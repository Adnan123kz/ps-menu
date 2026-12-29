<p align="center"><img src="docs/img/icono.png" width="96" alt=""></p>
<h1 align="center">PS Menu</h1>
<p align="center">Un menú ràpid per al teu PC que s’obre amb el botó <b>PS</b> del comandament, a sobre del joc.</p>
<p align="center"><a href="README.md">Español</a> · <a href="README.en.md">English</a> · <a href="README.de.md">Deutsch</a> · <b>Català</b></p>

<p align="center"><a href="https://github.com/Adnan123kz/ps-menu/raw/main/descargar/PSMenu-Instalar.exe"><img src="docs/img/descargar-ca.png" width="300" alt="Baixa PS Menu per al Windows"></a></p>

![El menú en quatre colors](docs/img/menu-ca.png)

Música, Discord, captures, volum i apagar el PC sense deixar el comandament ni sortir del joc. Gratuït i de codi obert.

## Instal·lar

**Necessites** el Windows 10 o 11 de 64 bits, internet i un comandament DualSense connectat per Bluetooth.

1. [Baixa **PSMenu-Instalar.exe**](https://github.com/Adnan123kz/ps-menu/raw/main/descargar/PSMenu-Instalar.exe) i obre’l.
2. Si el Windows avisa que ha protegit el PC, prem **Més informació** i després **Executa igualment**. Surt perquè el programa no porta una signatura de pagament.
3. Prem **Instal·la** i espera. La música triga una mica més, perquè es baixa a part.
4. **Reinicia el PC** quan t’ho demani. Sense reiniciar, el bloqueig del comandament no funciona.
5. Mantén premut **PS**. El primer cop surt un tutorial d’un minut.

![Tres passos del tutorial](docs/img/tutorial-ca.png)

L’instal·lador i el menú surten en l’idioma del teu Windows: català, castellà, alemany o anglès.

## Botons

| Botó | Què fa |
|---|---|
| Mantenir **PS** | Obrir el menú |
| **PS** o **○** | Tancar-lo o tornar enrere |
| **Creueta** | Moure’t i canviar valors |
| **✕** | Triar |
| **□** | Pausar la música, tancar una aplicació o desar un preferit |
| **L1 / R1** | Canviar de pestanya a la música |

Per sortir del tot: clic dret a la icona del costat del rellotge → **Surt de PS Menu**.

## Què s’instal·la

L’instal·lador et deixa treure el que no vulguis. Els drivers i l’instal·lador de la música es baixen de la seva pàgina oficial, i abans d’obrir-los es comprova que siguin els originals. Després, Pear Desktop baixa la resta pel seu compte.

| Peça | Per a què serveix | De qui és |
|---|---|---|
| **PS Menu** | El menú | Aquest projecte |
| **[HidHide](https://github.com/nefarius/HidHide)** | Amaga el comandament al joc mentre fas servir el menú | Nefarius |
| **[ViGEmBus](https://github.com/nefarius/ViGEmBus)** | Dona al joc una còpia del comandament que PS Menu pot aturar | Nefarius |
| **[Pear Desktop](https://github.com/pear-devs/pear-desktop)** | YouTube Music, amagat darrere del menú | pear-devs |

Si deixes les caselles marcades, també canvia aquests ajustos: PS Menu s’obre amb el Windows, els jocs a pantalla completa passen a finestra sense vores i el Windows desa els últims 30 segons.

**Desinstal·lar:** Configuració del Windows → Aplicacions → PS Menu. HidHide, ViGEmBus i Pear Desktop es queden per si els fa servir un altre programa; es treuen des de la mateixa llista. La gravació en segon pla del Windows també continua activada: s’apaga a Jocs → Captures.

## Música

Ves a **Música** i prem ✕. El primer cop s’obre una finestra per iniciar la sessió a YouTube Music. Després s’amaga sola i ho controles tot des del menú: inici, èxits, llistes i cua.

## Discord

El Discord només deixa que un programa controli la teva veu si l’app de Discord és teva. Per això **cada persona crea la seva**. És gratuït, es fa un sol cop i triga uns cinc minuts.

1. Entra a [discord.com/developers/applications](https://discord.com/developers/applications) amb el teu compte de Discord.
2. Prem **New Application**, posa-li un nom (per exemple, «El meu menú»), accepta les condicions i prem **Create**.
3. Obre **OAuth2** a la llista de l’esquerra:
   - Activa **Public Client**.
   - A **Redirects**, prem **Add Redirect**, escriu exactament `http://127.0.0.1` i prem **Save Changes**.
4. Obre **General Information** i prem **Copy** a sota d’**Application ID**.
5. Mantén **PS**, ves a **Party** i tria **Enganxa l’ID**.
6. Amb el Discord obert, tria **Connecta Discord** i accepta l’avís que surt al Discord.

Ja pots silenciar-te, canviar el volum de cada persona i entrar a canals de veu.

**No veus els teus amics?** El Discord demana un permís a part. A la pàgina de la teva app, obre **Discord Social SDK → Getting Started**, omple el formulari i després tria **Party → Amics → Mostra els amics**. El Discord decideix si el concedeix.

**Un amic el vol fer servir?** Que segueixi aquests mateixos passos amb el seu compte. No comparteixis el teu Application ID: amb el teu no li funcionarà.

PS Menu no veu la teva contrasenya. El permís que li dones es desa xifrat al teu PC i el treus amb **Party → Opcions → Desconnecta Discord**.

## Desar els últims 30 segons

Ho fa la barra de joc del Windows. PS Menu només prem la drecera per tu.

1. Si vas deixar marcada la casella en instal·lar, ja està activat. Si no: Configuració del Windows → **Jocs** → **Captures**, i activa la gravació del que ha passat.
2. Juga. Quan passi alguna cosa bona, mantén **PS** → **Captures** → **Desa els últims 30 s**.
3. El vídeo és a la carpeta `Captures`, dins de `Vídeos`. També l’obres des de **Captures → Obre la carpeta**.

Només funciona dins d’un joc o una aplicació, no a l’escriptori. El Windows grava en segon pla mentre jugues; si notes que va més lent, desactiva-ho en aquest mateix ajust.

## Finestra sense vores

Alguns jocs fan servir una pantalla completa que tapa qualsevol altra finestra, també aquest menú. La solució és la **finestra sense vores**: es veu igual de gran, però deixa que el menú surti a sobre.

- **Automàtic:** si un joc està en aquesta pantalla completa, PS Menu intenta canviar-lo sol.
- **A mà:** amb el joc obert, mantén **PS**, ves a la casella del joc i marca **Sense vores**. Es recorda per a aquell joc.
- **Si no canvia:** tria «Finestra sense vores» als ajustos de vídeo del mateix joc.

PS Menu només canvia la finestra des de fora. No modifica el joc ni en llegeix la memòria. Tot i això, no puc saber com reacciona cada antitrampes: en jocs en línia competitius, fes-ho millor des dels ajustos del joc i posa **Personalitza → Jocs en finestra** a **Només els que triï**. Així PS Menu no en canvia cap pel seu compte.

## Personalitzar

20 colors, 4 idiomes, mida del menú, i els teus sons i icones: **Personalitza → Icones i sons** obre la carpeta, amb un `LEEME.txt` que explica els noms.

![Els 20 colors](docs/img/colores.png)

## Si alguna cosa no va

| Problema | Prova això |
|---|---|
| Mantinc PS i no passa res | Mira si el comandament està connectat per Bluetooth i si la icona de PS Menu és al costat del rellotge. Tanca DS4Windows, DSX o Steam si fan servir el comandament. |
| El menú no es veu a sobre del joc | Marca [Sense vores](#finestra-sense-vores). |
| El joc es mou mentre faig servir el menú | Reinicia el PC. Després: So/Dispositius → Comandament → **Bloqueja el comandament al joc**. |
| El joc no reconeix el comandament | Tanca el joc i Steam, i obre’ls amb PS Menu ja obert. O canvia **Comandament que veuen els jocs** entre Xbox i PS4. |
| Falta HidHide o ViGEmBus | So/Dispositius → Comandament → **Instal·la el que falta**. |
| No desa els últims 30 segons | Activa la gravació del que ha passat al Windows. |
| Una altra cosa | Personalitza → **Registre d’errors** i [obre un avís](https://github.com/Adnan123kz/ps-menu/issues) amb aquest fitxer. El registre és en castellà. |

El comandament per cable encara no s’ha provat.

## És segur?

- Tot el codi és aquí. El pots llegir o [compilar tu mateix](docs/DESARROLLO.md) (guia en castellà).
- No recull dades, no porta publicitat i no té servidor propi. Només es connecta a YouTube Music, al Discord i a les baixades de la taula de dalt.
- El registre d’errors no desa el teu nom, els teus missatges ni els teus amics.
- Per comprovar que la teva baixada és l’original, obre PowerShell a la carpeta i compara el resultat amb [SHA256.txt](descargar/SHA256.txt):

  ```powershell
  Get-FileHash .\PSMenu-Instalar.exe
  ```

## Sobre el projecte

És un projecte personal, fet en el meu temps lliure amb l’ajuda de Claude (Anthropic). Es comparteix tal com és, sense garantia.

Codi sota llicència [MIT](LICENSE). Les peces d’altres tenen la seva [pròpia llicència](installer/licencias.txt).

«PlayStation», «PS4» i «DualSense» són marques de Sony Interactive Entertainment. Aquest projecte no està afiliat ni avalat per Sony, YouTube ni Discord, i no inclou sons, icones ni codi de la consola.
