#ifndef JOBS_H
#define JOBS_H

#include <sys/types.h>
#include <termios.h>

#define MAX_JOBS 64

/* 作业状态 */
typedef enum {
    JOB_RUNNING = 0,
    JOB_STOPPED,
    JOB_DONE
} JobStatus;

/* 作业描述符 */
typedef struct {
    int           job_id;      /* Shell 作业号（1?based）    */
    pid_t         pgid;        /* 进程组 ID                  */
    char         *command_str; /* 原始命令字符串              */
    JobStatus     status;      /* 当前状态                   */
    struct termios tmodes;     /* 前台时保存的终端模式        */
    int           notified;    /* 已向用户通知完成？          */
} Job;

/* ---- 全局变量（在 jobs.c 中定义） ---- */
extern Job   job_list[MAX_JOBS];
extern int   num_jobs;

extern int            shell_terminal;  /* Shell 控制终端 fd  */
extern pid_t          shell_pgid;      /* Shell 进程组 ID    */
extern struct termios shell_tmodes;    /* Shell 终端模式      */
extern int            shell_is_interactive; /* Shell 是否交互模式 */

/* ---- 初始化 ---- */
void init_job_control(void);

/* ---- 作业列表管理 ---- */
int   add_job(pid_t pgid, const char *cmd, JobStatus status);
void  remove_job_by_id(int job_id);
Job  *find_job_by_id(int job_id);
Job  *find_job_by_pgid(pid_t pgid);

/* ---- 状态更新 ---- */
void  update_job_status(void);     /* 以 WNOHANG 方式非阻塞检查全部后台作业 */
void  print_jobs(void);            /* 打印作业列表（对应 jobs 内置命令）     */

/* ---- 前/后台切换 ---- */
void  put_job_in_foreground(Job *job, int cont); /* cont=1 时发 SIGCONT */
void  put_job_in_background(Job *job, int cont);

/* ---- 等待前台作业完成 ---- */
void  wait_for_foreground_job(Job *job);

#endif /* JOBS_H */
