; SlickShot per-user installer for Windows.
;
; Built by .github/workflows/release.yml with:
;   makensis /DVERSION=<x.y.z> /DSTAGING=<cmake --install prefix> ^
;            /DOUTFILE=<setup.exe> packaging\win-installer\SlickShot.nsi
;
; Installs to %LOCALAPPDATA%\Programs\SlickShot, so no administrator rights
; or UAC prompt is needed. The in-app updater runs this file with /S.

Unicode true
SetCompressor /SOLID lzma

!ifndef VERSION
  !define VERSION "0.0.0"
!endif
!ifndef STAGING
  !error "Pass /DSTAGING=<install prefix> to makensis"
!endif
!ifndef OUTFILE
  !define OUTFILE "SlickShot-setup.exe"
!endif

!define APP_NAME "SlickShot"
!define APP_EXE "bin\flameshot.exe"
!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APP_NAME}"

Name "${APP_NAME}"
OutFile "${OUTFILE}"
InstallDir "$LOCALAPPDATA\Programs\${APP_NAME}"
RequestExecutionLevel user

!include "MUI2.nsh"

!define MUI_ICON "${__FILEDIR__}\..\..\data\img\app\slickshot.ico"
!define MUI_UNICON "${__FILEDIR__}\..\..\data\img\app\slickshot.ico"
!define MUI_FINISHPAGE_RUN "$INSTDIR\${APP_EXE}"
!define MUI_FINISHPAGE_RUN_TEXT "Start ${APP_NAME}"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Section "Install"
  ; A running SlickShot keeps bin\flameshot.exe locked. Stop here, before the
  ; old install is removed, so a refused install leaves the old one intact.
  IfFileExists "$INSTDIR\${APP_EXE}" +1 +7
    ClearErrors
    FileOpen $0 "$INSTDIR\${APP_EXE}" a
    IfErrors 0 +3
    MessageBox MB_OK|MB_ICONSTOP "SlickShot is running. Close it, then run this installer again." /SD IDOK
    Abort
    FileClose $0

  ; Remove the previous install first so files from an older build don't linger.
  ; The old uninstaller is not run: _?= makes it run in place, where it cannot
  ; delete its own image and leaves uninstall.exe behind. Only clear a folder
  ; that holds a SlickShot install, so a stray /D= cannot wipe an unrelated one.
  IfFileExists "$INSTDIR\uninstall.exe" +2 0
  IfFileExists "$INSTDIR\${APP_EXE}" 0 +2
  RMDir /r "$INSTDIR"

  SetOutPath "$INSTDIR"
  File /r "${STAGING}\*.*"

  ; Defense in depth (audit L4): cmake --install stages dev files from
  ; bundled dependencies (KDSingleApplication headers/libs/shared data).
  ; release.yml strips them from its staging tree, but a manual build from
  ; a raw install prefix must not ship them to end users either.
  RMDir /r "$INSTDIR\include"
  RMDir /r "$INSTDIR\lib"
  RMDir /r "$INSTDIR\share"

  ; Clear the legacy Flameshot autostart entry left by a predecessor
  ; install, so an upgrade does not keep launching the old binary.
  ; Ownership-checked (review D7): only delete when the entry points at
  ; this install's flameshot.exe, mirroring ConfigHandler's legacy-run
  ; match -- a genuine separate Flameshot install keeps its entry.
  ReadRegStr $2 HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "Flameshot"
  StrCmp $2 '"$INSTDIR\${APP_EXE}"' legacy_run_ours
  StrCmp $2 '$INSTDIR\${APP_EXE}' legacy_run_ours
  StrCmp $2 '$INSTDIR\${APP_EXE} ' legacy_run_ours
  Goto legacy_run_done
  legacy_run_ours:
    DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "Flameshot"
  legacy_run_done:

  WriteUninstaller "$INSTDIR\uninstall.exe"

  CreateShortcut "$SMPROGRAMS\${APP_NAME}.lnk" "$INSTDIR\${APP_EXE}"

  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayName" "${APP_NAME}"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "Publisher" "SlickShot"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\${APP_EXE}"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKCU "${UNINSTALL_KEY}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
  WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoRepair" 1
SectionEnd

Section "un.Uninstall"
  ; A running SlickShot keeps bin\flameshot.exe locked. Refuse before anything is
  ; removed, so a refused uninstall leaves the app whole.
  IfFileExists "$INSTDIR\${APP_EXE}" +1 +7
    ClearErrors
    FileOpen $0 "$INSTDIR\${APP_EXE}" a
    IfErrors 0 +3
    MessageBox MB_OK|MB_ICONSTOP "SlickShot is running. Close it, then uninstall again." /SD IDOK
    Abort
    FileClose $0

  Delete "$SMPROGRAMS\${APP_NAME}.lnk"
  DeleteRegKey HKCU "${UNINSTALL_KEY}"

  ; Undo the Windows integration the app turns on. Leaving these behind would
  ; keep pointing Windows at a SlickShot copy that no longer exists.
  ;
  ; Ownership-checked, mirroring SnippingToolManager::restoreSnippingTool():
  ; another snipping replacement may have claimed ms-screenclip or the App
  ; Paths entries since SlickShot installed; deleting those unconditionally
  ; would break the other tool. Only delete an entry when its command
  ; points at this install's flameshot.exe (quoted-path prefix match,
  ; case-insensitive -- the runtime writes the path quoted, and
  ; commandMatchesAppPath also accepts the bare path followed by a space).
  ;
  ; PrintScreenKeyForSnippingEnabled is a plain 0/1 toggle with no owner to
  ; match, so it is deleted only when some other component provably pointed
  ; at us in this same uninstall (same rule as the runtime restore).
  StrCpy $0 "$INSTDIR\${APP_EXE}"
  StrCpy $1 "0" ; anyOurs

  ; ms-screenclip protocol handler: ours only if its open command points at us.
  ReadRegStr $2 HKCU "Software\Classes\ms-screenclip\shell\open\command" ""
  StrCmp $2 '"$0" gui "%1"' clip_ours
  StrCmp $2 '"$0"' clip_ours
  StrCmp $2 '$0 gui "%1"' clip_ours
  StrCmp $2 '$0' clip_ours
  Goto clip_done
  clip_ours:
    StrCpy $1 "1"
    DeleteRegKey HKCU "Software\Classes\ms-screenclip"
  clip_done:

  ; SlickShot's own ProgID / capabilities / RegisteredApplications value
  ; live under SlickShot-specific names no other tool owns, so they are
  ; always removed.
  DeleteRegKey HKCU "Software\Classes\SlickShot.ms-screenclip"
  DeleteRegKey HKCU "Software\SlickShot"
  DeleteRegValue HKCU "Software\RegisteredApplications" "SlickShot"

  ; App Paths: delete each entry only when its own command pointed at us.
  ReadRegStr $4 HKCU "Software\Microsoft\Windows\CurrentVersion\App Paths\SnippingTool.exe" ""
  StrCmp $4 '"$0"' snip_ours
  StrCmp $4 '$0' snip_ours
  Goto snip_done
  snip_ours:
    StrCpy $1 "1"
    DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\App Paths\SnippingTool.exe"
  snip_done:
  ReadRegStr $4 HKCU "Software\Microsoft\Windows\CurrentVersion\App Paths\ScreenClippingHost.exe" ""
  StrCmp $4 '"$0"' host_ours
  StrCmp $4 '$0' host_ours
  Goto host_done
  host_ours:
    StrCpy $1 "1"
    DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\App Paths\ScreenClippingHost.exe"
  host_done:

  ; flameshot.exe App Path + Run values are SlickShot's own names.
  DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\App Paths\flameshot.exe"
  DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "SlickShot"
  DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "Flameshot"

  StrCmp $1 "1" 0 +2
  DeleteRegValue HKCU "Control Panel\Keyboard" "PrintScreenKeyForSnippingEnabled"

  RMDir /r "$INSTDIR\bin"
  RMDir /r "$INSTDIR\include"
  RMDir /r "$INSTDIR\lib"
  RMDir /r "$INSTDIR\share"
  Delete "$INSTDIR\uninstall.exe"
  RMDir "$INSTDIR"
SectionEnd
