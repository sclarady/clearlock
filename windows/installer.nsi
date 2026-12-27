; Copyright (C) 2026 Shawn Clarady
; SPDX-License-Identifier: GPL-3.0-only
Unicode true
!include MUI2.nsh
!include x64.nsh
!include WinVer.nsh
!define VERSION "1.7"
!define UNKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\ClearLock"
Name "ClearLock"
OutFile "out/ClearLock-Setup-${VERSION}.exe"
RequestExecutionLevel user          ; installs for this user only: no administrator needed
InstallDir "$LOCALAPPDATA\Programs\ClearLock"
SetCompressor /SOLID lzma
ManifestDPIAware true
VIProductVersion "1.7.0.0"
VIAddVersionKey ProductName "ClearLock"
VIAddVersionKey FileDescription "ClearLock Setup"
VIAddVersionKey FileVersion "${VERSION}"
VIAddVersionKey ProductVersion "${VERSION}"
VIAddVersionKey CompanyName "Shawn Clarady"
VIAddVersionKey LegalCopyright "Copyright (C) 2026 Shawn Clarady. GPL-3.0-only."
!define MUI_ICON "res/clearlock.ico"
!define MUI_UNICON "res/clearlock.ico"
!define MUI_WELCOMEFINISHPAGE_BITMAP "res/side.bmp"
!define MUI_UNWELCOMEFINISHPAGE_BITMAP "res/side.bmp"
!define MUI_WELCOMEPAGE_TITLE "Install ClearLock ${VERSION}"
!define MUI_WELCOMEPAGE_TEXT "ClearLock locks your keyboard, mouse and touchscreen while everything on the screen stays visible.$\r$\n$\r$\nYou need a keyboard with a number pad. ClearLock only unlocks from the number pad: the numbers above the letters do not work.$\r$\n$\r$\nClearLock stops accidents, not intruders. Use the Windows lock screen for security.$\r$\n$\r$\nClick Install to continue."
!define MUI_FINISHPAGE_TITLE "ClearLock is installed"
!define MUI_FINISHPAGE_TEXT "To lock, open ClearLock from the desktop or the Start menu.$\r$\n$\r$\nTo unlock, type your PIN on the number pad and press the number pad's Enter key."
!define MUI_FINISHPAGE_RUN "$INSTDIR\ClearLock.exe"
!define MUI_FINISHPAGE_RUN_PARAMETERS "$RunWith"
!define MUI_FINISHPAGE_RUN_TEXT "$RunText"

Var RunWith
Var RunText
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Function .onInit
  ${IfNot} ${RunningX64}
  ${OrIfNot} ${AtLeastWin10}
    MessageBox MB_ICONSTOP "ClearLock needs 64-bit Windows 10 or Windows 11."
    Abort
  ${EndIf}
  ; New here: set up the PIN. Upgrading: open Settings, do not lock.
  StrCpy $RunWith ""
  StrCpy $RunText "Choose my PIN now"
  ClearErrors
  EnumRegValue $0 HKCU "Software\ClearLock" 0
  StrCmp $0 "" +3
    StrCpy $RunWith "--settings"
    StrCpy $RunText "Open ClearLock Settings"
FunctionEnd

Section
  SetOutPath "$INSTDIR"
  IfFileExists "$INSTDIR\ClearLock.exe" 0 +2
    ExecWait '"$INSTDIR\ClearLock.exe" --quit'
  File "out/ClearLock.exe"
  File "LICENSE"
  File "/oname=README.txt" "README.md"
  CreateShortcut "$DESKTOP\ClearLock.lnk" "$INSTDIR\ClearLock.exe" "" "$INSTDIR\ClearLock.exe" 0 SW_SHOWNORMAL "" "Lock your input. Not your view."
  CreateDirectory "$SMPROGRAMS\ClearLock"
  CreateShortcut "$SMPROGRAMS\ClearLock\ClearLock.lnk" "$INSTDIR\ClearLock.exe" "" "$INSTDIR\ClearLock.exe" 0 SW_SHOWNORMAL "" "Lock your keyboard, mouse and touchscreen"
  CreateShortcut "$SMPROGRAMS\ClearLock\ClearLock Settings.lnk" "$INSTDIR\ClearLock.exe" "--settings"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  WriteRegStr HKCU "${UNKEY}" "DisplayName" "ClearLock"
  WriteRegStr HKCU "${UNKEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNKEY}" "Publisher" "Shawn Clarady"
  WriteRegStr HKCU "${UNKEY}" "DisplayIcon" "$INSTDIR\ClearLock.exe"
  WriteRegStr HKCU "${UNKEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNKEY}" "URLInfoAbout" "https://sclarady.github.io/clearlock/"
  WriteRegStr HKCU "${UNKEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKCU "${UNKEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
  WriteRegDWORD HKCU "${UNKEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNKEY}" "NoRepair" 1
  WriteRegDWORD HKCU "${UNKEY}" "EstimatedSize" 700
SectionEnd

Section Uninstall
  ExecWait '"$INSTDIR\ClearLock.exe" --quit'
  Delete "$INSTDIR\ClearLock.exe"
  Delete "$INSTDIR\LICENSE"
  Delete "$INSTDIR\README.txt"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
  Delete "$DESKTOP\ClearLock.lnk"
  Delete "$SMPROGRAMS\ClearLock\ClearLock.lnk"
  Delete "$SMPROGRAMS\ClearLock\ClearLock Settings.lnk"
  RMDir "$SMPROGRAMS\ClearLock"
  DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "ClearLock"
  DeleteRegKey HKCU "Software\ClearLock"
  DeleteRegKey HKCU "${UNKEY}"
SectionEnd
