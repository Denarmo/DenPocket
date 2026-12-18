#!/usr/bin/env bash
# Build DenPocket libretro core for Linux x86_64.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${1:-${ROOT}/build-linux}"
JOBS="${JOBS:-$(nproc 2>/dev/null || echo 8)}"

cmake -S "${ROOT}" -B "${BUILD_DIR}" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_POSITION_INDEPENDENT_CODE=ON

cmake --build "${BUILD_DIR}" --target denpocket_libretro --parallel "${JOBS}"

SO="${BUILD_DIR}/denpocket_libretro.so"
if [[ -f "${SO}" ]]; then
    echo "Built: ${SO}"
    nm -D --defined-only "${SO}" | grep -c ' retro_' || true
else
    echo "Missing output: ${SO}" >&2
    exit 1
fi
