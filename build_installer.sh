#!/bin/sh
# Compila PS Menu y su instalador (necesita nsis):  build/PSMenu-Instalar.exe
# Con tus propios sonidos, solo para ti:  SONIDOS=/ruta/a/tus/wav ./build_installer.sh
set -e
cd "$(dirname "$0")"
./build.sh
cd installer
makensis -WX -V2 PSMenu.nsi
[ -z "$SONIDOS" ] || makensis -WX -V2 -DSONIDOS="$SONIDOS" -DSALIDA=../build/PSMenu-Instalar-MisSonidos.exe PSMenu.nsi
ls -la ../build/PSMenu-Instalar*.exe
