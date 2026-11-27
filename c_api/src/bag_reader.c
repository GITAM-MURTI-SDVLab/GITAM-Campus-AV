#include "bag_reader.h"
#include "cdr_decoder.h"
#include <dirent.h>
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <zstd.h>

static int has_suffix(const char *s, const char *suf) {
    size_t ls = strlen(s), lf = strlen(suf);
    return ls >= lf && strcmp(s + ls - lf, suf) == 0;
}

static int resolve_bag_file(const char *in_path, char *out, size_t cap, char *fmt, size_t fmt_cap) {
    struct stat st;
    if (stat(in_path, &st) != 0) return -1;
    if (S_ISREG(st.st_mode)) {
        snprintf(out, cap, "%s", in_path);
        if (has_suffix(in_path, ".db3")) { snprintf(fmt, fmt_cap, "db3"); return 0; }
        if (has_suffix(in_path, ".mcap")) { snprintf(fmt, fmt_cap, "mcap"); return 0; }
        return -1;
    }
    if (S_ISDIR(st.st_mode)) {
        DIR *d = opendir(in_path);
        if (!d) return -1;
        struct dirent *ent;
        int found = -1;
        while ((ent = readdir(d)) != NULL) {
            if (has_suffix(ent->d_name, ".mcap")) {
                snprintf(out, cap, "%s/%s", in_path, ent->d_name);
                snprintf(fmt, fmt_cap, "mcap");
                found = 0;
                break;
            }
            if (has_suffix(ent->d_name, ".db3") && found != 0) {
                snprintf(out, cap, "%s/%s", in_path, ent->d_name);
                snprintf(fmt, fmt_cap, "db3");
                found = 0;
            }
        }
        closedir(d);
        return found;
    }
    return -1;
}

void bag_summary_free(BagSummary *s) {
    if (!s) return;
    free(s->topics);
    s->topics = NULL;
    s->num_topics = 0;
}

/* ==================== SQLite3 (.db3) Backend ==================== */

static int db3_read_summary(const char *file_path, BagSummary *out) {
    sqlite3 *db = NULL;
    if (sqlite3_open_v2(file_path, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
        if (db) sqlite3_close(db);
        return -1;
    }
    snprintf(out->path, sizeof(out->path), "%s", file_path);
    snprintf(out->format, sizeof(out->format), "db3");

    const char *sql =
        "SELECT t.id, t.name, t.type, t.serialization_format, "
        "COUNT(m.id), COALESCE(MIN(m.timestamp),0), COALESCE(MAX(m.timestamp),0) "
        "FROM topics t LEFT JOIN messages m ON m.topic_id = t.id "
        "GROUP BY t.id ORDER BY t.name";

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        sqlite3_close(db);
        return -1;
    }

    size_t cap = 32;
    out->topics = (BagTopicInfo *)calloc(cap, sizeof(BagTopicInfo));
    out->num_topics = 0;
    out->total_messages = 0;
    int64_t gmin = 0, gmax = 0;

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        if (out->num_topics == cap) {
            cap *= 2;
            out->topics = (BagTopicInfo *)realloc(out->topics, cap * sizeof(BagTopicInfo));
        }
        BagTopicInfo *ti = &out->topics[out->num_topics++];
        memset(ti, 0, sizeof(*ti));
        ti->id = sqlite3_column_int(stmt, 0);
        const char *name = (const char *)sqlite3_column_text(stmt, 1);
        const char *type = (const char *)sqlite3_column_text(stmt, 2);
        const char *enc = (const char *)sqlite3_column_text(stmt, 3);
        snprintf(ti->name, sizeof(ti->name), "%s", name ? name : "");
        snprintf(ti->type, sizeof(ti->type), "%s", type ? type : "");
        snprintf(ti->encoding, sizeof(ti->encoding), "%s", enc ? enc : "cdr");
        ti->count = (uint64_t)sqlite3_column_int64(stmt, 4);
        ti->min_ts_ns = sqlite3_column_int64(stmt, 5);
        ti->max_ts_ns = sqlite3_column_int64(stmt, 6);
        double dur = (ti->max_ts_ns > ti->min_ts_ns) ? (double)(ti->max_ts_ns - ti->min_ts_ns) / 1e9 : 0.0;
        ti->hz = (dur > 0.0 && ti->count > 1) ? ((double)(ti->count - 1) / dur) : 0.0;
        out->total_messages += ti->count;
        if (ti->count > 0) {
            if (gmin == 0 || ti->min_ts_ns < gmin) gmin = ti->min_ts_ns;
            if (ti->max_ts_ns > gmax) gmax = ti->max_ts_ns;
        }
    }
    sqlite3_finalize(stmt);
    sqlite3_close(db);

    out->start_ns = gmin;
    out->end_ns = gmax;
    out->duration_s = (gmax > gmin) ? (double)(gmax - gmin) / 1e9 : 0.0;
    return 0;
}

static int db3_read_messages(const char *file_path, const char *topic_name,
                             size_t offset, size_t limit,
                             const char *format, JsonBuf *out) {
    sqlite3 *db = NULL;
    if (sqlite3_open_v2(file_path, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
        if (db) sqlite3_close(db);
        return -1;
    }

    int topic_id = -1;
    char msg_type[128] = {0};
    {
        sqlite3_stmt *st = NULL;
        const char *q = "SELECT id, type FROM topics WHERE name = ?";
        if (sqlite3_prepare_v2(db, q, -1, &st, NULL) == SQLITE_OK) {
            sqlite3_bind_text(st, 1, topic_name, -1, SQLITE_STATIC);
            if (sqlite3_step(st) == SQLITE_ROW) {
                topic_id = sqlite3_column_int(st, 0);
                const char *t = (const char *)sqlite3_column_text(st, 1);
                snprintf(msg_type, sizeof(msg_type), "%s", t ? t : "");
            }
            sqlite3_finalize(st);
        }
    }
    if (topic_id < 0) {
        sqlite3_close(db);
        return -1;
    }

    int is_csv = (format && strcmp(format, "csv") == 0);
    if (is_csv) {
        jb_append_str(out, cdr_csv_header(msg_type));
        jb_append_str(out, "\n");
    } else {
        jb_append_str(out, "{\"source\":\"db3\",\"topic\":");
        jb_append_json_str(out, topic_name);
        jb_append_str(out, ",\"type\":");
        jb_append_json_str(out, msg_type);
        jb_append_fmt(out, ",\"offset\":%zu,\"limit\":%zu,\"messages\":[", offset, limit);
    }

    const char *mq = "SELECT timestamp, data FROM messages WHERE topic_id = ? ORDER BY timestamp ASC LIMIT ? OFFSET ?";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, mq, -1, &stmt, NULL) != SQLITE_OK) {
        sqlite3_close(db);
        return -1;
    }
    sqlite3_bind_int(stmt, 1, topic_id);
    sqlite3_bind_int64(stmt, 2, (sqlite3_int64)limit);
    sqlite3_bind_int64(stmt, 3, (sqlite3_int64)offset);

    size_t idx = 0;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        int64_t ts = sqlite3_column_int64(stmt, 0);
        const uint8_t *blob = (const uint8_t *)sqlite3_column_blob(stmt, 1);
        int blen = sqlite3_column_bytes(stmt, 1);
        if (is_csv) {
            cdr_decode_to_csv(msg_type, ts, blob, (size_t)(blen > 0 ? blen : 0), out);
        } else {
            if (idx > 0) jb_append_str(out, ",");
            jb_append_fmt(out, "{\"index\":%zu,\"timestamp_ns\":%lld,\"data\":", offset + idx, (long long)ts);
            cdr_decode_to_json(msg_type, blob, (size_t)(blen > 0 ? blen : 0), out);
            jb_append_str(out, "}");
        }
        idx++;
    }
    sqlite3_finalize(stmt);
    sqlite3_close(db);

    if (!is_csv) {
        jb_append_fmt(out, "],\"returned\":%zu}", idx);
    }
    return 0;
}

/* ==================== MCAP v0 (.mcap) Backend ==================== */

static const uint8_t MCAP_MAGIC[8] = {0x89, 'M', 'C', 'A', 'P', '0', '\r', '\n'};

static uint16_t rd_u16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static uint32_t rd_u32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint64_t rd_u64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }

static size_t rd_mcap_str(const uint8_t *p, size_t avail, char *out, size_t out_cap) {
    if (avail < 4) return 0;
    uint32_t sl = rd_u32(p);
    if (4 + (size_t)sl > avail) return 0;
    size_t copy = sl < out_cap - 1 ? sl : out_cap - 1;
    memcpy(out, p + 4, copy);
    out[copy] = '\0';
    return 4 + (size_t)sl;
}

typedef struct {
    uint16_t id;
    char name[128];
} McapSchema;

typedef struct {
    uint64_t chunk_start_offset;
    uint64_t chunk_length;
} McapChunkIdx;

typedef struct {
    McapSchema schemas[64];
    size_t nschemas;
    BagTopicInfo channels[128];
    size_t nchannels;
    McapChunkIdx *chunks;
    size_t nchunks;
    size_t cap_chunks;
    int64_t start_ns;
    int64_t end_ns;
    uint64_t total_messages;
} McapMeta;

static void mcap_meta_free(McapMeta *m) {
    free(m->chunks);
    m->chunks = NULL;
    m->nchunks = 0;
}

static const char *mcap_find_schema(const McapMeta *m, uint16_t sid) {
    for (size_t i = 0; i < m->nschemas; ++i) {
        if (m->schemas[i].id == sid) return m->schemas[i].name;
    }
    return "unknown";
}

static int mcap_load_meta(const char *file_path, McapMeta *m) {
    memset(m, 0, sizeof(*m));
    FILE *fp = fopen(file_path, "rb");
    if (!fp) return -1;

    uint8_t magic[8];
    if (fread(magic, 1, 8, fp) != 8 || memcmp(magic, MCAP_MAGIC, 8) != 0) {
        fclose(fp);
        return -1;
    }
    if (fseek(fp, 0, SEEK_END) != 0) { fclose(fp); return -1; }
    long fsize = ftell(fp);
    if (fsize < 8 + 29 + 8) { fclose(fp); return -1; }

    /* Footer record: 1B opcode (0x02) + 8B len (20) + 8B summary_start + 8B summary_offset_start + 4B crc + 8B magic = 37 bytes */
    if (fseek(fp, fsize - 37, SEEK_SET) != 0) { fclose(fp); return -1; }
    uint8_t tail[37];
    if (fread(tail, 1, 37, fp) != 37 || memcmp(tail + 29, MCAP_MAGIC, 8) != 0 || tail[0] != 0x02) {
        fclose(fp);
        return -1;
    }
    uint64_t summary_start = rd_u64(tail + 9);
    uint64_t summary_end = (uint64_t)(fsize - 37);
    if (summary_start == 0 || summary_start >= summary_end) {
        fclose(fp);
        return -1;
    }

    size_t sum_len = (size_t)(summary_end - summary_start);
    uint8_t *buf = (uint8_t *)malloc(sum_len);
    if (!buf) { fclose(fp); return -1; }
    if (fseek(fp, (long)summary_start, SEEK_SET) != 0 || fread(buf, 1, sum_len, fp) != sum_len) {
        free(buf);
        fclose(fp);
        return -1;
    }
    fclose(fp);

    /* Parse records inside summary section */
    size_t pos = 0;
    uint16_t ch_schema_ids[128] = {0};
    while (pos + 9 <= sum_len) {
        uint8_t op = buf[pos];
        uint64_t rlen = rd_u64(buf + pos + 1);
        pos += 9;
        if (pos + rlen > sum_len) break;
        const uint8_t *rec = buf + pos;

        if (op == 0x03 && rlen >= 10 && m->nschemas < 64) { /* Schema */
            uint16_t sid = rd_u16(rec);
            McapSchema *sc = &m->schemas[m->nschemas++];
            sc->id = sid;
            rd_mcap_str(rec + 2, (size_t)(rlen - 2), sc->name, sizeof(sc->name));
        } else if (op == 0x04 && rlen >= 12 && m->nchannels < 128) { /* Channel */
            uint16_t cid = rd_u16(rec);
            uint16_t sid = rd_u16(rec + 2);
            BagTopicInfo *ti = &m->channels[m->nchannels];
            memset(ti, 0, sizeof(*ti));
            ti->id = (int)cid;
            ch_schema_ids[m->nchannels] = sid;
            size_t o = 4;
            size_t n1 = rd_mcap_str(rec + o, (size_t)(rlen - o), ti->name, sizeof(ti->name));
            o += n1;
            if (n1 > 0 && o < rlen) {
                rd_mcap_str(rec + o, (size_t)(rlen - o), ti->encoding, sizeof(ti->encoding));
            }
            m->nchannels++;
        } else if (op == 0x0b && rlen >= 52) { /* Statistics */
            m->total_messages = rd_u64(rec);
            m->start_ns = (int64_t)rd_u64(rec + 24);
            m->end_ns = (int64_t)rd_u64(rec + 32);
            /* channel_message_counts map starts at byte 40: uint32 byte_len, then (u16 ch_id, u64 count)* */
            uint32_t map_bytes = rd_u32(rec + 40);
            size_t mo = 44;
            size_t mend = mo + map_bytes;
            if (mend > rlen) mend = (size_t)rlen;
            while (mo + 10 <= mend) {
                uint16_t cid = rd_u16(rec + mo);
                uint64_t cnt = rd_u64(rec + mo + 2);
                mo += 10;
                for (size_t i = 0; i < m->nchannels; ++i) {
                    if (m->channels[i].id == (int)cid) {
                        m->channels[i].count = cnt;
                        m->channels[i].min_ts_ns = m->start_ns;
                        m->channels[i].max_ts_ns = m->end_ns;
                    }
                }
            }
        } else if (op == 0x08 && rlen >= 32) { /* ChunkIndex */
            uint64_t cstart = rd_u64(rec + 16);
            uint64_t clen = rd_u64(rec + 24);
            if (m->nchunks == m->cap_chunks) {
                m->cap_chunks = m->cap_chunks ? m->cap_chunks * 2 : 64;
                m->chunks = (McapChunkIdx *)realloc(m->chunks, m->cap_chunks * sizeof(McapChunkIdx));
            }
            m->chunks[m->nchunks].chunk_start_offset = cstart;
            m->chunks[m->nchunks].chunk_length = clen;
            m->nchunks++;
        }
        pos += (size_t)rlen;
    }
    free(buf);

    double dur = (m->end_ns > m->start_ns) ? (double)(m->end_ns - m->start_ns) / 1e9 : 0.0;
    for (size_t i = 0; i < m->nchannels; ++i) {
        snprintf(m->channels[i].type, sizeof(m->channels[i].type), "%s", mcap_find_schema(m, ch_schema_ids[i]));
        if (dur > 0.0 && m->channels[i].count > 1) {
            m->channels[i].hz = (double)(m->channels[i].count - 1) / dur;
        }
    }
    return 0;
}

static int mcap_read_summary(const char *file_path, BagSummary *out) {
    McapMeta meta;
    if (mcap_load_meta(file_path, &meta) != 0) return -1;
    snprintf(out->path, sizeof(out->path), "%s", file_path);
    snprintf(out->format, sizeof(out->format), "mcap");
    out->start_ns = meta.start_ns;
    out->end_ns = meta.end_ns;
    out->duration_s = (meta.end_ns > meta.start_ns) ? (double)(meta.end_ns - meta.start_ns) / 1e9 : 0.0;
    out->total_messages = meta.total_messages;
    out->num_topics = meta.nchannels;
    out->topics = (BagTopicInfo *)calloc(meta.nchannels ? meta.nchannels : 1, sizeof(BagTopicInfo));
    memcpy(out->topics, meta.channels, meta.nchannels * sizeof(BagTopicInfo));
    mcap_meta_free(&meta);
    return 0;
}

static int mcap_read_messages(const char *file_path, const char *topic_name,
                              size_t offset, size_t limit,
                              const char *format, JsonBuf *out) {
    McapMeta meta;
    if (mcap_load_meta(file_path, &meta) != 0) return -1;

    int target_cid = -1;
    char msg_type[128] = {0};
    for (size_t i = 0; i < meta.nchannels; ++i) {
        if (strcmp(meta.channels[i].name, topic_name) == 0) {
            target_cid = meta.channels[i].id;
            snprintf(msg_type, sizeof(msg_type), "%s", meta.channels[i].type);
            break;
        }
    }
    if (target_cid < 0) {
        mcap_meta_free(&meta);
        return -1;
    }

    FILE *fp = fopen(file_path, "rb");
    if (!fp) { mcap_meta_free(&meta); return -1; }

    int is_csv = (format && strcmp(format, "csv") == 0);
    if (is_csv) {
        jb_append_str(out, cdr_csv_header(msg_type));
        jb_append_str(out, "\n");
    } else {
        jb_append_str(out, "{\"source\":\"mcap\",\"topic\":");
        jb_append_json_str(out, topic_name);
        jb_append_str(out, ",\"type\":");
        jb_append_json_str(out, msg_type);
        jb_append_fmt(out, ",\"offset\":%zu,\"limit\":%zu,\"messages\":[", offset, limit);
    }

    size_t seen = 0, returned = 0;
    for (size_t ci = 0; ci < meta.nchunks && returned < limit; ++ci) {
        if (fseek(fp, (long)meta.chunks[ci].chunk_start_offset, SEEK_SET) != 0) break;
        uint8_t hdr[9];
        if (fread(hdr, 1, 9, fp) != 9 || hdr[0] != 0x06) continue;
        uint64_t rlen = rd_u64(hdr + 1);
        uint8_t *cbuf = (uint8_t *)malloc((size_t)rlen);
        if (!cbuf) break;
        if (fread(cbuf, 1, (size_t)rlen, fp) != (size_t)rlen) { free(cbuf); break; }

        /* Chunk layout: u64 start, u64 end, u64 uncompressed_size, u32 crc, str compression, u64 records_len, bytes */
        if (rlen < 36) { free(cbuf); continue; }
        uint64_t uncomp_sz = rd_u64(cbuf + 16);
        char comp[32] = {0};
        size_t o = 28;
        size_t sl = rd_mcap_str(cbuf + o, (size_t)(rlen - o), comp, sizeof(comp));
        o += sl;
        if (sl == 0 || o + 8 > rlen) { free(cbuf); continue; }
        uint64_t data_len = rd_u64(cbuf + o);
        o += 8;
        if (o + data_len > rlen) { free(cbuf); continue; }

        uint8_t *records = NULL;
        size_t records_sz = 0;
        int must_free_rec = 0;
        if (strcmp(comp, "") == 0 || strcmp(comp, "none") == 0) {
            records = cbuf + o;
            records_sz = (size_t)data_len;
        } else if (strcmp(comp, "zstd") == 0) {
            records = (uint8_t *)malloc((size_t)uncomp_sz);
            if (!records) { free(cbuf); break; }
            size_t dec = ZSTD_decompress(records, (size_t)uncomp_sz, cbuf + o, (size_t)data_len);
            if (ZSTD_isError(dec)) { free(records); free(cbuf); continue; }
            records_sz = dec;
            must_free_rec = 1;
        } else {
            free(cbuf);
            continue;
        }

        size_t rp = 0;
        while (rp + 9 <= records_sz && returned < limit) {
            uint8_t op = records[rp];
            uint64_t ml = rd_u64(records + rp + 1);
            rp += 9;
            if (rp + ml > records_sz) break;
            if (op == 0x05 && ml >= 22) { /* Message record */
                const uint8_t *mr = records + rp;
                uint16_t cid = rd_u16(mr);
                if ((int)cid == target_cid) {
                    if (seen >= offset) {
                        int64_t log_time = (int64_t)rd_u64(mr + 6);
                        const uint8_t *payload = mr + 22;
                        size_t plen = (size_t)(ml - 22);
                        if (is_csv) {
                            cdr_decode_to_csv(msg_type, log_time, payload, plen, out);
                        } else {
                            if (returned > 0) jb_append_str(out, ",");
                            jb_append_fmt(out, "{\"index\":%zu,\"timestamp_ns\":%lld,\"data\":",
                                          seen, (long long)log_time);
                            cdr_decode_to_json(msg_type, payload, plen, out);
                            jb_append_str(out, "}");
                        }
                        returned++;
                    }
                    seen++;
                }
            }
            rp += (size_t)ml;
        }

        if (must_free_rec) free(records);
        free(cbuf);
    }

    fclose(fp);
    mcap_meta_free(&meta);
    if (!is_csv) {
        jb_append_fmt(out, "],\"returned\":%zu}", returned);
    }
    return 0;
}

/* ==================== Public Dispatch ==================== */

int bag_read_summary(const char *path, BagSummary *out) {
    memset(out, 0, sizeof(*out));
    char resolved[512], fmt[16];
    if (resolve_bag_file(path, resolved, sizeof(resolved), fmt, sizeof(fmt)) != 0) return -1;
    if (strcmp(fmt, "db3") == 0) return db3_read_summary(resolved, out);
    if (strcmp(fmt, "mcap") == 0) return mcap_read_summary(resolved, out);
    return -1;
}

void bag_summary_to_json(const BagSummary *s, JsonBuf *jb) {
    jb_append_str(jb, "{\"path\":");
    jb_append_json_str(jb, s->path);
    jb_append_str(jb, ",\"format\":");
    jb_append_json_str(jb, s->format);
    jb_append_fmt(jb, ",\"start_ns\":%lld,\"end_ns\":%lld,\"duration_s\":%.3f,\"total_messages\":%llu,\"topics\":[",
                  (long long)s->start_ns, (long long)s->end_ns, s->duration_s,
                  (unsigned long long)s->total_messages);
    for (size_t i = 0; i < s->num_topics; ++i) {
        const BagTopicInfo *t = &s->topics[i];
        if (i > 0) jb_append_str(jb, ",");
        jb_append_str(jb, "{\"name\":");
        jb_append_json_str(jb, t->name);
        jb_append_str(jb, ",\"type\":");
        jb_append_json_str(jb, t->type);
        jb_append_str(jb, ",\"encoding\":");
        jb_append_json_str(jb, t->encoding);
        jb_append_fmt(jb, ",\"count\":%llu,\"hz\":%.2f}", (unsigned long long)t->count, t->hz);
    }
    jb_append_str(jb, "]}");
}

int bag_read_messages(const char *path, const char *topic_name,
                      size_t offset, size_t limit,
                      const char *format, JsonBuf *out) {
    char resolved[512], fmt[16];
    if (resolve_bag_file(path, resolved, sizeof(resolved), fmt, sizeof(fmt)) != 0) return -1;
    if (strcmp(fmt, "db3") == 0) return db3_read_messages(resolved, topic_name, offset, limit, format, out);
    if (strcmp(fmt, "mcap") == 0) return mcap_read_messages(resolved, topic_name, offset, limit, format, out);
    return -1;
}
