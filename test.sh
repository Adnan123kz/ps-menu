#!/bin/sh
# Pruebas que se pueden ejecutar en Linux.
set -e
cd "$(dirname "$0")"
mkdir -p build
run() {
    name=$1; shift
    g++ -std=c++17 -O1 -Wall -Wextra "tests/test_$name.cpp" "$@" -o "build/test_$name" -lpthread
    printf '%-10s ' "$name"
    "./build/test_$name" | tail -1
}
run dualsense
run sounds src/sounds_synth.cpp
run custom src/custom_core.cpp
run anim
run cache
run theme
run tour
run lang src/lang.cpp
run setup
run winmode
run capture src/lang.cpp
run ytm_view src/ytm_view.cpp src/lang.cpp
run ytm_retry src/ytm.cpp src/lang.cpp
run discord src/discord.cpp src/lang.cpp
