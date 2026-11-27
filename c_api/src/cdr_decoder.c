#include "cdr_decoder.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    const uint8_t *p; /* points to payload start (byte 4 after CDR encapsulation header) */
    size_t len;
    size_t off;
    int err;
} CdrCursor;

static void cdr_init(CdrCursor *c, const uint8_t *buf, size_t len) {
    if (!buf || len < 4) {
        c->p = NULL;
        c->len = 0;
        c->off = 0;
        c->err = 1;
        return;
    }
    /* ROS 2 CDR encapsulation: 4 bytes (0x00, 0x01, 0x00, 0x00 for CDR_LE) */
    c->p = buf + 4;
    c->len = len - 4;
    c->off = 0;
    c->err = 0;
}

static void cdr_align(CdrCursor *c, size_t a) {
    if (c->err || a <= 1) return;
    size_t rem = c->off % a;
    if (rem) c->off += (a - rem);
    if (c->off > c->len) c->err = 1;
}

static uint8_t cdr_u8(CdrCursor *c) {
    if (c->err || c->off + 1 > c->len) { c->err = 1; return 0; }
    return c->p[c->off++];
}

static int8_t cdr_i8(CdrCursor *c) { return (int8_t)cdr_u8(c); }

static uint16_t cdr_u16(CdrCursor *c) {
    cdr_align(c, 2);
    if (c->err || c->off + 2 > c->len) { c->err = 1; return 0; }
    uint16_t v;
    memcpy(&v, c->p + c->off, 2);
    c->off += 2;
    return v;
}

static uint32_t cdr_u32(CdrCursor *c) {
    cdr_align(c, 4);
    if (c->err || c->off + 4 > c->len) { c->err = 1; return 0; }
    uint32_t v;
    memcpy(&v, c->p + c->off, 4);
    c->off += 4;
    return v;
}

static int32_t cdr_i32(CdrCursor *c) { return (int32_t)cdr_u32(c); }

static double cdr_f64(CdrCursor *c) {
    cdr_align(c, 8);
    if (c->err || c->off + 8 > c->len) { c->err = 1; return 0.0; }
    double v;
    memcpy(&v, c->p + c->off, 8);
    c->off += 8;
    return isfinite(v) ? v : 0.0;
}

static void cdr_str(CdrCursor *c, char *out, size_t out_cap) {
    uint32_t slen = cdr_u32(c);
    if (c->err || slen == 0 || c->off + slen > c->len) {
        if (out_cap) out[0] = '\0';
        if (slen > 0) c->err = 1;
        return;
    }
    size_t copy = slen - 1;
    if (copy >= out_cap) copy = out_cap - 1;
    memcpy(out, c->p + c->off, copy);
    out[copy] = '\0';
    c->off += slen;
}

typedef struct {
    int32_t sec;
    uint32_t nanosec;
    char frame_id[128];
} RosHeader;

static void cdr_header(CdrCursor *c, RosHeader *h) {
    h->sec = cdr_i32(c);
    h->nanosec = cdr_u32(c);
    cdr_str(c, h->frame_id, sizeof(h->frame_id));
}

static void jb_header(JsonBuf *jb, const RosHeader *h) {
    jb_append_fmt(jb, "\"header\":{\"sec\":%d,\"nanosec\":%u,\"frame_id\":", h->sec, h->nanosec);
    jb_append_json_str(jb, h->frame_id);
    jb_append_str(jb, "}");
}

int cdr_decode_to_json(const char *msg_type, const uint8_t *buf, size_t len, JsonBuf *jb) {
    CdrCursor c;
    cdr_init(&c, buf, len);
    if (c.err || !msg_type) {
        jb_append_fmt(jb, "{\"raw_bytes\":%zu}", len);
        return -1;
    }

    if (strcmp(msg_type, "std_msgs/msg/Float64") == 0) {
        double v = cdr_f64(&c);
        if (c.err) goto fallback;
        jb_append_fmt(jb, "{\"data\":%.9g}", v);
        return 0;
    }

    if (strcmp(msg_type, "sensor_msgs/msg/Imu") == 0) {
        RosHeader h;
        cdr_header(&c, &h);
        double qx = cdr_f64(&c), qy = cdr_f64(&c), qz = cdr_f64(&c), qw = cdr_f64(&c);
        for (int i = 0; i < 9; ++i) (void)cdr_f64(&c);
        double gx = cdr_f64(&c), gy = cdr_f64(&c), gz = cdr_f64(&c);
        for (int i = 0; i < 9; ++i) (void)cdr_f64(&c);
        double ax = cdr_f64(&c), ay = cdr_f64(&c), az = cdr_f64(&c);
        if (c.err) goto fallback;
        jb_append_str(jb, "{");
        jb_header(jb, &h);
        jb_append_fmt(jb,
            ",\"orientation\":{\"x\":%.6f,\"y\":%.6f,\"z\":%.6f,\"w\":%.6f}"
            ",\"angular_velocity\":{\"x\":%.6f,\"y\":%.6f,\"z\":%.6f}"
            ",\"linear_acceleration\":{\"x\":%.6f,\"y\":%.6f,\"z\":%.6f}}",
            qx, qy, qz, qw, gx, gy, gz, ax, ay, az);
        return 0;
    }

    if (strcmp(msg_type, "sensor_msgs/msg/NavSatFix") == 0) {
        RosHeader h;
        cdr_header(&c, &h);
        int8_t status = cdr_i8(&c);
        uint16_t service = cdr_u16(&c);
        double lat = cdr_f64(&c), lon = cdr_f64(&c), alt = cdr_f64(&c);
        double cov[9];
        for (int i = 0; i < 9; ++i) cov[i] = cdr_f64(&c);
        uint8_t cov_type = cdr_u8(&c);
        if (c.err) goto fallback;
        jb_append_str(jb, "{");
        jb_header(jb, &h);
        jb_append_fmt(jb,
            ",\"status\":%d,\"service\":%u,\"latitude\":%.10f,\"longitude\":%.10f,\"altitude\":%.4f"
            ",\"position_covariance_diag\":[%.6f,%.6f,%.6f],\"covariance_type\":%u}",
            (int)status, (unsigned)service, lat, lon, alt, cov[0], cov[4], cov[8], (unsigned)cov_type);
        return 0;
    }

    if (strcmp(msg_type, "geometry_msgs/msg/QuaternionStamped") == 0) {
        RosHeader h;
        cdr_header(&c, &h);
        double qx = cdr_f64(&c), qy = cdr_f64(&c), qz = cdr_f64(&c), qw = cdr_f64(&c);
        if (c.err) goto fallback;
        double siny = 2.0 * (qw * qz + qx * qy);
        double cosy = 1.0 - 2.0 * (qy * qy + qz * qz);
        double yaw = atan2(siny, cosy);
        jb_append_str(jb, "{");
        jb_header(jb, &h);
        jb_append_fmt(jb, ",\"quaternion\":{\"x\":%.6f,\"y\":%.6f,\"z\":%.6f,\"w\":%.6f},\"yaw_rad\":%.6f}",
                      qx, qy, qz, qw, yaw);
        return 0;
    }

    if (strcmp(msg_type, "nav_msgs/msg/Odometry") == 0) {
        RosHeader h;
        cdr_header(&c, &h);
        char child[128];
        cdr_str(&c, child, sizeof(child));
        double px = cdr_f64(&c), py = cdr_f64(&c), pz = cdr_f64(&c);
        double qx = cdr_f64(&c), qy = cdr_f64(&c), qz = cdr_f64(&c), qw = cdr_f64(&c);
        for (int i = 0; i < 36; ++i) (void)cdr_f64(&c);
        double vx = cdr_f64(&c), vy = cdr_f64(&c), vz = cdr_f64(&c);
        if (c.err) goto fallback;
        jb_append_str(jb, "{");
        jb_header(jb, &h);
        jb_append_str(jb, ",\"child_frame_id\":");
        jb_append_json_str(jb, child);
        jb_append_fmt(jb,
            ",\"position\":{\"x\":%.6f,\"y\":%.6f,\"z\":%.6f}"
            ",\"orientation\":{\"x\":%.6f,\"y\":%.6f,\"z\":%.6f,\"w\":%.6f}"
            ",\"linear_velocity\":{\"x\":%.6f,\"y\":%.6f,\"z\":%.6f}}",
            px, py, pz, qx, qy, qz, qw, vx, vy, vz);
        return 0;
    }

    if (strcmp(msg_type, "sensor_msgs/msg/CameraInfo") == 0) {
        RosHeader h;
        cdr_header(&c, &h);
        uint32_t height = cdr_u32(&c), width = cdr_u32(&c);
        char dmodel[64];
        cdr_str(&c, dmodel, sizeof(dmodel));
        uint32_t dlen = cdr_u32(&c);
        double dvals[8] = {0};
        for (uint32_t i = 0; i < dlen; ++i) {
            double v = cdr_f64(&c);
            if (i < 8) dvals[i] = v;
        }
        double k[9];
        for (int i = 0; i < 9; ++i) k[i] = cdr_f64(&c);
        if (c.err) goto fallback;
        jb_append_str(jb, "{");
        jb_header(jb, &h);
        jb_append_fmt(jb, ",\"width\":%u,\"height\":%u,\"distortion_model\":", width, height);
        jb_append_json_str(jb, dmodel);
        jb_append_fmt(jb, ",\"K\":[%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f],\"D_len\":%u}",
                      k[0], k[1], k[2], k[3], k[4], k[5], k[6], k[7], k[8], dlen);
        (void)dvals;
        return 0;
    }

    if (strcmp(msg_type, "sensor_msgs/msg/Image") == 0) {
        RosHeader h;
        cdr_header(&c, &h);
        uint32_t height = cdr_u32(&c), width = cdr_u32(&c);
        char enc[64];
        cdr_str(&c, enc, sizeof(enc));
        uint8_t is_big = cdr_u8(&c);
        uint32_t step = cdr_u32(&c);
        uint32_t dlen = cdr_u32(&c);
        if (c.err) goto fallback;
        jb_append_str(jb, "{");
        jb_header(jb, &h);
        jb_append_fmt(jb, ",\"width\":%u,\"height\":%u,\"encoding\":", width, height);
        jb_append_json_str(jb, enc);
        jb_append_fmt(jb, ",\"is_bigendian\":%u,\"step\":%u,\"data_bytes\":%u}",
                      (unsigned)is_big, step, dlen);
        return 0;
    }

    if (strcmp(msg_type, "sensor_msgs/msg/PointCloud2") == 0) {
        RosHeader h;
        cdr_header(&c, &h);
        uint32_t height = cdr_u32(&c), width = cdr_u32(&c);
        uint32_t nfields = cdr_u32(&c);
        jb_append_str(jb, "{");
        jb_header(jb, &h);
        jb_append_fmt(jb, ",\"width\":%u,\"height\":%u,\"fields\":[", width, height);
        for (uint32_t i = 0; i < nfields && !c.err; ++i) {
            char fname[64];
            cdr_str(&c, fname, sizeof(fname));
            uint32_t foff = cdr_u32(&c);
            uint8_t fdt = cdr_u8(&c);
            uint32_t fcnt = cdr_u32(&c);
            if (i > 0) jb_append_str(jb, ",");
            jb_append_json_str(jb, fname);
            (void)foff; (void)fdt; (void)fcnt;
        }
        uint8_t is_big = cdr_u8(&c);
        uint32_t pstep = cdr_u32(&c);
        uint32_t rstep = cdr_u32(&c);
        uint32_t dlen = cdr_u32(&c);
        if (c.err) goto fallback;
        jb_append_fmt(jb, "],\"is_bigendian\":%u,\"point_step\":%u,\"row_step\":%u,\"data_bytes\":%u}",
                      (unsigned)is_big, pstep, rstep, dlen);
        return 0;
    }

    if (strcmp(msg_type, "tf2_msgs/msg/TFMessage") == 0) {
        uint32_t ntr = cdr_u32(&c);
        if (c.err || ntr > 256) goto fallback;
        jb_append_str(jb, "{\"transforms\":[");
        for (uint32_t i = 0; i < ntr && !c.err; ++i) {
            RosHeader h;
            cdr_header(&c, &h);
            char child[128];
            cdr_str(&c, child, sizeof(child));
            double tx = cdr_f64(&c), ty = cdr_f64(&c), tz = cdr_f64(&c);
            double qx = cdr_f64(&c), qy = cdr_f64(&c), qz = cdr_f64(&c), qw = cdr_f64(&c);
            if (i > 0) jb_append_str(jb, ",");
            jb_append_str(jb, "{\"parent\":");
            jb_append_json_str(jb, h.frame_id);
            jb_append_str(jb, ",\"child\":");
            jb_append_json_str(jb, child);
            jb_append_fmt(jb, ",\"t\":[%.6f,%.6f,%.6f],\"q\":[%.6f,%.6f,%.6f,%.6f]}",
                          tx, ty, tz, qx, qy, qz, qw);
        }
        if (c.err) goto fallback;
        jb_append_str(jb, "]}");
        return 0;
    }

fallback:
    jb_append_fmt(jb, "{\"type\":");
    jb_append_json_str(jb, msg_type ? msg_type : "unknown");
    jb_append_fmt(jb, ",\"raw_bytes\":%zu}", len);
    return -1;
}

const char *cdr_csv_header(const char *msg_type) {
    if (!msg_type) return "timestamp_ns,raw_bytes";
    if (strcmp(msg_type, "std_msgs/msg/Float64") == 0) return "timestamp_ns,data";
    if (strcmp(msg_type, "sensor_msgs/msg/Imu") == 0)
        return "timestamp_ns,qx,qy,qz,qw,gx,gy,gz,ax,ay,az";
    if (strcmp(msg_type, "sensor_msgs/msg/NavSatFix") == 0)
        return "timestamp_ns,status,latitude,longitude,altitude,cov_xx,cov_yy,cov_zz";
    if (strcmp(msg_type, "geometry_msgs/msg/QuaternionStamped") == 0)
        return "timestamp_ns,qx,qy,qz,qw,yaw_rad";
    if (strcmp(msg_type, "nav_msgs/msg/Odometry") == 0)
        return "timestamp_ns,x,y,z,qx,qy,qz,qw,vx,vy,vz";
    return "timestamp_ns,raw_bytes";
}

int cdr_decode_to_csv(const char *msg_type, int64_t ts_ns, const uint8_t *buf, size_t len, JsonBuf *jb) {
    CdrCursor c;
    cdr_init(&c, buf, len);
    if (c.err || !msg_type) {
        jb_append_fmt(jb, "%lld,%zu\n", (long long)ts_ns, len);
        return -1;
    }
    if (strcmp(msg_type, "std_msgs/msg/Float64") == 0) {
        double v = cdr_f64(&c);
        jb_append_fmt(jb, "%lld,%.9g\n", (long long)ts_ns, v);
        return c.err ? -1 : 0;
    }
    if (strcmp(msg_type, "sensor_msgs/msg/Imu") == 0) {
        RosHeader h; cdr_header(&c, &h);
        double qx = cdr_f64(&c), qy = cdr_f64(&c), qz = cdr_f64(&c), qw = cdr_f64(&c);
        for (int i = 0; i < 9; ++i) (void)cdr_f64(&c);
        double gx = cdr_f64(&c), gy = cdr_f64(&c), gz = cdr_f64(&c);
        for (int i = 0; i < 9; ++i) (void)cdr_f64(&c);
        double ax = cdr_f64(&c), ay = cdr_f64(&c), az = cdr_f64(&c);
        jb_append_fmt(jb, "%lld,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f\n",
                      (long long)ts_ns, qx, qy, qz, qw, gx, gy, gz, ax, ay, az);
        return c.err ? -1 : 0;
    }
    if (strcmp(msg_type, "sensor_msgs/msg/NavSatFix") == 0) {
        RosHeader h; cdr_header(&c, &h);
        int8_t status = cdr_i8(&c); (void)cdr_u16(&c);
        double lat = cdr_f64(&c), lon = cdr_f64(&c), alt = cdr_f64(&c);
        double cov[9]; for (int i = 0; i < 9; ++i) cov[i] = cdr_f64(&c);
        jb_append_fmt(jb, "%lld,%d,%.10f,%.10f,%.4f,%.6f,%.6f,%.6f\n",
                      (long long)ts_ns, (int)status, lat, lon, alt, cov[0], cov[4], cov[8]);
        return c.err ? -1 : 0;
    }
    if (strcmp(msg_type, "geometry_msgs/msg/QuaternionStamped") == 0) {
        RosHeader h; cdr_header(&c, &h);
        double qx = cdr_f64(&c), qy = cdr_f64(&c), qz = cdr_f64(&c), qw = cdr_f64(&c);
        double yaw = atan2(2.0*(qw*qz + qx*qy), 1.0 - 2.0*(qy*qy + qz*qz));
        jb_append_fmt(jb, "%lld,%.6f,%.6f,%.6f,%.6f,%.6f\n",
                      (long long)ts_ns, qx, qy, qz, qw, yaw);
        return c.err ? -1 : 0;
    }
    if (strcmp(msg_type, "nav_msgs/msg/Odometry") == 0) {
        RosHeader h; cdr_header(&c, &h);
        char child[128]; cdr_str(&c, child, sizeof(child));
        double px = cdr_f64(&c), py = cdr_f64(&c), pz = cdr_f64(&c);
        double qx = cdr_f64(&c), qy = cdr_f64(&c), qz = cdr_f64(&c), qw = cdr_f64(&c);
        for (int i = 0; i < 36; ++i) (void)cdr_f64(&c);
        double vx = cdr_f64(&c), vy = cdr_f64(&c), vz = cdr_f64(&c);
        jb_append_fmt(jb, "%lld,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f\n",
                      (long long)ts_ns, px, py, pz, qx, qy, qz, qw, vx, vy, vz);
        return c.err ? -1 : 0;
    }
    jb_append_fmt(jb, "%lld,%zu\n", (long long)ts_ns, len);
    return 0;
}
