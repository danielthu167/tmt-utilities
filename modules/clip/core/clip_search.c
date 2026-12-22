// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_search.h"

#include <string.h>

/* Base letter for U+00C0..U+00FF; '\0' = not a letter, copy through. */
/* 64 letters plus the literal's NUL (never read: indexes stop at 63). */
static const char kLatin1[65] =
    "aaaaaaaceeeeiiii" "dnooooo\0ouuuuy\0s"
    "aaaaaaaceeeeiiii" "dnooooo\0ouuuuy\0y";

/* Base letter for U+0100..U+017F (Latin Extended-A). */
static const char kLatinExtA[129] =
    "aaaaaaccccccccdd" "ddeeeeeeeeeegggg" "gggghhhhiiiiiiii" "iiiijjkkklllllll"
    "lllnnnnnnnnnoooo" "oooorrrrrrssssss" "ssttttttuuuuuuuu" "uuuuwwyyyzzzzzzs";

/* Base letter for a code point, or 0 when it has none. */
static char base_letter(unsigned cp)
{
    if (cp >= 0xC0 && cp <= 0xFF)
        return kLatin1[cp - 0xC0];
    if (cp >= 0x100 && cp <= 0x17F)
        return kLatinExtA[cp - 0x100];
    if (cp == 0x1A0 || cp == 0x1A1)
        return 'o';
    if (cp == 0x1AF || cp == 0x1B0)
        return 'u';
    if (cp >= 0x1EA0 && cp <= 0x1EB7)
        return 'a';
    if (cp >= 0x1EB8 && cp <= 0x1EC7)
        return 'e';
    if (cp >= 0x1EC8 && cp <= 0x1ECB)
        return 'i';
    if (cp >= 0x1ECC && cp <= 0x1EE3)
        return 'o';
    if (cp >= 0x1EE4 && cp <= 0x1EF1)
        return 'u';
    if (cp >= 0x1EF2 && cp <= 0x1EF9)
        return 'y';
    return 0;
}

/* Decodes one UTF-8 sequence at s[0..len). Returns its byte length (1 for an
 * invalid or truncated lead byte, with *cp = 0xFFFFFFFF). */
static size_t decode(const unsigned char *s, size_t len, unsigned *cp)
{
    size_t n;
    unsigned c = s[0];
    if (c < 0x80) {
        *cp = c;
        return 1;
    }
    if ((c & 0xE0) == 0xC0) {
        n = 2;
        c &= 0x1F;
    } else if ((c & 0xF0) == 0xE0) {
        n = 3;
        c &= 0x0F;
    } else if ((c & 0xF8) == 0xF0) {
        n = 4;
        c &= 0x07;
    } else {
        *cp = 0xFFFFFFFFu;
        return 1;
    }
    if (n > len) {
        *cp = 0xFFFFFFFFu;
        return 1;
    }
    for (size_t i = 1; i < n; i++) {
        if ((s[i] & 0xC0) != 0x80) {
            *cp = 0xFFFFFFFFu;
            return 1;
        }
        c = (c << 6) | (s[i] & 0x3F);
    }
    *cp = c;
    return n;
}

size_t clip_search_fold(const char *utf8, size_t len, char *out, size_t cap)
{
    if (cap == 0)
        return 0;
    const unsigned char *s = (const unsigned char *)utf8;
    size_t o = 0;
    size_t i = 0;
    while (i < len) {
        unsigned cp;
        size_t n = decode(s + i, len - i, &cp);
        if (cp >= 0x300 && cp <= 0x36F) {       /* combining mark */
            i += n;
            continue;
        }
        char letter = cp < 0x80 ? (char)cp : base_letter(cp);
        if (letter) {
            if (o + 1 >= cap)
                break;
            out[o++] = (letter >= 'A' && letter <= 'Z') ? (char)(letter - 'A' + 'a') : letter;
        } else {
            if (o + n >= cap)
                break;
            memcpy(out + o, s + i, n);
            o += n;
        }
        i += n;
    }
    out[o] = '\0';
    return o;
}

static int is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

size_t clip_search_parse(ClipSearchQuery *q, const char *utf8, size_t len)
{
    q->count = 0;
    size_t i = 0;
    while (i < len && q->count < CLIP_SEARCH_MAX_WORDS) {
        while (i < len && is_space(utf8[i]))
            i++;
        size_t start = i;
        while (i < len && !is_space(utf8[i]))
            i++;
        if (i > start) {
            char *word = q->words[q->count];
            if (clip_search_fold(utf8 + start, i - start, word, CLIP_SEARCH_WORD_MAX) > 0)
                q->count++;
        }
    }
    return q->count;
}

/* 1 when `word` is a 2+ char prefix of one of kind's keywords. */
static int keyword_prefix(const char *word, ClipKind kind)
{
    static const char *const kText[] = { "text", "vanban", NULL };
    static const char *const kLink[] = { "link", "lienket", NULL };
    static const char *const kImage[] = { "image", "anh", "hinh", NULL };
    static const char *const kFile[] = { "file", "tep", NULL };
    static const char *const kPassword[] = { "password", "matkhau", NULL };
    const char *const *keywords;
    switch (kind) {
    case CLIP_KIND_TEXT:  keywords = kText; break;
    case CLIP_KIND_LINK:  keywords = kLink; break;
    case CLIP_KIND_IMAGE: keywords = kImage; break;
    case CLIP_KIND_FILE:  keywords = kFile; break;
    case CLIP_KIND_PASSWORD: keywords = kPassword; break;
    default:              return 0;
    }
    size_t n = strlen(word);
    if (n < 2)
        return 0;
    for (; *keywords; keywords++) {
        if (strlen(*keywords) >= n && memcmp(*keywords, word, n) == 0)
            return 1;
    }
    return 0;
}

static int contains(const char *haystack, size_t len, const char *needle)
{
    size_t n = strlen(needle);
    if (n == 0)
        return 1;
    for (size_t i = 0; i + n <= len; i++) {
        if (haystack[i] == needle[0] && memcmp(haystack + i, needle, n) == 0)
            return 1;
    }
    return 0;
}

int clip_search_match(const ClipSearchQuery *q, ClipKind kind, const char *folded, size_t len)
{
    size_t i = 0;
    while (i < q->count) {
        if (i + 1 < q->count) {
            char pair[2 * CLIP_SEARCH_WORD_MAX];
            size_t a = strlen(q->words[i]);
            size_t b = strlen(q->words[i + 1]);
            memcpy(pair, q->words[i], a);
            memcpy(pair + a, q->words[i + 1], b + 1);
            if (keyword_prefix(pair, kind)) {
                i += 2;
                continue;
            }
        }
        if (!keyword_prefix(q->words[i], kind) && !contains(folded, len, q->words[i]))
            return 0;
        i++;
    }
    return 1;
}
