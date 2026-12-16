; SPDX-License-Identifier: AGPL-3.0-or-later
; Copyright (C) 2026 MusikaAudio

Unicode true
RequestExecutionLevel user

!if "${MUSIKA_CONFIG}" != "Release"
  !error "Build MusikaInstaller with the Release configuration."
!endif

!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "${MUSIKA_PAYLOAD}"

!ifdef MUSIKA_EXPORT_UNINST
  !ifdef MUSIKA_SIGNED_UNINST
    !error "Cannot define both MUSIKA_EXPORT_UNINST and MUSIKA_SIGNED_UNINST."
  !endif
  !if "${MUSIKA_EXPORT_UNINST}" == ""
    !error "MUSIKA_EXPORT_UNINST must not be empty."
  !endif
  !uninstfinalize 'cmd /c copy /Y "%1" "${MUSIKA_EXPORT_UNINST}"'
!endif

!ifdef MUSIKA_SIGNED_UNINST
  !if "${MUSIKA_SIGNED_UNINST}" == ""
    !error "MUSIKA_SIGNED_UNINST must not be empty."
  !endif
!endif

!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\Musika"
!define CLASSES "Software\Classes"
!define PROG_ID "Musika.Project"

Name "Musika ${MUSIKA_VERSION}"
OutFile "${MUSIKA_SETUP}"
InstallDir "$LOCALAPPDATA\Programs\Musika"
InstallDirRegKey HKCU "${UNINSTALL_KEY}" "InstallLocation"
SetCompressor /SOLID lzma

VIProductVersion "${MUSIKA_VERSION}.0"
VIAddVersionKey "ProductName" "Musika"
VIAddVersionKey "CompanyName" "MusikaAudio"
VIAddVersionKey "FileDescription" "Musika Setup"
VIAddVersionKey "FileVersion" "${MUSIKA_VERSION}"
VIAddVersionKey "ProductVersion" "${MUSIKA_VERSION}"
VIAddVersionKey "LegalCopyright" "Copyright (C) 2026 MusikaAudio (GNU AGPL-3.0-or-later)"

!define MUI_ICON "${MUSIKA_ICON}"
!define MUI_UNICON "${MUSIKA_ICON}"
!define MUI_ABORTWARNING
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!ifndef MUSIKA_SIGNED_UNINST
  !insertmacro MUI_UNPAGE_CONFIRM
  !insertmacro MUI_UNPAGE_INSTFILES
!endif
!insertmacro MUI_LANGUAGE "English"

Section "Musika"
  SetOutPath "$INSTDIR"
  ClearErrors
  File /oname=Musika.exe "${MUSIKA_EXE}"
  !insertmacro InstallPayload
  SetOutPath "$INSTDIR"
!ifdef MUSIKA_SIGNED_UNINST
  File /oname=Uninstall.exe "${MUSIKA_SIGNED_UNINST}"
!else
  WriteUninstaller "$INSTDIR\Uninstall.exe"
!endif
  ${If} ${Errors}
    MessageBox MB_OK|MB_ICONSTOP "Musika setup could not write its files. Close Musika and try again." /SD IDOK
    SetErrorLevel 1
    Abort
  ${EndIf}

  CreateShortcut "$SMPROGRAMS\Musika.lnk" "$INSTDIR\Musika.exe"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayName" "Musika"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayVersion" "${MUSIKA_VERSION}"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "Publisher" "MusikaAudio"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "URLInfoAbout" "https://github.com/T03TU/Musika"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\Musika.exe,0"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKCU "${UNINSTALL_KEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
  WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoRepair" 1

  WriteRegStr HKCU "${CLASSES}\${PROG_ID}" "" "Musika Project"
  WriteRegStr HKCU "${CLASSES}\${PROG_ID}\DefaultIcon" "" '"$INSTDIR\Musika.exe",0'
  WriteRegStr HKCU "${CLASSES}\${PROG_ID}\shell\open\command" "" '"$INSTDIR\Musika.exe" "%1"'
  WriteRegStr HKCU "${CLASSES}\.musika\OpenWithProgids" "${PROG_ID}" ""
  ReadRegStr $0 HKCR ".musika" ""
  ${If} $0 == ""
    WriteRegStr HKCU "${CLASSES}\.musika" "" "${PROG_ID}"
  ${EndIf}
  System::Call "shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)"
SectionEnd

!ifndef MUSIKA_SIGNED_UNINST
Section "Uninstall"
  SetOutPath "$TEMP"
  ${If} ${FileExists} "$INSTDIR\Musika.exe"
    ClearErrors
    Delete "$INSTDIR\Musika.exe"
    ${If} ${Errors}
      MessageBox MB_OK|MB_ICONSTOP "Close Musika before uninstalling it." /SD IDOK
      SetErrorLevel 1
      Abort
    ${EndIf}
  ${EndIf}

  ReadRegStr $0 HKCU "${CLASSES}\${PROG_ID}\shell\open\command" ""
  ${If} $0 == '"$INSTDIR\Musika.exe" "%1"'
    DeleteRegKey HKCU "${CLASSES}\${PROG_ID}"
    DeleteRegValue HKCU "${CLASSES}\.musika\OpenWithProgids" "${PROG_ID}"
    DeleteRegKey /ifempty HKCU "${CLASSES}\.musika\OpenWithProgids"
    ReadRegStr $0 HKCU "${CLASSES}\.musika" ""
    ${If} $0 == "${PROG_ID}"
      DeleteRegValue HKCU "${CLASSES}\.musika" ""
    ${EndIf}
    DeleteRegKey /ifempty HKCU "${CLASSES}\.musika"
    System::Call "shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)"
  ${EndIf}

  Delete "$SMPROGRAMS\Musika.lnk"
  DeleteRegKey HKCU "${UNINSTALL_KEY}"
  !insertmacro RemovePayload
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
SectionEnd
!endif
