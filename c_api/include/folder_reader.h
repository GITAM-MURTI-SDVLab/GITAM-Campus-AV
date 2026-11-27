#ifndef GITAM_FOLDER_READER_H
#define GITAM_FOLDER_READER_H

#include "json_buf.h"
#include <stddef.h>

/* Check whether `dir` looks like an extracted KITTI-compatible drive folder. */
int folder_is_extracted_drive(const char *dir);

/* Emit JSON summary of all available modalities/topics inside an extracted folder. */
int folder_topics_to_json(const char *extracted_dir, JsonBuf *jb);

/* Read paginated rows/entries from an extracted modality/topic (supports CSV, poses, frames). */
int folder_read_messages(const char *extracted_dir, const char *topic_or_modality,
                         size_t offset, size_t limit, const char *format, JsonBuf *jb);

/* Resolve path to a specific frame file (rgb PNG, depth PNG, velodyne .bin). Returns 0 if exists. */
int folder_resolve_frame(const char *extracted_dir, const char *modality,
                         size_t index, char *out_path, size_t out_cap,
                         const char **out_mime);

#endif
