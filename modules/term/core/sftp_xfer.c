// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "sftp_xfer.h"
#include "sftp_codec.h"
#include <string.h>

void sftp_xfer_init(SftpXfer *x, int upload, uint64_t size, uint32_t chunk, int depth)
{
    memset(x, 0, sizeof *x);
    x->upload = upload ? 1 : 0;
    x->end = size;
    x->chunk = chunk ? chunk : SFTP_XFER_CHUNK;
    x->depth = depth < 1 ? 1 : (depth > SFTP_XFER_DEPTH ? SFTP_XFER_DEPTH : depth);
}

/* Drops or trims the redo ranges that lie past end. */
static void trim_redo(SftpXfer *x)
{
    int k = 0;
    for (int i = 0; i < x->redo_count; i++) {
        SftpXferReq r = x->redo[i];
        if (r.offset >= x->end)
            continue;
        if (x->end - r.offset < r.len)
            r.len = (uint32_t)(x->end - r.offset);
        x->redo[k++] = r;
    }
    x->redo_count = k;
}

static void lower_end(SftpXfer *x, uint64_t end)
{
    if (end < x->end) {
        x->end = end;
        trim_redo(x);
    }
}

int sftp_xfer_next(SftpXfer *x, uint64_t *offset, uint32_t *len)
{
    if (x->stopped || x->outstanding >= x->depth)
        return 0;
    if (x->redo_count > 0) {
        *offset = x->redo[0].offset;
        *len = x->redo[0].len;
        return 1;
    }
    if (x->next >= x->end)
        return 0;
    uint64_t left = x->end - x->next;
    *offset = x->next;
    *len = left < x->chunk ? (uint32_t)left : x->chunk;
    return 1;
}

static SftpXferReq *find(SftpXfer *x, uint32_t id)
{
    for (int i = 0; i < SFTP_XFER_DEPTH; i++)
        if (x->req[i].used && x->req[i].id == id)
            return &x->req[i];
    return NULL;
}

void sftp_xfer_sent(SftpXfer *x, uint32_t id, uint64_t offset, uint32_t len)
{
    int redo = -1;
    for (int i = 0; i < x->redo_count; i++)
        if (x->redo[i].offset == offset)
            redo = i;
    if (redo >= 0) {
        memmove(&x->redo[redo], &x->redo[redo + 1], (size_t)(x->redo_count - redo - 1) * sizeof x->redo[0]);
        x->redo_count--;
    } else {
        uint64_t left = x->end > offset ? x->end - offset : 0;
        uint32_t proposed = left < x->chunk ? (uint32_t)left : x->chunk;
        x->next = offset + len;
        if (x->upload && len < proposed)
            lower_end(x, offset + len);
    }
    SftpXferReq *slot = NULL;
    for (int i = 0; i < SFTP_XFER_DEPTH && !slot; i++)
        if (!x->req[i].used)
            slot = &x->req[i];
    if (!slot) {                         /* caller ignored sftp_xfer_next: cannot track it */
        x->error = x->error ? x->error : SFTP_XFER_EPROTO;
        x->stopped = 1;
        return;
    }
    slot->used = 1;
    slot->id = id;
    slot->offset = offset;
    slot->len = len;
    x->outstanding++;
    if (x->outstanding > x->peak)
        x->peak = x->outstanding;
}

void sftp_xfer_end_at(SftpXfer *x, uint64_t offset)
{
    lower_end(x, offset);
}

int sftp_xfer_owns(const SftpXfer *x, uint32_t id)
{
    for (int i = 0; i < SFTP_XFER_DEPTH; i++)
        if (x->req[i].used && x->req[i].id == id)
            return 1;
    return 0;
}

static void release(SftpXfer *x, SftpXferReq *r)
{
    r->used = 0;
    x->outstanding--;
}

static void fail(SftpXfer *x, int error)
{
    if (!x->error)
        x->error = error;
    x->stopped = 1;
}

int sftp_xfer_data(SftpXfer *x, uint32_t id, size_t n, uint64_t *offset, size_t *write_len)
{
    SftpXferReq *r = find(x, id);
    if (!r)
        return 0;
    SftpXferReq q = *r;
    release(x, r);
    if (x->upload || n == 0 || n > q.len) {
        fail(x, SFTP_XFER_EPROTO);
        return 0;
    }
    if (x->stopped || q.offset >= x->end)
        return 0;
    if (x->end - q.offset < n)          /* never past an EOF seen earlier */
        n = (size_t)(x->end - q.offset);
    if (n < q.len && q.offset + n < x->end && x->redo_count < SFTP_XFER_DEPTH) {
        SftpXferReq rest = { 0, q.offset + n, (uint32_t)(q.len - n), 0 };
        x->redo[x->redo_count++] = rest;
    }
    x->done += n;
    *offset = q.offset;
    if (write_len)
        *write_len = n;
    return 1;
}

void sftp_xfer_status(SftpXfer *x, uint32_t id, uint32_t code)
{
    SftpXferReq *r = find(x, id);
    if (!r)
        return;
    SftpXferReq q = *r;
    release(x, r);
    if (x->upload) {
        if (code == SFTP_FX_OK) {
            if (!x->stopped)
                x->done += q.len;
        } else {
            fail(x, (int)code);
        }
        return;
    }
    if (code == SFTP_FX_EOF)
        lower_end(x, q.offset);
    else if (code == SFTP_FX_OK)
        fail(x, SFTP_XFER_EPROTO);
    else
        fail(x, (int)code);
}

void sftp_xfer_cancel(SftpXfer *x)
{
    x->cancelled = 1;
    x->stopped = 1;
}

int sftp_xfer_finished(const SftpXfer *x)
{
    if (x->outstanding > 0)
        return 0;
    return x->stopped || (x->redo_count == 0 && x->next >= x->end);
}

int sftp_xfer_ok(const SftpXfer *x)
{
    return sftp_xfer_finished(x) && x->error == 0 && !x->cancelled;
}
