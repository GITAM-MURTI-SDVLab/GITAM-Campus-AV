#include "dataset_index.h"
#include "folder_reader.h"
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int is_dir(const char *p) { struct stat st; return stat(p, &st) == 0 && S_ISDIR(st.st_mode); }
static int is_file(const char *p) { struct stat st; return stat(p, &st) == 0 && S_ISREG(st.st_mode); }

static int is_date_dir(const char *name) {
    return strlen(name) == 10 &&
           isdigit((unsigned char)name[0]) && isdigit((unsigned char)name[1]) &&
           isdigit((unsigned char)name[2]) && isdigit((unsigned char)name[3]) &&
           name[4] == '_' &&
           isdigit((unsigned char)name[5]) && isdigit((unsigned char)name[6]) &&
           name[7] == '_' &&
           isdigit((unsigned char)name[8]) && isdigit((unsigned char)name[9]);
}

static void safe_copy(char *dst, size_t cap, const char *src) {
    if (!cap) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void safe_join(char *dst, size_t cap, const char *a, const char *b) {
    if (!cap) return;
    size_t la = strlen(a), lb = strlen(b);
    if (la + 1 + lb >= cap) {
        if (la >= cap - 1) { safe_copy(dst, cap, a); return; }
        memcpy(dst, a, la);
        dst[la] = '/';
        size_t rem = cap - la - 2;
        memcpy(dst + la + 1, b, rem);
        dst[cap - 1] = '\0';
        return;
    }
    memcpy(dst, a, la);
    dst[la] = '/';
    memcpy(dst + la + 1, b, lb);
    dst[la + 1 + lb] = '\0';
}

static void infer_metadata(DriveEntry *e) {
    /* Try reading metadata.json if extracted exists */
    if (e->extracted_path[0]) {
        char mpath[1100];
        safe_join(mpath, sizeof(mpath), e->extracted_path, "metadata.json");
        FILE *fp = fopen(mpath, "r");
        if (fp) {
            char buf[4096];
            size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
            buf[n] = '\0';
            fclose(fp);
            const char *keys[] = {"\"category\"", "\"rig_version\"", "\"paper_id\""};
            char *dsts[] = {e->category, e->rig_version, e->paper_id};
            size_t caps[] = {sizeof(e->category), sizeof(e->rig_version), sizeof(e->paper_id)};
            for (int k = 0; k < 3; ++k) {
                char *p = strstr(buf, keys[k]);
                if (p) {
                    p = strchr(p + strlen(keys[k]), ':');
                    if (p) {
                        while (*p && (*p == ':' || *p == ' ')) p++;
                        if (*p == '"') {
                            p++;
                            char *q = strchr(p, '"');
                            if (q && (size_t)(q - p) < caps[k]) {
                                memcpy(dsts[k], p, (size_t)(q - p));
                                dsts[k][q - p] = '\0';
                            }
                        }
                    }
                }
            }
            if (strstr(buf, "\"has_gnss_gt\": true") || strstr(buf, "\"has_gnss_gt\":true")) {
                e->has_gnss_gt = 1;
            }
        }
    }

    if (!e->category[0]) {
        if (strstr(e->drive_id, "calib")) snprintf(e->category, sizeof(e->category), "calibration");
        else if (strstr(e->drive_id, "circles") || strstr(e->drive_id, "gate") || strstr(e->drive_id, "Buggy1") || strstr(e->drive_id, "Buggy2"))
            snprintf(e->category, sizeof(e->category), "odometry");
        else snprintf(e->category, sizeof(e->category), "campus_raw");
    }
    if (!e->rig_version[0]) {
        if (strcmp(e->session, "2026_01_14") == 0) {
            snprintf(e->rig_version, sizeof(e->rig_version), "rig_v2_roof_colocated");
            e->has_gnss_gt = 1;
        } else if (strcmp(e->session, "2025_09_14") == 0) {
            snprintf(e->rig_version, sizeof(e->rig_version), "rig_v1_alt_cam");
        } else {
            snprintf(e->rig_version, sizeof(e->rig_version), "unknown");
        }
    }
}

static void index_push(DatasetIndex *idx, const DriveEntry *e) {
    if (idx->count == idx->cap) {
        idx->cap = idx->cap ? idx->cap * 2 : 16;
        idx->drives = (DriveEntry *)realloc(idx->drives, idx->cap * sizeof(DriveEntry));
    }
    idx->drives[idx->count++] = *e;
}

static void find_bag_in_dir(const char *dir, const char *ext, char *out, size_t cap) {
    DIR *d = opendir(dir);
    if (!d) return;
    size_t le = strlen(ext);
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        size_t l = strlen(ent->d_name);
        if (l >= le && strcmp(ent->d_name + l - le, ext) == 0) {
            safe_join(out, cap, dir, ent->d_name);
            break;
        }
    }
    closedir(d);
}

static int cmp_drives(const void *a, const void *b) {
    const DriveEntry *da = (const DriveEntry *)a;
    const DriveEntry *db = (const DriveEntry *)b;
    return strcmp(da->drive_id, db->drive_id);
}

int index_scan(const char *root_dir, DatasetIndex *out) {
    memset(out, 0, sizeof(*out));
    safe_copy(out->root_dir, sizeof(out->root_dir), root_dir);

    DIR *rd = opendir(root_dir);
    if (!rd) return -1;
    struct dirent *ent;
    while ((ent = readdir(rd)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        char full[1024];
        safe_join(full, sizeof(full), root_dir, ent->d_name);

        if (is_dir(full) && is_date_dir(ent->d_name)) {
            /* Scan drives inside YYYY_MM_DD/ */
            DIR *sd = opendir(full);
            if (!sd) continue;
            struct dirent *de;
            while ((de = readdir(sd)) != NULL) {
                if (de->d_name[0] == '.' || strcmp(de->d_name, "calib") == 0) continue;
                char dpath[1024];
                safe_join(dpath, sizeof(dpath), full, de->d_name);
                if (!is_dir(dpath)) continue;

                DriveEntry e;
                memset(&e, 0, sizeof(e));
                safe_copy(e.drive_id, sizeof(e.drive_id), de->d_name);
                safe_copy(e.session, sizeof(e.session), ent->d_name);
                safe_copy(e.root_path, sizeof(e.root_path), dpath);

                char ext_dir[1024], mcap_dir[1024], db3_dir[1024];
                safe_join(ext_dir, sizeof(ext_dir), dpath, "extracted");
                safe_join(mcap_dir, sizeof(mcap_dir), dpath, "ros2_mcap");
                safe_join(db3_dir, sizeof(db3_dir), dpath, "ros2_db3");

                if (folder_is_extracted_drive(ext_dir)) safe_copy(e.extracted_path, sizeof(e.extracted_path), ext_dir);
                else if (folder_is_extracted_drive(dpath)) safe_copy(e.extracted_path, sizeof(e.extracted_path), dpath);

                if (is_dir(mcap_dir)) find_bag_in_dir(mcap_dir, ".mcap", e.mcap_path, sizeof(e.mcap_path));
                if (!e.mcap_path[0]) find_bag_in_dir(dpath, ".mcap", e.mcap_path, sizeof(e.mcap_path));

                if (is_dir(db3_dir)) find_bag_in_dir(db3_dir, ".db3", e.db3_path, sizeof(e.db3_path));
                if (!e.db3_path[0]) find_bag_in_dir(dpath, ".db3", e.db3_path, sizeof(e.db3_path));

                if (e.extracted_path[0] || e.mcap_path[0] || e.db3_path[0]) {
                    infer_metadata(&e);
                    index_push(out, &e);
                }
            }
            closedir(sd);
        } else if (is_file(full)) {
            size_t l = strlen(ent->d_name);
            int is_db3 = (l > 4 && strcmp(ent->d_name + l - 4, ".db3") == 0);
            int is_mcap = (l > 5 && strcmp(ent->d_name + l - 5, ".mcap") == 0);
            if (is_db3 || is_mcap) {
                DriveEntry e;
                memset(&e, 0, sizeof(e));
                size_t stem = l - (is_db3 ? 4 : 5);
                if (stem >= sizeof(e.drive_id)) stem = sizeof(e.drive_id) - 1;
                memcpy(e.drive_id, ent->d_name, stem);
                safe_copy(e.session, sizeof(e.session), "standalone");
                safe_copy(e.root_path, sizeof(e.root_path), full);
                if (is_db3) safe_copy(e.db3_path, sizeof(e.db3_path), full);
                else safe_copy(e.mcap_path, sizeof(e.mcap_path), full);
                infer_metadata(&e);
                index_push(out, &e);
            }
        }
    }
    closedir(rd);
    if (out->count > 1) qsort(out->drives, out->count, sizeof(DriveEntry), cmp_drives);
    return 0;
}

void index_free(DatasetIndex *idx) {
    free(idx->drives);
    idx->drives = NULL;
    idx->count = 0;
    idx->cap = 0;
}

const DriveEntry *index_find(const DatasetIndex *idx, const char *drive_id) {
    for (size_t i = 0; i < idx->count; ++i) {
        if (strcmp(idx->drives[i].drive_id, drive_id) == 0) return &idx->drives[i];
    }
    return NULL;
}

void index_to_json(const DatasetIndex *idx, const char *filter_category,
                   const char *filter_session, JsonBuf *jb) {
    jb_append_str(jb, "{\"root\":");
    jb_append_json_str(jb, idx->root_dir);
    jb_append_str(jb, ",\"drives\":[");
    size_t emitted = 0;
    for (size_t i = 0; i < idx->count; ++i) {
        const DriveEntry *e = &idx->drives[i];
        if (filter_category && filter_category[0] && strcmp(e->category, filter_category) != 0) continue;
        if (filter_session && filter_session[0] && strcmp(e->session, filter_session) != 0) continue;
        if (emitted > 0) jb_append_str(jb, ",");
        jb_append_str(jb, "{\"drive_id\":");
        jb_append_json_str(jb, e->drive_id);
        jb_append_str(jb, ",\"session\":");
        jb_append_json_str(jb, e->session);
        jb_append_str(jb, ",\"category\":");
        jb_append_json_str(jb, e->category);
        jb_append_str(jb, ",\"rig_version\":");
        jb_append_json_str(jb, e->rig_version);
        jb_append_str(jb, ",\"paper_id\":");
        jb_append_json_str(jb, e->paper_id);
        jb_append_fmt(jb, ",\"has_gnss_gt\":%s,\"formats\":{\"extracted\":%s,\"mcap\":%s,\"db3\":%s}}",
                      e->has_gnss_gt ? "true" : "false",
                      e->extracted_path[0] ? "true" : "false",
                      e->mcap_path[0] ? "true" : "false",
                      e->db3_path[0] ? "true" : "false");
        emitted++;
    }
    jb_append_fmt(jb, "],\"count\":%zu}", emitted);
}

void index_categories_to_json(const DatasetIndex *idx, JsonBuf *jb) {
    char cats[32][64];
    size_t counts[32] = {0};
    size_t ncats = 0;
    for (size_t i = 0; i < idx->count; ++i) {
        const char *c = idx->drives[i].category;
        size_t j = 0;
        for (; j < ncats; ++j) if (strcmp(cats[j], c) == 0) break;
        if (j == ncats && ncats < 32) {
            snprintf(cats[ncats], sizeof(cats[ncats]), "%s", c);
            ncats++;
        }
        if (j < ncats) counts[j]++;
    }
    jb_append_str(jb, "{\"categories\":[");
    for (size_t j = 0; j < ncats; ++j) {
        if (j > 0) jb_append_str(jb, ",");
        jb_append_str(jb, "{\"name\":");
        jb_append_json_str(jb, cats[j]);
        jb_append_fmt(jb, ",\"drive_count\":%zu}", counts[j]);
    }
    jb_append_str(jb, "]}");
}
