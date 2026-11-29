#include "bag_reader.h"
#include "dataset_index.h"
#include "folder_reader.h"
#include "http_server.h"
#include "json_buf.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static void print_usage(const char *prog) {
    fprintf(stderr,
        "gitam-campus-api — Pure C11 Explorer & Topic Exporter for GITAM-Campus-AV (GITAM MURTI-SDV Lab)\n\n"
        "Usage:\n"
        "  %s list <dataset_root> [--category <cat>] [--session <YYYY_MM_DD>]\n"
        "  %s categories <dataset_root>\n"
        "  %s topics <sequence_or_bag_path> [--source auto|extracted|mcap|db3]\n"
        "  %s export <sequence_or_bag_path> --topic <name> [--format json|csv] [--offset N] [--limit N] [--out <file>]\n"
        "  %s serve <dataset_root> [--host 127.0.0.1] [--port 8080]\n",
        prog, prog, prog, prog, prog);
}

static int resolve_target_paths(const char *path, char *ext_out, size_t ecap, char *bag_out, size_t bcap) {
    ext_out[0] = '\0';
    bag_out[0] = '\0';
    struct stat st;
    if (stat(path, &st) != 0) return -1;
    if (S_ISREG(st.st_mode)) {
        snprintf(bag_out, bcap, "%s", path);
        return 0;
    }
    if (folder_is_extracted_drive(path)) {
        snprintf(ext_out, ecap, "%s", path);
    } else {
        char sub[600];
        snprintf(sub, sizeof(sub), "%s/extracted", path);
        if (folder_is_extracted_drive(sub)) snprintf(ext_out, ecap, "%s", sub);
    }
    /* Check ros2_mcap / ros2_db3 / self for bag */
    const char *cands[3];
    char c0[600], c1[600];
    snprintf(c0, sizeof(c0), "%s/ros2_mcap", path);
    snprintf(c1, sizeof(c1), "%s/ros2_db3", path);
    cands[0] = c0; cands[1] = c1; cands[2] = path;
    for (int i = 0; i < 3; ++i) {
        BagSummary tmp;
        if (bag_read_summary(cands[i], &tmp) == 0) {
            snprintf(bag_out, bcap, "%s", tmp.path);
            bag_summary_free(&tmp);
            break;
        }
    }
    return (ext_out[0] || bag_out[0]) ? 0 : -1;
}

int main(int argc, char **argv) {
    if (argc < 3) {
        print_usage(argv[0]);
        return 1;
    }
    const char *cmd = argv[1];

    if (strcmp(cmd, "list") == 0) {
        const char *root = argv[2];
        const char *cat = NULL, *ses = NULL;
        for (int i = 3; i + 1 < argc; i += 2) {
            if (strcmp(argv[i], "--category") == 0) cat = argv[i + 1];
            else if (strcmp(argv[i], "--session") == 0) ses = argv[i + 1];
        }
        DatasetIndex idx;
        if (index_scan(root, &idx) != 0) {
            fprintf(stderr, "Error: cannot scan '%s'\n", root);
            return 1;
        }
        JsonBuf jb; jb_init(&jb, 2048);
        index_to_json(&idx, cat, ses, &jb);
        printf("%s\n", jb.data);
        jb_free(&jb);
        index_free(&idx);
        return 0;
    }

    if (strcmp(cmd, "categories") == 0) {
        DatasetIndex idx;
        if (index_scan(argv[2], &idx) != 0) {
            fprintf(stderr, "Error: cannot scan '%s'\n", argv[2]);
            return 1;
        }
        JsonBuf jb; jb_init(&jb, 512);
        index_categories_to_json(&idx, &jb);
        printf("%s\n", jb.data);
        jb_free(&jb);
        index_free(&idx);
        return 0;
    }

    if (strcmp(cmd, "topics") == 0) {
        const char *target = argv[2];
        const char *src = "auto";
        for (int i = 3; i + 1 < argc; i += 2) {
            if (strcmp(argv[i], "--source") == 0) src = argv[i + 1];
        }
        char extp[600], bagp[600];
        if (resolve_target_paths(target, extp, sizeof(extp), bagp, sizeof(bagp)) != 0) {
            fprintf(stderr, "Error: no readable extracted folder or ROS 2 bag at '%s'\n", target);
            return 1;
        }
        JsonBuf jb; jb_init(&jb, 4096);
        int ok = -1;
        if ((strcmp(src, "extracted") == 0 || !bagp[0]) && extp[0]) {
            ok = folder_topics_to_json(extp, &jb);
        } else if (bagp[0]) {
            BagSummary bs;
            if (bag_read_summary(bagp, &bs) == 0) {
                bag_summary_to_json(&bs, &jb);
                bag_summary_free(&bs);
                ok = 0;
            }
        }
        if (ok != 0) {
            fprintf(stderr, "Error: failed to read topics\n");
            jb_free(&jb);
            return 1;
        }
        printf("%s\n", jb.data);
        jb_free(&jb);
        return 0;
    }

    if (strcmp(cmd, "export") == 0) {
        const char *target = argv[2];
        const char *topic = NULL, *fmt = "json", *out_file = NULL, *src = "auto";
        size_t offset = 0, limit = 100;
        for (int i = 3; i + 1 < argc; i += 2) {
            if (strcmp(argv[i], "--topic") == 0) topic = argv[i + 1];
            else if (strcmp(argv[i], "--format") == 0) fmt = argv[i + 1];
            else if (strcmp(argv[i], "--offset") == 0) offset = (size_t)strtoull(argv[i + 1], NULL, 10);
            else if (strcmp(argv[i], "--limit") == 0) limit = (size_t)strtoull(argv[i + 1], NULL, 10);
            else if (strcmp(argv[i], "--out") == 0) out_file = argv[i + 1];
            else if (strcmp(argv[i], "--source") == 0) src = argv[i + 1];
        }
        if (!topic) {
            fprintf(stderr, "Error: --topic is required\n");
            return 1;
        }
        char extp[600], bagp[600];
        if (resolve_target_paths(target, extp, sizeof(extp), bagp, sizeof(bagp)) != 0) {
            fprintf(stderr, "Error: cannot resolve '%s'\n", target);
            return 1;
        }
        JsonBuf jb; jb_init(&jb, 8192);
        int ok = -1;
        if ((strcmp(src, "extracted") == 0 || !bagp[0]) && extp[0]) {
            ok = folder_read_messages(extp, topic, offset, limit, fmt, &jb);
        }
        if (ok != 0 && bagp[0]) {
            jb.len = 0; if (jb.data) jb.data[0] = '\0';
            ok = bag_read_messages(bagp, topic, offset, limit, fmt, &jb);
        }
        if (ok != 0 && extp[0]) {
            jb.len = 0; if (jb.data) jb.data[0] = '\0';
            ok = folder_read_messages(extp, topic, offset, limit, fmt, &jb);
        }
        if (ok != 0) {
            fprintf(stderr, "Error: topic '%s' not found or failed to export\n", topic);
            jb_free(&jb);
            return 1;
        }
        if (out_file) {
            FILE *fp = fopen(out_file, "wb");
            if (!fp) { perror("fopen"); jb_free(&jb); return 1; }
            fwrite(jb.data, 1, jb.len, fp);
            fclose(fp);
            printf("Exported %zu bytes to %s\n", jb.len, out_file);
        } else {
            fwrite(jb.data, 1, jb.len, stdout);
            printf("\n");
        }
        jb_free(&jb);
        return 0;
    }

    if (strcmp(cmd, "serve") == 0) {
        const char *root = argv[2];
        const char *host = "127.0.0.1";
        int port = 8080;
        for (int i = 3; i + 1 < argc; i += 2) {
            if (strcmp(argv[i], "--host") == 0) host = argv[i + 1];
            else if (strcmp(argv[i], "--port") == 0) port = atoi(argv[i + 1]);
        }
        return http_server_run(root, host, port) == 0 ? 0 : 1;
    }

    print_usage(argv[0]);
    return 1;
}
