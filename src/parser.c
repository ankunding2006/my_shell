#include "parser.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* ------------------------------------------------------------------ *
 * 内部辅助：从 src 中读取下一个 token（只读扫描，不修改 line）
 *
 * 特殊单字符 token：  |  <  >  &
 * 双字符 token：      >>
 * 普通 token：        连续非空白、非特殊字符（支持 "双引号" 包围的字符串）
 *
 * *pos 在返回后指向 token 之后的位置。
 * 返回值：堆上分配的字符串（需调用方 free），NULL 表示行尾或出错。
 * ------------------------------------------------------------------ */
static char *next_token(const char *line, int *pos)
{
    const char *p = line + *pos;

    /* 跳空白 */
    while (*p && isspace((unsigned char)*p)) p++;

    if (!*p) {
        *pos = (int)(p - line);
        return NULL;
    }

    /* 双字符：>> */
    if (p[0] == '>' && p[1] == '>') {
        *pos = (int)(p - line) + 2;
        return strdup(">>");
    }

    /* 单字符特殊符号 */
    if (*p == '|' || *p == '<' || *p == '>' || *p == '&') {
        *pos = (int)(p - line) + 1;
        char buf[2] = { *p, '\0' };
        return strdup(buf);
    }

    /* 带双引号的字符串 */
    if (*p == '"') {
        const char *start = p + 1;
        const char *end   = strchr(start, '"');
        if (!end) end = start + strlen(start);
        *pos = (int)(end - line) + 1; /* 跳过闭合引号 */
        return strndup(start, (size_t)(end - start));
    }

    /* 普通 token */
    {
        const char *start = p;
        while (*p && !isspace((unsigned char)*p) &&
               *p != '|' && *p != '<' && *p != '>' &&
               *p != '&' && *p != '"') {
            p++;
        }
        *pos = (int)(p - line);
        return strndup(start, (size_t)(p - start));
    }
}

/* ------------------------------------------------------------------ *
 * parse_line
 *
 * 将 line 拆分为 Pipeline（line 不再被修改）。
 * ------------------------------------------------------------------ */
int parse_line(char *line, Pipeline *pipeline)
{
    if (!line || !pipeline)
        return -1;

    /* 初始化 */
    memset(pipeline, 0, sizeof(*pipeline));

    /* 去掉末尾换行 */
    {
        size_t len = strlen(line);
        while (len > 0 && (line[len-1] == '\n' || line[len-1] == '\r'))
            line[--len] = '\0';
    }

    /* 去掉注释（# 之后的内容） */
    {
        char *comment = strchr(line, '#');
        if (comment) *comment = '\0';
    }

    int   pos          = 0;
    int   cmd_idx      = 0;
    Command *cur       = &pipeline->commands[0];
    memset(cur, 0, sizeof(*cur));

    char *tok;
    while ((tok = next_token(line, &pos)) != NULL) {

        /* ---- 管道符 ---- */
        if (strcmp(tok, "|") == 0) {
            free(tok);
            if (cur->argc == 0) {
                fprintf(stderr, "my_shell: 语法错误：| 前缺少命令\n");
                return -1;
            }
            cur->argv[cur->argc] = NULL;
            cmd_idx++;
            if (cmd_idx >= MAX_COMMANDS) {
                fprintf(stderr, "my_shell: 管道段数超过上限 %d\n", MAX_COMMANDS);
                return -1;
            }
            cur = &pipeline->commands[cmd_idx];
            memset(cur, 0, sizeof(*cur));
            continue;
        }

        /* ---- 后台符 ---- */
        if (strcmp(tok, "&") == 0) {
            free(tok);
            pipeline->background = 1;
            continue;
        }

        /* ---- 追加输出重定向 >> ---- */
        if (strcmp(tok, ">>") == 0) {
            free(tok);
            char *file = next_token(line, &pos);
            if (!file) {
                fprintf(stderr, "my_shell: >> 后缺少文件名\n");
                return -1;
            }
            cur->output_file = file; /* next_token 已 strdup */
            cur->append      = 1;
            continue;
        }

        /* ---- 输出重定向 > ---- */
        if (strcmp(tok, ">") == 0) {
            free(tok);
            char *file = next_token(line, &pos);
            if (!file) {
                fprintf(stderr, "my_shell: > 后缺少文件名\n");
                return -1;
            }
            cur->output_file = file;
            cur->append      = 0;
            continue;
        }

        /* ---- 输入重定向 < ---- */
        if (strcmp(tok, "<") == 0) {
            free(tok);
            char *file = next_token(line, &pos);
            if (!file) {
                fprintf(stderr, "my_shell: < 后缺少文件名\n");
                return -1;
            }
            cur->input_file = file;
            continue;
        }

        /* ---- 普通参数 ---- */
        if (cur->argc >= MAX_ARGS - 1) {
            free(tok);
            fprintf(stderr, "my_shell: 参数过多（上限 %d）\n", MAX_ARGS - 1);
            return -1;
        }
        cur->argv[cur->argc++] = tok; /* tok 已是堆上字符串，直接存储 */
    }

    /* 收尾 */
    cur->argv[cur->argc] = NULL;
    pipeline->num_commands = cmd_idx + 1;

    /* 空行 */
    if (pipeline->num_commands == 1 && pipeline->commands[0].argc == 0) {
        pipeline->num_commands = 0;
        return -1;
    }

    return 0;
}

/* ------------------------------------------------------------------ *
 * free_pipeline
 * ------------------------------------------------------------------ */
void free_pipeline(Pipeline *pipeline)
{
    if (!pipeline) return;

    for (int i = 0; i < pipeline->num_commands; i++) {
        Command *cmd = &pipeline->commands[i];
        for (int j = 0; j < cmd->argc; j++) {
            free(cmd->argv[j]);
            cmd->argv[j] = NULL;
        }
        free(cmd->input_file);
        free(cmd->output_file);
        cmd->input_file  = NULL;
        cmd->output_file = NULL;
    }
}

/* ------------------------------------------------------------------ *
 * print_pipeline（调试用）
 * ------------------------------------------------------------------ */
void print_pipeline(const Pipeline *pipeline)
{
    if (!pipeline) return;
    printf("[Pipeline] %d 段命令, 后台=%d\n",
           pipeline->num_commands, pipeline->background);
    for (int i = 0; i < pipeline->num_commands; i++) {
        const Command *cmd = &pipeline->commands[i];
        printf("  [%d] argc=%d argv=", i, cmd->argc);
        for (int j = 0; j < cmd->argc; j++)
            printf("'%s' ", cmd->argv[j]);
        if (cmd->input_file)  printf(" <'%s'", cmd->input_file);
        if (cmd->output_file) printf(" %s'%s'",
                                     cmd->append ? ">>" : ">",
                                     cmd->output_file);
        printf("\n");
    }
}
