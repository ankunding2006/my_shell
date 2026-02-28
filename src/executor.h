#ifndef EXECUTOR_H
#define EXECUTOR_H

#include "parser.h"

/**
 * 执行一条完整的管道命令。
 * 返回最后一条命令的退出码（前台），或 0（后台立即返回）。
 */
int execute_pipeline(Pipeline *pipeline);

#endif /* EXECUTOR_H */
