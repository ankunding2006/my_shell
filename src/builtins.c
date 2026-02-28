#include "builtins.h"
#include "jobs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>

/* ================================================================== *
 * 内置命令表
 * ================================================================== */
static const char *builtin_names[] = {
    "cd", "exit", "quit",
    "jobs",
    "fg", "bg",
    "export", "unset",
    "help",
    "pwd",
    NULL
};

int is_builtin(const char *cmd)
{
    if (!cmd) return 0;
    for (int i = 0; builtin_names[i]; i++) {
        if (strcmp(cmd, builtin_names[i]) == 0)
            return 1;
    }
    return 0;
}

/* ================================================================== *
 * 内置命令实现
 * ================================================================== */

/* ---- cd ---- */
static int builtin_cd(Command *cmd)
{
    const char *dir = NULL;

    if (cmd->argc == 1) {
        /* 无参数：回到家目录 */
        dir = getenv("HOME");
        if (!dir) {
            fprintf(stderr, "cd: HOME 未设置\n");
            return 1;
        }
    } else if (cmd->argc == 2) {
        dir = cmd->argv[1];
        /* cd - ：切回上一个目录 */
        if (strcmp(dir, "-") == 0) {
            dir = getenv("OLDPWD");
            if (!dir) {
                fprintf(stderr, "cd: OLDPWD 未设置\n");
                return 1;
            }
            printf("%s\n", dir);
        }
    } else {
        fprintf(stderr, "cd: 参数过多\n");
        return 1;
    }

    /* 保存当前目录为 OLDPWD */
    char cwd[4096];
    if (getcwd(cwd, sizeof(cwd)))
        setenv("OLDPWD", cwd, 1);

    if (chdir(dir) != 0) {
        fprintf(stderr, "cd: %s: %s\n", dir, strerror(errno));
        return 1;
    }

    /* 更新 PWD */
    if (getcwd(cwd, sizeof(cwd)))
        setenv("PWD", cwd, 1);

    return 0;
}

/* ---- pwd ---- */
static int builtin_pwd(Command *cmd)
{
    (void)cmd;
    char cwd[4096];
    if (!getcwd(cwd, sizeof(cwd))) {
        perror("pwd");
        return 1;
    }
    printf("%s\n", cwd);
    return 0;
}

/* ---- export ---- */
static int builtin_export(Command *cmd)
{
    if (cmd->argc == 1) {
        /* 无参数：列出所有环境变量 */
        extern char **environ;
        for (char **ep = environ; *ep; ep++)
            printf("export %s\n", *ep);
        return 0;
    }

    for (int i = 1; i < cmd->argc; i++) {
        char *arg = cmd->argv[i];
        char *eq  = strchr(arg, '=');
        if (eq) {
            /* export VAR=value */
            *eq = '\0';
            setenv(arg, eq + 1, 1);
            *eq = '=';
        } else {
            /* export VAR（只标记，值已存在或为空） */
            const char *val = getenv(arg);
            setenv(arg, val ? val : "", 1);
        }
    }
    return 0;
}

/* ---- unset ---- */
static int builtin_unset(Command *cmd)
{
    if (cmd->argc < 2) {
        fprintf(stderr, "unset: 缺少变量名\n");
        return 1;
    }
    for (int i = 1; i < cmd->argc; i++)
        unsetenv(cmd->argv[i]);
    return 0;
}

/* ---- jobs ---- */
static int builtin_jobs(Command *cmd)
{
    (void)cmd;
    update_job_status();
    print_jobs();
    return 0;
}

/* ---- fg ---- */
static int builtin_fg(Command *cmd)
{
    int job_id;

    if (cmd->argc < 2) {
        /* 默认操作最近的一个作业 */
        job_id = -1;
        for (int i = 0; i < MAX_JOBS; i++) {
            if (job_list[i].pgid != 0) {
                if (job_id < job_list[i].job_id)
                    job_id = job_list[i].job_id;
            }
        }
        if (job_id < 0) {
            fprintf(stderr, "fg: 没有当前作业\n");
            return 1;
        }
    } else {
        /* 支持 "fg 1" 或 "fg %1" */
        const char *arg = cmd->argv[1];
        if (arg[0] == '%') arg++;
        job_id = atoi(arg);
    }

    Job *job = find_job_by_id(job_id);
    if (!job) {
        fprintf(stderr, "fg: %%%d: 没有这样的作业\n", job_id);
        return 1;
    }

    printf("%s\n", job->command_str);
    put_job_in_foreground(job, (job->status == JOB_STOPPED) ? 1 : 0);
    return 0;
}

/* ---- bg ---- */
static int builtin_bg(Command *cmd)
{
    int job_id;

    if (cmd->argc < 2) {
        job_id = -1;
        /* 找最近停止的作业 */
        for (int i = 0; i < MAX_JOBS; i++) {
            if (job_list[i].pgid != 0 && job_list[i].status == JOB_STOPPED) {
                if (job_id < job_list[i].job_id)
                    job_id = job_list[i].job_id;
            }
        }
        if (job_id < 0) {
            fprintf(stderr, "bg: 没有已停止的作业\n");
            return 1;
        }
    } else {
        const char *arg = cmd->argv[1];
        if (arg[0] == '%') arg++;
        job_id = atoi(arg);
    }

    Job *job = find_job_by_id(job_id);
    if (!job) {
        fprintf(stderr, "bg: %%%d: 没有这样的作业\n", job_id);
        return 1;
    }

    printf("[%d] %s &\n", job->job_id, job->command_str);
    put_job_in_background(job, 1);
    return 0;
}

/* ---- help ---- */
static int builtin_help(Command *cmd)
{
    (void)cmd;
    printf(
        "my_shell 内置命令：\n"
        "  cd [目录]        切换工作目录（不带参数则回 HOME）\n"
        "  pwd              显示当前目录\n"
        "  export [VAR=值]  设置/查看环境变量\n"
        "  unset VAR        删除环境变量\n"
        "  jobs             列出后台/停止的作业\n"
        "  fg [%%作业号]     将作业切换到前台\n"
        "  bg [%%作业号]     将已停止作业在后台继续运行\n"
        "  help             显示此帮助信息\n"
        "  exit/quit [n]    退出 Shell（可选退出码）\n"
        "\n"
        "特殊语法：\n"
        "  cmd1 | cmd2      管道\n"
        "  cmd < file       输入重定向\n"
        "  cmd > file       输出重定向（覆盖）\n"
        "  cmd >> file      输出重定向（追加）\n"
        "  cmd &            后台运行\n"
    );
    return 0;
}

/* ================================================================== *
 * execute_builtin
 * ================================================================== */
int execute_builtin(Command *cmd)
{
    if (!cmd || cmd->argc == 0) return 1;

    const char *name = cmd->argv[0];

    if (strcmp(name, "cd") == 0)
        return builtin_cd(cmd);

    if (strcmp(name, "pwd") == 0)
        return builtin_pwd(cmd);

    if (strcmp(name, "export") == 0)
        return builtin_export(cmd);

    if (strcmp(name, "unset") == 0)
        return builtin_unset(cmd);

    if (strcmp(name, "jobs") == 0)
        return builtin_jobs(cmd);

    if (strcmp(name, "fg") == 0)
        return builtin_fg(cmd);

    if (strcmp(name, "bg") == 0)
        return builtin_bg(cmd);

    if (strcmp(name, "help") == 0)
        return builtin_help(cmd);

    if (strcmp(name, "exit") == 0 || strcmp(name, "quit") == 0) {
        int code = 0;
        if (cmd->argc >= 2)
            code = atoi(cmd->argv[1]);
        exit(code);   /* 直接退出进程 */
    }

    fprintf(stderr, "my_shell: 未知内置命令: %s\n", name);
    return 1;
}
