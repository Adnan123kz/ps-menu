<p align="center"><img src="docs/img/icono.png" width="96" alt=""></p>
<h1 align="center">PS Menu</h1>
<p align="center">Ein Schnellmenü für deinen PC, das sich mit der <b>PS</b>-Taste des Controllers direkt über dem Spiel öffnet.</p>
<p align="center"><a href="README.md">Español</a> · <a href="README.en.md">English</a> · <b>Deutsch</b> · <a href="README.ca.md">Català</a></p>

<p align="center"><a href="https://github.com/Adnan123kz/ps-menu/raw/main/descargar/PSMenu-Instalar.exe"><img src="docs/img/descargar-de.png" width="300" alt="PS Menu für Windows herunterladen"></a></p>

![Das Menü in vier Farben](docs/img/menu-de.png)

Musik, Discord, Aufnahmen, Lautstärke und PC ausschalten, ohne den Controller wegzulegen oder das Spiel zu verlassen. Kostenlos und Open Source.

## Installieren

**Du brauchst** Windows 10 oder 11 (64 Bit), Internet und einen DualSense-Controller, der per Bluetooth verbunden ist.

1. [Lade **PSMenu-Instalar.exe** herunter](https://github.com/Adnan123kz/ps-menu/raw/main/descargar/PSMenu-Instalar.exe) und öffne die Datei.
2. Meldet Windows „Der Computer wurde durch Windows geschützt“, klicke auf **Weitere Informationen** und dann auf **Trotzdem ausführen**. Die Meldung erscheint, weil das Programm keine kostenpflichtige Signatur hat.
3. Klicke auf **Installieren** und warte. Die Musik dauert etwas länger, weil sie extra heruntergeladen wird.
4. **Starte den PC neu**, wenn du dazu aufgefordert wirst. Ohne Neustart funktioniert die Controller-Sperre nicht.
5. Halte **PS** gedrückt. Beim ersten Mal siehst du ein Tutorial von einer Minute.

![Drei Schritte des Tutorials](docs/img/tutorial-de.png)

Installer und Menü nutzen deine Windows-Sprache: Deutsch, Englisch, Spanisch oder Katalanisch.

## Tasten

| Taste | Was sie macht |
|---|---|
| **PS** halten | Menü öffnen |
| **PS** oder **○** | Schließen oder zurück |
| **Steuerkreuz** | Bewegen und Werte ändern |
| **✕** | Wählen |
| **□** | Musik pausieren, App schließen oder Favorit speichern |
| **L1 / R1** | Tab in der Musik wechseln |

Ganz beenden: Rechtsklick auf das Symbol neben der Uhr → **PS Menu beenden**.

## Was installiert wird

Du kannst alles abwählen, was du nicht willst. Die Treiber und der Musik-Installer werden von ihren offiziellen Seiten geladen. Vor dem Öffnen wird geprüft, ob es die Originale sind. Pear Desktop lädt danach den Rest selbst.

| Teil | Wofür | Von wem |
|---|---|---|
| **PS Menu** | Das Menü | Dieses Projekt |
| **[HidHide](https://github.com/nefarius/HidHide)** | Versteckt deinen Controller vor dem Spiel, während du das Menü nutzt | Nefarius |
| **[ViGEmBus](https://github.com/nefarius/ViGEmBus)** | Gibt dem Spiel eine Kopie des Controllers, die PS Menu anhalten kann | Nefarius |
| **[Pear Desktop](https://github.com/pear-devs/pear-desktop)** | YouTube Music, versteckt hinter dem Menü | pear-devs |

Lässt du die Häkchen gesetzt, ändern sich auch diese Einstellungen: PS Menu startet mit Windows, Spiele im Vollbild wechseln in ein randloses Fenster und Windows behält die letzten 30 Sekunden.

**Deinstallieren:** Windows-Einstellungen → Apps → PS Menu. HidHide, ViGEmBus und Pear Desktop bleiben, falls ein anderes Programm sie braucht. Du kannst sie in derselben Liste entfernen. Auch die Hintergrundaufnahme von Windows bleibt an: Du schaltest sie unter Spielen → Aufzeichnungen aus.

## Musik

Geh auf **Musik** und drück ✕. Beim ersten Mal öffnet sich ein Fenster, in dem du dich bei YouTube Music anmeldest. Danach versteckt es sich von selbst und du steuerst alles im Menü: Start, Charts, Playlists und Liste.

## Discord

Discord lässt ein Programm deine Sprache nur steuern, wenn die Discord-App dir gehört. Deshalb **erstellt jede Person ihre eigene**. Das ist kostenlos, einmalig und dauert etwa fünf Minuten.

1. Geh auf [discord.com/developers/applications](https://discord.com/developers/applications) und melde dich mit deinem Discord-Konto an.
2. Klicke auf **New Application**, gib einen Namen ein (zum Beispiel „Mein Menü“), akzeptiere die Bedingungen und klicke auf **Create**.
3. Öffne links **OAuth2**:
   - Aktiviere **Public Client**.
   - Klicke bei **Redirects** auf **Add Redirect**, gib genau `http://127.0.0.1` ein und klicke auf **Save Changes**.
4. Öffne **General Information** und klicke unter **Application ID** auf **Copy**.
5. Halte **PS**, geh auf **Party** und wähle **App-ID einfügen**.
6. Öffne Discord, wähle im Menü **Discord verbinden** und bestätige die Anfrage in Discord.

Jetzt kannst du dich stummschalten, die Lautstärke jeder Person ändern und Sprachkanälen beitreten.

**Du siehst deine Freunde nicht?** Dafür verlangt Discord eine eigene Erlaubnis. Öffne auf der Seite deiner App **Discord Social SDK → Getting Started**, fülle das Formular aus und wähle dann **Party → Freunde → Freunde anzeigen**. Ob du die Erlaubnis bekommst, entscheidet Discord.

**Ein Freund will es auch nutzen?** Dann macht er dieselben Schritte mit seinem eigenen Konto. Gib deine Application ID nicht weiter: Bei ihm funktioniert sie nicht.

PS Menu sieht dein Passwort nie. Die Erlaubnis wird verschlüsselt auf deinem PC gespeichert. Du entfernst sie mit **Party → Optionen → Discord trennen**.

## Die letzten 30 Sekunden speichern

Die Aufnahme macht die Spielleiste von Windows. PS Menu drückt nur das Tastenkürzel für dich.

1. Wenn du das Häkchen bei der Installation gelassen hast, ist es schon aktiv. Sonst: Windows-Einstellungen → **Spielen** → **Aufzeichnungen** und dort die Hintergrundaufnahme einschalten.
2. Spiel los. Wenn etwas Gutes passiert: **PS** halten → **Aufnahmen** → **Speichern: letzte 30 s**.
3. Das Video liegt unter `Videos\Aufzeichnungen` oder `Videos\Captures`. Du öffnest den Ordner auch über **Aufnahmen → Ordner öffnen**.

Das geht nur in einem Spiel oder einer App, nicht auf dem Desktop. Windows nimmt beim Spielen im Hintergrund auf. Läuft dein Spiel dadurch langsamer, schalte es in derselben Einstellung aus.

## Randloses Fenster

Manche Spiele nutzen einen Vollbildmodus, der jedes andere Fenster verdeckt, auch dieses Menü. Die Lösung ist ein **randloses Fenster**: Es sieht genauso groß aus, lässt das Menü aber darüber erscheinen.

- **Automatisch:** Läuft ein Spiel in diesem Vollbildmodus, versucht PS Menu, es umzustellen.
- **Von Hand:** Halte im Spiel **PS**, geh auf die Kachel des Spiels und aktiviere **Randlos**. Das wird für dieses Spiel gemerkt.
- **Wenn sich nichts ändert:** Wähle „Randloses Fenster“ in den Videooptionen des Spiels.

PS Menu ändert nur das Fenster von außen. Es verändert das Spiel nicht und liest seinen Speicher nicht. Trotzdem weiß ich nicht, wie jeder Anti-Cheat reagiert: Nimm bei kompetitiven Onlinespielen lieber die Einstellung im Spiel und stelle **Anpassen → Spiele im Fenster** auf **Nur ausgewählte**. Dann ändert PS Menu kein Spiel von selbst.

## Anpassen

20 Farben, 4 Sprachen, Menügröße und eigene Töne und Symbole: **Anpassen → Symbole und Töne** öffnet den Ordner. Dort erklärt eine `LEEME.txt` die Namen.

![Die 20 Farben](docs/img/colores.png)

## Wenn etwas nicht klappt

| Problem | Versuch das |
|---|---|
| Ich halte PS und nichts passiert | Prüfe, ob der Controller per Bluetooth verbunden ist und das PS-Menu-Symbol neben der Uhr steht. Beende DS4Windows, DSX oder Steam, falls sie den Controller nutzen. |
| Das Menü erscheint nicht über dem Spiel | Aktiviere [Randlos](#randloses-fenster). |
| Das Spiel bewegt sich, während ich das Menü nutze | Starte den PC neu. Danach: Ton/Geräte → Controller → **Controller im Spiel sperren**. |
| Das Spiel erkennt den Controller nicht | Beende das Spiel und Steam und öffne sie neu, während PS Menu läuft. Oder wechsle **Controller für Spiele** zwischen Xbox und PS4. |
| HidHide oder ViGEmBus fehlt | Ton/Geräte → Controller → **Fehlendes installieren**. |
| Die letzten 30 Sekunden werden nicht gespeichert | Schalte die Hintergrundaufnahme in Windows ein. |
| Etwas anderes | Anpassen → **Fehlerprotokoll** und [melde das Problem](https://github.com/Adnan123kz/ps-menu/issues) mit dieser Datei. Das Protokoll ist auf Spanisch. |

Der Controller per Kabel ist noch nicht getestet.

## Ist das sicher?

- Der ganze Code steht hier. Du kannst ihn lesen oder [selbst kompilieren](docs/DESARROLLO.md) (Anleitung auf Spanisch).
- Es sammelt keine Daten, zeigt keine Werbung und hat keinen eigenen Server. Es verbindet sich nur mit YouTube Music, Discord und den Downloads aus der Tabelle oben.
- Das Fehlerprotokoll speichert weder deinen Namen noch deine Nachrichten oder Freunde.
- So prüfst du, ob dein Download das Original ist: Öffne PowerShell im Ordner und vergleiche das Ergebnis mit [SHA256.txt](descargar/SHA256.txt):

  ```powershell
  Get-FileHash .\PSMenu-Instalar.exe
  ```

## Über das Projekt

Ein persönliches Projekt, in meiner Freizeit mit Hilfe von Claude (Anthropic) gemacht. Ich teile es so, wie es ist, ohne Garantie.

Code unter der [MIT-Lizenz](LICENSE). Teile von anderen haben [eigene Lizenzen](installer/licencias.txt).

„PlayStation“, „PS4“ und „DualSense“ sind Marken von Sony Interactive Entertainment. Dieses Projekt ist nicht mit Sony, YouTube oder Discord verbunden und enthält keine Töne, Symbole oder Codes der Konsole.
