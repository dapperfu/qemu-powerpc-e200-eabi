# SPDX-License-Identifier: GPL-2.0-or-later
#
# Windows packaging for the e200/VLE fork of QEMU.
#
# This file belongs to the e200 fork and is not an upstream QEMU file.
#
#   make win        build qemu-system-e200.exe and write the self-extracting
#                   qemu-e200-<branch>.<git tag>[+dirty].exe
#   make win-clean  remove the package and its staging trees (keeps the build)
#
# Run them in an MSYS2 UCRT64 shell. The packages they need are
#
#   pacman -S --needed diffutils git grep make sed \
#     mingw-w64-ucrt-x86_64-{binutils,dtc,gcc,glib2,ninja} \
#     mingw-w64-ucrt-x86_64-{nsis,pkgconf,python,zlib}
#
# The file has the name of the .deb: DIST_BASE comes from scripts/deb.mak,
# and so do DEB_BRANCH and the version. The configure options are those of
# "make deb" too, and so is the layout: bin/qemu-system-e200.exe, with the
# DLLs it needs beside it, and share/qemu. The default folder is
# C:\e200-toolchain, where the package of the LLVM fork unpacks as well. Any
# other folder will do: QEMU finds its firmware relative to the executable.
#
# The .exe unpacks and does nothing else: no administrator rights, no
# registry keys, no uninstaller. It asks for the folder, and
# "qemu-e200-....exe /S /D=C:\some\folder" unpacks without asking.

WIN_PREFIX  ?= C:/e200-toolchain
WIN_BUILD   ?= build-win
WIN_OUT     ?= $(DIST_BASE).exe
WIN_JOBS    ?= $(shell nproc)
# Extra arguments for configure, as DEB_CONFIGURE_ARGS
WIN_CONFIGURE_ARGS ?=

win-build := $(abspath $(WIN_BUILD))

.PHONY: win win-clean
win:
	@test -n "$$MINGW_PREFIX" || { \
	  echo "make win: run this in an MSYS2 UCRT64 shell" >&2; exit 1; }
	@command -v makensis > /dev/null || { \
	  echo "make win: makensis not found," \
	       "install $$MINGW_PACKAGE_PREFIX-nsis" >&2; exit 1; }
	mkdir -p $(win-build)
	cd $(win-build) && $(deb-src)/configure \
	  --prefix=$(WIN_PREFIX) --bindir=bin --with-suffix=qemu \
	  --target-list=e200-softmmu \
	  --without-default-features \
	  --enable-system --enable-tcg --enable-fdt \
	  --disable-debug-tcg --enable-strip \
	  "--with-pkgversion=$(DEB_NAME) $(DEB_VERSION)" \
	  $(WIN_CONFIGURE_ARGS)
	$(MAKE) -C $(win-build) \
	  $(if $(filter -j%,$(MAKEFLAGS)),,-j$(WIN_JOBS))
	cd $(win-build) && rm -rf ./win-stage ./win-root
	$(MAKE) -C $(win-build) install DESTDIR=$(win-build)/win-stage
	# The prefix ends up somewhere below the stage: take the folder above
	# bin, and put the DLLs the emulator needs from MSYS2 beside it.
	set -e; cd $(win-build); \
	exe=$$(find win-stage -name qemu-system-e200.exe | head -n 1); \
	test -n "$$exe"; \
	cp -r "$$(dirname "$$exe")/.." win-root; \
	dlls=$$(ldd win-root/bin/qemu-system-e200.exe | \
	  awk -v p="$$MINGW_PREFIX/" 'index($$3, p) == 1 { print $$3 }' | \
	  sort -u); \
	test -n "$$dlls"; \
	cp $$dlls win-root/bin/; \
	mkdir -p win-root/share/doc/$(DEB_NAME); \
	cp $(deb-src)/COPYING $(deb-src)/COPYING.LIB \
	  win-root/share/doc/$(DEB_NAME)/
	makensis -V2 -NOCD \
	  "-DNAME=$(DIST_BASE)" \
	  "-DSTAGE=$$(cygpath -w $(win-build)/win-root)" \
	  "-DICON=$$(cygpath -w $(deb-src)/pc-bios/qemu-nsis.ico)" \
	  "-DOUTFILE=$$(cygpath -aw "$(WIN_OUT)")" \
	  "$$(cygpath -w $(deb-src)/scripts/win-sfx.nsi)"
	@echo "wrote $(WIN_OUT) ($(DEB_NAME) $(DEB_VERSION))"

win-clean:
	test ! -d $(win-build) || \
	  { cd $(win-build) && rm -rf ./win-stage ./win-root; }
	rm -f qemu-e200-*.exe
