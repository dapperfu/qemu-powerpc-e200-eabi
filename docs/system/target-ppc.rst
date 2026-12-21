.. _PowerPC-System-emulator:

PowerPC System emulator
-----------------------

Board-specific documentation
============================

You can get a complete list by running ``qemu-system-ppc64 --machine
help``.

In the e200 fork, the NXP e200 boards (``devkit-mpc5744p``,
``devkit-mpc5748g`` and ``e200-test``) are built into a binary of their
own, ``qemu-system-e200``, and not into ``qemu-system-ppc``.

..
   This table of contents should be kept sorted alphabetically
   by the title text of each file, which isn't the same ordering
   as an alphabetical sort by filename.

.. toctree::
   :maxdepth: 1

   ppc/amigang
   ppc/devkit-mpc5744p
   ppc/e200-sil
   ppc/embedded
   ppc/powermac
   ppc/powernv
   ppc/ppce500
   ppc/prep
   ppc/pseries
