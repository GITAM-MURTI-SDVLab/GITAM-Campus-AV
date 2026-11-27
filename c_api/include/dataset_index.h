#ifndef GITAM_DATASET_INDEX_H
#define GITAM_DATASET_INDEX_H

#include "json_buf.h"
#include <stddef.h>

typedef struct {
    char drive_id[256];
    char session[64];
    char category[64];
    char rig_version[64];
    char paper_id[32];
    int has_gnss_gt;
    char root_path[1024];
    char extracted_path[1024];
    char mcap_path[1024];
    char db3_path[1024];
} DriveEntry;

typedef struct {
    char root_dir[1024];
    DriveEntry *drives;
    size_t count;
    size_t cap;
} DatasetIndex;

void index_free(DatasetIndex *idx);

/* Scan root_dir for KITTI-Raw date sessions (YYYY_MM_DD/<drive_id>/{extracted,ros2_mcap})
 * as well as standalone .db3/.mcap files. Returns 0 on success. */
int index_scan(const char *root_dir, DatasetIndex *out);

const DriveEntry *index_find(const DatasetIndex *idx, const char *drive_id);

void index_to_json(const DatasetIndex *idx, const char *filter_category,
                   const char *filter_session, JsonBuf *jb);

void index_categories_to_json(const DatasetIndex *idx, JsonBuf *jb);

#endif
