#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <sys/wait.h>

#include "parser.h"
#include "executor.h"
#include "jobs.h"
#include "builtins.h"

/* ================================================================== *
 * 全局：最近一次退出码（用于提示符显示）
 * ================================================================== */
static int last_exit_code = 0;

/* ================================================================== *
 * SIGCHLD 处理：非阻塞地回收后台进程
 * ================================================================== */
static void sigchld_handler(int sig)
{
    (void)sig;
    /* 延迟处理：在主循环中调用 update_job_status() */
}

/* ================================================================== *
 * SIGINT 处理：交互时只打印换行，不退出 Shell
 * ================================================================== */
static void sigint_handler(int sig)
{
    (void)sig;
    write(STDOUT_FILENO, "\n", 1);
}

/* ================================================================== *
 * 打印提示符
 * ================================================================== */
static void print_prompt(void)
{
    /* 格式：  用户名@主机名:目录 [退出码] $ */
    const char *pwd  = getenv("PWD");
    const char *home = getenv("HOME");
    char display_pwd[512] = {0};

    if (pwd) {
        if (home && strncmp(pwd, home, strlen(home)) == 0) {
            snprintf(display_pwd, sizeof(display_pwd),
                     "~%s", pwd + strlen(home));
        } else {
            strncpy(display_pwd, pwd, sizeof(display_pwd) - 1);
        }
    } else {
        strncpy(display_pwd, "?", sizeof(display_pwd) - 1);
    }

    /* 颜色转义（仅在交互终端中使用） */
    if (shell_is_interactive) {
        if (last_exit_code == 0)
            printf("\033[1;32mmy_shell\033[0m:\033[1;34m%s\033[0m$ ",
                   display_pwd);
        else
            printf("\033[1;32mmy_shell\033[0m:\033[1;34m%s\033[0m"
                   "\033[1;31m[%d]\033[0m$ ",
                   display_pwd, last_exit_code);
    } else {
        /* 非交互（脚本模式）：无提示符 */
    }
    fflush(stdout);
}

/* ================================================================== *
 * 处理变量展开（简单的 $VAR 和 ${VAR}）
 * ================================================================== */
static void expand_variables(char *line, size_t size)
{
    char result[MAX_INPUT];
    char *r = result;
    char *p = line;

    while (*p && (size_t)(r - result) < size - 1) {
        if (*p == '$') {
            p++;
            char varname[256] = {0};
            int vi = 0;
            int braced = 0;

            if (*p == '{') {
                braced = 1;
                p++;
                while (*p && *p != '}' && vi < 255)
                    varname[vi++] = *p++;
                if (*p == '}') p++;
            } else if (*p == '?') {
                /* $? 上一命令退出码 */
                char tmp[16];
                snprintf(tmp, sizeof(tmp), "%d", last_exit_code);
                for (char *t = tmp; *t && (size_t)(r - result) < size - 1; t++)
                    *r++ = *t;
                p++;
                continue;
            } else if (*p == '$') {
                /* $$ 当前 Shell PID */
                char tmp[16];
                snprintf(tmp, sizeof(tmp), "%d", (int)getpid());
                for (char *t = tmp; *t && (size_t)(r - result) < size - 1; t++)
                    *r++ = *t;
                p++;
                continue;
            } else {
                while ((*p == '_' || (*p >= 'a' && *p <= 'z') ||
                        (*p >= 'A' && *p <= 'Z') ||
                        (*p >= '0' && *p <= '9')) && vi < 255)
                    varname[vi++] = *p++;
                (void)braced;
            }

            if (vi > 0) {
                const char *val = getenv(varname);
                if (val) {
                    while (*val && (size_t)(r - result) < size - 1)
                        *r++ = *val++;
                }
            } else {
                *r++ = '$';
            }
        } else {
            *r++ = *p++;
        }
    }
    *r = '\0';
    strncpy(line, result, size - 1);
    line[size - 1] = '\0';
}

/* ================================================================== *
 * main
 * ================================================================== */
int main(int argc, char *argv[])
{
    /* ---- 初始化作业控制 ---- */
    init_job_control();

    /* ---- 注册信号 ---- */
    if (shell_is_interactive) {
        signal(SIGCHLD, sigchld_handler);
        signal(SIGINT,  sigint_handler);
    }

    /* ---- 脚本模式：从文件读取命令 ---- */
    FILE *input = stdin;
    if (argc >= 2) {
        input = fopen(argv[1], "r");
        if (!input) {
            fprintf(stderr, "my_shell: 无法打开文件 %s: %s\n",
                    argv[1], strerror(errno));
            return 1;
        }
    }

    /* ---- 设置初始 PWD ---- */
    {
        char cwd[4096];
        if (getcwd(cwd, sizeof(cwd)))
            setenv("PWD", cwd, 0);
    }

    /* ---- 主循环 ---- */
    char    line[MAX_INPUT];
    Pipeline pipeline;

    while (1) {
        /* 检查后台作业状态 */
        update_job_status();

        /* 打印提示符 */
        if (input == stdin)
            print_prompt();

        /* 读取输入 */
        if (!fgets(line, sizeof(line), input)) {
            if (feof(input)) {
                if (shell_is_interactive)
                    printf("\nexit\n");
                break;
            }
            if (errno == EINTR) {
                clearerr(input);
                continue; /* 被信号中断，重试 */
            }
            perror("fgets");
            break;
        }

        /* 展开变量 */
        expand_variables(line, sizeof(line));

        /* 解析 */
        if (parse_line(line, &pipeline) < 0)
            continue; /* 空行或语法错误 */

        /* 执行 */
        last_exit_code = execute_pipeline(&pipeline);

        /* 释放资源 */
        free_pipeline(&pipeline);
    }

    if (input != stdin)
        fclose(input);

    return last_exit_code;
}
