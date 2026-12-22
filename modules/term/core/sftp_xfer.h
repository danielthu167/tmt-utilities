// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_TERM_SFTP_XFER_H
#define TMT_TERM_SFTP_XFER_H

/* sftp_xfer.h — bookkeeping of pipelined READ (download) or WRITE (upload) requests for one file.
 * Pure logic: the caller encodes, sends and does the file I/O. Fixed size, no allocation. */

#include <stddef.h>
#include <stdint.h>

enum { SFTP_XFER_CHUNK = 32768, SFTP_XFER_DEPTH = 64, SFTP_XFER_EPROTO = -1 };
#define SFTP_XFER_SIZE_UNKNOWN UINT64_MAX            /* download until EOF */

typedef struct SftpXferReq { uint32_t id; uint64_t offset; uint32_t len; int used; } SftpXferReq;
typedef struct SftpXfer {
    int upload;
    uint64_t end;               /* bytes to move: size, lowered by EOF or a short local read */
    uint32_t chunk;
    int depth;                  /* 1..SFTP_XFER_DEPTH */
    uint64_t next;              /* next new offset */
    uint64_t done;              /* received (download) or acknowledged (upload) bytes */
    int outstanding, peak;
    int error;                  /* 0, an SFTP status code, or SFTP_XFER_EPROTO */
    int stopped, cancelled;
    SftpXferReq req[SFTP_XFER_DEPTH];     /* in flight */
    SftpXferReq redo[SFTP_XFER_DEPTH];    /* rest of short reads, asked again before new ranges */
    int redo_count;
} SftpXfer;

void sftp_xfer_init(SftpXfer *x, int upload, uint64_t size, uint32_t chunk, int depth);
/* 1 = send a request for *offset and *len now, then call sftp_xfer_sent; 0 = nothing to send now. */
int  sftp_xfer_next(SftpXfer *x, uint64_t *offset, uint32_t *len);
/* Records a sent request. Upload: len shorter than proposed (the local file is shorter) ends the
 * transfer at offset + len. */
void sftp_xfer_sent(SftpXfer *x, uint32_t id, uint64_t offset, uint32_t len);
void sftp_xfer_end_at(SftpXfer *x, uint64_t offset);   /* upload: local read returned 0 at offset */
int  sftp_xfer_owns(const SftpXfer *x, uint32_t id);
/* Download DATA of n bytes for id: 1, *offset to write at and *write_len (may be NULL) bytes to
 * write — fewer than n when the data runs past an EOF seen earlier. 0 when n is 0 or larger than
 * asked (error = SFTP_XFER_EPROTO, stopped). A short read queues the rest. Once stopped (error or
 * cancel) the reply only frees its slot and 0 is returned: nothing more is written. */
int  sftp_xfer_data(SftpXfer *x, uint32_t id, size_t n, uint64_t *offset, size_t *write_len);
/* STATUS for id. Upload: OK counts the bytes. Download: EOF ends the file at that request's
 * offset (ranges after it are dropped). Anything else — and OK to a READ (EPROTO) — fails and stops. */
void sftp_xfer_status(SftpXfer *x, uint32_t id, uint32_t code);
void sftp_xfer_cancel(SftpXfer *x);
int  sftp_xfer_finished(const SftpXfer *x);   /* nothing in flight and nothing more to send */
int  sftp_xfer_ok(const SftpXfer *x);         /* finished, no error, not cancelled */

#endif /* TMT_TERM_SFTP_XFER_H */
