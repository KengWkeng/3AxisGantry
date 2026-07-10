#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
export COPPELIASIM_ROOT_DIR="${COPPELIASIM_ROOT_DIR:-/opt/CoppeliaSim}"
export CMAKE_PREFIX_PATH="${CMAKE_PREFIX_PATH:-/home/wsk/6.10.0/gcc_64}"
export LD_LIBRARY_PATH="/home/wsk/6.10.0/gcc_64/lib:${LD_LIBRARY_PATH:-}"
export QT_PLUGIN_PATH="/home/wsk/6.10.0/gcc_64/plugins"

ZMQ_CPP="${ROOT}/../ZMQtest/zmqRemoteApi/clients/cpp"
ZMQ_BUILD="${ZMQ_CPP}/build"

if [[ ! -f "${ZMQ_BUILD}/libRemoteAPIClient.a" ]]; then
    echo "Building zmqRemoteApi C++ client..."
    cmake -S "${ZMQ_CPP}" -B "${ZMQ_BUILD}" -DCMAKE_BUILD_TYPE=Release
    cmake --build "${ZMQ_BUILD}" -j"$(nproc)"
fi

cmake -S "${ROOT}" -B "${ROOT}/build" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="${CMAKE_PREFIX_PATH}"
cmake --build "${ROOT}/build" -j"$(nproc)"

MODE="${1:-gui}"
echo
echo "Make sure CoppeliaSim is running with ZMQ remote API enabled."
echo

if [[ "${MODE}" == "headless" || "${MODE}" == "-c" || "${MODE}" == "--headless" ]]; then
    exec "${ROOT}/build/3AxisGantryController" --headless --root "${ROOT}"
else
    exec "${ROOT}/build/3AxisGantryController" --root "${ROOT}"
fi
