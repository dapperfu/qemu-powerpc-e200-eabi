# Default configuration for e200-softmmu
#
# SPDX-License-Identifier: GPL-2.0-or-later
#
# e200 fork only, not an upstream QEMU file. The ppc boards are
# left to qemu-system-ppc; this target builds the e200 boards.

CONFIG_E200=y

# The ppc boards that default to y:
CONFIG_PPC405=n
CONFIG_PPC440=n
CONFIG_SAM460EX=n
CONFIG_AMIGAONE=n
CONFIG_PEGASOS=n
CONFIG_PREP=n
CONFIG_MAC_OLDWORLD=n
CONFIG_MAC_NEWWORLD=n
CONFIG_E500PLAT=n
CONFIG_MPC8544DS=n
CONFIG_VIRTEX=n

# Uncomment the following lines to disable these optional devices:
# CONFIG_PCI_DEVICES=n
# CONFIG_TEST_DEVICES=n
