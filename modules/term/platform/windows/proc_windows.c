// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* proc_windows.c — term_proc on CreateProcessW and three anonymous pipes; the child runs in a
 * Job Object (KILL_ON_JOB_CLOSE), the counterpart of a POSIX process group. */
#include "term_win_spawn.h"

#include "term_proc.h"

typedef struct Child {
    DWORD pid;
    HANDLE hproc, hjob;
} Child;

static TermWinTable g_pipes;
static Child g_child[TERM_WIN_TABLE_SIZE];
static TwCommand g_cmd;

static Child *child_of(const TermProc *p)
{
    if (!p || p->pid < 0) return NULL;
    for (int i = 0; i < TERM_WIN_TABLE_SIZE; i++)
        if (g_child[i].hproc && g_child[i].pid == (DWORD)p->pid) return &g_child[i];
    return NULL;
}

static void close_pipe(int *fd)
{
    HANDLE h = (HANDLE)term_win_table_remove(&g_pipes, *fd);
    if (h) CloseHandle(h);
    *fd = -1;
}

static void drop_child(Child *c)
{
    if (c->hjob) CloseHandle(c->hjob);
    CloseHandle(c->hproc);
    memset(c, 0, sizeof *c);
}

int term_proc_spawn(TermProc *p, const char *path, char *const argv[], char *const envp[])
{
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE in_r = NULL, in_w = NULL, out_r = NULL, out_w = NULL, err_r = NULL, err_w = NULL;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION li;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    Child *c = NULL;
    HANDLE job;
    DWORD nowait = PIPE_NOWAIT;
    int rc, i;

    if (!p) return -EINVAL;
    p->in_fd = p->out_fd = p->err_fd = -1; p->pid = -1; p->status = 0;
    rc = tw_build(&g_cmd, path, argv, envp);
    if (rc < 0) return rc;
    for (i = 0; i < TERM_WIN_TABLE_SIZE && g_child[i].hproc; i++) {}
    if (i == TERM_WIN_TABLE_SIZE) { tw_wipe(&g_cmd); return -EMFILE; }
    c = &g_child[i];

    if (!CreatePipe(&in_r, &in_w, &sa, 0) || !CreatePipe(&out_r, &out_w, &sa, 0) ||
        !CreatePipe(&err_r, &err_w, &sa, 0)) {
        rc = -term_win_errno(GetLastError());
        goto fail;
    }
    /* Only the child's ends are inherited. */
    SetHandleInformation(in_w, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(out_r, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(err_r, HANDLE_FLAG_INHERIT, 0);
    SetNamedPipeHandleState(in_w, &nowait, NULL, NULL); /* a full stdin pipe must not block the UI */

    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = in_r; si.hStdOutput = out_w; si.hStdError = err_w;
    memset(&pi, 0, sizeof pi);
    if (!CreateProcessW(NULL, g_cmd.cmd, NULL, NULL, TRUE,
                        CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT,
                        g_cmd.has_env ? g_cmd.env : NULL, NULL, &si, &pi)) {
        rc = -term_win_errno(GetLastError());
        goto fail;
    }
    tw_wipe(&g_cmd);
    CloseHandle(in_r); CloseHandle(out_w); CloseHandle(err_w);
    in_r = out_w = err_w = NULL;

    job = CreateJobObjectW(NULL, NULL);
    if (job) {
        memset(&li, 0, sizeof li);
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof li) ||
            !AssignProcessToJobObject(job, pi.hProcess)) {
            CloseHandle(job);
            job = NULL;
        }
    }
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);

    c->pid = pi.dwProcessId; c->hproc = pi.hProcess; c->hjob = job;
    p->in_fd = term_win_table_add(&g_pipes, in_w);
    p->out_fd = term_win_table_add(&g_pipes, out_r);
    p->err_fd = term_win_table_add(&g_pipes, err_r);
    if (p->in_fd < 0 || p->out_fd < 0 || p->err_fd < 0) {
        if (job) TerminateJobObject(job, 1); else TerminateProcess(pi.hProcess, 1);
        drop_child(c);
        /* Table ids that were handed out close their handle; the rest are closed directly. */
        if (p->in_fd >= 0) close_pipe(&p->in_fd); else CloseHandle(in_w);
        if (p->out_fd >= 0) close_pipe(&p->out_fd); else CloseHandle(out_r);
        if (p->err_fd >= 0) close_pipe(&p->err_fd); else CloseHandle(err_r);
        p->in_fd = p->out_fd = p->err_fd = -1;
        return -EMFILE;
    }
    p->pid = (int)pi.dwProcessId;
    return 0;

fail:
    tw_wipe(&g_cmd);
    if (in_r) CloseHandle(in_r);
    if (in_w) CloseHandle(in_w);
    if (out_r) CloseHandle(out_r);
    if (out_w) CloseHandle(out_w);
    if (err_r) CloseHandle(err_r);
    if (err_w) CloseHandle(err_w);
    return rc;
}

long term_proc_read(int fd, unsigned char *buf, size_t n)
{
    HANDLE h = (HANDLE)term_win_table_get(&g_pipes, fd);
    DWORD avail = 0, got = 0;
    if (!h) return -EBADF;
    if (!buf || n == 0) return 0;
    if (!PeekNamedPipe(h, NULL, 0, NULL, &avail, NULL)) return -EIO; /* writer side gone */
    if (avail == 0) return 0;
    if (avail > n) avail = (DWORD)n;
    if (!ReadFile(h, buf, avail, &got, NULL)) return -EIO;
    return (long)got;
}

long term_proc_write(int fd, const unsigned char *buf, size_t n)
{
    HANDLE h = (HANDLE)term_win_table_get(&g_pipes, fd);
    DWORD put = 0;
    if (!h) return -EBADF;
    if (!buf || n == 0) return 0;
    if (!WriteFile(h, buf, (DWORD)n, &put, NULL)) {
        int e = term_win_errno(GetLastError());
        return e == EPIPE ? -EPIPE : -e;
    }
    return (long)put; /* 0 while the nowait pipe is full */
}

void term_proc_close_input(TermProc *p)
{
    if (p && p->in_fd >= 0) close_pipe(&p->in_fd);
}

int term_proc_wait(TermProc *p, int *status)
{
    Child *c;
    DWORD code = 0;
    if (!p || !status) return -EINVAL;
    if (p->pid < 0) { *status = p->status; return 1; } /* already reported */
    c = child_of(p);
    if (!c) return -ESRCH;
    if (WaitForSingleObject(c->hproc, 0) != WAIT_OBJECT_0) return 0;
    if (!GetExitCodeProcess(c->hproc, &code)) return -term_win_errno(GetLastError());
    p->status = (int)code;
    p->pid = -1;
    drop_child(c);
    *status = p->status;
    return 1;
}

void term_proc_kill(TermProc *p)
{
    Child *c;
    if (!p) return;
    c = child_of(p);
    if (c) {
        if (c->hjob) TerminateJobObject(c->hjob, 1);
        else TerminateProcess(c->hproc, 1);
    }
    if (p->in_fd >= 0) close_pipe(&p->in_fd);
    if (p->out_fd >= 0) close_pipe(&p->out_fd);
    if (p->err_fd >= 0) close_pipe(&p->err_fd);
    /* Not reaped: the handle stays so term_proc_wait can still report the exit code. */
}
