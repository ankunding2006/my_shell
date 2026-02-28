#ifndef PARSER_H
#define PARSER_H

#define MAX_ARGS     128   /* 单条命令最多参数数 */
#define MAX_COMMANDS  32   /* 管道中最多命令段数 */
#define MAX_INPUT    4096  /* 输入行最大长度     */

/* 单条命令（管道一段） */
typedef struct {
    char  *argv[MAX_ARGS]; /* 参数向量，末尾为 NULL */
    int    argc;           /* 参数个数             */
    char  *input_file;     /* 输入重定向文件名      */
    char  *output_file;    /* 输出重定向文件名      */
    int    append;         /* 1 = ">>"，0 = ">"    */
} Command;

/* 一条管道（多段命令） */
typedef struct {
    Command commands[MAX_COMMANDS]; /* 各段命令         */
    int     num_commands;           /* 命令段数         */
    int     background;             /* 1 = 后台运行 (&) */
} Pipeline;

/**
 * 解析输入行，结果写入 pipeline。
 * 返回  0  成功
 * 返回 -1  解析错误（语法错误、行为空等）
 */
int  parse_line(char *line, Pipeline *pipeline);

/** 释放 pipeline 中动态分配的内存 */
void free_pipeline(Pipeline *pipeline);

/** 调试用：打印 pipeline 结构 */
void print_pipeline(const Pipeline *pipeline);

#endif /* PARSER_H */
