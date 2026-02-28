#include "jobs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <errno.h>

/* ================================================================== *
 * 全局变量定义
 * ================================================================== */
Job   job_list[MAX_JOBS];
int   num_jobs          = 0;

int            shell_terminal      = -1;
pid_t          shell_pgid          = 0;
struct termios shell_tmodes;
int            shell_is_interactive = 0;

/* ================================================================== *
 * init_job_control
 *
 * 将 Shell 自身放入前台进程组，并保存终端属性。
 * 若 stdout 不是终端（脚本/管道模式），则跳过。
 * ================================================================== */
void init_job_control(void)
{
    shell_terminal = STDIN_FILENO;
    shell_is_interactive = isatty(shell_terminal);

    if (!shell_is_interactive)
        return;

    /* 等到自己成为前台进程组 */
    while (tcgetpgrp(shell_terminal) != (shell_pgid = getpgrp()))
        kill(-shell_pgid, SIGTTIN);

    /* 忽略作业控制相关信号 */
    signal(SIGINT,  SIG_IGN);
    signal(SIGQUIT, SIG_IGN);
    signal(SIGTSTP, SIG_IGN);
    signal(SIGTTIN, SIG_IGN);
    signal(SIGTTOU, SIG_IGN);

    /* 建立独立进程组并抢占终端 */
    shell_pgid = getpid();
    if (setpgid(shell_pgid, shell_pgid) < 0) {
        perror("my_shell: setpgid");
        exit(EXIT_FAILURE);
    }
    tcsetpgrp(shell_terminal, shell_pgid);

    /* 保存初始终端属性 */
    tcgetattr(shell_terminal, &shell_tmodes);

    memset(job_list, 0, sizeof(job_list));
    num_jobs = 0;
}

/* ================================================================== *
 * add_job
 * ================================================================== */
int add_job(pid_t pgid, const char *cmd, JobStatus status)
{
    if (num_jobs >= MAX_JOBS) {
        fprintf(stderr, "my_shell: 作业数已达上限 %d\n", MAX_JOBS);
        return -1;
    }

    /* 找空槽 */
    int slot = -1;
    for (int i = 0; i < MAX_JOBS; i++) {
        if (job_list[i].pgid == 0) {
            slot = i;
            break;
        }
    }
    if (slot < 0) return -1;

    /* 分配作业号（找最小未使用的正整数） */
    int job_id = 1;
    int found  = 1;
    while (found) {
        found = 0;
        for (int i = 0; i < MAX_JOBS; i++) {
            if (job_list[i].pgid != 0 && job_list[i].job_id == job_id) {
                job_id++;
                found = 1;
                break;
            }
        }
    }

    job_list[slot].job_id      = job_id;
    job_list[slot].pgid        = pgid;
    job_list[slot].command_str = strdup(cmd ? cmd : "");
    job_list[slot].status      = status;
    job_list[slot].notified    = 0;
    num_jobs++;
    return job_id;
}

/* ================================================================== *
 * remove_job_by_id
 * ================================================================== */
void remove_job_by_id(int job_id)
{
    for (int i = 0; i < MAX_JOBS; i++) {
        if (job_list[i].pgid != 0 && job_list[i].job_id == job_id) {
            free(job_list[i].command_str);
            memset(&job_list[i], 0, sizeof(Job));
            num_jobs--;
            return;
        }
    }
}

/* ================================================================== *
 * find_job_by_id / find_job_by_pgid
 * ================================================================== */
Job *find_job_by_id(int job_id)
{
    for (int i = 0; i < MAX_JOBS; i++) {
        if (job_list[i].pgid != 0 && job_list[i].job_id == job_id)
            return &job_list[i];
    }
    return NULL;
}

Job *find_job_by_pgid(pid_t pgid)
{
    for (int i = 0; i < MAX_JOBS; i++) {
        if (job_list[i].pgid == pgid)
            return &job_list[i];
    }
    return NULL;
}

/* ================================================================== *
 * update_job_status
 *
 * 非阻塞地收割所有后台僵尸进程，更新作业状态并打印已完成的作业。
 * ================================================================== */
void update_job_status(void)
{
    int   status;
    pid_t pid;

    while ((pid = waitpid(-1, &status, WNOHANG | WUNTRACED)) > 0) {
        /* 找到对应的进程组 */
        Job *job = NULL;
        for (int i = 0; i < MAX_JOBS; i++) {
            /* 简单策略：遍历所有作业，pgid 不一定等于 pid，
               但对于单进程后台命令 pgid == pid */
            if (job_list[i].pgid != 0 && job_list[i].pgid == (pid_t)pid) {
                job = &job_list[i];
                break;
            }
        }
        if (!job) continue;

        if (WIFSTOPPED(status)) {
            job->status = JOB_STOPPED;
        } else if (WIFEXITED(status) || WIFSIGNALED(status)) {
            job->status   = JOB_DONE;
            job->notified = 0;
        }
    }

    /* 通知并清理已完成的后台作业 */
    for (int i = 0; i < MAX_JOBS; i++) {
        Job *job = &job_list[i];
        if (job->pgid == 0) continue;
        if (job->status == JOB_DONE && !job->notified) {
            printf("\n[%d]  完成    %s\n", job->job_id, job->command_str);
            job->notified = 1;
            remove_job_by_id(job->job_id);
        }
    }
}

/* ================================================================== *
 * print_jobs
 * ================================================================== */
void print_jobs(void)
{
    for (int i = 0; i < MAX_JOBS; i++) {
        Job *job = &job_list[i];
        if (job->pgid == 0) continue;

        const char *state_str;
        switch (job->status) {
            case JOB_RUNNING: state_str = "运行中"; break;
            case JOB_STOPPED: state_str = "已停止"; break;
            case JOB_DONE:    state_str = "已完成"; break;
            default:          state_str = "未知";   break;
        }
        printf("[%d]  %-6s  %s\n", job->job_id, state_str, job->command_str);
    }
}

/* ================================================================== *
 * wait_for_foreground_job
 *
 * 阻塞等待前台进程组执行完毕（或被停止）。
 * ================================================================== */
void wait_for_foreground_job(Job *job)
{
    int status;
    pid_t pid;

    /* 等待整个进程组 */
    while ((pid = waitpid(-job->pgid, &status, WUNTRACED)) > 0) {
        if (WIFSTOPPED(status)) {
            job->status = JOB_STOPPED;
            /* 保存终端属性以便后续恢复 */
            if (shell_is_interactive)
                tcgetattr(shell_terminal, &job->tmodes);
            printf("\n[%d]  已停止  %s\n", job->job_id, job->command_str);
            break;
        }
        /* WIFEXITED 或 WIFSIGNALED：继续等待剩余进程 */
        if (WIFEXITED(status) || WIFSIGNALED(status)) {
            /* 判断是否整个进程组都退出了 */
            /* 简单实现：继续 waitpid 直到 ECHILD */
        }
    }

    if (job->status != JOB_STOPPED) {
        /* 清理已结束的前台作业（不加入后台列表） */
        remove_job_by_id(job->job_id);
    }
}

/* ================================================================== *
 * put_job_in_foreground
 * ================================================================== */
void put_job_in_foreground(Job *job, int cont)
{
    if (!job) return;

    if (shell_is_interactive) {
        /* 把终端控制权交给目标进程组 */
        tcsetpgrp(shell_terminal, job->pgid);
        /* 恢复该作业保存的终端属性 */
        if (cont)
            tcsetattr(shell_terminal, TCSADRAIN, &job->tmodes);
    }

    job->status = JOB_RUNNING;
    if (cont)
        kill(-job->pgid, SIGCONT);

    wait_for_foreground_job(job);

    /* 将终端控制权归还给 Shell */
    if (shell_is_interactive) {
        tcsetpgrp(shell_terminal, shell_pgid);
        tcgetattr(shell_terminal, &job->tmodes);
        tcsetattr(shell_terminal, TCSADRAIN, &shell_tmodes);
    }
}

/* ================================================================== *
 * put_job_in_background
 * ================================================================== */
void put_job_in_background(Job *job, int cont)
{
    if (!job) return;
    job->status = JOB_RUNNING;
    if (cont)
        kill(-job->pgid, SIGCONT);
}
