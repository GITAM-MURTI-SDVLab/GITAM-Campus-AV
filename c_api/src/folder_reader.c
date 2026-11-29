#include "folder_reader.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int file_exists(const char *p) {
    struct stat st;
    return stat(p, &st) == 0 && S_ISREG(st.st_mode);
}

static int dir_exists(const char *p) {
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

static size_t count_files_with_ext(const char *dir, const char *ext) {
    DIR *d = opendir(dir);
    if (!d) return 0;
    size_t n = 0, le = strlen(ext);
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        size_t l = strlen(e->d_name);
        if (l >= le && strcmp(e->d_name + l - le, ext) == 0) n++;
    }
    closedir(d);
    return n;
}

static size_t count_csv_rows(const char *csv_path) {
    FILE *fp = fopen(csv_path, "r");
    if (!fp) return 0;
    size_t lines = 0;
    char buf[1024];
    while (fgets(buf, sizeof(buf), fp)) lines++;
    fclose(fp);
    return lines > 0 ? lines - 1 : 0; /* exclude header */
}

int folder_is_extracted_drive(const char *dir) {
    char p1[600], p2[600];
    snprintf(p1, sizeof(p1), "%s/metadata.json", dir);
    snprintf(p2, sizeof(p2), "%s/image_rgb", dir);
    return file_exists(p1) || dir_exists(p2);
}

typedef struct {
    const char *topic;
    const char *modality;
    const char *type;
    const char *rel_path;
    const char *ext; /* NULL for CSV/TXT file */
} ModalitySpec;

static const ModalitySpec SPECS[] = {
    {"/camera/color/image_raw", "rgb", "image/png (640x480 rgb8)", "image_rgb", ".png"},
    {"/camera/aligned_depth_to_color/image_raw", "depth", "image/png (640x480 16UC1 mm)", "image_depth", ".png"},
    {"/camera/depth/image_rect_raw", "depth_raw", "image/png (640x480 16UC1 mm raw)", "image_depth_raw", ".png"},
    {"/velodyne_points", "velodyne", "binary float32 [x,y,z,intensity]", "velodyne", ".bin"},
    {"/camera/accel/sample", "imu_camera_accel", "csv (timestamp_ns,ax,ay,az)", "imu_camera/accel.csv", NULL},
    {"/camera/gyro/sample", "imu_camera_gyro", "csv (timestamp_ns,gx,gy,gz)", "imu_camera/gyro.csv", NULL},
    {"/gnss/fix", "gnss_fix", "csv (NavSatFix)", "ground_truth/gnss_fix.csv", NULL},
    {"/gnss/heading", "gnss_heading", "csv (QuaternionStamped)", "ground_truth/gnss_heading.csv", NULL},
    {"/gnss/odometry/base_link", "gnss_odom", "csv (Odometry ENU)", "ground_truth/gnss_odom_local.csv", NULL},
    {"/ground_truth/poses_se3", "poses_se3", "txt (3x4 SE(3) optical poses)", "ground_truth/poses_se3.txt", NULL},
    {"/ground_truth/poses_enu", "poses_enu", "txt (timestamp + ENU quaternion poses)", "ground_truth/poses_enu.txt", NULL},
    {"/imu/data", "imu_base", "csv (Base IMU 100Hz)", "imu_base/imu_data.csv", NULL},
    {"/frontLeft/cloud", "sick_front_left", "binary float32 [x,y,z,intensity]", "sick_lidar/front_left", ".bin"},
    {"/frontRight/cloud", "sick_front_right", "binary float32 [x,y,z,intensity]", "sick_lidar/front_right", ".bin"},
    {"/vehicle_speed", "vehicle_speed", "csv (Float64 m/s)", "vehicle_can/speed.csv", NULL},
    {"/currentSteerAngle", "steer_angle", "csv (Float64 deg)", "vehicle_can/steer_angle.csv", NULL},
};

int folder_topics_to_json(const char *extracted_dir, JsonBuf *jb) {
    if (!folder_is_extracted_drive(extracted_dir)) return -1;
    jb_append_str(jb, "{\"source\":\"extracted\",\"path\":");
    jb_append_json_str(jb, extracted_dir);
    jb_append_str(jb, ",\"topics\":[");
    int first = 1;
    for (size_t i = 0; i < sizeof(SPECS) / sizeof(SPECS[0]); ++i) {
        char full[600];
        snprintf(full, sizeof(full), "%s/%s", extracted_dir, SPECS[i].rel_path);
        size_t cnt = 0;
        if (SPECS[i].ext) {
            if (!dir_exists(full)) continue;
            cnt = count_files_with_ext(full, SPECS[i].ext);
        } else {
            if (!file_exists(full)) continue;
            cnt = count_csv_rows(full);
        }
        if (cnt == 0) continue;
        if (!first) jb_append_str(jb, ",");
        first = 0;
        jb_append_str(jb, "{\"name\":");
        jb_append_json_str(jb, SPECS[i].topic);
        jb_append_str(jb, ",\"modality\":");
        jb_append_json_str(jb, SPECS[i].modality);
        jb_append_str(jb, ",\"type\":");
        jb_append_json_str(jb, SPECS[i].type);
        jb_append_str(jb, ",\"relative_path\":");
        jb_append_json_str(jb, SPECS[i].rel_path);
        jb_append_fmt(jb, ",\"count\":%zu}", cnt);
    }
    jb_append_str(jb, "]}");
    return 0;
}

static void trim_newline(char *s) {
    size_t l = strlen(s);
    while (l > 0 && (s[l-1] == '\n' || s[l-1] == '\r')) s[--l] = '\0';
}

int folder_read_messages(const char *extracted_dir, const char *topic_or_modality,
                         size_t offset, size_t limit, const char *format, JsonBuf *jb) {
    const ModalitySpec *spec = NULL;
    for (size_t i = 0; i < sizeof(SPECS) / sizeof(SPECS[0]); ++i) {
        if (strcmp(SPECS[i].topic, topic_or_modality) == 0 ||
            strcmp(SPECS[i].modality, topic_or_modality) == 0) {
            spec = &SPECS[i];
            break;
        }
    }
    if (!spec) return -1;

    char full[600];
    snprintf(full, sizeof(full), "%s/%s", extracted_dir, spec->rel_path);
    int is_csv = (format && strcmp(format, "csv") == 0);

    if (spec->ext) {
        /* Frame directory: return frame index + file size + download endpoint metadata */
        size_t total = count_files_with_ext(full, spec->ext);
        if (is_csv) {
            jb_append_str(jb, "index,filename,bytes\n");
        } else {
            jb_append_str(jb, "{\"source\":\"extracted\",\"topic\":");
            jb_append_json_str(jb, spec->topic);
            jb_append_str(jb, ",\"modality\":");
            jb_append_json_str(jb, spec->modality);
            jb_append_fmt(jb, ",\"total\":%zu,\"offset\":%zu,\"limit\":%zu,\"messages\":[", total, offset, limit);
        }
        size_t ret = 0;
        for (size_t idx = offset; idx < total && ret < limit; ++idx) {
            char fpath[700];
            snprintf(fpath, sizeof(fpath), "%s/%06zu%s", full, idx, spec->ext);
            struct stat st;
            if (stat(fpath, &st) != 0) continue;
            if (is_csv) {
                jb_append_fmt(jb, "%zu,%06zu%s,%lld\n", idx, idx, spec->ext, (long long)st.st_size);
            } else {
                if (ret > 0) jb_append_str(jb, ",");
                jb_append_fmt(jb, "{\"index\":%zu,\"filename\":\"%06zu%s\",\"bytes\":%lld}",
                              idx, idx, spec->ext, (long long)st.st_size);
            }
            ret++;
        }
        if (!is_csv) jb_append_fmt(jb, "],\"returned\":%zu}", ret);
        return 0;
    }

    /* CSV / whitespace text file */
    FILE *fp = fopen(full, "r");
    if (!fp) return -1;
    char header[512] = {0};
    int has_csv_header = (strstr(spec->rel_path, ".csv") != NULL);
    if (has_csv_header) {
        if (!fgets(header, sizeof(header), fp)) { fclose(fp); return -1; }
        trim_newline(header);
    }

    if (is_csv) {
        if (has_csv_header) { jb_append_str(jb, header); jb_append_str(jb, "\n"); }
        char line[1024];
        size_t row = 0, ret = 0;
        while (fgets(line, sizeof(line), fp)) {
            if (row >= offset) {
                jb_append_str(jb, line);
                ret++;
                if (ret >= limit) break;
            }
            row++;
        }
        fclose(fp);
        return 0;
    }

    /* Split header columns */
    char *cols[32];
    int ncols = 0;
    char hcopy[512];
    snprintf(hcopy, sizeof(hcopy), "%s", header);
    if (has_csv_header) {
        char *tok = strtok(hcopy, ",");
        while (tok && ncols < 32) { cols[ncols++] = tok; tok = strtok(NULL, ","); }
    }

    jb_append_str(jb, "{\"source\":\"extracted\",\"topic\":");
    jb_append_json_str(jb, spec->topic);
    jb_append_str(jb, ",\"modality\":");
    jb_append_json_str(jb, spec->modality);
    jb_append_fmt(jb, ",\"offset\":%zu,\"limit\":%zu,\"messages\":[", offset, limit);

    char line[1024];
    size_t row = 0, ret = 0;
    while (fgets(line, sizeof(line), fp)) {
        if (row >= offset) {
            trim_newline(line);
            if (ret > 0) jb_append_str(jb, ",");
            if (has_csv_header && ncols > 0) {
                jb_append_fmt(jb, "{\"index\":%zu,\"data\":{", row);
                char *p = line;
                for (int c = 0; c < ncols; ++c) {
                    char *comma = strchr(p, ',');
                    if (comma) *comma = '\0';
                    if (c > 0) jb_append_str(jb, ",");
                    jb_append_json_str(jb, cols[c]);
                    jb_append_str(jb, ":");
                    /* numeric if looks like number */
                    char *endp = NULL;
                    (void)strtod(p, &endp);
                    if (endp && *endp == '\0' && *p != '\0') {
                        jb_append_str(jb, p);
                    } else {
                        jb_append_json_str(jb, p);
                    }
                    if (!comma) break;
                    p = comma + 1;
                }
                jb_append_str(jb, "}}");
            } else {
                jb_append_fmt(jb, "{\"index\":%zu,\"line\":", row);
                jb_append_json_str(jb, line);
                jb_append_str(jb, "}");
            }
            ret++;
            if (ret >= limit) break;
        }
        row++;
    }
    fclose(fp);
    jb_append_fmt(jb, "],\"returned\":%zu}", ret);
    return 0;
}

int folder_resolve_frame(const char *extracted_dir, const char *modality,
                         size_t index, char *out_path, size_t out_cap,
                         const char **out_mime) {
    if (strcmp(modality, "rgb") == 0) {
        snprintf(out_path, out_cap, "%s/image_rgb/%06zu.png", extracted_dir, index);
        *out_mime = "image/png";
    } else if (strcmp(modality, "depth") == 0) {
        snprintf(out_path, out_cap, "%s/image_depth/%06zu.png", extracted_dir, index);
        *out_mime = "image/png";
    } else if (strcmp(modality, "depth_raw") == 0) {
        snprintf(out_path, out_cap, "%s/image_depth_raw/%06zu.png", extracted_dir, index);
        *out_mime = "image/png";
    } else if (strcmp(modality, "velodyne") == 0) {
        snprintf(out_path, out_cap, "%s/velodyne/%06zu.bin", extracted_dir, index);
        *out_mime = "application/octet-stream";
    } else if (strcmp(modality, "sick_front_left") == 0) {
        snprintf(out_path, out_cap, "%s/sick_lidar/front_left/%06zu.bin", extracted_dir, index);
        *out_mime = "application/octet-stream";
    } else if (strcmp(modality, "sick_front_right") == 0) {
        snprintf(out_path, out_cap, "%s/sick_lidar/front_right/%06zu.bin", extracted_dir, index);
        *out_mime = "application/octet-stream";
    } else {
        return -1;
    }
    return file_exists(out_path) ? 0 : -1;
}
