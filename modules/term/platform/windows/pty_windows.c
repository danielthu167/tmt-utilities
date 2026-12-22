// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* pty_windows.c — term_pty on ConPTY, resolved from kernel32 at runtime (-ENOSYS before
 * Windows 10 1809). TermPty.fd is an id into a fixed table of sessions. */
#include "term_win_spawn.h"

#include "term_pty.h"

#ifndef PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE
#define PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE 0x00020016
#endif

typedef VOID *TwHpc;
typedef HRESULT (WINAPI *CreatePcFn)(COORD, HANDLE, HANDLE, DWORD, TwHpc *);
typedef HRESULT (WINAPI *ResizePcFn)(TwHpc, COORD);
typedef VOID (WINAPI *ClosePcFn)(TwHpc);

typedef struct Session {
    TwHpc hpc;
    HANDLE in_w, out_r, hproc, hjob;
} Session;

static TermWinTable g_table;
static Session g_pool[TERM_WIN_TABLE_SIZE];
static TwCommand g_cmd;
static CreatePcFn g_create;
static ResizePcFn g_resize;
static ClosePcFn g_close;
static int g_resolved;

static void resolve(void)
{
    HMODULE k;
    if (g_resolved) return;
    g_resolved = 1;
    k = GetModuleHandleW(L"kernel32.dll");
    if (!k) return;
    g_create = (CreatePcFn)(void *)GetProcAddress(k, "CreatePseudoConsole");
    g_resize = (ResizePcFn)(void *)GetProcAddress(k, "ResizePseudoConsole");
    g_close = (ClosePcFn)(void *)GetProcAddress(k, "ClosePseudoConsole");
}

static int dims_ok(int rows, int cols)
{
    return rows >= 1 && rows <= 65535 && cols >= 1 && cols <= 65535;
}

static Session *session(const TermPty *p)
{
    return p ? (Session *)term_win_table_get(&g_table, p->fd) : NULL;
}

static void release(Session *s, int id)
{
    if (s->out_r) CloseHandle(s->out_r);
    if (s->in_w) CloseHandle(s->in_w);
    if (s->hpc && g_close) g_close(s->hpc);
    if (s->hjob) CloseHandle(s->hjob);
    if (s->hproc) CloseHandle(s->hproc);
    memset(s, 0, sizeof *s);
    term_win_table_remove(&g_table, id);
}

static HANDLE make_job(void)
{
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION li;
    HANDLE j = CreateJobObjectW(NULL, NULL);
    if (!j) return NULL;
    memset(&li, 0, sizeof li);
    li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(j, JobObjectExtendedLimitInformation, &li, sizeof li)) {
        CloseHandle(j);
        return NULL;
    }
    return j;
}

int term_pty_spawn(TermPty *p, const char *path, char *const argv[], char *const envp[],
                   int rows, int cols)
{
    HANDLE in_r = NULL, in_w = NULL, out_r = NULL, out_w = NULL;
    STARTUPINFOEXW si;
    PROCESS_INFORMATION pi;
    SIZE_T asz = 0;
    Session *s = NULL;
    TwHpc hpc = NULL;
    COORD size;
    DWORD flags;
    int rc, id = -1, i;

    if (!p) return -EINVAL;
    p->fd = -1; p->pid = -1; p->status = 0;
    if (!dims_ok(rows, cols)) return -EINVAL;
    resolve();
    if (!g_create || !g_resize || !g_close) return -ENOSYS;
    rc = tw_build(&g_cmd, path, argv, envp);
    if (rc < 0) return rc;

    for (i = 0; i < TERM_WIN_TABLE_SIZE && g_pool[i].hproc; i++) {}
    if (i == TERM_WIN_TABLE_SIZE) { tw_wipe(&g_cmd); return -EMFILE; }
    s = &g_pool[i];

    if (!CreatePipe(&in_r, &in_w, NULL, 0) || !CreatePipe(&out_r, &out_w, NULL, 0)) {
        rc = -term_win_errno(GetLastError());
        goto fail;
    }
    size.X = (SHORT)cols; size.Y = (SHORT)rows;
    if (FAILED(g_create(size, in_r, out_w, 0, &hpc))) { rc = -EIO; goto fail; }
    CloseHandle(in_r); in_r = NULL;
    CloseHandle(out_w); out_w = NULL;

    memset(&si, 0, sizeof si);
    si.StartupInfo.cb = sizeof si;
    InitializeProcThreadAttributeList(NULL, 1, 0, &asz);
    si.lpAttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)HeapAlloc(GetProcessHeap(), 0, asz);
    if (!si.lpAttributeList) { rc = -ENOMEM; goto fail; }
    if (!InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &asz) ||
        !UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
                                   hpc, sizeof hpc, NULL, NULL)) {
        rc = -term_win_errno(GetLastError());
        HeapFree(GetProcessHeap(), 0, si.lpAttributeList);
        goto fail;
    }
    flags = EXTENDED_STARTUPINFO_PRESENT | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT;
    memset(&pi, 0, sizeof pi);
    if (!CreateProcessW(NULL, g_cmd.cmd, NULL, NULL, FALSE, flags, g_cmd.has_env ? g_cmd.env : NULL,
                        NULL, &si.StartupInfo, &pi))
        rc = -term_win_errno(GetLastError());
    else
        rc = 0;
    tw_wipe(&g_cmd);
    DeleteProcThreadAttributeList(si.lpAttributeList);
    HeapFree(GetProcessHeap(), 0, si.lpAttributeList);
    if (rc < 0) goto fail;

    /* A job lets kill take the whole child tree; assigned before the child runs. */
    s->hjob = make_job();
    if (s->hjob) AssignProcessToJobObject(s->hjob, pi.hProcess);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);

    s->hpc = hpc; s->in_w = in_w; s->out_r = out_r; s->hproc = pi.hProcess;
    id = term_win_table_add(&g_table, s);
    if (id < 0) {
        TerminateProcess(pi.hProcess, 1);
        release(s, 0);
        return id;
    }
    p->fd = id;
    p->pid = (int)pi.dwProcessId;
    return 0;

fail:
    tw_wipe(&g_cmd);
    if (in_r) CloseHandle(in_r);
    if (in_w) CloseHandle(in_w);
    if (out_r) CloseHandle(out_r);
    if (out_w) CloseHandle(out_w);
    if (hpc) g_close(hpc);
    return rc;
}

int term_pty_resize(const TermPty *p, int rows, int cols)
{
    Session *s;
    COORD size;
    if (!dims_ok(rows, cols)) return -EINVAL;
    s = session(p);
    if (!s) return -EBADF;
    if (!g_resize) return -ENOSYS;
    size.X = (SHORT)cols; size.Y = (SHORT)rows;
    return FAILED(g_resize(s->hpc, size)) ? -EIO : 0;
}

long term_pty_read(const TermPty *p, unsigned char *buf, size_t n)
{
    Session *s = session(p);
    DWORD avail = 0, got = 0;
    if (!s) return -EBADF;
    if (!buf || n == 0) return 0;
    if (!PeekNamedPipe(s->out_r, NULL, 0, NULL, &avail, NULL)) return -EIO;
    if (avail == 0)
        return WaitForSingleObject(s->hproc, 0) == WAIT_OBJECT_0 ? -EIO : 0;
    if (avail > n) avail = (DWORD)n;
    if (!ReadFile(s->out_r, buf, avail, &got, NULL)) return -EIO;
    return (long)got;
}

long term_pty_write(const TermPty *p, const unsigned char *buf, size_t n)
{
    Session *s = session(p);
    DWORD put = 0;
    if (!s) return -EBADF;
    if (!buf || n == 0) return 0;
    if (!WriteFile(s->in_w, buf, (DWORD)n, &put, NULL)) return -term_win_errno(GetLastError());
    return (long)put;
}

int term_pty_wait(TermPty *p, int *status)
{
    Session *s;
    DWORD code = 0;
    if (!p || !status) return -EINVAL;
    if (p->pid < 0) { *status = p->status; return 1; } /* already reported */
    s = session(p);
    if (!s) return -EBADF;
    if (WaitForSingleObject(s->hproc, 0) != WAIT_OBJECT_0) return 0;
    if (!GetExitCodeProcess(s->hproc, &code)) return -term_win_errno(GetLastError());
    p->status = (int)code;
    p->pid = -1;
    *status = p->status;
    return 1;
}

void term_pty_kill(TermPty *p)
{
    Session *s = session(p);
    if (!s) return;
    if (s->hjob) TerminateJobObject(s->hjob, 1);
    else TerminateProcess(s->hproc, 1);
    /* Close the pipes first: ClosePseudoConsole may wait for the output to drain. */
    release(s, p->fd);
    if (p->pid >= 0) { p->pid = -1; p->status = -1; }
    p->fd = -1;
}
