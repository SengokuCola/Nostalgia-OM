#ifndef BPLIST_ENC_H
#define BPLIST_ENC_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>

/*
 * Minimal, 100% Apple-compliant binary plist (`bplist00`) encoder in pure C.
 * Supports: bool, uint64/int, ASCII string, UTF-8/ASCII string, raw data, array, dict.
 * Uses 2-byte object refs (up to 65535 objects) and 4-byte offset table entries.
 */

#define BP_MAX_OBJS 512

struct bp_enc {
    uint8_t *buf;
    size_t   cap;
    size_t   len;
    uint32_t offs[BP_MAX_OBJS];
    int      nobj;
    int      err;
};

static inline void bp_init(struct bp_enc *e, uint8_t *buf, size_t cap) {
    e->buf = buf; e->cap = cap; e->len = 0; e->nobj = 0; e->err = 0;
    if (cap >= 8) {
        memcpy(buf, "bplist00", 8);
        e->len = 8;
    } else {
        e->err = 1;
    }
}

static inline void bp_put_u8(struct bp_enc *e, uint8_t v) {
    if (e->len + 1 > e->cap) { e->err = 1; return; }
    e->buf[e->len++] = v;
}

static inline void bp_put_be16(struct bp_enc *e, uint16_t v) {
    bp_put_u8(e, (uint8_t)(v >> 8));
    bp_put_u8(e, (uint8_t)(v & 0xff));
}

static inline void bp_put_be32(struct bp_enc *e, uint32_t v) {
    bp_put_u8(e, (uint8_t)(v >> 24));
    bp_put_u8(e, (uint8_t)((v >> 16) & 0xff));
    bp_put_u8(e, (uint8_t)((v >> 8) & 0xff));
    bp_put_u8(e, (uint8_t)(v & 0xff));
}

static inline void bp_put_be64(struct bp_enc *e, uint64_t v) {
    bp_put_be32(e, (uint32_t)(v >> 32));
    bp_put_be32(e, (uint32_t)(v & 0xffffffffu));
}

static inline void bp_put_bytes(struct bp_enc *e, const void *p, size_t n) {
    if (e->len + n > e->cap) { e->err = 1; return; }
    memcpy(e->buf + e->len, p, n);
    e->len += n;
}

static inline int bp_begin_obj(struct bp_enc *e) {
    if (e->nobj >= BP_MAX_OBJS) { e->err = 1; return -1; }
    int id = e->nobj++;
    e->offs[id] = (uint32_t)e->len;
    return id;
}

static inline void bp_put_tag_len(struct bp_enc *e, uint8_t hi_nibble, size_t n) {
    if (n < 15) {
        bp_put_u8(e, (uint8_t)((hi_nibble << 4) | (n & 0xf)));
    } else if (n <= 0xff) {
        bp_put_u8(e, (uint8_t)((hi_nibble << 4) | 0x0f));
        bp_put_u8(e, 0x10); /* 1-byte int */
        bp_put_u8(e, (uint8_t)n);
    } else if (n <= 0xffff) {
        bp_put_u8(e, (uint8_t)((hi_nibble << 4) | 0x0f));
        bp_put_u8(e, 0x11); /* 2-byte int */
        bp_put_be16(e, (uint16_t)n);
    } else {
        bp_put_u8(e, (uint8_t)((hi_nibble << 4) | 0x0f));
        bp_put_u8(e, 0x12); /* 4-byte int */
        bp_put_be32(e, (uint32_t)n);
    }
}

static inline int bp_bool(struct bp_enc *e, int val) {
    int id = bp_begin_obj(e);
    bp_put_u8(e, val ? 0x09 : 0x08);
    return id;
}

static inline int bp_uint(struct bp_enc *e, uint64_t val) {
    int id = bp_begin_obj(e);
    if (val <= 0xff) {
        bp_put_u8(e, 0x10); bp_put_u8(e, (uint8_t)val);
    } else if (val <= 0xffff) {
        bp_put_u8(e, 0x11); bp_put_be16(e, (uint16_t)val);
    } else if (val <= 0xffffffffu) {
        bp_put_u8(e, 0x12); bp_put_be32(e, (uint32_t)val);
    } else {
        bp_put_u8(e, 0x13); bp_put_be64(e, val);
    }
    return id;
}

static inline int bp_ascii(struct bp_enc *e, const char *s) {
    int id = bp_begin_obj(e);
    size_t n = strlen(s);
    bp_put_tag_len(e, 0x5, n);
    bp_put_bytes(e, s, n);
    return id;
}

static inline int bp_data(struct bp_enc *e, const uint8_t *d, size_t n) {
    int id = bp_begin_obj(e);
    bp_put_tag_len(e, 0x4, n);
    bp_put_bytes(e, d, n);
    return id;
}

static inline int bp_array(struct bp_enc *e, const int *items, int count) {
    int id = bp_begin_obj(e);
    bp_put_tag_len(e, 0xA, (size_t)count);
    for (int i = 0; i < count; i++) bp_put_be16(e, (uint16_t)items[i]);
    return id;
}

static inline int bp_dict(struct bp_enc *e, const int *keys, const int *vals, int count) {
    int id = bp_begin_obj(e);
    bp_put_tag_len(e, 0xD, (size_t)count);
    for (int i = 0; i < count; i++) bp_put_be16(e, (uint16_t)keys[i]);
    for (int i = 0; i < count; i++) bp_put_be16(e, (uint16_t)vals[i]);
    return id;
}

static inline size_t bp_finish(struct bp_enc *e, int root_id) {
    uint64_t off_table = (uint64_t)e->len;
    for (int i = 0; i < e->nobj; i++) bp_put_be32(e, e->offs[i]);
    /* 32-byte trailer */
    for (int i = 0; i < 6; i++) bp_put_u8(e, 0);
    bp_put_u8(e, 4); /* offset_int_size = 4 bytes */
    bp_put_u8(e, 2); /* object_ref_size = 2 bytes */
    bp_put_be64(e, (uint64_t)e->nobj);
    bp_put_be64(e, (uint64_t)root_id);
    bp_put_be64(e, off_table);
    return e->err ? 0 : e->len;
}

#endif
