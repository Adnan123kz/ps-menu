<p align="center"><img src="docs/img/icono.png" width="96" alt=""></p>
<h1 align="center">PS Menu</h1>
<p align="center">Un menú rápido para tu PC que se abre con el botón <b>PS</b> del mando, encima del juego.</p>
<p align="center"><b>Español</b> · <a href="README.en.md">English</a> · <a href="README.de.md">Deutsch</a> · <a href="README.ca.md">Català</a></p>

<p align="center"><a href="https://github.com/Adnan123kz/ps-menu/raw/main/descargar/PSMenu-Instalar.exe"><img src="docs/img/descargar-es.png" width="300" alt="Descargar PS Menu para Windows"></a></p>

![El menú en cuatro colores](docs/img/menu-es.png)

Música, Discord, capturas, volumen y apagar el PC sin soltar el mando ni salir del juego. Gratis y de código abierto.

## Instalar

**Necesitas** Windows 10 u 11 de 64 bits, internet y un mando DualSense conectado por Bluetooth.

1. [Descarga **PSMenu-Instalar.exe**](https://github.com/Adnan123kz/ps-menu/raw/main/descargar/PSMenu-Instalar.exe) y ábrelo.
2. Si Windows dice «Windows protegió su PC», pulsa **Más información** y luego **Ejecutar de todas formas**. Sale porque el programa no lleva una firma de pago.
3. Pulsa **Instalar** y espera. La música tarda un poco más, porque se descarga aparte.
4. **Reinicia el PC** cuando te lo pida. Sin reiniciar, el bloqueo del mando no funciona.
5. Mantén pulsado **PS**. La primera vez sale un tutorial de un minuto.

![Tres pasos del tutorial](docs/img/tutorial-es.png)

## Botones

| Botón | Qué hace |
|---|---|
| Mantener **PS** | Abrir el menú |
| **PS** o **○** | Cerrarlo o volver atrás |
| **Cruceta** | Moverte y cambiar valores |
| **✕** | Elegir |
| **□** | Pausar la música, cerrar una app o guardar un favorito |
| **L1 / R1** | Cambiar de pestaña en la música |

Para salir del todo: clic derecho en el icono junto al reloj → **Salir de PS Menu**.

## Qué se instala

El instalador te deja quitar lo que no quieras. Los drivers y el instalador de la música se descargan de su página oficial, y antes de abrirlos se comprueba que sean los originales. Pear Desktop descarga después el resto por su cuenta.

| Pieza | Para qué sirve | De quién es |
|---|---|---|
| **PS Menu** | El menú | Este proyecto |
| **[HidHide](https://github.com/nefarius/HidHide)** | Esconde tu mando al juego mientras usas el menú | Nefarius |
| **[ViGEmBus](https://github.com/nefarius/ViGEmBus)** | Le da al juego una copia del mando que PS Menu puede pausar | Nefarius |
| **[Pear Desktop](https://github.com/pear-devs/pear-desktop)** | YouTube Music, escondido detrás del menú | pear-devs |

Si dejas las casillas marcadas, también cambia estos ajustes: PS Menu se abre con Windows, los juegos en pantalla completa pasan a ventana sin bordes y Windows guarda los últimos 30 segundos.

**Desinstalar:** Configuración de Windows → Aplicaciones → PS Menu. HidHide, ViGEmBus y Pear Desktop se quedan por si los usa otro programa; se quitan desde la misma lista. La grabación en segundo plano de Windows también sigue activada: se apaga en Juegos → Capturas.

## Música

Ve a **Música** y pulsa ✕. La primera vez se abre una ventana para iniciar sesión en YouTube Music. Después se esconde sola y ya manejas todo desde el menú: inicio, éxitos, playlists y cola.

## Discord

Discord solo deja que un programa controle tu voz si la app de Discord es tuya. Por eso **cada persona crea la suya**. Es gratis, se hace una sola vez y se tarda unos cinco minutos.

1. Entra en [discord.com/developers/applications](https://discord.com/developers/applications) con tu cuenta de Discord.
2. Pulsa **New Application**, ponle un nombre (por ejemplo, «Mi menú»), acepta las condiciones y pulsa **Create**.
3. Abre **OAuth2** en la lista de la izquierda:
   - Activa **Public Client**.
   - En **Redirects**, pulsa **Add Redirect**, escribe exactamente `http://127.0.0.1` y pulsa **Save Changes**.
4. Abre **General Information** y pulsa **Copy** debajo de **Application ID**.
5. Mantén **PS**, ve a **Party** y elige **Pegar el ID**.
6. Con Discord abierto, elige **Conectar Discord** y acepta el aviso que sale en Discord.

Ya puedes silenciarte, cambiar el volumen de cada persona y entrar en canales de voz.

**¿No ves a tus amigos?** Discord pide un permiso aparte. En la página de tu app, abre **Discord Social SDK → Getting Started**, rellena el formulario y luego elige **Party → Amigos → Ver mis amigos**. Discord decide si lo concede.

**¿Un amigo quiere usarlo?** Que siga estos mismos pasos con su cuenta. No compartas tu Application ID: con el tuyo no le funcionará.

PS Menu no ve tu contraseña. El permiso que le das se guarda cifrado en tu PC y lo quitas con **Party → Opciones → Desconectar Discord**.

## Guardar los últimos 30 segundos

Lo hace la barra de juego de Windows. PS Menu solo pulsa el atajo por ti.

1. Si dejaste marcada la casilla al instalar, ya está activado. Si no: Configuración de Windows → **Juegos** → **Capturas** → **Grabar lo que ha ocurrido**.
2. Juega. Cuando pase algo bueno, mantén **PS** → **Capturas** → **Guardar últimos 30 s**.
3. El vídeo está en `Vídeos\Capturas`. También lo abres desde **Capturas → Abrir la carpeta**.

Solo funciona dentro de un juego o una app, no en el escritorio. Windows graba en segundo plano mientras juegas; si notas que va más lento, desactívalo en ese mismo ajuste.

## Ventana sin bordes

Algunos juegos usan una pantalla completa que tapa cualquier otra ventana, también este menú. La solución es la **ventana sin bordes**: se ve igual de grande, pero deja que el menú salga encima.

- **Automático:** si un juego está en esa pantalla completa, PS Menu intenta cambiarlo solo.
- **A mano:** con el juego abierto, mantén **PS**, ve a la casilla del juego y marca **Sin bordes**. Se recuerda para ese juego.
- **Si no cambia:** elige «Ventana sin bordes» en los ajustes de vídeo del propio juego.

PS Menu solo cambia la ventana desde fuera. No modifica el juego ni lee su memoria. Aun así, no puedo saber cómo reacciona cada antitrampas: en juegos online competitivos, hazlo mejor desde los ajustes del juego y pon **Personalizar → Juegos en ventana** en **Solo los que elija**. Así PS Menu no cambia ninguno por su cuenta.

## Personalizar

20 colores, 4 idiomas, tamaño del menú, y tus propios sonidos e iconos: **Personalizar → Iconos y sonidos** abre la carpeta, con un `LEEME.txt` que explica los nombres.

![Los 20 colores](docs/img/colores.png)

## Si algo no va

| Problema | Prueba esto |
|---|---|
| Mantengo PS y no pasa nada | Mira si el mando está conectado por Bluetooth y si el icono de PS Menu está junto al reloj. Cierra DS4Windows, DSX o Steam si usan el mando. |
| El menú no se ve encima del juego | Marca [Sin bordes](#ventana-sin-bordes). |
| El juego se mueve mientras uso el menú | Reinicia el PC. Luego: Sonido/Dispositivos → Mando → **Bloquear el mando al juego**. |
| El juego no reconoce el mando | Cierra el juego y Steam, y ábrelos con PS Menu ya abierto. O cambia **Mando que ven los juegos** entre Xbox y PS4. |
| Falta HidHide o ViGEmBus | Sonido/Dispositivos → Mando → **Instalar lo que falta**. |
| No guarda los últimos 30 segundos | Activa «Grabar lo que ha ocurrido» en Windows. |
| Otra cosa | Personalizar → **Registro para fallos** y [abre un aviso](https://github.com/Adnan123kz/ps-menu/issues) con ese archivo. |

El mando por cable todavía no está probado.

## ¿Es seguro?

- Todo el código está aquí. Puedes leerlo o [compilarlo tú](docs/DESARROLLO.md).
- No recoge datos, no lleva publicidad y no tiene servidor propio. Solo se conecta a YouTube Music, a Discord y a las descargas de la tabla de arriba.
- El registro para fallos no guarda tu nombre, tus mensajes ni tus amigos.
- Para comprobar que tu descarga es la original, abre PowerShell en la carpeta y compara el resultado con [SHA256.txt](descargar/SHA256.txt):

  ```powershell
  Get-FileHash .\PSMenu-Instalar.exe
  ```

## Sobre el proyecto

Es un proyecto personal, hecho en mi tiempo libre con la ayuda de Claude (Anthropic). Se comparte tal cual, sin garantía. Si quieres mejorarlo, mira la [guía para desarrollar](docs/DESARROLLO.md).

Código bajo licencia [MIT](LICENSE). Las piezas de otros tienen su [propia licencia](installer/licencias.txt).

«PlayStation», «PS4» y «DualSense» son marcas de Sony Interactive Entertainment. Este proyecto no está afiliado ni respaldado por Sony, YouTube ni Discord, y no incluye sonidos, iconos ni código de la consola.
