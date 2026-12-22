// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "sftp_codec.h"
#include <string.h>

/* ---- Encoding: a cursor over the free space; the packet is committed only when it all fits. ---- */

typedef struct Cursor { unsigned char *p; size_t cap, len; int fail; } Cursor;

static void cur_begin(Cursor *c, SftpBuf *b)
{
    c->p = b->p + b->len;
    c->cap = b->cap - b->len;
    c->len = 0;
    c->fail = 0;
}

static int cur_room(Cursor *c, size_t n)
{
    if (c->fail || c->cap - c->len < n) {
        c->fail = 1;
        return 0;
    }
    return 1;
}

static void put_u8(Cursor *c, unsigned v)
{
    if (!cur_room(c, 1))
        return;
    c->p[c->len++] = (unsigned char)v;
}

static void put_u32(Cursor *c, uint32_t v)
{
    if (!cur_room(c, 4))
        return;
    c->p[c->len++] = (unsigned char)(v >> 24);
    c->p[c->len++] = (unsigned char)(v >> 16);
    c->p[c->len++] = (unsigned char)(v >> 8);
    c->p[c->len++] = (unsigned char)v;
}

static void put_u64(Cursor *c, uint64_t v)
{
    put_u32(c, (uint32_t)(v >> 32));
    put_u32(c, (uint32_t)v);
}

static void put_string(Cursor *c, const unsigned char *s, size_t n)
{
    if (n > 0xffffffffu) {
        c->fail = 1;
        return;
    }
    put_u32(c, (uint32_t)n);
    if (!cur_room(c, n))
        return;
    if (n)
        memcpy(c->p + c->len, s, n);
    c->len += n;
}

static void put_attrs(Cursor *c, const SftpAttrs *a)
{
    const uint32_t known = SFTP_ATTR_SIZE | SFTP_ATTR_UIDGID | SFTP_ATTR_PERMISSIONS | SFTP_ATTR_ACMODTIME;
    uint32_t flags = a ? (a->flags & known) : 0;
    put_u32(c, flags);
    if (flags & SFTP_ATTR_SIZE)
        put_u64(c, a->size);
    if (flags & SFTP_ATTR_UIDGID) {
        put_u32(c, a->uid);
        put_u32(c, a->gid);
    }
    if (flags & SFTP_ATTR_PERMISSIONS)
        put_u32(c, a->permissions);
    if (flags & SFTP_ATTR_ACMODTIME) {
        put_u32(c, a->atime);
        put_u32(c, a->mtime);
    }
}

/* Reserves the length field (filled by pkt_commit) and writes the type. */
static void pkt_begin(Cursor *c, SftpBuf *b, int type)
{
    cur_begin(c, b);
    put_u32(c, 0);
    put_u8(c, (unsigned)type);
}

static int pkt_commit(Cursor *c, SftpBuf *b)
{
    if (c->fail) {
        b->overflow = 1;
        return 0;
    }
    uint32_t len = (uint32_t)(c->len - 4);
    c->p[0] = (unsigned char)(len >> 24);
    c->p[1] = (unsigned char)(len >> 16);
    c->p[2] = (unsigned char)(len >> 8);
    c->p[3] = (unsigned char)len;
    b->len += c->len;
    return 1;
}

static int path_ok(const char *path, size_t *n)
{
    if (!path)
        return 0;
    size_t len = strlen(path);
    if (len == 0 || len > SFTP_MAX_PATH)
        return 0;
    *n = len;
    return 1;
}

void sftp_buf_init(SftpBuf *b, unsigned char *mem, size_t cap)
{
    b->p = mem;
    b->cap = cap;
    b->len = 0;
    b->overflow = 0;
}

void sftp_buf_consume(SftpBuf *b, size_t n)
{
    if (n >= b->len) {
        b->len = 0;
        return;
    }
    memmove(b->p, b->p + n, b->len - n);
    b->len -= n;
}

int sftp_enc_init(SftpBuf *b)
{
    Cursor c;
    pkt_begin(&c, b, SFTP_FXP_INIT);
    put_u32(&c, SFTP_VERSION);
    return pkt_commit(&c, b);
}

int sftp_enc_open(SftpBuf *b, uint32_t id, const char *path, uint32_t pflags, const SftpAttrs *attrs)
{
    size_t n;
    if (!path_ok(path, &n))
        return 0;
    Cursor c;
    pkt_begin(&c, b, SFTP_FXP_OPEN);
    put_u32(&c, id);
    put_string(&c, (const unsigned char *)path, n);
    put_u32(&c, pflags);
    put_attrs(&c, attrs);
    return pkt_commit(&c, b);
}

int sftp_enc_mkdir(SftpBuf *b, uint32_t id, const char *path, const SftpAttrs *attrs)
{
    size_t n;
    if (!path_ok(path, &n))
        return 0;
    Cursor c;
    pkt_begin(&c, b, SFTP_FXP_MKDIR);
    put_u32(&c, id);
    put_string(&c, (const unsigned char *)path, n);
    put_attrs(&c, attrs);
    return pkt_commit(&c, b);
}

int sftp_enc_path(SftpBuf *b, int type, uint32_t id, const char *path)
{
    if (type != SFTP_FXP_OPENDIR && type != SFTP_FXP_LSTAT && type != SFTP_FXP_STAT &&
        type != SFTP_FXP_REALPATH)
        return 0;
    size_t n;
    if (!path_ok(path, &n))
        return 0;
    Cursor c;
    pkt_begin(&c, b, type);
    put_u32(&c, id);
    put_string(&c, (const unsigned char *)path, n);
    return pkt_commit(&c, b);
}

int sftp_enc_remove(SftpBuf *b, uint32_t id, const char *path)
{
    size_t n;
    if (!path_ok(path, &n))
        return 0;
    Cursor c;
    pkt_begin(&c, b, SFTP_FXP_REMOVE);
    put_u32(&c, id);
    put_string(&c, (const unsigned char *)path, n);
    return pkt_commit(&c, b);
}

int sftp_enc_rename(SftpBuf *b, uint32_t id, const char *from, const char *to, int posix)
{
    size_t nf, nt;
    if (!path_ok(from, &nf) || !path_ok(to, &nt))
        return 0;
    Cursor c;
    pkt_begin(&c, b, posix ? SFTP_FXP_EXTENDED : SFTP_FXP_RENAME);
    put_u32(&c, id);
    if (posix)
        put_string(&c, (const unsigned char *)SFTP_EXT_POSIX_RENAME, strlen(SFTP_EXT_POSIX_RENAME));
    put_string(&c, (const unsigned char *)from, nf);
    put_string(&c, (const unsigned char *)to, nt);
    return pkt_commit(&c, b);
}

int sftp_enc_handle(SftpBuf *b, int type, uint32_t id, const unsigned char *handle, size_t handle_len)
{
    if (type != SFTP_FXP_CLOSE && type != SFTP_FXP_READDIR && type != SFTP_FXP_FSTAT)
        return 0;
    if (handle_len > SFTP_MAX_HANDLE)
        return 0;
    Cursor c;
    pkt_begin(&c, b, type);
    put_u32(&c, id);
    put_string(&c, handle, handle_len);
    return pkt_commit(&c, b);
}

int sftp_enc_read(SftpBuf *b, uint32_t id, const unsigned char *handle, size_t handle_len,
                  uint64_t offset, uint32_t len)
{
    if (handle_len > SFTP_MAX_HANDLE)
        return 0;
    Cursor c;
    pkt_begin(&c, b, SFTP_FXP_READ);
    put_u32(&c, id);
    put_string(&c, handle, handle_len);
    put_u64(&c, offset);
    put_u32(&c, len);
    return pkt_commit(&c, b);
}

int sftp_enc_write(SftpBuf *b, uint32_t id, const unsigned char *handle, size_t handle_len,
                   uint64_t offset, const unsigned char *data, uint32_t n)
{
    if (handle_len > SFTP_MAX_HANDLE)
        return 0;
    if (sftp_write_packet_size(handle_len, n) - 4 > SFTP_MAX_PACKET)
        return 0;
    Cursor c;
    pkt_begin(&c, b, SFTP_FXP_WRITE);
    put_u32(&c, id);
    put_string(&c, handle, handle_len);
    put_u64(&c, offset);
    put_string(&c, data, n);
    return pkt_commit(&c, b);
}

size_t sftp_write_packet_size(size_t handle_len, uint32_t n)
{
    /* length 4, type 1, id 4, handle 4 + h, offset 8, data 4 + n */
    return 25 + handle_len + (size_t)n;
}

/* ---- Framing ---- */

static uint32_t get_u32(const unsigned char *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

int sftp_frame(const unsigned char *buf, size_t n, size_t *pkt_len)
{
    if (n < 4)
        return 0;
    uint32_t len = get_u32(buf);
    if (len == 0 || len > SFTP_MAX_PACKET)
        return -1;
    if (n - 4 < len)
        return 0;
    *pkt_len = 4 + (size_t)len;
    return 1;
}

/* ---- Decoding: a reader that never moves past end; any short field fails the whole packet. ---- */

typedef struct Reader { const unsigned char *p, *end; } Reader;

static size_t rd_left(const Reader *r) { return (size_t)(r->end - r->p); }

static int get_u32r(Reader *r, uint32_t *v)
{
    if (rd_left(r) < 4)
        return 0;
    *v = get_u32(r->p);
    r->p += 4;
    return 1;
}

static int get_u64r(Reader *r, uint64_t *v)
{
    uint32_t hi, lo;
    if (rd_left(r) < 8)
        return 0;
    get_u32r(r, &hi);
    get_u32r(r, &lo);
    *v = ((uint64_t)hi << 32) | lo;
    return 1;
}

static int get_string(Reader *r, const unsigned char **s, size_t *n)
{
    uint32_t len;
    if (!get_u32r(r, &len))
        return 0;
    if (rd_left(r) < len)
        return 0;
    *s = r->p;
    *n = len;
    r->p += len;
    return 1;
}

int sftp_version_has_extension(const unsigned char *pkt, size_t pkt_len, const char *name)
{
    Reader r;
    uint32_t version;
    size_t want;
    if (!pkt || !name || pkt_len < 9 || pkt[4] != SFTP_FXP_VERSION)
        return 0;
    want = strlen(name);
    r.p = pkt + 5;
    r.end = pkt + pkt_len;
    if (!get_u32r(&r, &version))
        return 0;
    while (rd_left(&r) > 0) {
        const unsigned char *ext, *data;
        size_t ext_len, data_len;
        if (!get_string(&r, &ext, &ext_len) || !get_string(&r, &data, &data_len))
            return 0;
        if (ext_len == want && memcmp(ext, name, want) == 0)
            return 1;
    }
    return 0;
}

static int get_attrs(Reader *r, SftpAttrs *a)
{
    memset(a, 0, sizeof *a);
    if (!get_u32r(r, &a->flags))
        return 0;
    if ((a->flags & SFTP_ATTR_SIZE) && !get_u64r(r, &a->size))
        return 0;
    if ((a->flags & SFTP_ATTR_UIDGID) && (!get_u32r(r, &a->uid) || !get_u32r(r, &a->gid)))
        return 0;
    if ((a->flags & SFTP_ATTR_PERMISSIONS) && !get_u32r(r, &a->permissions))
        return 0;
    if ((a->flags & SFTP_ATTR_ACMODTIME) && (!get_u32r(r, &a->atime) || !get_u32r(r, &a->mtime)))
        return 0;
    if (a->flags & SFTP_ATTR_EXTENDED) {
        uint32_t count;
        if (!get_u32r(r, &count))
            return 0;
        if (count > rd_left(r) / 8)          /* each pair is at least two empty strings */
            return 0;
        for (uint32_t i = 0; i < count; i++) {
            const unsigned char *s;
            size_t n;
            if (!get_string(r, &s, &n) || !get_string(r, &s, &n))
                return 0;
        }
    }
    return 1;
}

static int get_entry(Reader *r, SftpName *e)
{
    const unsigned char *longname;
    size_t longname_len;
    return get_string(r, &e->name, &e->name_len) &&
           get_string(r, &longname, &longname_len) &&
           get_attrs(r, &e->attrs);
}

int sftp_parse(const unsigned char *pkt, size_t pkt_len, SftpReply *out)
{
    memset(out, 0, sizeof *out);
    if (pkt_len < 5 || get_u32(pkt) != pkt_len - 4)
        return -1;
    Reader r = { pkt + 5, pkt + pkt_len };
    int type = pkt[4];
    out->type = type;
    if (type == SFTP_FXP_VERSION) {
        if (!get_u32r(&r, &out->version))
            return -1;
        while (rd_left(&r) > 0) {           /* extension pairs: validated, never used */
            const unsigned char *s;
            size_t n;
            if (!get_string(&r, &s, &n) || !get_string(&r, &s, &n))
                return -1;
        }
        return 0;
    }
    if (!get_u32r(&r, &out->id))
        return -1;
    switch (type) {
    case SFTP_FXP_STATUS:
        if (!get_u32r(&r, &out->status))
            return -1;
        if (rd_left(&r) > 0) {
            if (!get_string(&r, &out->msg, &out->msg_len))
                return -1;
            if (rd_left(&r) > 0) {
                const unsigned char *lang;
                size_t lang_len;
                if (!get_string(&r, &lang, &lang_len))
                    return -1;
            }
        }
        return 0;
    case SFTP_FXP_HANDLE:
        if (!get_string(&r, &out->handle, &out->handle_len) || out->handle_len > SFTP_MAX_HANDLE)
            return -1;
        return 0;
    case SFTP_FXP_DATA:
        return get_string(&r, &out->data, &out->data_len) ? 0 : -1;
    case SFTP_FXP_NAME:
        if (!get_u32r(&r, &out->count))
            return -1;
        if (out->count > rd_left(&r) / 12)  /* name, longname and flags take 12 bytes at least */
            return -1;
        out->names = r.p;
        for (uint32_t i = 0; i < out->count; i++) {
            SftpName e;
            if (!get_entry(&r, &e))
                return -1;
        }
        out->names_end = r.p;
        return 0;
    case SFTP_FXP_ATTRS:
        return get_attrs(&r, &out->attrs) ? 0 : -1;
    default:
        return -1;
    }
}

void sftp_name_begin(SftpNameIter *it, const SftpReply *r)
{
    it->p = r->names;
    it->end = r->names_end;
    it->left = (r->type == SFTP_FXP_NAME && r->names) ? r->count : 0;
}

int sftp_name_next(SftpNameIter *it, SftpName *out)
{
    if (it->left == 0 || !it->p)
        return 0;
    Reader r = { it->p, it->end };
    if (!get_entry(&r, out)) {
        it->left = 0;
        return 0;
    }
    it->p = r.p;
    it->left--;
    return 1;
}

SftpKind sftp_attrs_kind(const SftpAttrs *a)
{
    if (!(a->flags & SFTP_ATTR_PERMISSIONS))
        return SFTP_KIND_UNKNOWN;
    switch (a->permissions & SFTP_S_IFMT) {
    case SFTP_S_IFDIR: return SFTP_KIND_DIR;
    case SFTP_S_IFREG: return SFTP_KIND_FILE;
    case SFTP_S_IFLNK: return SFTP_KIND_LINK;
    default:           return SFTP_KIND_OTHER;
    }
}
