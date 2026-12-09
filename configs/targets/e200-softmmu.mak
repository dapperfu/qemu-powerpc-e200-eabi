# SPDX-License-Identifier: GPL-2.0-or-later
#
# e200 fork only, not an upstream QEMU file: qemu-system-e200, the NXP
# e200 cores and their boards, built from the 32-bit ppc target.
TARGET_ARCH=ppc
TARGET_ARCH_VARIANT=ppc
TARGET_BIG_ENDIAN=y
TARGET_XML_FILES= power-core.xml power-fpu.xml power-altivec.xml power-spe.xml
TARGET_LONG_BITS=32
