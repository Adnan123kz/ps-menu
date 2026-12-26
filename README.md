# PS Menu

Menú rápido estilo consola para **Windows**: mantén pulsado el botón **PS** del mando **DualSense** y aparece un panel encima del juego, sin salir de él.

> **Proyecto personal en desarrollo.** Lo hago para mí y lo comparto tal cual. Todavía queda mucho por pulir y puede fallar. Versión actual: **0.9.0**.

## Qué hace

- **Se abre encima del juego** manteniendo PS. Funciona con juegos en ventana sin bordes (en pantalla completa exclusiva puede no verse).
- **Dos columnas**: al ponerte encima de una opción, sus opciones salen solas a la derecha.
- **Sonido/Dispositivos**: salidas de audio, volumen general y de cada app, micrófono y mando.
- **Música**: un mini YouTube Music dentro del menú, con tu inicio, el Top, tus playlists y la cola. Usa [Pear Desktop](https://github.com/pear-devs/pear-desktop) escondido, así que hay que tenerlo instalado.
- **Party (Discord)**: micrófono, sonido, canales de voz y amigos. Ver los límites más abajo.
- **Capturas**: captura de pantalla, guardar los últimos segundos y grabar (con NVIDIA o la Xbox Game Bar).
- **Apps**: volver al juego, cambiar a otra app, cerrar o forzar el cierre.
- **Energía**: suspender, reiniciar y apagar.
- **Bloqueo del mando**: mientras el menú está abierto, el juego no recibe lo que pulsas.
- **Personalizable**: pon tus propios sonidos e iconos.

## Requisitos

- Windows 10 u 11 de 64 bits.
- Mando DualSense por **Bluetooth** (por cable todavía no está probado).
- Opcional, para bloquear el mando al juego: [HidHide](https://github.com/nefarius/HidHide/releases) y [ViGEmBus](https://github.com/nefarius/ViGEmBus/releases).
- Opcional, para la música: [Pear Desktop](https://github.com/pear-devs/pear-desktop/releases).
- Opcional, para guardar los últimos segundos: la repetición instantánea de NVIDIA o la Xbox Game Bar.

## Cómo usarlo

Compila `PSMenu.exe` (más abajo), ábrelo y mantén **PS**. Para salir: clic derecho en el icono junto al reloj.

| Botón | Qué hace |
|---|---|
| Mantener PS | Abrir el menú |
| Cruceta | Moverte y ajustar volúmenes |
| ✕ | Elegir |
| ○ | Volver / cerrar |
| □ | Pausar la música, cerrar una app o guardar un favorito |
| L1 / R1 | Cambiar de pestaña en la música |

Los ajustes y el registro se guardan en `%LOCALAPPDATA%\PSMenu`.

## Límites de Discord

Discord solo deja controlar la voz a apps aprobadas y a sus testers. Para usarlo con tu cuenta, crea tu propia app en [discord.com/developers](https://discord.com/developers/applications), activa **Public Client**, añade el redirect `http://127.0.0.1` y pega su Application ID en **Party → Cambiar el ID**. La lista de amigos necesita además un permiso aparte de Discord.

PS Menu no guarda tu contraseña ni usa ninguna clave secreta. El permiso de Discord se guarda cifrado en tu PC, y tu sesión de Google se queda dentro de Pear Desktop.

## Sonidos e iconos propios

En **Personalizar → Iconos y sonidos** se abre la carpeta, con un `LEEME.txt` que explica todos los nombres. También se leen los sonidos de una carpeta `PSMenu-Sonidos` al lado del `.exe`.

## Compilar

Se compila desde **Linux** con MinGW-w64 (sale un único `.exe` sin dependencias):

```sh
sudo apt install g++-mingw-w64-x86-64-posix
./build.sh        # crea build/PSMenu.exe
./test.sh         # pruebas que se ejecutan en Linux
./test_ytm.sh     # prueba de la música (necesita google-chrome)
```

## Cómo está hecho

| Archivo | Para qué |
|---|---|
| `src/app_main.cpp`, `src/app_*.inc` | Ventana encima del juego, menús, dibujo y botones |
| `src/anim.h` | Animaciones que se pueden interrumpir en cualquier momento |
| `src/input.cpp`, `src/dualsense.h` | Lectura directa del DualSense |
| `src/blocker.cpp` | Bloqueo del mando (HidHide y ViGEmBus) |
| `src/audio.cpp`, `src/system.cpp` | Volumen, dispositivos, capturas, apps y energía |
| `src/ytm*` | Conexión privada con YouTube Music y portadas |
| `src/discord*` | Conexión con el Discord del PC |
| `src/sounds*.cpp`, `src/custom*.cpp` | Sonidos del menú y personalización |
| `third_party/` | [ViGEmClient](https://github.com/nefarius/ViGEmClient) y [JSON for Modern C++](https://github.com/nlohmann/json) (MIT) |

## Qué falta

- Probar y pulir la lista de amigos y las llamadas de Discord.
- Mando por cable.
- Diseño alternativo estilo PS5.

## Aviso

"PlayStation", "PS4", "PS5" y "DualSense" son marcas de Sony Interactive Entertainment. Este proyecto no está afiliado ni respaldado por Sony, YouTube ni Discord. Los iconos y sonidos incluidos no son los de la consola: los dibuja y genera el propio programa.

Hecho con la ayuda de Claude (Anthropic).

## Licencia

[MIT](LICENSE). Las librerías de `third_party` tienen sus propias licencias MIT.
