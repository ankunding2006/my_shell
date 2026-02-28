#ifndef BUILTINS_H
#define BUILTINS_H

#include "parser.h"

/**
 * 判断 cmd 是否为内置命令。
 * 返回 1 是内置命令，0 不是。
 */
int is_builtin(const char *cmd);

/**
 * 执行内置命令。
 * 返回退出码（0 成功，非 0 失败）。
 * 返回 -2 表示请求退出 Shell。
 */
int execute_builtin(Command *cmd);

#endif /* BUILTINS_H */
