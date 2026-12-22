// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_TERM_SFTP_CODEC_H
#define TMT_TERM_SFTP_CODEC_H

/* sftp_codec.h — SFTP version 3 (draft-ietf-secsh-filexfer-02), big-endian on the wire.
 * Requests are written into caller memory; replies are framed and decoded in place.
 * No allocation, no OS headers. A packet is u32 length + u8 type + body. */

#include <stddef.h>
#include <stdint.h>

enum {
    SFTP_VERSION = 3,
    SFTP_MAX_PACKET = 262144,   /* largest accepted length field (OpenSSH's own limit) */
    SFTP_MAX_HANDLE = 256,      /* v3: a handle is at most 256 bytes */
    SFTP_MAX_PATH = 4096        /* longest path this client sends */
};
enum {
    SFTP_FXP_INIT = 1, SFTP_FXP_VERSION = 2, SFTP_FXP_OPEN = 3, SFTP_FXP_CLOSE = 4,
    SFTP_FXP_READ = 5, SFTP_FXP_WRITE = 6, SFTP_FXP_LSTAT = 7, SFTP_FXP_FSTAT = 8,
    SFTP_FXP_OPENDIR = 11, SFTP_FXP_READDIR = 12, SFTP_FXP_MKDIR = 14, SFTP_FXP_REALPATH = 16,
    SFTP_FXP_STAT = 17, SFTP_FXP_STATUS = 101, SFTP_FXP_HANDLE = 102, SFTP_FXP_DATA = 103,
    SFTP_FXP_NAME = 104, SFTP_FXP_ATTRS = 105
};
enum {
    SFTP_FX_OK = 0, SFTP_FX_EOF = 1, SFTP_FX_NO_SUCH_FILE = 2, SFTP_FX_PERMISSION_DENIED = 3,
    SFTP_FX_FAILURE = 4, SFTP_FX_BAD_MESSAGE = 5, SFTP_FX_NO_CONNECTION = 6,
    SFTP_FX_CONNECTION_LOST = 7, SFTP_FX_OP_UNSUPPORTED = 8
};
enum {
    SFTP_FXF_READ = 0x01, SFTP_FXF_WRITE = 0x02, SFTP_FXF_APPEND = 0x04,
    SFTP_FXF_CREAT = 0x08, SFTP_FXF_TRUNC = 0x10, SFTP_FXF_EXCL = 0x20
};
/* #define: 0x80000000 is not a valid C99 enum constant. */
#define SFTP_ATTR_SIZE        0x00000001u
#define SFTP_ATTR_UIDGID      0x00000002u
#define SFTP_ATTR_PERMISSIONS 0x00000004u
#define SFTP_ATTR_ACMODTIME   0x00000008u
#define SFTP_ATTR_EXTENDED    0x80000000u
/* POSIX file-type bits of SftpAttrs.permissions (no <sys/stat.h> in core). */
#define SFTP_S_IFMT  0170000u
#define SFTP_S_IFDIR 0040000u
#define SFTP_S_IFREG 0100000u
#define SFTP_S_IFLNK 0120000u

typedef struct SftpAttrs {
    uint32_t flags;             /* SFTP_ATTR_* present; extended pairs are never kept */
    uint64_t size;
    uint32_t uid, gid, permissions, atime, mtime;
} SftpAttrs;

typedef struct SftpBuf { unsigned char *p; size_t cap, len; int overflow; } SftpBuf;
void sftp_buf_init(SftpBuf *b, unsigned char *mem, size_t cap);
void sftp_buf_consume(SftpBuf *b, size_t n);      /* drops n sent bytes from the front */

/* Each encoder appends one whole packet and returns 1, or returns 0 with b->len unchanged:
 * no room (sets b->overflow), empty path or longer than SFTP_MAX_PATH, handle longer than
 * SFTP_MAX_HANDLE, or a type the helper does not encode. attrs NULL = flags 0. Only SIZE,
 * UIDGID, PERMISSIONS and ACMODTIME are written; the EXTENDED bit is never sent. */
int sftp_enc_init(SftpBuf *b);                                       /* version 3, no extensions */
int sftp_enc_open(SftpBuf *b, uint32_t id, const char *path, uint32_t pflags, const SftpAttrs *attrs);
int sftp_enc_mkdir(SftpBuf *b, uint32_t id, const char *path, const SftpAttrs *attrs);
int sftp_enc_path(SftpBuf *b, int type, uint32_t id, const char *path);      /* OPENDIR LSTAT STAT REALPATH */
int sftp_enc_handle(SftpBuf *b, int type, uint32_t id,
                    const unsigned char *handle, size_t handle_len);         /* CLOSE READDIR FSTAT */
int sftp_enc_read(SftpBuf *b, uint32_t id, const unsigned char *handle, size_t handle_len,
                  uint64_t offset, uint32_t len);
int sftp_enc_write(SftpBuf *b, uint32_t id, const unsigned char *handle, size_t handle_len,
                   uint64_t offset, const unsigned char *data, uint32_t n);
size_t sftp_write_packet_size(size_t handle_len, uint32_t n);        /* 25 + handle_len + n */

/* Requests that move an upload from its temporary name to its final one. All three are answered
 * with a STATUS. */
enum { SFTP_FXP_REMOVE = 13, SFTP_FXP_RENAME = 18, SFTP_FXP_EXTENDED = 200 };
#define SFTP_EXT_POSIX_RENAME "posix-rename@openssh.com"
int sftp_enc_remove(SftpBuf *b, uint32_t id, const char *path);
/* posix != 0 sends the posix-rename@openssh.com extension (replaces an existing target in one
 * step; only when the server lists it, see sftp_version_has_extension); 0 sends the v3 RENAME,
 * which fails when the target exists. */
int sftp_enc_rename(SftpBuf *b, uint32_t id, const char *from, const char *to, int posix);
/* 1 when the framed VERSION packet (pkt_len = 4 + length) lists the extension name. A truncated
 * extension list counts as "not listed". */
int sftp_version_has_extension(const unsigned char *pkt, size_t pkt_len, const char *name);

/* 1 = the first packet in buf is complete (*pkt_len = 4 + length); 0 = need more bytes;
 * -1 = length 0 or > SFTP_MAX_PACKET, decided from the 4-byte header alone. */
int sftp_frame(const unsigned char *buf, size_t n, size_t *pkt_len);

typedef struct SftpReply {
    int type;                       /* SFTP_FXP_VERSION … SFTP_FXP_ATTRS */
    uint32_t id;                    /* 0 for VERSION */
    uint32_t version;               /* VERSION */
    uint32_t status;                /* STATUS code */
    const unsigned char *msg;       /* STATUS message, not NUL-terminated (msg_len 0 if absent) */
    size_t msg_len;
    const unsigned char *handle;    /* HANDLE */
    size_t handle_len;
    const unsigned char *data;      /* DATA */
    size_t data_len;
    uint32_t count;                 /* NAME */
    const unsigned char *names, *names_end;
    SftpAttrs attrs;                /* ATTRS */
} SftpReply;
/* Parses one framed packet. 0 = ok; -1 = truncated field, handle > SFTP_MAX_HANDLE, NAME/ATTRS
 * counts that cannot fit the bytes present, or a type other than the six replies. STATUS message
 * and language tag are optional (if any byte follows, the field must be complete); bytes after
 * the known fields are ignored. Pointers point into pkt. */
int sftp_parse(const unsigned char *pkt, size_t pkt_len, SftpReply *r);

typedef struct SftpName { const unsigned char *name; size_t name_len; SftpAttrs attrs; } SftpName;
typedef struct SftpNameIter { const unsigned char *p, *end; uint32_t left; } SftpNameIter;
void sftp_name_begin(SftpNameIter *it, const SftpReply *r);
/* 1 = *out filled (the longname is skipped, never read); 0 = no more entries. */
int  sftp_name_next(SftpNameIter *it, SftpName *out);

typedef enum { SFTP_KIND_UNKNOWN, SFTP_KIND_FILE, SFTP_KIND_DIR, SFTP_KIND_LINK, SFTP_KIND_OTHER } SftpKind;
SftpKind sftp_attrs_kind(const SftpAttrs *a);   /* UNKNOWN without SFTP_ATTR_PERMISSIONS */

#endif /* TMT_TERM_SFTP_CODEC_H */
