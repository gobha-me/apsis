#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

if [[ $# -gt 1 || ( $# -eq 1 && $1 != --export ) ]]; then
    echo "usage: $0 [--export]" >&2
    exit 2
fi

godot_bin=${GODOT_BIN:-godot}
build=${APSIS_GODOT_BUILD_DIR:-"$PWD/build"}
project="$PWD/project"
mkdir -p "$build"
build=$(cd "$build" && pwd)
cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER="${CXX:-g++-13}"
cmake --build "$build" --target apsis_native apsis_extension --parallel "${JOBS:-2}"

# Register before the first scan, following Breakwater's Godot smoke script.
mkdir -p "$project/.godot"
printf '%s\n' 'res://bin/apsis.gdextension' > "$project/.godot/extension_list.cfg"

run_godot() {
    local log=$1
    shift
    if ! timeout 60 "$@" > "$log" 2>&1; then
        cat "$log"
        return 1
    fi
    cat "$log"
    if grep -Eq 'SCRIPT ERROR|^ERROR|leaked at exit|Leaked instance' "$log"; then
        return 1
    fi
}

native=$("$build/apsis_native")
printf '%s\n' "$native"
run_godot "$build/headless.log" "$godot_bin" --headless --path "$project"
expected="${native/native digest /godot digest }"
grep -Fxq "$expected" "$build/headless.log"

if [[ ${1:-} == --export ]]; then
    # Godot installs its official templates through Manage Export Templates.
    # Keep the export and its runtime proof outside the project directory.
    export_dir="$build/export"
    mkdir -p "$export_dir"
    run_godot "$build/import.log" "$godot_bin" --headless --path "$project" --import
    run_godot "$build/export.log" "$godot_bin" --headless --path "$project" \
        --export-release Linux "$export_dir/apsis.x86_64"
    run_godot "$build/export-headless.log" "$export_dir/apsis.x86_64" --headless
    grep -Fxq "$expected" "$build/export-headless.log"
    wc -c "$export_dir/apsis.x86_64" "$export_dir/apsis.pck" \
        "$export_dir/libapsis_spike.so"
fi
