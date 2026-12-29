# Guía para desarrollar

PS Menu está hecho en C++17 con la API de Windows y GDI+. Sale un único `.exe` sin dependencias.

## Compilar

Se compila desde Linux (o WSL) con MinGW-w64:

```sh
sudo apt install g++-mingw-w64-x86-64-posix nsis
./build.sh              # build/PSMenu.exe
./build_installer.sh    # build/PSMenu-Instalar.exe
./test.sh               # pruebas (se ejecutan en Linux)
./test_ytm.sh           # prueba de la música (necesita google-chrome)
```

## Dónde está cada cosa

| Archivo | Para qué |
|---|---|
| `src/app_main.cpp`, `src/app_*.inc` | Ventana encima del juego, menús, dibujo y botones |
| `src/app_tour.inc`, `src/tour_core.h` | Tutorial de la primera vez |
| `src/lang_table.inc` | Todos los textos, con los cuatro idiomas en la misma fila |
| `src/theme.h` | Los 20 colores y cómo sale cada paleta |
| `src/anim.h` | Animaciones que se pueden interrumpir en cualquier momento |
| `src/input.cpp`, `src/dualsense.h` | Lectura directa del DualSense |
| `src/blocker.cpp` | Bloqueo del mando (HidHide y ViGEmBus) |
| `src/winmode*` | Juegos en ventana sin bordes |
| `src/capture*` | Capturas y vídeos con la barra de juego de Windows |
| `src/setup*` | Descarga, comprobación e instalación de las piezas |
| `src/ytm*` | Conexión con YouTube Music y portadas |
| `src/discord*` | Conexión con el Discord del PC |
| `src/sounds*`, `src/custom*` | Sonidos del menú y personalización |
| `installer/` | Instalador (NSIS) |
| `third_party/` | [ViGEmClient](https://github.com/nefarius/ViGEmClient) y [JSON for Modern C++](https://github.com/nlohmann/json) (MIT) |

Los archivos `*_core.h` no usan nada de Windows, para poder probarlos en Linux.

## Añadir un idioma o un color

- **Idioma:** añade una columna en `src/lang_table.inc` y el código del idioma en `src/lang.h`. Si falta un texto, no compila.
- **Color:** añade una fila en `kThemes`, en `src/theme.h`, y su nombre en `src/lang_table.inc`. `test_theme` comprueba que se lea bien.

## Seguridad

- Las direcciones y huellas SHA-256 de las descargas son fijas en `src/setup_core.h`. No se pueden cambiar con ajustes ni argumentos.
- El programa funciona sin permisos de administrador. Solo los pide para instalar los drivers.
- Los permisos de Discord se cifran con DPAPI. No hay ninguna clave secreta en el código.
- La conexión con Pear Desktop va por tuberías privadas, sin abrir puertos.
