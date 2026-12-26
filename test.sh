#!/bin/sh
# Pruebas que se pueden ejecutar en Linux (mando, sonidos, animaciones, música y Discord).
set -e
cd "$(dirname "$0")"
mkdir -p build
g++ -std=c++17 -O2 -Wall -Wextra tests/test_dualsense.cpp -o build/test_dualsense && ./build/test_dualsense
g++ -std=c++17 -O2 -Wall -Wextra tests/test_sounds.cpp src/sounds_synth.cpp -o build/test_sounds && ./build/test_sounds
g++ -std=c++17 -O2 -Wall -Wextra tests/test_custom.cpp src/custom_core.cpp -o build/test_custom && ./build/test_custom
g++ -std=c++17 -O2 -Wall -Wextra tests/test_anim.cpp -o build/test_anim && ./build/test_anim
g++ -std=c++17 -O2 -Wall -Wextra tests/test_cache.cpp -o build/test_cache && ./build/test_cache
g++ -std=c++17 -O2 -Wall -Wextra tests/test_ytm_view.cpp src/ytm_view.cpp -o build/test_ytm_view && ./build/test_ytm_view
g++ -std=c++17 -O2 -Wall -Wextra tests/test_discord.cpp src/discord.cpp -o build/test_discord && ./build/test_discord
