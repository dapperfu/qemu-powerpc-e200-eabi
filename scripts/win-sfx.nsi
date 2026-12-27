; SPDX-License-Identifier: GPL-2.0-or-later
;
; Self-extracting .exe of qemu-system-e200 for Windows.
;
; This file belongs to the e200 fork and is not an upstream QEMU file.
;
; It unpacks into one folder and changes nothing else: no registry keys, no
; PATH entry and no administrator rights. "make win" (scripts/win.mak) runs it:
;
;   makensis -DNAME=<name> -DSTAGE=<tree> -DICON=<ico> -DOUTFILE=<exe> \
;     win-sfx.nsi
;
; The .exe takes /S to unpack without a window, and /D=<folder> as the last
; argument, unquoted, to choose the folder.

Unicode true
SetCompressor /SOLID lzma
Name "${NAME}"
OutFile "${OUTFILE}"
Icon "${ICON}"
; The folder of the e200 toolchain package, as /opt/e200-toolchain is for
; the two .deb packages.
InstallDir "C:\e200-toolchain"
RequestExecutionLevel user
; A file that cannot be written stops the extraction with a non-zero exit code.
AllowSkipFiles off
ShowInstDetails nevershow

Page directory
Page instfiles

Section
    SetOutPath "$INSTDIR"
    File /r "${STAGE}\*.*"
SectionEnd
