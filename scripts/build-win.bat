@rem SPDX-License-Identifier: GPL-2.0-or-later
@rem
@rem Run build-win.ps1, which Windows by default does not let PowerShell do.
@rem
@rem This file belongs to the e200 fork and is not an upstream QEMU file.
@powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0build-win.ps1" %*
