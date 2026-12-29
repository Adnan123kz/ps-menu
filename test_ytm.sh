#!/bin/sh
# Prueba de la conexión con YouTube Music contra una imitación local (necesita google-chrome).
set -e
cd "$(dirname "$0")"
tmp=$(mktemp -d)
openssl req -x509 -newkey rsa:2048 -nodes -days 2 -subj /CN=music.youtube.com -keyout "$tmp/key.pem" -out "$tmp/cert.pem" 2>/dev/null
g++ -std=c++17 -Wall -Wextra -O1 tests/test_ytm.cpp src/ytm.cpp src/lang.cpp -o "$tmp/test_ytm"
python3 tests/mock/serve.py 8443 "$tmp/cert.pem" "$tmp/key.pem" & server=$!
trap 'kill $server 2>/dev/null; rm -rf "$tmp" /tmp/ytm-test-profile' EXIT
sleep 1
timeout 150 "$tmp/test_ytm" src/ytm_bridge.js https://music.youtube.com:8443/ 2>"$tmp/chrome.log"
