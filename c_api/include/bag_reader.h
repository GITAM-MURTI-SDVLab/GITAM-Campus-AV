#ifndef GITAM_BAG_READER_H
#define GITAM_BAG_READER_H

#include "json_buf.h"
#include <stddef.h>
#include <stdint.h>

typedef struct {
    int id;
    char name[128];
    char type[128];
    char encoding[32];
    uint64_t count;
    int64_t min_ts_ns;
    int64_t max_ts_ns;
    double hz;
} BagTopicInfo;

typedef struct {
    char path[512];
    char format[16]; /* "db3" or "mcap" */
    int64_t start_ns;
    int64_t end_ns;
    double duration_s;
    uint64_t total_messages;
    BagTopicInfo *topics;
    size_t num_topics;
} BagSummary;

void bag_summary_free(BagSummary *s);

/* Inspect a .db3 or .mcap file (or directory containing one). Returns 0 on success. */
int bag_read_summary(const char *path, BagSummary *out);

/* Append BagSummary as JSON object to jb. */
void bag_summary_to_json(const BagSummary *s, JsonBuf *jb);

/* Read paginated decoded messages for a topic from .db3 or .mcap.
 * format: "json" or "csv". Returns 0 on success. */
int bag_read_messages(const char *path, const char *topic_name,
                      size_t offset, size_t limit,
                      const char *format, JsonBuf *out);

#endif
