#include "json_buf.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int jb_reserve(JsonBuf *jb, size_t extra) {
    if (jb->error) return -1;
    if (jb->len + extra + 1 <= jb->cap) return 0;
    size_t ncap = jb->cap ? jb->cap : 256;
    while (ncap < jb->len + extra + 1) {
        ncap *= 2;
    }
    char *nd = (char *)realloc(jb->data, ncap);
    if (!nd) {
        jb->error = 1;
        return -1;
    }
    jb->data = nd;
    jb->cap = ncap;
    return 0;
}

void jb_init(JsonBuf *jb, size_t initial_cap) {
    jb->data = NULL;
    jb->len = 0;
    jb->cap = 0;
    jb->error = 0;
    if (initial_cap == 0) initial_cap = 256;
    if (jb_reserve(jb, initial_cap) == 0) {
        jb->data[0] = '\0';
    }
}

void jb_free(JsonBuf *jb) {
    free(jb->data);
    jb->data = NULL;
    jb->len = 0;
    jb->cap = 0;
}

void jb_append_raw(JsonBuf *jb, const char *s, size_t n) {
    if (!s || n == 0 || jb->error) return;
    if (jb_reserve(jb, n) != 0) return;
    memcpy(jb->data + jb->len, s, n);
    jb->len += n;
    jb->data[jb->len] = '\0';
}

void jb_append_str(JsonBuf *jb, const char *s) {
    if (!s) return;
    jb_append_raw(jb, s, strlen(s));
}

void jb_append_fmt(JsonBuf *jb, const char *fmt, ...) {
    if (jb->error) return;
    va_list ap, ap2;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    int needed = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (needed < 0) {
        va_end(ap2);
        return;
    }
    if (jb_reserve(jb, (size_t)needed) == 0) {
        vsnprintf(jb->data + jb->len, (size_t)needed + 1, fmt, ap2);
        jb->len += (size_t)needed;
    }
    va_end(ap2);
}

void jb_append_json_str(JsonBuf *jb, const char *s) {
    jb_append_raw(jb, "\"", 1);
    if (s) {
        for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
            unsigned char c = *p;
            switch (c) {
                case '"':  jb_append_raw(jb, "\\\"", 2); break;
                case '\\': jb_append_raw(jb, "\\\\", 2); break;
                case '\b': jb_append_raw(jb, "\\b", 2); break;
                case '\f': jb_append_raw(jb, "\\f", 2); break;
                case '\n': jb_append_raw(jb, "\\n", 2); break;
                case '\r': jb_append_raw(jb, "\\r", 2); break;
                case '\t': jb_append_raw(jb, "\\t", 2); break;
                default:
                    if (c < 0x20) {
                        jb_append_fmt(jb, "\\u%04x", (unsigned)c);
                    } else {
                        jb_append_raw(jb, (const char *)&c, 1);
                    }
                    break;
            }
        }
    }
    jb_append_raw(jb, "\"", 1);
}
