; SPDX-License-Identifier: GPL-2.0-or-later
;
; Self-extracting archive of qemu-system-e200 for Windows.
;
; This file belongs to the e200 fork and is not an upstream QEMU file.
;
; "make win" (scripts/win.mak) runs it and defines:
;   NAME     name of the package and of the folder it unpacks
;   ROOT     folder with the files to pack
;   ICON     icon of the .exe
;   OUTFILE  the .exe to write

Unicode true
SetCompressor /SOLID lzma
ManifestDPIAware true

Name "${NAME}"
OutFile "${OUTFILE}"
Icon "${ICON}"
BrandingText " "
RequestExecutionLevel user
ShowInstDetails show

; Next to the .exe unless the user, or /D=, says otherwise.
InstallDir "$EXEDIR\${NAME}"

Caption "${NAME}"
SubCaption 1 ": Folder"
SubCaption 3 ": Unpacking"
SubCaption 4 ": Done"
DirText "Unpack qemu-system-e200 and its firmware to this folder." \
        "Folder" "Browse..." "Choose the folder to unpack to:"
InstallButtonText "Unpack"
CompletedText "Done"

Page directory
Page instfiles

Section
    ClearErrors
    SetOutPath "$INSTDIR"
    File /r "${ROOT}\*"
    IfErrors 0 +2
        SetErrorLevel 2
SectionEnd
