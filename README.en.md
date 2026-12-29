<p align="center"><img src="docs/img/icono.png" width="96" alt=""></p>
<h1 align="center">PS Menu</h1>
<p align="center">A quick menu for your PC that opens with the <b>PS</b> button on your controller, right over the game.</p>
<p align="center"><a href="README.md">Español</a> · <b>English</b> · <a href="README.de.md">Deutsch</a> · <a href="README.ca.md">Català</a></p>

<p align="center"><a href="https://github.com/Adnan123kz/ps-menu/raw/main/descargar/PSMenu-Instalar.exe"><img src="docs/img/descargar-en.png" width="300" alt="Download PS Menu for Windows"></a></p>

![The menu in four colors](docs/img/menu-en.png)

Music, Discord, captures, volume and power without putting the controller down or leaving your game. Free and open source.

## Install

**You need** 64-bit Windows 10 or 11, an internet connection and a DualSense controller connected over Bluetooth.

1. [Download **PSMenu-Instalar.exe**](https://github.com/Adnan123kz/ps-menu/raw/main/descargar/PSMenu-Instalar.exe) and open it.
2. If Windows says “Windows protected your PC”, click **More info**, then **Run anyway**. You see this because the program has no paid signature.
3. Click **Install** and wait. Music takes a bit longer because it is downloaded separately.
4. **Restart your PC** when asked. Controller blocking does not work until you restart.
5. Hold **PS**. The first time, you get a one-minute tutorial.

![Three steps of the tutorial](docs/img/tutorial-en.png)

The installer and the menu use your Windows language: English, German, Spanish or Catalan.

## Buttons

| Button | What it does |
|---|---|
| Hold **PS** | Open the menu |
| **PS** or **○** | Close it or go back |
| **D-pad** | Move and change values |
| **✕** | Select |
| **□** | Pause music, close an app or save a favorite |
| **L1 / R1** | Switch tabs in Music |

To quit completely, right-click the icon next to the clock → **Quit PS Menu**.

## What gets installed

You can untick anything you do not want. The drivers and the music installer are downloaded from their official pages and checked against the originals before they are opened. Pear Desktop then downloads the rest by itself.

| Piece | What it is for | Made by |
|---|---|---|
| **PS Menu** | The menu | This project |
| **[HidHide](https://github.com/nefarius/HidHide)** | Hides your controller from the game while you use the menu | Nefarius |
| **[ViGEmBus](https://github.com/nefarius/ViGEmBus)** | Gives the game a copy of the controller that PS Menu can pause | Nefarius |
| **[Pear Desktop](https://github.com/pear-devs/pear-desktop)** | YouTube Music, hidden behind the menu | pear-devs |

If you leave the boxes ticked, it also changes these settings: PS Menu opens with Windows, full-screen games switch to a borderless window, and Windows keeps the last 30 seconds.

**Uninstall:** Windows Settings → Apps → PS Menu. HidHide, ViGEmBus and Pear Desktop stay in case another program uses them; you can remove them from the same list. Windows background recording also stays on: turn it off in Gaming → Captures.

## Music

Go to **Music** and press ✕. The first time, a window opens so you can sign in to YouTube Music. After that it hides itself and you control everything from the menu: home, charts, playlists and queue.

## Discord

Discord only lets a program control your voice if you own the Discord app it uses. That is why **everyone creates their own**. It is free, you do it once, and it takes about five minutes.

1. Go to [discord.com/developers/applications](https://discord.com/developers/applications) and sign in with your Discord account.
2. Click **New Application**, give it a name (for example, “My menu”), accept the terms and click **Create**.
3. Open **OAuth2** in the list on the left:
   - Turn on **Public Client**.
   - Under **Redirects**, click **Add Redirect**, type exactly `http://127.0.0.1` and click **Save Changes**.
4. Open **General Information** and click **Copy** under **Application ID**.
5. Hold **PS**, go to **Party** and choose **Paste the app ID**.
6. With Discord open, choose **Connect Discord** and accept the request that appears in Discord.

You can now mute yourself, change each person’s volume and join voice channels.

**Can’t see your friends?** Discord needs a separate permission for that. On your app’s page, open **Discord Social SDK → Getting Started**, fill in the form, then choose **Party → Friends → See my friends**. Discord decides whether to grant it.

**Does a friend want it?** They follow these same steps with their own account. Do not share your Application ID: it will not work for them.

PS Menu never sees your password. The permission you give is stored encrypted on your PC, and you can remove it with **Party → Options → Disconnect Discord**.

## Save the last 30 seconds

The Windows game bar does the recording. PS Menu just presses the shortcut for you.

1. If you left the box ticked during setup, it is already on. If not: Windows Settings → **Gaming** → **Captures** → **Record what happened**.
2. Play. When something good happens, hold **PS** → **Captures** → **Save last 30 s**.
3. The video is in `Videos\Captures`. You can also open it from **Captures → Open folder**.

It only works inside a game or an app, not on the desktop. Windows records in the background while you play; if your game feels slower, turn it off in that same setting.

## Borderless window

Some games use a full-screen mode that covers every other window, including this menu. The fix is a **borderless window**: it looks just as big, but lets the menu show on top.

- **Automatic:** if a game is in that full-screen mode, PS Menu tries to switch it for you.
- **By hand:** with the game open, hold **PS**, go to the game tile and tick **Borderless**. It is remembered for that game.
- **If it does not change:** choose “Borderless window” in the game’s own video settings.

PS Menu only changes the window from the outside. It does not modify the game or read its memory. Even so, I cannot know how every anti-cheat reacts: for competitive online games, use the game’s own settings instead and set **Customize → Games in a window** to **Only the ones I pick**. PS Menu will then leave every game alone.

## Customize

20 colors, 4 languages, menu size, and your own sounds and icons: **Customize → Icons and sounds** opens the folder, with a `LEEME.txt` that explains the names.

![The 20 colors](docs/img/colores.png)

## If something goes wrong

| Problem | Try this |
|---|---|
| I hold PS and nothing happens | Check that the controller is connected over Bluetooth and that the PS Menu icon is next to the clock. Close DS4Windows, DSX or Steam if they are using the controller. |
| The menu does not show over the game | Tick [Borderless](#borderless-window). |
| The game moves while I use the menu | Restart your PC. Then: Sound/Devices → Controller → **Block controller in games**. |
| The game does not see the controller | Close the game and Steam, and open them again with PS Menu already running. Or switch **Controller games see** between Xbox and PS4. |
| HidHide or ViGEmBus is missing | Sound/Devices → Controller → **Install what is missing**. |
| It does not save the last 30 seconds | Turn on “Record what happened” in Windows. |
| Something else | Customize → **Error log**, then [open an issue](https://github.com/Adnan123kz/ps-menu/issues) with that file. The log is in Spanish. |

Using the controller with a cable has not been tested yet.

## Is it safe?

- All the code is here. You can read it or [build it yourself](docs/DESARROLLO.md) (guide in Spanish).
- It collects no data, has no ads and no server of its own. It only connects to YouTube Music, Discord and the downloads in the table above.
- The error log does not store your name, your messages or your friends.
- To check that your download is the original, open PowerShell in the folder and compare the result with [SHA256.txt](descargar/SHA256.txt):

  ```powershell
  Get-FileHash .\PSMenu-Instalar.exe
  ```

## About the project

This is a personal project, made in my free time with help from Claude (Anthropic). It is shared as is, with no warranty.

Code under the [MIT license](LICENSE). Pieces made by others have [their own licenses](installer/licencias.txt).

“PlayStation”, “PS4” and “DualSense” are trademarks of Sony Interactive Entertainment. This project is not affiliated with or endorsed by Sony, YouTube or Discord, and it includes no sounds, icons or code from the console.
