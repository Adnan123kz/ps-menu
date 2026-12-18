#!/bin/sh
# Pruebas que se pueden ejecutar en Linux (lectura del mando, sonidos, audio propio).
set -e
cd "$(dirname "$0")"
mkdir -p build
g++ -std=c++17 -O2 -Wall -Wextra tests/test_dualsense.cpp -o build/test_dualsense && ./build/test_dualsense
g++ -std=c++17 -O2 -Wall -Wextra tests/test_sounds.cpp src/sounds_synth.cpp -o build/test_sounds && ./build/test_sounds
g++ -std=c++17 -O2 -Wall -Wextra tests/test_custom.cpp src/custom_core.cpp -o build/test_custom && ./build/test_custom
