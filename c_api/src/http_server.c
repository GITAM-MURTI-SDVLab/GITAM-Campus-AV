#include "http_server.h"
#include "bag_reader.h"
#include "dataset_index.h"
#include "folder_reader.h"
#include "json_buf.h"
#include <arpa/inet.h>
#include <ctype.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    int fd;
    const DatasetIndex *idx;
} ClientCtx;

static volatile sig_atomic_t g_stop = 0;
static int g_listen_fd = -1;

static void handle_sig(int sig) {
    (void)sig;
    g_stop = 1;
    if (g_listen_fd >= 0) close(g_listen_fd);
}

static void url_decode(const char *src, char *dst, size_t cap) {
    size_t j = 0;
    for (size_t i = 0; src[i] && j + 1 < cap; ++i) {
        if (src[i] == '%' && isxdigit((unsigned char)src[i+1]) && isxdigit((unsigned char)src[i+2])) {
            char hex[3] = {src[i+1], src[i+2], '\0'};
            dst[j++] = (char)strtol(hex, NULL, 16);
            i += 2;
        } else if (src[i] == '+') {
            dst[j++] = ' ';
        } else {
            dst[j++] = src[i];
        }
    }
    dst[j] = '\0';
}

static int query_param(const char *qs, const char *key, char *out, size_t cap) {
    if (!qs || !*qs) return 0;
    size_t klen = strlen(key);
    const char *p = qs;
    while (*p) {
        const char *amp = strchr(p, '&');
        size_t plen = amp ? (size_t)(amp - p) : strlen(p);
        if (plen > klen && strncmp(p, key, klen) == 0 && p[klen] == '=') {
            char raw[512];
            size_t vlen = plen - klen - 1;
            if (vlen >= sizeof(raw)) vlen = sizeof(raw) - 1;
            memcpy(raw, p + klen + 1, vlen);
            raw[vlen] = '\0';
            url_decode(raw, out, cap);
            return 1;
        }
        if (!amp) break;
        p = amp + 1;
    }
    return 0;
}

static void send_all(int fd, const void *buf, size_t len) {
    const uint8_t *p = (const uint8_t *)buf;
    while (len > 0) {
        ssize_t n = send(fd, p, len, MSG_NOSIGNAL);
        if (n <= 0) break;
        p += n;
        len -= (size_t)n;
    }
}

static void send_response(int fd, int status, const char *status_text,
                          const char *content_type, const char *extra_hdr,
                          const void *body, size_t body_len) {
    char hdr[1024];
    int n = snprintf(hdr, sizeof(hdr),
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Connection: close\r\n"
        "%s\r\n",
        status, status_text, content_type, body_len, extra_hdr ? extra_hdr : "");
    send_all(fd, hdr, (size_t)n);
    if (body && body_len > 0) send_all(fd, body, body_len);
}

static void send_file(int fd, const char *fpath, const char *mime) {
    struct stat st;
    if (stat(fpath, &st) != 0 || !S_ISREG(st.st_mode)) {
        const char *msg = "{\"error\":\"file not found\"}";
        send_response(fd, 404, "Not Found", "application/json", NULL, msg, strlen(msg));
        return;
    }
    FILE *fp = fopen(fpath, "rb");
    if (!fp) {
        const char *msg = "{\"error\":\"cannot open file\"}";
        send_response(fd, 500, "Internal Server Error", "application/json", NULL, msg, strlen(msg));
        return;
    }
    size_t sz = (size_t)st.st_size;
    char *buf = (char *)malloc(sz ? sz : 1);
    if (!buf) { fclose(fp); return; }
    size_t rd = fread(buf, 1, sz, fp);
    fclose(fp);
    send_response(fd, 200, "OK", mime, NULL, buf, rd);
    free(buf);
}

static const char *pick_bag_path(const DriveEntry *e, const char *src_pref) {
    if (src_pref && strcmp(src_pref, "db3") == 0 && e->db3_path[0]) return e->db3_path;
    if (src_pref && strcmp(src_pref, "mcap") == 0 && e->mcap_path[0]) return e->mcap_path;
    if (e->mcap_path[0]) return e->mcap_path;
    if (e->db3_path[0]) return e->db3_path;
    return NULL;
}

static void handle_request(int fd, const DatasetIndex *idx, const char *path_raw, const char *qs) {
    char path[512];
    url_decode(path_raw, path, sizeof(path));

    if (strcmp(path, "/") == 0 || strcmp(path, "/index.html") == 0) {
        char web_path[512];
        snprintf(web_path, sizeof(web_path), "%s/index.html", GITAM_WEB_DIR);
        struct stat st;
        if (stat(web_path, &st) == 0) {
            send_file(fd, web_path, "text/html; charset=utf-8");
        } else {
            const char *fb = "<html><body><h1>GITAM-Campus-AV C11 API</h1><p>Use <code>/api/sequences</code></p></body></html>";
            send_response(fd, 200, "OK", "text/html", NULL, fb, strlen(fb));
        }
        return;
    }

    if (strcmp(path, "/api/health") == 0) {
        const char *ok = "{\"status\":\"ok\",\"engine\":\"gitam-campus-api-c11\"}";
        send_response(fd, 200, "OK", "application/json", NULL, ok, strlen(ok));
        return;
    }

    if (strcmp(path, "/api/categories") == 0) {
        JsonBuf jb; jb_init(&jb, 512);
        index_categories_to_json(idx, &jb);
        send_response(fd, 200, "OK", "application/json", NULL, jb.data, jb.len);
        jb_free(&jb);
        return;
    }

    if (strcmp(path, "/api/sequences") == 0) {
        char cat[64] = {0}, ses[32] = {0};
        query_param(qs, "category", cat, sizeof(cat));
        query_param(qs, "session", ses, sizeof(ses));
        JsonBuf jb; jb_init(&jb, 2048);
        index_to_json(idx, cat, ses, &jb);
        send_response(fd, 200, "OK", "application/json", NULL, jb.data, jb.len);
        jb_free(&jb);
        return;
    }

    /* Routes under /api/sequences/<drive_id>... */
    const char *prefix = "/api/sequences/";
    if (strncmp(path, prefix, strlen(prefix)) == 0) {
        const char *rest = path + strlen(prefix);
        char drive_id[256] = {0};
        const char *slash = strchr(rest, '/');
        if (slash) {
            size_t dl = (size_t)(slash - rest);
            if (dl >= sizeof(drive_id)) dl = sizeof(drive_id) - 1;
            memcpy(drive_id, rest, dl);
        } else {
            size_t dl = strlen(rest);
            if (dl >= sizeof(drive_id)) dl = sizeof(drive_id) - 1;
            memcpy(drive_id, rest, dl);
        }

        const DriveEntry *e = index_find(idx, drive_id);
        if (!e) {
            const char *nf = "{\"error\":\"sequence not found\"}";
            send_response(fd, 404, "Not Found", "application/json", NULL, nf, strlen(nf));
            return;
        }

        if (!slash || strcmp(slash, "/") == 0) {
            JsonBuf jb; jb_init(&jb, 1024);
            jb_append_str(&jb, "{\"drive_id\":"); jb_append_json_str(&jb, e->drive_id);
            jb_append_str(&jb, ",\"session\":"); jb_append_json_str(&jb, e->session);
            jb_append_str(&jb, ",\"category\":"); jb_append_json_str(&jb, e->category);
            jb_append_str(&jb, ",\"rig_version\":"); jb_append_json_str(&jb, e->rig_version);
            jb_append_str(&jb, ",\"paper_id\":"); jb_append_json_str(&jb, e->paper_id);
            jb_append_fmt(&jb, ",\"has_gnss_gt\":%s", e->has_gnss_gt ? "true" : "false");
            jb_append_str(&jb, ",\"extracted_path\":"); jb_append_json_str(&jb, e->extracted_path);
            jb_append_str(&jb, ",\"mcap_path\":"); jb_append_json_str(&jb, e->mcap_path);
            jb_append_str(&jb, ",\"db3_path\":"); jb_append_json_str(&jb, e->db3_path);
            jb_append_str(&jb, "}");
            send_response(fd, 200, "OK", "application/json", NULL, jb.data, jb.len);
            jb_free(&jb);
            return;
        }

        if (strcmp(slash, "/topics") == 0) {
            char src[32] = "auto";
            query_param(qs, "source", src, sizeof(src));
            JsonBuf jb; jb_init(&jb, 4096);
            int ok = -1;
            const char *bagp = pick_bag_path(e, src);
            if ((strcmp(src, "extracted") == 0 || !bagp) && e->extracted_path[0]) {
                ok = folder_topics_to_json(e->extracted_path, &jb);
            } else if (bagp) {
                BagSummary bs;
                if (bag_read_summary(bagp, &bs) == 0) {
                    bag_summary_to_json(&bs, &jb);
                    bag_summary_free(&bs);
                    ok = 0;
                }
            }
            if (ok == 0) send_response(fd, 200, "OK", "application/json", NULL, jb.data, jb.len);
            else {
                const char *err = "{\"error\":\"failed to read topics\"}";
                send_response(fd, 500, "Internal Server Error", "application/json", NULL, err, strlen(err));
            }
            jb_free(&jb);
            return;
        }

        if (strcmp(slash, "/messages") == 0 || strcmp(slash, "/export") == 0) {
            char topic[256] = {0}, off_s[32] = "0", lim_s[32] = "50", fmt[16] = "json", src[32] = "auto";
            query_param(qs, "topic", topic, sizeof(topic));
            query_param(qs, "offset", off_s, sizeof(off_s));
            query_param(qs, "limit", lim_s, sizeof(lim_s));
            query_param(qs, "format", fmt, sizeof(fmt));
            query_param(qs, "source", src, sizeof(src));
            if (!topic[0]) {
                const char *err = "{\"error\":\"missing query parameter: topic\"}";
                send_response(fd, 400, "Bad Request", "application/json", NULL, err, strlen(err));
                return;
            }
            size_t offset = (size_t)strtoull(off_s, NULL, 10);
            size_t limit = (size_t)strtoull(lim_s, NULL, 10);
            if (limit == 0) limit = 50;
            if (limit > 50000) limit = 50000;

            JsonBuf jb; jb_init(&jb, 8192);
            int ok = -1;
            const char *bagp = pick_bag_path(e, src);
            if ((strcmp(src, "extracted") == 0 || (!bagp && e->extracted_path[0])) && e->extracted_path[0]) {
                ok = folder_read_messages(e->extracted_path, topic, offset, limit, fmt, &jb);
            }
            if (ok != 0 && bagp) {
                jb.len = 0; if (jb.data) jb.data[0] = '\0';
                ok = bag_read_messages(bagp, topic, offset, limit, fmt, &jb);
            }
            if (ok != 0 && e->extracted_path[0]) {
                jb.len = 0; if (jb.data) jb.data[0] = '\0';
                ok = folder_read_messages(e->extracted_path, topic, offset, limit, fmt, &jb);
            }

            if (ok == 0) {
                int is_csv = (strcmp(fmt, "csv") == 0);
                const char *ctype = is_csv ? "text/csv; charset=utf-8" : "application/json";
                char disp[512] = {0};
                if (strcmp(slash, "/export") == 0) {
                    snprintf(disp, sizeof(disp), "Content-Disposition: attachment; filename=\"%.200s_export.%s\"\r\n",
                             e->drive_id, is_csv ? "csv" : "json");
                }
                send_response(fd, 200, "OK", ctype, disp[0] ? disp : NULL, jb.data, jb.len);
            } else {
                const char *err = "{\"error\":\"topic not found or unreadable\"}";
                send_response(fd, 404, "Not Found", "application/json", NULL, err, strlen(err));
            }
            jb_free(&jb);
            return;
        }

        if (strncmp(slash, "/frame/", 7) == 0) {
            if (!e->extracted_path[0]) {
                const char *err = "{\"error\":\"extracted folder not available for this sequence\"}";
                send_response(fd, 404, "Not Found", "application/json", NULL, err, strlen(err));
                return;
            }
            size_t fidx = (size_t)strtoull(slash + 7, NULL, 10);
            char mod[64] = "rgb";
            query_param(qs, "modality", mod, sizeof(mod));
            char fpath[700];
            const char *mime = NULL;
            if (folder_resolve_frame(e->extracted_path, mod, fidx, fpath, sizeof(fpath), &mime) == 0) {
                send_file(fd, fpath, mime);
            } else {
                const char *err = "{\"error\":\"frame not found\"}";
                send_response(fd, 404, "Not Found", "application/json", NULL, err, strlen(err));
            }
            return;
        }
    }

    const char *nf = "{\"error\":\"endpoint not found\"}";
    send_response(fd, 404, "Not Found", "application/json", NULL, nf, strlen(nf));
}

static void *client_thread(void *arg) {
    ClientCtx *ctx = (ClientCtx *)arg;
    char req[4096];
    ssize_t n = recv(ctx->fd, req, sizeof(req) - 1, 0);
    if (n > 0) {
        req[n] = '\0';
        char method[16] = {0}, target[1024] = {0};
        if (sscanf(req, "%15s %1023s", method, target) == 2 && strcmp(method, "GET") == 0) {
            char *q = strchr(target, '?');
            const char *qs = "";
            if (q) { *q = '\0'; qs = q + 1; }
            handle_request(ctx->fd, ctx->idx, target, qs);
        } else {
            const char *m = "{\"error\":\"only GET is supported\"}";
            send_response(ctx->fd, 405, "Method Not Allowed", "application/json", NULL, m, strlen(m));
        }
    }
    close(ctx->fd);
    free(ctx);
    return NULL;
}

int http_server_run(const char *dataset_root, const char *bind_addr, int port) {
    DatasetIndex idx;
    if (index_scan(dataset_root, &idx) != 0) {
        fprintf(stderr, "Error: cannot scan dataset root '%s'\n", dataset_root);
        return -1;
    }

    int sfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sfd < 0) { perror("socket"); index_free(&idx); return -1; }
    int opt = 1;
    setsockopt(sfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, bind_addr, &addr.sin_addr) <= 0) {
        fprintf(stderr, "Error: invalid bind address '%s'\n", bind_addr);
        close(sfd); index_free(&idx); return -1;
    }
    if (bind(sfd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        perror("bind"); close(sfd); index_free(&idx); return -1;
    }
    if (listen(sfd, 32) != 0) {
        perror("listen"); close(sfd); index_free(&idx); return -1;
    }

    g_listen_fd = sfd;
    g_stop = 0;
    signal(SIGINT, handle_sig);
    signal(SIGTERM, handle_sig);

    printf("gitam-campus-api (C11) serving %zu sequences from '%s' at http://%s:%d\n",
           idx.count, dataset_root, bind_addr, port);
    fflush(stdout);

    while (!g_stop) {
        int cfd = accept(sfd, NULL, NULL);
        if (cfd < 0) {
            if (g_stop) break;
            continue;
        }
        ClientCtx *ctx = (ClientCtx *)malloc(sizeof(ClientCtx));
        if (!ctx) { close(cfd); continue; }
        ctx->fd = cfd;
        ctx->idx = &idx;
        pthread_t th;
        if (pthread_create(&th, NULL, client_thread, ctx) == 0) {
            pthread_detach(th);
        } else {
            close(cfd);
            free(ctx);
        }
    }

    if (g_listen_fd >= 0) close(g_listen_fd);
    g_listen_fd = -1;
    index_free(&idx);
    return 0;
}
