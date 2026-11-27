#ifndef GITAM_JSON_BUF_H
#define GITAM_JSON_BUF_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    char *data;
    size_t len;
    size_t cap;
    int error;
} JsonBuf;

void jb_init(JsonBuf *jb, size_t initial_cap);
void jb_free(JsonBuf *jb);
void jb_append_raw(JsonBuf *jb, const char *s, size_t n);
void jb_append_str(JsonBuf *jb, const char *s);
void jb_append_fmt(JsonBuf *jb, const char *fmt, ...);
void jb_append_json_str(JsonBuf *jb, const char *s);

#endif
