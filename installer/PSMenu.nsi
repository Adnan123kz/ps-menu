; Instalador de PS Menu. Se compila con ../build_installer.sh
; -DSONIDOS=carpeta  incluye esos .wav como PSMenu-Sonidos.
Unicode true
!include "MUI2.nsh"
!include "nsDialogs.nsh"
!include "LogicLib.nsh"
!include "x64.nsh"
!include "WinVer.nsh"

!ifndef SALIDA
  !define SALIDA "..\build\PSMenu-Instalar.exe"
!endif
!define VERSION "1.0.0"
!define QUITAR "Software\Microsoft\Windows\CurrentVersion\Uninstall\PSMenu"
!define ARRANQUE "Software\Microsoft\Windows\CurrentVersion\Run"

Name "PS Menu"
OutFile "${SALIDA}"
InstallDir "$PROGRAMFILES64\PS Menu"
RequestExecutionLevel admin
SetCompressor /SOLID lzma
ShowInstDetails show
ShowUninstDetails show
BrandingText "PS Menu ${VERSION}"

Var Bloqueo
Var Musica
Var Arrancar
Var Ventana
Var Grabar
Var cBloqueo
Var cMusica
Var cArrancar
Var cVentana
Var cGrabar
Var Falta
Var TextoFinal

!define MUI_ICON "..\res\app.ico"
!define MUI_UNICON "..\res\app.ico"
!define MUI_ABORTWARNING
!define MUI_WELCOMEFINISHPAGE_BITMAP "lateral.bmp"
!define MUI_UNCONFIRMPAGE_TEXT_TOP "$(SE_QUEDAN)"

Page custom PaginaOpciones SalirOpciones
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_TEXT "$TextoFinal"
!define MUI_FINISHPAGE_TEXT_LARGE
!define MUI_FINISHPAGE_RUN
!define MUI_FINISHPAGE_RUN_TEXT "$(ABRIR)"
!define MUI_FINISHPAGE_RUN_FUNCTION Abrir
!define MUI_FINISHPAGE_TEXT_REBOOT "$TextoFinal"
!define MUI_FINISHPAGE_TEXT_REBOOTNOW "$(REINICIAR)"
!define MUI_FINISHPAGE_TEXT_REBOOTLATER "$(LUEGO)"
!define MUI_FINISHPAGE_TITLE_3LINES  ; en catalán el título ocupa tres
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

; El primero es el que sale si Windows está en otro idioma.
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "SpanishInternational"
!insertmacro MUI_LANGUAGE "German"
!insertmacro MUI_LANGUAGE "Catalan"
!include "textos.nsh"

VIProductVersion "1.0.0.0"
VIAddVersionKey /LANG=${LANG_ENGLISH} "ProductName" "PS Menu"
VIAddVersionKey /LANG=${LANG_ENGLISH} "FileDescription" "PS Menu Setup"
VIAddVersionKey /LANG=${LANG_ENGLISH} "FileVersion" "${VERSION}"
VIAddVersionKey /LANG=${LANG_ENGLISH} "ProductVersion" "${VERSION}"
VIAddVersionKey /LANG=${LANG_ENGLISH} "LegalCopyright" "MIT"

Function .onInit
  ${IfNot} ${RunningX64}
  ${OrIfNot} ${AtLeastWin10}
    MessageBox MB_OK|MB_ICONSTOP "$(NO_COMPATIBLE)" /SD IDOK
    Abort
  ${EndIf}
  SetRegView 64
  StrCpy $Bloqueo 1
  StrCpy $Musica 1
  StrCpy $Arrancar 1
  StrCpy $Ventana 1
  StrCpy $Grabar 1
FunctionEnd

!macro Casilla control variable y texto
  ${NSD_CreateCheckbox} 0 ${y}u 100% 18u "${texto}"
  Pop ${control}
  ${NSD_AddStyle} ${control} ${BS_MULTILINE}
  ${If} ${variable} = 1
    ${NSD_Check} ${control}
  ${EndIf}
!macroend

Function PaginaOpciones
  !insertmacro MUI_HEADER_TEXT "$(TITULO)" "$(SUBTITULO)"
  nsDialogs::Create 1018
  Pop $0
  ${If} $0 == error
    Abort
  ${EndIf}
  ${NSD_CreateLabel} 0 0 100% 24u "$(INTRO)"
  Pop $0
  !insertmacro Casilla $cBloqueo $Bloqueo 28 "$(OP_BLOQUEO)"
  !insertmacro Casilla $cMusica $Musica 48 "$(OP_MUSICA)"
  !insertmacro Casilla $cArrancar $Arrancar 68 "$(OP_ARRANCAR)"
  !insertmacro Casilla $cVentana $Ventana 88 "$(OP_VENTANA)"
  !insertmacro Casilla $cGrabar $Grabar 108 "$(OP_GRABAR)"
  GetDlgItem $0 $HWNDPARENT 1
  SendMessage $0 ${WM_SETTEXT} 0 "STR:$(INSTALAR)"
  nsDialogs::Show
FunctionEnd

!macro Leer control variable
  ${NSD_GetState} ${control} $0
  ${If} $0 = ${BST_CHECKED}
    StrCpy ${variable} 1
  ${Else}
    StrCpy ${variable} 0
  ${EndIf}
!macroend

Function SalirOpciones
  !insertmacro Leer $cBloqueo $Bloqueo
  !insertmacro Leer $cMusica $Musica
  !insertmacro Leer $cArrancar $Arrancar
  !insertmacro Leer $cVentana $Ventana
  !insertmacro Leer $cGrabar $Grabar
FunctionEnd

; Cierra PS Menu si está abierto y espera a que se vaya.
!macro CerrarApp un
Function ${un}CerrarApp
  otra_vez:
  StrCpy $1 0
  bucle:
    FindWindow $0 "PSMenuHost"
    IntCmp $0 0 cerrado
    SendMessage $0 ${WM_CLOSE} 0 0 /TIMEOUT=3000
    Sleep 250
    IntOp $1 $1 + 1
    IntCmp $1 40 0 bucle 0
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "$(NO_SE_CIERRA)" /SD IDCANCEL IDRETRY otra_vez
    Abort "$(NO_SE_CIERRA)"
  cerrado:
    ; Que termine de salir y suelte el archivo (como mucho 10 s).
    StrCpy $1 0
    ${While} ${FileExists} "$INSTDIR\PSMenu.exe"
      ClearErrors
      FileOpen $0 "$INSTDIR\PSMenu.exe" a
      ${IfNot} ${Errors}
        FileClose $0
        ${ExitWhile}
      ${EndIf}
      Sleep 250
      IntOp $1 $1 + 1
      ${If} $1 >= 40
        ${ExitWhile}
      ${EndIf}
    ${EndWhile}
    ClearErrors
FunctionEnd
!macroend
!insertmacro CerrarApp ""
!insertmacro CerrarApp "un."

; Lanza "PSMenu.exe --preparar X" y explica el resultado. Un fallo no para la instalación.
!macro Preparar pieza nombre
  DetailPrint "$(PREPARANDO) ${nombre}..."
  ClearErrors
  StrCpy $0 4
  ExecWait '"$INSTDIR\PSMenu.exe" --preparar ${pieza}' $0
  ${If} ${Errors}
    StrCpy $0 4
  ${EndIf}
  ${Switch} $0
    ${Case} 0
      DetailPrint "${nombre}: $(R_INSTALADO)"
      ${Break}
    ${Case} 1
      DetailPrint "${nombre}: $(R_YA)"
      ${Break}
    ${Case} 10
      DetailPrint "${nombre}: $(R_REINICIAR)"
      SetRebootFlag true
      ${Break}
    ${Case} 2
      DetailPrint "${nombre}: $(R_SIN_DESCARGA)"
      StrCpy $Falta "$Falta ${nombre},"
      ${Break}
    ${Case} 3
      DetailPrint "${nombre}: $(R_HUELLA)"
      StrCpy $Falta "$Falta ${nombre},"
      ${Break}
    ${Default}
      DetailPrint "${nombre}: $(R_FALLO) ($0)"
      StrCpy $Falta "$Falta ${nombre},"
      ${Break}
  ${EndSwitch}
!macroend

Section
  SetRegView 64
  SetShellVarContext all
  Call CerrarApp
  SetOutPath "$INSTDIR"
  File "..\build\PSMenu.exe"
  File "LICENSE"
  File "licencias.txt"
!ifdef SONIDOS
  SetOutPath "$INSTDIR\PSMenu-Sonidos"
  File "${SONIDOS}/error.wav"
  File "${SONIDOS}/mensaje.wav"
  File "${SONIDOS}/mover.wav"
  File "${SONIDOS}/mover_lado.wav"
  File "${SONIDOS}/seccion.wav"
  SetOutPath "$INSTDIR"
!endif

  ; Lo que PS Menu aplica la primera vez que se abre.
  WriteINIStr "$INSTDIR\instalado.ini" "Instalado" "Version" "${VERSION}"
  WriteINIStr "$INSTDIR\instalado.ini" "Instalado" "AbrirAlIniciar" "$Arrancar"
  WriteINIStr "$INSTDIR\instalado.ini" "Instalado" "JuegosEnVentana" "$Ventana"
  WriteINIStr "$INSTDIR\instalado.ini" "Instalado" "Grabar30s" "$Grabar"
  WriteINIStr "$INSTDIR\instalado.ini" "Instalado" "Bloqueo" "$Bloqueo"
  ${Switch} $LANGUAGE
    ${Case} ${LANG_SPANISHINTERNATIONAL}
      StrCpy $0 es
      ${Break}
    ${Case} ${LANG_GERMAN}
      StrCpy $0 de
      ${Break}
    ${Case} ${LANG_CATALAN}
      StrCpy $0 ca
      ${Break}
    ${Default}
      StrCpy $0 en
      ${Break}
  ${EndSwitch}
  WriteINIStr "$INSTDIR\instalado.ini" "Instalado" "Idioma" "$0"

  WriteUninstaller "$INSTDIR\uninstall.exe"
  CreateShortcut "$SMPROGRAMS\PS Menu.lnk" "$INSTDIR\PSMenu.exe"
  WriteRegStr HKLM "${QUITAR}" "DisplayName" "PS Menu"
  WriteRegStr HKLM "${QUITAR}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${QUITAR}" "DisplayIcon" "$INSTDIR\PSMenu.exe"
  WriteRegStr HKLM "${QUITAR}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${QUITAR}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKLM "${QUITAR}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
  WriteRegDWORD HKLM "${QUITAR}" "NoModify" 1
  WriteRegDWORD HKLM "${QUITAR}" "NoRepair" 1
  ${If} $Arrancar = 1
    ; Por si no se abre ahora mismo: así arranca en el próximo inicio.
    WriteRegStr HKCU "${ARRANQUE}" "PSMenu" '"$INSTDIR\PSMenu.exe" --inicio'
  ${EndIf}

  StrCpy $Falta ""
  ${If} $Bloqueo = 1
    !insertmacro Preparar "hidhide" "HidHide"
    !insertmacro Preparar "vigem" "ViGEmBus"
  ${EndIf}
  ${If} $Musica = 1
    !insertmacro Preparar "musica" "YouTube Music (Pear Desktop)"
  ${EndIf}

  ${If} ${RebootFlag}
    StrCpy $TextoFinal "$(FIN_REINICIAR)"
    Call Abrir  ; antes de reiniciar, para que guarde sus ajustes
  ${Else}
    StrCpy $TextoFinal "$(FIN_LISTO)"
  ${EndIf}
  ${If} $Falta != ""
    StrCpy $Falta $Falta -1  ; la coma final
    DetailPrint "$(FALTA)$Falta. $(DESDE_EL_MENU)"
    StrCpy $TextoFinal "$TextoFinal$\r$\n$\r$\n$(FALTA)$Falta. $(DESDE_EL_MENU)"
  ${EndIf}
SectionEnd

; Siempre sin permisos de administrador: el explorador lo abre como tú.
Function Abrir
  Exec '"$WINDIR\explorer.exe" "$INSTDIR\PSMenu.exe"'
FunctionEnd

Function un.onInit
  SetRegView 64
FunctionEnd

Section "Uninstall"
  SetRegView 64
  SetShellVarContext all
  Call un.CerrarApp
  ExecWait '"$INSTDIR\PSMenu.exe" --soltar-mando'  ; que ningún mando se quede escondido
  Delete "$INSTDIR\PSMenu.exe"
  Delete "$INSTDIR\LICENSE"
  Delete "$INSTDIR\licencias.txt"
  Delete "$INSTDIR\instalado.ini"
  Delete "$INSTDIR\PSMenu-Sonidos\error.wav"
  Delete "$INSTDIR\PSMenu-Sonidos\mensaje.wav"
  Delete "$INSTDIR\PSMenu-Sonidos\mover.wav"
  Delete "$INSTDIR\PSMenu-Sonidos\mover_lado.wav"
  Delete "$INSTDIR\PSMenu-Sonidos\seccion.wav"
  RMDir "$INSTDIR\PSMenu-Sonidos"
  Delete "$INSTDIR\uninstall.exe"
  RMDir "$INSTDIR"  ; solo si se ha quedado vacía
  Delete "$SMPROGRAMS\PS Menu.lnk"
  ReadRegStr $4 HKLM "${QUITAR}" "InstallLocation"  ; dónde se instaló de verdad
  ${If} $4 == ""
    StrCpy $4 "$INSTDIR"
  ${EndIf}
  DeleteRegKey HKLM "${QUITAR}"
  ; El arranque con Windows solo si apunta a esta instalación.
  DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\RunOnce" "PSMenuSoltarMando"
  ReadRegStr $0 HKCU "${ARRANQUE}" "PSMenu"
  StrCpy $1 '"$4\'
  StrLen $2 $1
  StrCpy $3 $0 $2
  ${If} $3 == $1
    DeleteRegValue HKCU "${ARRANQUE}" "PSMenu"
  ${EndIf}
  MessageBox MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2 "$(BORRAR_AJUSTES)" /SD IDNO IDNO conservar
    SetShellVarContext current
    RMDir /r "$LOCALAPPDATA\PSMenu"
  conservar:
  DetailPrint "$(SE_QUEDAN)"
SectionEnd
