; Instala o plugin só para o usuário atual (não pede senha de administrador).
Unicode true
!include "MUI2.nsh"
!define NOME "InfoModel 3D para Civil 3D"
!define CHAVE "Software\Microsoft\Windows\CurrentVersion\Uninstall\InfoModel3D.Civil3D"
Name "${NOME}"
OutFile "${SAIDA}"
RequestExecutionLevel user
InstallDir "$APPDATA\Autodesk\ApplicationPlugins\InfoModel3D.bundle"
!define MUI_ICON "..\..\resources\brand\infomodel3d.ico"
!define MUI_UNICON "..\..\resources\brand\infomodel3d.ico"
!define MUI_WELCOMEPAGE_TEXT "Este programa instala a aba InfoModel 3D no Civil 3D (versões 2022 a 2027), com os botões Importar e Exportar .im3d.$\r$\n$\r$\nFeche o Civil 3D antes de continuar."
!define MUI_FINISHPAGE_TEXT "Pronto. Abra o Civil 3D: a aba InfoModel 3D aparece no fim da faixa de opções."
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "PortugueseBR"

; A DLL fica presa enquanto o Civil 3D está aberto.
!macro Livre DLL
  repetir_${DLL}:
  IfFileExists "$INSTDIR\Contents\${DLL}\InfoModel3D.Civil3D.dll" 0 livre_${DLL}
  ClearErrors
  FileOpen $0 "$INSTDIR\Contents\${DLL}\InfoModel3D.Civil3D.dll" a
  IfErrors 0 fechar_${DLL}
  MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "O Civil 3D está aberto. Feche-o e clique em Repetir." IDRETRY repetir_${DLL}
  Abort
  fechar_${DLL}:
  FileClose $0
  livre_${DLL}:
!macroend

Section
  !insertmacro Livre net48
  !insertmacro Livre net8
  !insertmacro Livre net10
  SetOutPath "$INSTDIR"
  File "${BUNDLE}/PackageContents.xml"
  SetOutPath "$INSTDIR\Contents\net48"
  File "${BUNDLE}/Contents/net48/InfoModel3D.Civil3D.dll"
  SetOutPath "$INSTDIR\Contents\net8"
  File "${BUNDLE}/Contents/net8/InfoModel3D.Civil3D.dll"
  SetOutPath "$INSTDIR\Contents\net10"
  File "${BUNDLE}/Contents/net10/InfoModel3D.Civil3D.dll"
  WriteUninstaller "$INSTDIR\Desinstalar.exe"
  WriteRegStr HKCU "${CHAVE}" "DisplayName" "${NOME}"
  WriteRegStr HKCU "${CHAVE}" "DisplayVersion" "0.3.0"
  WriteRegStr HKCU "${CHAVE}" "Publisher" "InfoModel 3D"
  WriteRegStr HKCU "${CHAVE}" "UninstallString" '"$INSTDIR\Desinstalar.exe"'
  WriteRegDWORD HKCU "${CHAVE}" "NoModify" 1
  WriteRegDWORD HKCU "${CHAVE}" "NoRepair" 1
SectionEnd

Section "Uninstall"
  Delete "$INSTDIR\Contents\net48\InfoModel3D.Civil3D.dll"
  Delete "$INSTDIR\Contents\net8\InfoModel3D.Civil3D.dll"
  Delete "$INSTDIR\Contents\net10\InfoModel3D.Civil3D.dll"
  Delete "$INSTDIR\PackageContents.xml"
  Delete "$INSTDIR\Desinstalar.exe"
  RMDir "$INSTDIR\Contents\net48"
  RMDir "$INSTDIR\Contents\net8"
  RMDir "$INSTDIR\Contents\net10"
  RMDir "$INSTDIR\Contents"
  RMDir "$INSTDIR"
  DeleteRegKey HKCU "${CHAVE}"
SectionEnd
