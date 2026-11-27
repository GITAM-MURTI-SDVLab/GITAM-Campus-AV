#ifndef GITAM_CDR_DECODER_H
#define GITAM_CDR_DECODER_H

#include "json_buf.h"
#include <stddef.h>
#include <stdint.h>

/* Decode a ROS 2 CDR payload into JSON inside `jb`.
 * Returns 0 on success, -1 if unsupported or malformed (still emits fallback metadata JSON). */
int cdr_decode_to_json(const char *msg_type, const uint8_t *buf, size_t len, JsonBuf *jb);

/* Format a CSV header line for supported scalar/telemetry ROS 2 message types. */
const char *cdr_csv_header(const char *msg_type);

/* Append a single CSV row (including timestamp_ns prefix) for supported types. */
int cdr_decode_to_csv(const char *msg_type, int64_t ts_ns, const uint8_t *buf, size_t len, JsonBuf *jb);

#endif
