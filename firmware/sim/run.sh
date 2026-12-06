#!/usr/bin/env bash
# MedReminder desktop simulator: build if needed, then launch. See firmware/SIM.md.
#   sim/run.sh round|rect [--dose-test] [--at "YYYY-MM-DD HH:MM"] [--reset] [other sim options]
# Other options go to the simulator (--zoom, --shot, --key, --click, --exit-after; --help lists them).
set -euo pipefail

FW="$(cd "$(dirname "$0")/.." && pwd)"
cd "$FW"

usage() {
    echo "usage: sim/run.sh round|rect [--dose-test] [--at \"YYYY-MM-DD HH:MM\"] [--reset] [sim options]" >&2
    exit 2
}

[[ $# -ge 1 ]] || usage
layout="$1"
shift
[[ "$layout" == round || "$layout" == rect ]] || usage

build="build/sim"
args=()
for a in "$@"; do
    if [[ "$a" == --dose-test ]]; then
        build="build/sim-dosetest"
    else
        args+=("$a")
    fi
done

for tool in cmake sdl2-config; do
    command -v "$tool" >/dev/null || { echo "missing $tool: brew install cmake sdl2" >&2; exit 1; }
done

if [[ ! -f "$build/CMakeCache.txt" ]]; then
    opts=()
    if [[ "$build" == build/sim-dosetest ]]; then
        opts+=(-DSIM_DOSE_TEST=ON)
        # Reuse build/sim's LVGL download when there is one
        [[ -d build/sim/_deps/lvgl-src ]] && opts+=(-DFETCHCONTENT_SOURCE_DIR_LVGL="$FW/build/sim/_deps/lvgl-src")
    fi
    cmake -S sim -B "$build" ${opts[@]+"${opts[@]}"}
fi
cmake --build "$build" -j --target "sim_$layout" | grep -E 'warning|error|Linking' || true
# grep swallows cmake's status: check the build really succeeded
cmake --build "$build" --target "sim_$layout" >/dev/null

exec "$build/sim_$layout" ${args[@]+"${args[@]}"}
