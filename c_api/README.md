# `gitam-campus-api` — Pure C11 Explorer, REST API & Topic Exporter

Zero-ROS-dependency C11 utility and HTTP server for browsing **GITAM-Campus-AV** drives across **standard extracted folders**, **zstd-compressed ROS 2 `.mcap` bags**, and **ROS 2 `.db3` SQLite3 bags**.

## Build
Requires only a C11 compiler (`gcc`/`clang`), `libsqlite3-dev`, and `libzstd-dev` (no ROS installation needed):

```bash
cmake -B build && cmake --build build -j
# or: make
```

## CLI Usage

```bash
# List all drives (filter by category tag or session date)
./build/gitam-campus-api list ../data_staging
./build/gitam-campus-api list ../data_staging --category odometry
./build/gitam-campus-api list ../data_staging --session 2025_09_14

# List available categories
./build/gitam-campus-api categories ../data_staging

# Inspect topics & frequencies (auto, extracted, mcap, or db3)
./build/gitam-campus-api topics ../data_staging/2026_01_14/2026_01_14_drive_0001_sb_circles --source mcap

# Export any topic slice as decoded JSON or CSV
./build/gitam-campus-api export ../data_staging/2026_01_14/2026_01_14_drive_0001_sb_circles \
    --topic /gnss/odometry/base_link --format csv --offset 0 --limit 500 --out odom.csv

# Start the HTTP JSON API + built-in browser explorer
./build/gitam-campus-api serve ../data_staging --host 127.0.0.1 --port 8080
```

## HTTP REST API Endpoints

| Endpoint | Description |
| :--- | :--- |
| `GET /` | Built-in single-page Web Dataset Explorer UI |
| `GET /api/health` | Service health check |
| `GET /api/categories` | Category tags (`odometry`, `calibration`, `campus_raw`, …) |
| `GET /api/sequences?category=&session=` | List drives with metadata & available formats |
| `GET /api/sequences/{drive_id}` | Single drive metadata & paths |
| `GET /api/sequences/{drive_id}/topics?source=auto\|extracted\|mcap\|db3` | Topic catalog, types, message counts, and frequencies |
| `GET /api/sequences/{drive_id}/messages?topic=...&offset=0&limit=50` | Paginated CDR-decoded JSON or extracted CSV messages |
| `GET /api/sequences/{drive_id}/export?topic=...&format=csv\|json&limit=1000` | Download topic slice as CSV or JSON |
| `GET /api/sequences/{drive_id}/frame/{index}?modality=rgb\|depth\|depth_raw\|velodyne` | Fetch raw PNG image or binary `.bin` LiDAR scan |

## Tests
```bash
./tests/test_c_api.sh ../data_staging
```
