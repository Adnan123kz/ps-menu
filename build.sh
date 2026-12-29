#!/bin/sh
# Compila PS Menu para Windows (64 bits) desde Linux con MinGW-w64.
#   Ubuntu/Debian:  sudo apt install g++-mingw-w64-x86-64-posix
# Resultado: build/PSMenu.exe (un solo archivo, sin instalar nada).
# Opcional: ./build.sh -DPSMENU_VISTAS=1  -> guarda imágenes del panel para revisar el diseño.
set -e
cd "$(dirname "$0")"
mkdir -p build
# El puente de JavaScript con YouTube Music va dentro del programa como texto.
{ printf 'R"PSM('; cat src/ytm_bridge.js; printf ')PSM"\n'; } > build/ytm_bridge_js.h
x86_64-w64-mingw32-windres res/psmenu.rc -O coff -o build/psmenu.res.o
# Librería externa (ViGEmClient, licencia MIT): se compila aparte y sin avisos.
x86_64-w64-mingw32-g++ -std=c++17 -O2 -w -municode \
    -Ithird_party/vigem/shim -Ithird_party/vigem/include -Ithird_party/vigem/src \
    -c third_party/vigem/src/ViGEmClient.cpp -o build/vigemclient.o
x86_64-w64-mingw32-g++ -std=c++17 -O2 -Wall -Wextra -municode -mwindows -static -s "$@" \
    -Ithird_party/vigem/shim -Ithird_party/vigem/include -Ibuild \
    src/app_main.cpp src/input.cpp src/audio.cpp src/system.cpp src/blocker.cpp \
    src/capture.cpp src/winmode.cpp src/setup.cpp src/lang.cpp src/sounds.cpp src/sounds_synth.cpp src/custom_core.cpp src/custom_win.cpp \
    src/ytm.cpp src/ytm_win.cpp src/ytm_view.cpp src/discord.cpp src/discord_win.cpp \
    build/vigemclient.o build/psmenu.res.o \
    -o build/PSMenu.exe \
    -lsetupapi -lcfgmgr32 -lhid -lgdiplus -lole32 -loleaut32 -luuid -luser32 -lgdi32 -lshell32 \
    -lversion -ldwmapi -ladvapi32 -lsecur32 -lwinhttp -lshlwapi -lcrypt32 -lbcrypt
ls -la build/PSMenu.exe
