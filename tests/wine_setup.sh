#!/bin/sh
# Prueba "--preparar" entero con wine contra un servidor local.
#   WINE="timeout 300 wine" WINEPREFIX=/tmp/x sh tests/wine_setup.sh /tmp/carpeta
# Usa un prefijo de wine propio: borra su registro de instalación al empezar.
set -e
cd "$(dirname "$0")/.."
T=${1:?carpeta de trabajo}
WINE=${WINE:-wine}
mkdir -p "$T/web"
CXX=x86_64-w64-mingw32-g++
sh build16.sh >/dev/null
SRC=$(sed -n '/src\/app_main.cpp/,/build\/vigemclient.o/p' build16.sh | tr -d '\\' | sed 's|build/vigemclient.o.*||')
FLAGS="-std=c++17 -O1 -Wall -Wextra -municode -static -Ithird_party/vigem/shim -Ithird_party/vigem/include -Ibuild"
LIBS="-lsetupapi -lcfgmgr32 -lhid -lgdiplus -lole32 -loleaut32 -luuid -luser32 -lgdi32 -lshell32 -lversion -ldwmapi -ladvapi32 -lsecur32 -lwinhttp -lshlwapi -lcrypt32 -lbcrypt"
$CXX $FLAGS -mwindows -DPSMENU_TEST_SETUP $SRC build/vigemclient.o build/app16.res.o -o "$T/PSMenu-prueba.exe" $LIBS
$CXX -std=c++17 -O1 -Wall -Wextra -static tests/wine_sha.cpp src/setup.cpp src/system.cpp src/ytm_win.cpp src/audio.cpp src/lang.cpp -o "$T/sha.exe" $LIBS
$WINE "$T/sha.exe"
for n in 0 3010 7; do
  printf '#include <cstdio>\nint main() { return %s; }\n' "$n" > "$T/falso$n.cpp"
  $CXX -static "$T/falso$n.cpp" -o "$T/web/falso$n.exe"
done
python3 -m http.server 8931 --bind 127.0.0.1 --directory "$T/web" >"$T/server.log" 2>&1 &
SERVER=$!
trap 'kill $SERVER 2>/dev/null' EXIT
sleep 1
FAILS=0
check() { # nombre, pieza, url, huella, código esperado, programa
  set +e
  PSMENU_TEST_URL="$3" PSMENU_TEST_SHA="$4" $WINE "$6" --preparar "$2"
  code=$?
  set -e
  if [ "$code" = "$5" ]; then echo "bien: $1 ($code)"; else echo "MAL: $1, dio $code y se esperaba $5"; FAILS=$((FAILS+1)); fi
}
hash_of() { sha256sum "$1" | cut -d' ' -f1; }
BASE=http://127.0.0.1:8931
ZERO=0000000000000000000000000000000000000000000000000000000000000000
APP="$T/PSMenu-prueba.exe"
check "huella buena se ejecuta" vigem $BASE/falso0.exe "$(hash_of "$T/web/falso0.exe")" 0 "$APP"
check "huella mala no se ejecuta" vigem $BASE/falso0.exe $ZERO 3 "$APP"
check "no existe en el servidor" vigem $BASE/nada.exe $ZERO 2 "$APP"
check "sin servidor" vigem http://127.0.0.1:8932/x.exe $ZERO 2 "$APP"
check "instalador con 3010" vigem $BASE/falso3010.exe "$(hash_of "$T/web/falso3010.exe")" 10 "$APP"
check "instalador con 7" vigem $BASE/falso7.exe "$(hash_of "$T/web/falso7.exe")" 4 "$APP"
check "hidhide recien puesto" hidhide $BASE/falso0.exe "$(hash_of "$T/web/falso0.exe")" 10 "$APP"
check "musica" musica $BASE/falso0.exe "$(hash_of "$T/web/falso0.exe")" 0 "$APP"
check "nombre desconocido" otra $BASE/falso0.exe $ZERO 4 "$APP"
# El programa normal no lee esas variables (ni las lleva dentro).
if grep -q -a 'P.S.M.E.N.U._.T.E.S.T' build/PSMenu.exe; then echo "MAL: el programa normal lleva las variables"; FAILS=$((FAILS+1)); else echo "bien: el programa normal no las lleva"; fi
if grep -q -a 'P.S.M.E.N.U._.T.E.S.T' "$APP"; then echo "bien: la de pruebas si"; else echo "MAL: la de pruebas no las lleva"; FAILS=$((FAILS+1)); fi
echo "$FAILS fallos"
[ "$FAILS" = 0 ]
