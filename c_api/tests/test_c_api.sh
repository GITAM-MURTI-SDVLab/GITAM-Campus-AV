#!/usr/bin/env bash
set -euo pipefail

# Integration test suite for pure C11 gitam-campus-api (CLI + HTTP JSON API + .db3 + .mcap + extracted folders)
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BIN="${ROOT}/build/gitam-campus-api"
STAGING="${1:-${ROOT}/../data_staging}"
PORT="${2:-18089}"

if [[ ! -x "${BIN}" ]]; then
  echo "Building gitam-campus-api..."
  cmake -S "${ROOT}" -B "${ROOT}/build" && cmake --build "${ROOT}/build" -j
fi

echo "[1/5] Testing CLI list & categories..."
"${BIN}" list "${STAGING}" | python3 -c "import sys,json; d=json.load(sys.stdin); assert d['count']>0, d; print('  drives:', d['count'])"
"${BIN}" categories "${STAGING}" | python3 -c "import sys,json; d=json.load(sys.stdin); assert len(d['categories'])>0, d; print('  categories:', [c['name'] for c in d['categories']])"

FIRST_DRIVE=$("${BIN}" list "${STAGING}" | python3 -c "import sys,json; print(json.load(sys.stdin)['drives'][0]['drive_id'])")
FIRST_SESSION=$("${BIN}" list "${STAGING}" | python3 -c "import sys,json; print(json.load(sys.stdin)['drives'][0]['session'])")
DRIVE_DIR="${STAGING}/${FIRST_SESSION}/${FIRST_DRIVE}"

echo "[2/5] Testing CLI topics (extracted & mcap) on ${FIRST_DRIVE}..."
"${BIN}" topics "${DRIVE_DIR}" --source extracted | python3 -c "import sys,json; d=json.load(sys.stdin); assert len(d['topics'])>=4; print('  extracted topics:', len(d['topics']))"
"${BIN}" topics "${DRIVE_DIR}" --source mcap | python3 -c "import sys,json; d=json.load(sys.stdin); assert d['format']=='mcap' and len(d['topics'])>=10; print('  mcap topics:', len(d['topics']), 'total msgs:', d['total_messages'])"

echo "[3/5] Testing CLI export (MCAP CDR decode + extracted CSV)..."
"${BIN}" export "${DRIVE_DIR}" --source mcap --topic /camera/color/camera_info --format json --limit 2 | python3 -c "import sys,json; d=json.load(sys.stdin); assert d['returned']==2 and d['messages'][0]['data']['width']==640; print('  MCAP CDR decode OK')"
"${BIN}" export "${DRIVE_DIR}" --source extracted --topic /camera/gyro/sample --format csv --limit 5 | head -n 4

echo "[4/5] Starting C11 HTTP server on port ${PORT}..."
"${BIN}" serve "${STAGING}" --host 127.0.0.1 --port "${PORT}" >/tmp/gitam_api_test.log 2>&1 &
SRV_PID=$!
trap 'kill ${SRV_PID} 2>/dev/null || true' EXIT
sleep 0.5

echo "[5/5] Testing HTTP JSON API + Frame PNG + CSV Export endpoints..."
curl -sf "http://127.0.0.1:${PORT}/api/health" | grep -q '"status":"ok"'
curl -sf "http://127.0.0.1:${PORT}/api/sequences" | python3 -c "import sys,json; d=json.load(sys.stdin); assert d['count']>0; print('  HTTP /api/sequences OK:', d['count'])"
curl -sf "http://127.0.0.1:${PORT}/api/sequences/${FIRST_DRIVE}/topics?source=mcap" | python3 -c "import sys,json; d=json.load(sys.stdin); assert d['format']=='mcap'; print('  HTTP /topics?source=mcap OK')"
curl -sf "http://127.0.0.1:${PORT}/api/sequences/${FIRST_DRIVE}/messages?topic=/camera/gyro/sample&limit=3&source=mcap" | python3 -c "import sys,json; d=json.load(sys.stdin); assert d['returned']==3; print('  HTTP /messages (zstd MCAP decode) OK')"
PNG_BYTES=$(curl -sf "http://127.0.0.1:${PORT}/api/sequences/${FIRST_DRIVE}/frame/0?modality=rgb" | wc -c)
[[ "${PNG_BYTES}" -gt 10000 ]] || { echo "Expected valid PNG bytes, got ${PNG_BYTES}"; exit 1; }
echo "  HTTP /frame/0?modality=rgb OK (${PNG_BYTES} bytes)"

echo "ALL C11 API TESTS PASSED!"
