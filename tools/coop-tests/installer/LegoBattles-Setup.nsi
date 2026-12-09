; LEGO Battles co-op: the one-click installer (2026-12-08).
;
; Built with NSIS (MSYS2 mingw-w64-ucrt-x86_64-nsis):
;   makensis LegoBattles-Setup.nsi       (from this folder; payload\ beside it)
;
; Installs for the current user only (no administrator prompt) into
; %LOCALAPPDATA%\Programs\LEGO Battles Co-op, because the game writes its saves,
; logs and settings beside itself. Adds Start menu and desktop shortcuts and an
; "Apps & features" entry. Uninstalling removes the game's files and shortcuts
; and KEEPS the player's saves, logs, settings and mods. Later versions arrive
; through the game's own updater.

Unicode true
SetCompressor /SOLID lzma
SetCompressorDictSize 64
RequestExecutionLevel user
ManifestDPIAware true

!define APPNAME "LEGO Battles Co-op"
!define APPVERSION "v9"
!define UNINSTKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\LegoBattlesCoop"

Name "${APPNAME}"
OutFile "..\send\LegoBattles-Setup.exe"
InstallDir "$LOCALAPPDATA\Programs\${APPNAME}"
InstallDirRegKey HKCU "${UNINSTKEY}" "InstallLocation"
BrandingText "${APPNAME} ${APPVERSION}"

!include "MUI2.nsh"
!define MUI_ICON "lb_app.ico"
!define MUI_UNICON "lb_app.ico"
!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TITLE "${APPNAME}"
!define MUI_WELCOMEPAGE_TEXT "This installs LEGO Battles with campaign co-op and versus for up to four players.$\r$\n$\r$\nIt installs for you only and needs no administrator rights. Your saves stay in the game's folder and are kept if you ever uninstall.$\r$\n$\r$\nClick Install to continue."
!define MUI_FINISHPAGE_RUN "$INSTDIR\LegoBattles.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Start LEGO Battles now"
!define MUI_FINISHPAGE_SHOWREADME "$INSTDIR\CO-OP README.txt"
!define MUI_FINISHPAGE_SHOWREADME_TEXT "Show the co-op guide"
!define MUI_FINISHPAGE_SHOWREADME_NOTCHECKED

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Section "Install"
  SetOutPath "$INSTDIR"
  ; A running copy would block the exe; ask the player to close it.
  retry:
  ClearErrors
  FileOpen $0 "$INSTDIR\LegoBattles.exe" a
  IfErrors 0 +3
    IfFileExists "$INSTDIR\LegoBattles.exe" 0 +2
      MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "LEGO Battles is running. Close it, then click Retry." IDRETRY retry IDCANCEL cancel
  FileClose $0
  Goto go
  cancel:
  Abort
  go:
  File /r "payload\*.*"
  File "lb_app.ico"
  CreateDirectory "$INSTDIR\saves"
  WriteUninstaller "$INSTDIR\Uninstall.exe"

  CreateDirectory "$SMPROGRAMS\${APPNAME}"
  CreateShortcut "$SMPROGRAMS\${APPNAME}\${APPNAME}.lnk" "$INSTDIR\LegoBattles.exe" "" "$INSTDIR\lb_app.ico" 0 SW_SHOWNORMAL "" "LEGO Battles co-op"
  CreateShortcut "$SMPROGRAMS\${APPNAME}\Co-op guide.lnk" "$INSTDIR\CO-OP README.txt"
  CreateShortcut "$SMPROGRAMS\${APPNAME}\Uninstall.lnk" "$INSTDIR\Uninstall.exe"
  CreateShortcut "$DESKTOP\${APPNAME}.lnk" "$INSTDIR\LegoBattles.exe" "" "$INSTDIR\lb_app.ico" 0 SW_SHOWNORMAL "" "LEGO Battles co-op"

  WriteRegStr HKCU "${UNINSTKEY}" "DisplayName" "${APPNAME}"
  WriteRegStr HKCU "${UNINSTKEY}" "DisplayVersion" "${APPVERSION}"
  WriteRegStr HKCU "${UNINSTKEY}" "Publisher" "LEGO Battles co-op (private)"
  WriteRegStr HKCU "${UNINSTKEY}" "DisplayIcon" "$INSTDIR\lb_app.ico"
  WriteRegStr HKCU "${UNINSTKEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINSTKEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegDWORD HKCU "${UNINSTKEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINSTKEY}" "NoRepair" 1
  WriteRegDWORD HKCU "${UNINSTKEY}" "EstimatedSize" 330000
SectionEnd

Section "Uninstall"
  ; The game's files only: saves, logs, settings and mods stay.
  Delete "$INSTDIR\LegoBattles.exe"
  Delete "$INSTDIR\LegoBattles.old.exe"
  Delete "$INSTDIR\LegoBattles.new.exe"
  Delete "$INSTDIR\*.dll"
  Delete "$INSTDIR\CO-OP README.txt"
  Delete "$INSTDIR\README.txt"
  Delete "$INSTDIR\THIRD_PARTY_NOTICES.md"
  Delete "$INSTDIR\Start with sync log.bat"
  Delete "$INSTDIR\game.toml"
  Delete "$INSTDIR\lb_app.ico"
  RMDir /r "$INSTDIR\rom"
  RMDir /r "$INSTDIR\data"
  RMDir /r "$INSTDIR\LICENSES"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR\saves"
  RMDir "$INSTDIR"
  Delete "$DESKTOP\${APPNAME}.lnk"
  RMDir /r "$SMPROGRAMS\${APPNAME}"
  DeleteRegKey HKCU "${UNINSTKEY}"
SectionEnd
