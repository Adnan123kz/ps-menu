# PS Menu

Menú rápido estilo consola para **Windows**: mantén pulsado el botón **PS** del mando **DualSense** y aparece un panel encima del juego (sin salir de él) para cambiar el volumen, poner música, hacer capturas, cambiar de app, apagar el PC y más.

> Proyecto personal en desarrollo. Versión actual: **0.6.0** (fase 6).

## Qué hace

- **Se abre encima del juego** manteniendo PS (el tiempo se puede cambiar). Funciona con juegos en ventana sin bordes o "pantalla completa en ventana" (no en pantalla completa exclusiva).
- **Lista a la izquierda + desplegable a la derecha**: al ponerte encima de una opción, sus opciones salen solas a la derecha. ✕ o ▶ para entrar, ○ o ◀ para volver.
- **Sonido/Dispositivos**: volumen general, volumen de cada app por separado, elegir salida de audio, micrófono (volumen y cuál usar) y el mando.
- **Música**: reproducir/pausar, siguiente y anterior (YouTube Music, Spotify o lo que esté sonando).
- **Capturas**: captura de pantalla, guardar los últimos segundos y grabar (con la app de NVIDIA o con la Xbox Game Bar de Windows).
- **Aplicaciones**: volver al juego, cambiar a otra app abierta, cerrar o forzar el cierre.
- **Alimentación**: suspender, reiniciar y apagar (con doble confirmación).
- **Bloqueo del mando**: mientras el menú está abierto, el juego no recibe lo que pulsas (el juego ve un mando copia de Xbox o PS4; la vibración sigue funcionando).
- **Animaciones**: el panel entra deslizándose, las opciones aparecen una detrás de otra, el marco de selección se desliza y "respira".
- **Sonidos propios del menú** (generados por código) con volumen ajustable.
- **Personalizable**: pon tus propios sonidos e iconos en una carpeta (ver abajo).
- Batería del mando, hora y usuario de Windows en la barra de abajo. Puede arrancar con Windows.

## Requisitos

- Windows 10 u 11 de 64 bits.
- Mando DualSense conectado por **Bluetooth** (por cable todavía no está probado).
- Opcional, solo para **bloquear el mando al juego**: los drivers gratuitos [HidHide](https://github.com/nefarius/HidHide/releases) y [ViGEmBus](https://github.com/nefarius/ViGEmBus/releases). Si no están, el resto del menú funciona igual.
- Opcional, para **guardar los últimos segundos**: la repetición instantánea de NVIDIA activada (o la grabación en segundo plano de la Xbox Game Bar).

## Cómo usarlo

1. Descarga `PSMenu.exe` de la sección [Releases](../../releases) y ábrelo (no hace falta instalar nada).
2. Aparece un icono junto al reloj de Windows. Desde ahí también se puede abrir el menú sin mando o salir del programa.
3. Mantén **PS** para abrir el menú. Pulsa PS otra vez (o ○ en la lista) para cerrarlo.

| Botón | Qué hace |
|---|---|
| Mantener PS | Abrir el menú |
| Cruceta ▲▼ | Moverte |
| ✕ o ▶ | Entrar en el desplegable / elegir |
| ○ o ◀ | Volver / cerrar |
| ◀ ▶ | Ajustar volúmenes y opciones |
| □ | Acción secundaria (por ejemplo, cerrar una app) |

Los ajustes se guardan en `%LOCALAPPDATA%\PSMenu\ajustes.ini`. Si algo falla, el programa escribe un registro (`PSMenu-registro.txt`) al lado del `.exe`.

## Sonidos e iconos propios

En **Ajustes → Sonidos e iconos propios** se abre la carpeta `%LOCALAPPDATA%\PSMenu\Personalizar` (dentro hay un `LEEME.txt` con todos los nombres).

- **Sonidos** (carpeta `Sonidos`): pon archivos llamados `abrir`, `cerrar`, `mover`, `elegir`, `atras`, `interruptor`, `tope` o `desplegar`. Formatos: `.wav`, `.mp3`, `.m4a`, `.wma`, `.flac` (como máximo se usan 10 segundos). Ejemplo: `abrir.mp3`.
- **Iconos** (carpeta `Iconos`): imágenes `.png` cuadradas, mejor con fondo transparente. Ejemplo: `musica.png`, `sonido.png`, `ajustes.png`.

Los cambios se cargan la próxima vez que abres el menú. Si borras un archivo, vuelve el de PS Menu.

## Compilar

Se compila desde **Linux** con MinGW-w64 (sale un único `.exe` sin dependencias):

```sh
sudo apt install g++-mingw-w64-x86-64-posix
./build.sh        # crea build/PSMenu.exe
./test.sh         # pruebas que se ejecutan en Linux
```

## Cómo está hecho

| Archivo | Para qué |
|---|---|
| `src/app_main.cpp` | Ventana encima del juego, dibujo del panel (GDI+), animaciones, menús y botones |
| `src/input.cpp`, `src/dualsense.h` | Lectura directa del DualSense (HID): botones, batería, vibración |
| `src/blocker.cpp` | Bloqueo del mando: lo esconde a los juegos (HidHide) y crea un mando copia (ViGEmBus) |
| `src/audio.cpp` | Volumen general, de cada app, salidas y micrófonos (Core Audio de Windows) |
| `src/system.cpp` | Teclas multimedia, capturas, cambiar/cerrar apps, apagar, arranque con Windows |
| `src/sounds*.cpp` | Sonidos del menú (generados por código) y reproducción con XAudio2 |
| `src/custom*.cpp` | Carpeta de personalización y lectura de audio (Media Foundation / WAV) |
| `third_party/vigem` | [ViGEmClient](https://github.com/nefarius/ViGEmClient) (licencia MIT) |

## Próximas fases

- **Discord**: silenciar/ensordecer, llamar a amigos y entrar en canales de voz.
- **YouTube Music**: portada, Top y tus playlists dentro del menú.
- Soporte por cable y diseño alternativo estilo PS5.

## Aviso

"PlayStation", "PS4", "PS5" y "DualSense" son marcas de Sony Interactive Entertainment. Este proyecto no está afiliado ni respaldado por Sony. Los iconos y sonidos incluidos no son los de la consola: los iconos son los de Windows y los sonidos están generados por el propio programa.

Hecho con la ayuda de Claude (Anthropic).

## Licencia

[MIT](LICENSE). La librería ViGEmClient incluida tiene su propia licencia MIT (`third_party/vigem/LICENSE`).
