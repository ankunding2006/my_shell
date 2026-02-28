#include "executor.h"
#include "builtins.h"
#include "jobs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <errno.h>
#include <sys/wait.h>

/* ================================================================== *
 * 内部辅助：在子进程中设置重定向
 * ================================================================== */
static int setup_redirections(Command *cmd)
{
    /* 输入重定向 */
    if (cmd->input_file) {
        int fd = open(cmd->input_file, O_RDONLY);
        if (fd < 0) {
            fprintf(stderr, "my_shell: %s: %s\n",
                    cmd->input_file, strerror(errno));
            return -1;
        }
        if (dup2(fd, STDIN_FILENO) < 0) {
            perror("dup2 stdin");
            close(fd);
            return -1;
        }
        close(fd);
    }

    /* 输出重定向 */
    if (cmd->output_file) {
        int flags = O_WRONLY | O_CREAT | (cmd->append ? O_APPEND : O_TRUNC);
        int fd = open(cmd->output_file, flags, 0644);
        if (fd < 0) {
            fprintf(stderr, "my_shell: %s: %s\n",
                    cmd->output_file, strerror(errno));
            return -1;
        }
        if (dup2(fd, STDOUT_FILENO) < 0) {
            perror("dup2 stdout");
            close(fd);
            return -1;
        }
        close(fd);
    }

    return 0;
}

/* ================================================================== *
 * 内部辅助：在子进程中恢复信号默认行为
 * ================================================================== */
static void restore_child_signals(void)
{
    signal(SIGINT,  SIG_DFL);
    signal(SIGQUIT, SIG_DFL);
    signal(SIGTSTP, SIG_DFL);
    signal(SIGTTIN, SIG_DFL);
    signal(SIGTTOU, SIG_DFL);
    signal(SIGCHLD, SIG_DFL);
}

/* ================================================================== *
 * execute_pipeline
 * ================================================================== */
int execute_pipeline(Pipeline *pipeline)
{
    if (!pipeline || pipeline->num_commands == 0)
        return 0;

    int    n   = pipeline->num_commands;
    int    bg  = pipeline->background;

    /* ---- 单内置命令（无管道,无重定向）：直接在当前进程执行 ---- */
    if (n == 1 &&
        is_builtin(pipeline->commands[0].argv[0]) &&
        !pipeline->commands[0].input_file &&
        !pipeline->commands[0].output_file &&
        !bg)
    {
        return execute_builtin(&pipeline->commands[0]);
    }

    /* ---- 非交互时将 bg 当前台处理（避免僵尸） ---- */
    if (!shell_is_interactive)
        bg = 0;

    /* ---- 创建管道数组：n 条命令需要 n-1 条管道 ---- */
    int pipes[MAX_COMMANDS - 1][2];
    for (int i = 0; i < n - 1; i++) {
        if (pipe(pipes[i]) < 0) {
            perror("pipe");
            return -1;
        }
    }

    /* ---- 进程组 ID（第一个子进程的 pid）和所有子进程 pid 列表 ---- */
    pid_t pgid         = 0;
    pid_t pids[MAX_COMMANDS];
    memset(pids, 0, sizeof(pids));

    /* ---- 构造命令字符串（用于作业显示） ---- */
    char cmd_str[1024] = {0};
    for (int i = 0; i < n; i++) {
        for (int j = 0; j < pipeline->commands[i].argc; j++) {
            strncat(cmd_str, pipeline->commands[i].argv[j],
                    sizeof(cmd_str) - strlen(cmd_str) - 1);
            if (j < pipeline->commands[i].argc - 1)
                strncat(cmd_str, " ", sizeof(cmd_str) - strlen(cmd_str) - 1);
        }
        if (i < n - 1)
            strncat(cmd_str, " | ", sizeof(cmd_str) - strlen(cmd_str) - 1);
    }

    /* ---- fork 每条命令 ---- */
    for (int i = 0; i < n; i++) {
        Command *cmd = &pipeline->commands[i];

        pid_t pid = fork();
        if (pid < 0) {
            perror("fork");
            for (int k = 0; k < n - 1; k++) {
                close(pipes[k][0]);
                close(pipes[k][1]);
            }
            return -1;
        }

        if (pid == 0) {
            /* ======== 子进程 ======== */

            /* 设置进程组（仅交互模式） */
            if (shell_is_interactive) {
                if (pgid == 0) pgid = getpid();
                setpgid(0, pgid);
                if (!bg)
                    tcsetpgrp(shell_terminal, pgid);
            }

            restore_child_signals();

            /* 连接管道 stdin */
            if (i > 0) {
                if (dup2(pipes[i-1][0], STDIN_FILENO) < 0) {
                    perror("dup2 pipe stdin");
                    exit(EXIT_FAILURE);
                }
            }

            /* 连接管道 stdout */
            if (i < n - 1) {
                if (dup2(pipes[i][1], STDOUT_FILENO) < 0) {
                    perror("dup2 pipe stdout");
                    exit(EXIT_FAILURE);
                }
            }

            /* 关闭所有管道 fd */
            for (int k = 0; k < n - 1; k++) {
                close(pipes[k][0]);
                close(pipes[k][1]);
            }

            /* 设置文件重定向 */
            if (setup_redirections(cmd) < 0)
                exit(EXIT_FAILURE);

            /* 执行命令 */
            if (is_builtin(cmd->argv[0])) {
                exit(execute_builtin(cmd));
            } else {
                execvp(cmd->argv[0], cmd->argv);
                fprintf(stderr, "my_shell: %s: %s\n",
                        cmd->argv[0], strerror(errno));
                exit(EXIT_FAILURE);
            }
        }

        /* ======== 父进程 ======== */
        pids[i] = pid;
        if (shell_is_interactive) {
            if (pgid == 0) pgid = pid;
            setpgid(pid, pgid);
        } else {
            if (pgid == 0) pgid = pid;
        }
    }

    /* ---- 父进程关闭所有管道 ---- */
    for (int k = 0; k < n - 1; k++) {
        close(pipes[k][0]);
        close(pipes[k][1]);
    }

    /* ---- 注册作业 ---- */
    int job_id = add_job(pgid, cmd_str, JOB_RUNNING);
    Job *job   = find_job_by_pgid(pgid);

    if (bg) {
        printf("[%d] %d\n", job_id, (int)pgid);
        return 0;
    }

    /* 前台（交互模式）：交由作业控制等待 */
    if (shell_is_interactive && job) {
        tcsetpgrp(shell_terminal, pgid);
        put_job_in_foreground(job, 0);
        return 0;
    }

    /* 非交互（脚本、管道输入）：逐一 waitpid 具体 pid */
    int last_status = 0;
    for (int i = 0; i < n; i++) {
        int status = 0;
        if (waitpid(pids[i], &status, 0) > 0) {
            if (i == n - 1) {
                if (WIFEXITED(status))
                    last_status = WEXITSTATUS(status);
                else if (WIFSIGNALED(status))
                    last_status = 128 + WTERMSIG(status);
            }
        }
    }
    if (job) remove_job_by_id(job_id);
    return last_status;
}
