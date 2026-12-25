# SPDX-License-Identifier: GPL-2.0-or-later
#
# Debian packaging for the e200/VLE fork of QEMU.
#
# This file belongs to the e200 fork and is not an upstream QEMU file.
#
#   make deb        build qemu-system-e200 and write
#                   qemu-e200-<branch>.<git tag>[+dirty].deb
#   make deb-clean  remove the package and its staging tree (keeps the build)
#   make local-deb  the same package as "make deb", named
#                   powerpc-vle-qemu[-tag]~git<YYYYMMDD>.<commit>[.dirty].deb
#                   LOCAL_DEB_TAG selects one tag when HEAD has several
#   make local-deb-install
#                   build that package and run sudo apt install on it
#   make local-install
#                   copy qemu-system-e200 to ~/.local/bin
#   make local-uninstall
#                   remove qemu-system-e200 from ~/.local/bin
#
# These work from the source tree without a configured build: "make deb"
# and "make local-deb" configure their own build directory, $(DEB_BUILD).
#
# The package holds qemu-system-e200 and the firmware it loads. It installs
# to /opt/e200-toolchain, the prefix that holds everything for the e200:
# the powerpc-vle-llvm toolchain of the LLVM fork installs there as well.
# The emulator is $(DEB_PREFIX)/bin/qemu-system-e200 and its firmware is in
# $(DEB_PREFIX)/share/qemu. Apart from its copyright file the package puts
# nothing outside the prefix, and "dpkg -r powerpc-vle-qemu" takes out its
# own files and leaves the rest of the prefix alone.
#
# QEMU is configured with --without-default-features so that the package
# does not pick up whatever development libraries the build host happens to
# have. What is left links against glib, zlib and libfdt, and the Depends
# line is worked out from the binary with dpkg-shlibdeps.

DEB_NAME    ?= powerpc-vle-qemu
DEB_PREFIX  ?= /opt/e200-toolchain
DEB_BUILD   ?= build-deb
# The file is named after the branch and the nearest tag as "git describe"
# gives it (the deb-* release tags of CI left out), with +dirty when the
# tree has uncommitted changes. A detached HEAD, as in CI, needs DEB_BRANCH
# on the command line. A '/' in the branch or the tag becomes '-'.
# DIST_BASE is the name without the extension, so that the Windows build in
# CI can name its zip the same way ("make print-DIST_BASE").
DEB_BRANCH  ?= $(shell git -C $(SRC_PATH) rev-parse --abbrev-ref HEAD \
	2>/dev/null || echo unknown)
DEB_TAG     ?= $(shell git -C $(SRC_PATH) describe --tags --always \
	--exclude 'deb-*' 2>/dev/null || echo untagged)
DEB_DIRTY   := $(shell git -C $(SRC_PATH) diff --quiet HEAD 2>/dev/null \
	|| echo +dirty)
deb-slash   = $(subst /,-,$(1))
DIST_BASE   ?= qemu-e200-$(call deb-slash,$(DEB_BRANCH)).$(call \
	deb-slash,$(DEB_TAG))$(DEB_DIRTY)
DEB_OUT     ?= $(DIST_BASE).deb
DEB_JOBS    ?= $(shell nproc)
DEB_MAINTAINER ?= $(shell id -un) <$(shell id -un)@$(shell hostname)>
# Extra arguments for configure, e.g.
#   make deb DEB_CONFIGURE_ARGS="--enable-slirp --enable-capstone"
DEB_CONFIGURE_ARGS ?=

deb-src   := $(abspath $(SRC_PATH))
deb-build := $(abspath $(DEB_BUILD))
deb-stage := $(deb-build)/deb-root

# <qemu version>~git<commit date>.<commit>[.dirty]
deb-git-stamp := $(shell git -C $(deb-src) log -1 --date=format:%Y%m%d \
	--format=%cd.%h 2>/dev/null)
deb-git-dirty := $(shell git -C $(deb-src) diff --quiet HEAD 2>/dev/null \
	|| echo .dirty)
DEB_VERSION ?= $(shell cat $(deb-src)/VERSION)$(if \
	$(deb-git-stamp),~git$(deb-git-stamp)$(deb-git-dirty))

.PHONY: deb deb-clean local-deb local-deb-install local-install local-uninstall
deb:
	mkdir -p $(deb-build)
	cd $(deb-build) && $(deb-src)/configure \
	  --prefix=$(DEB_PREFIX) \
	  --target-list=e200-softmmu \
	  --without-default-features \
	  --enable-system --enable-tcg --enable-fdt \
	  --disable-debug-tcg --enable-strip \
	  "--with-pkgversion=$(DEB_NAME) $(DEB_VERSION)" \
	  $(DEB_CONFIGURE_ARGS)
	$(MAKE) -C $(deb-build) \
	  $(if $(filter -j%,$(MAKEFLAGS)),,-j$(DEB_JOBS))
	rm -rf $(deb-stage)
	$(MAKE) -C $(deb-build) install DESTDIR=$(deb-stage)
	install -D -m 644 $(deb-src)/COPYING \
	  $(deb-stage)/usr/share/doc/$(DEB_NAME)/copyright
	chmod -R u+rwX,go+rX,go-w $(deb-stage)
	# dpkg-shlibdeps wants a debian/control in the current directory.
	mkdir -p $(deb-build)/deb-shlibdeps/debian $(deb-stage)/DEBIAN
	touch $(deb-build)/deb-shlibdeps/debian/control
	depends=$$(cd $(deb-build)/deb-shlibdeps && \
	    dpkg-shlibdeps -O -e$(deb-stage)$(DEB_PREFIX)/bin/qemu-system-e200 \
	    | sed -n 's/^shlibs:Depends=//p') && \
	{ echo "Package: $(DEB_NAME)"; \
	  echo "Version: $(DEB_VERSION)"; \
	  echo "Architecture: $$(dpkg --print-architecture)"; \
	  echo "Maintainer: $(DEB_MAINTAINER)"; \
	  echo "Installed-Size: $$(du -sk --exclude=DEBIAN $(deb-stage) | cut -f1)"; \
	  echo "Depends: $$depends"; \
	  echo "Section: otherosfs"; \
	  echo "Priority: optional"; \
	  echo "Homepage: https://www.qemu.org/"; \
	  echo "Description: QEMU for PowerPC e200 cores with VLE"; \
	  echo " qemu-system-e200 with the NXP e200 cores, the VLE, SPE and"; \
	  echo " EFPU2 instruction sets and the devkit-mpc5744p machine for"; \
	  echo " the DEVKIT-MPC5744P board. Installed in $(DEB_PREFIX);"; \
	  echo " the emulator is $(DEB_PREFIX)/bin/qemu-system-e200."; \
	} > $(deb-stage)/DEBIAN/control
	# xz: read by every dpkg, unlike the zstd default of newer Ubuntu.
	dpkg-deb --root-owner-group -Zxz --build $(deb-stage) $(DEB_OUT)
	@echo "wrote $(DEB_OUT) ($(DEB_NAME) $(DEB_VERSION))"

deb-clean:
	rm -rf $(deb-stage) $(deb-build)/deb-shlibdeps qemu-e200-*.deb

# Same payload as "make deb". The filename comes from scripts/deb-filename.sh.
# LOCAL_DEB_TAG is separate from DEB_TAG, which "make deb" fills with git describe.
local-deb:
	$(MAKE) deb DEB_OUT="$$(DEB_TAG='$(LOCAL_DEB_TAG)' \
	  $(deb-src)/scripts/deb-filename.sh '$(deb-src)')"

local-deb-install: local-deb
	deb=$$(DEB_TAG='$(LOCAL_DEB_TAG)' \
	  $(deb-src)/scripts/deb-filename.sh '$(deb-src)') && \
	test -f "$$deb" || { echo "make local-deb-install: $$deb was not written" >&2; exit 1; } && \
	sudo apt install "./$$deb"

# Copy only the emulator. Firmware stays where the existing build put it.
local-install:
	@if [ ! -x "$(deb-build)/qemu-system-e200" ]; then \
	  mkdir -p $(deb-build) && \
	  cd $(deb-build) && $(deb-src)/configure \
	    --prefix=$(DEB_PREFIX) \
	    --target-list=e200-softmmu \
	    --without-default-features \
	    --enable-system --enable-tcg --enable-fdt \
	    --disable-debug-tcg --enable-strip \
	    "--with-pkgversion=$(DEB_NAME) $(DEB_VERSION)" \
	    $(DEB_CONFIGURE_ARGS) && \
	  $(MAKE) -C $(deb-build) \
	    $(if $(filter -j%,$(MAKEFLAGS)),,-j$(DEB_JOBS)); \
	fi
	install -D -m 755 $(deb-build)/qemu-system-e200 $(HOME)/.local/bin/qemu-system-e200

local-uninstall:
	rm -f $(HOME)/.local/bin/qemu-system-e200
