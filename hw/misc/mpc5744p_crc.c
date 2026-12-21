/*
 * MPC5744P Cyclic Redundancy Check unit (CRC_0)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p).
 * Written with AI assistance; under docs/devel/code-provenance.rst it must
 * never be submitted to upstream QEMU. Plan: plans/qemu-mpc5744p.md, Q10.
 *
 * Registers (MPC5744PRM 67.5; three contexts at 0x10 * (n - 1); 8, 16
 * and 32-bit aligned accesses, 67.4.1):
 *   0x00 CRC_CFGn   32 R/W  SWAP_BYTEWISE, SWAP_BITWISE, POLYG, SWAP, INV
 *                           (67.5.1)
 *   0x04 CRC_INPn   32 R/W  every byte written is fed to the engine of
 *                           the context (67.5.2)
 *   0x08 CRC_CSTATn 32 R/W  seed and running signature (67.5.3)
 *   0x0C CRC_OUTPn  32 R    CRC_CSTATn swapped and/or inverted (67.5.4)
 * Offsets 0x30 and above are not mapped and give a transfer error (67.4.1).
 *
 * The engine shifts the data in most-significant bit first against the
 * non-reflected polynomial: x^8+x^4+x^3+x^2+1 (CRC-8 VDA CAN, SAE J1850),
 * x^16+x^12+x^5+1 (CRC-CCITT) or the CRC-32 Ethernet polynomial
 * 0x04C11DB7 (67.6). SWAP_BITWISE mirrors the whole written unit,
 * SWAP_BYTEWISE mirrors each byte of it and has lower priority (67.7.2).
 * With SWAP_BYTEWISE, SWAP and INV this gives the IEEE 802.3 CRC-32.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/host-utils.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "hw/misc/mpc5744p_crc.h"
#include "migration/vmstate.h"

#define A_CFG           0x0
#define A_INP           0x4
#define A_CSTAT         0x8
#define A_OUTP          0xC
#define CTX_STRIDE      0x10
#define MAPPED_SIZE     (CTX_STRIDE * MPC5744P_CRC_CONTEXTS)

#define CFG_INV             (1u << 0)
#define CFG_SWAP            (1u << 1)
#define CFG_POLYG_SHIFT     2
#define CFG_POLYG_MASK      (3u << CFG_POLYG_SHIFT)
#define CFG_SWAP_BITWISE    (1u << 4)
#define CFG_SWAP_BYTEWISE   (1u << 5)
#define CFG_MASK            0x0000003Fu

#define POLYG_CCITT     0
#define POLYG_CRC32     1
#define POLYG_CRC8      2

/*
 * POLYG resets to 01b when the number of contexts is even and to 00b
 * when it is odd (67.5.1); this CRC_0 has three.
 */
#define CFG_RESET   ((MPC5744P_CRC_CONTEXTS % 2 == 0) ? \
                     (POLYG_CRC32 << CFG_POLYG_SHIFT) : 0)

static unsigned crc_polyg(uint32_t cfg)
{
    return (cfg & CFG_POLYG_MASK) >> CFG_POLYG_SHIFT;
}

/* Width of the signature, 0 for the reserved POLYG 11b */
static unsigned crc_width(unsigned polyg)
{
    switch (polyg) {
    case POLYG_CCITT:
        return 16;
    case POLYG_CRC32:
        return 32;
    case POLYG_CRC8:
        return 8;
    default:
        return 0;
    }
}

static uint32_t crc_poly(unsigned polyg)
{
    switch (polyg) {
    case POLYG_CCITT:
        return 0x1021;
    case POLYG_CRC32:
        return 0x04C11DB7;
    default:
        return 0x1D;
    }
}

static uint32_t crc_wmask(unsigned width)
{
    return width == 32 ? 0xFFFFFFFFu : (1u << width) - 1;
}

/* Mirror each byte of the @nbits wide @data */
static uint32_t crc_mirror_bytes(uint32_t data, unsigned nbits)
{
    uint32_t out = 0;
    unsigned i;

    for (i = 0; i < nbits; i += 8) {
        out |= (uint32_t)revbit8(data >> i) << i;
    }
    return out;
}

/* Feed @nbits of @data (right-aligned) to the engine of context @n */
static void crc_feed(MPC5744PCRCState *s, unsigned n, uint32_t data,
                     unsigned nbits)
{
    uint32_t cfg = s->cfg[n];
    unsigned polyg = crc_polyg(cfg);
    unsigned width = crc_width(polyg);
    uint32_t poly, top, crc;
    int i;

    if (!width) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-crc: CRC_CFG%u POLYG is "
                      "reserved, CRC_INP%u write ignored\n", n + 1, n + 1);
        return;
    }

    if (cfg & CFG_SWAP_BITWISE) {
        data = revbit32(data) >> (32 - nbits);
    } else if (cfg & CFG_SWAP_BYTEWISE) {
        if (polyg == POLYG_CRC8) {
            qemu_log_mask(LOG_UNIMP, "mpc5744p-crc: SWAP_BYTEWISE with "
                          "CRC-8 is undocumented, applied as for CRC-16\n");
        }
        data = crc_mirror_bytes(data, nbits);
    }

    poly = crc_poly(polyg);
    top = 1u << (width - 1);
    crc = s->cstat[n] & crc_wmask(width);
    for (i = nbits - 1; i >= 0; i--) {
        bool fb = !!(crc & top) ^ ((data >> i) & 1);

        crc = (crc << 1) & crc_wmask(width);
        if (fb) {
            crc ^= poly;
        }
    }
    s->cstat[n] = crc;
}

static uint32_t crc_outp(MPC5744PCRCState *s, unsigned n)
{
    uint32_t cfg = s->cfg[n];
    unsigned width = crc_width(crc_polyg(cfg));
    uint32_t out = s->cstat[n];
    uint32_t mask;

    if (!width) {
        return out;
    }
    mask = crc_wmask(width);
    if (cfg & CFG_SWAP) {
        out = (out & ~mask) | (revbit32(out & mask) >> (32 - width));
    }
    if (cfg & CFG_INV) {
        out ^= mask;
    }
    return out;
}

static uint32_t crc_reg(MPC5744PCRCState *s, unsigned n, hwaddr reg)
{
    switch (reg) {
    case A_CFG:
        return s->cfg[n];
    case A_INP:
        return s->inp[n];
    case A_CSTAT:
        return s->cstat[n];
    default:
        return crc_outp(s, n);
    }
}

static MemTxResult crc_read(void *opaque, hwaddr addr, uint64_t *data,
                            unsigned size, MemTxAttrs attrs)
{
    MPC5744PCRCState *s = opaque;
    unsigned shift = (4 - (addr & 3) - size) * 8;

    if (addr >= MAPPED_SIZE) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-crc: read of unmapped "
                      "offset 0x%" HWADDR_PRIx "\n", addr);
        return MEMTX_DECODE_ERROR;
    }
    *data = extract32(crc_reg(s, addr / CTX_STRIDE, addr & 0xC),
                      shift, size * 8);
    return MEMTX_OK;
}

static MemTxResult crc_write(void *opaque, hwaddr addr, uint64_t val,
                             unsigned size, MemTxAttrs attrs)
{
    MPC5744PCRCState *s = opaque;
    unsigned n = addr / CTX_STRIDE;
    unsigned shift = (4 - (addr & 3) - size) * 8;
    unsigned nbits = size * 8;

    if (addr >= MAPPED_SIZE) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-crc: write to unmapped "
                      "offset 0x%" HWADDR_PRIx "\n", addr);
        return MEMTX_DECODE_ERROR;
    }

    switch (addr & 0xC) {
    case A_CFG:
        s->cfg[n] = deposit32(s->cfg[n], shift, nbits, val) & CFG_MASK;
        break;
    case A_INP:
        s->inp[n] = deposit32(s->inp[n], shift, nbits, val);
        crc_feed(s, n, val, nbits);
        break;
    case A_CSTAT:
        s->cstat[n] = deposit32(s->cstat[n], shift, nbits, val);
        break;
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-crc: write to read-only "
                      "CRC_OUTP%u\n", n + 1);
        break;
    }
    return MEMTX_OK;
}

static const MemoryRegionOps crc_ops = {
    .read_with_attrs = crc_read,
    .write_with_attrs = crc_write,
    .endianness = DEVICE_BIG_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
        .unaligned = false,
    },
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void crc_reset(DeviceState *dev)
{
    MPC5744PCRCState *s = MPC5744P_CRC(dev);
    unsigned n;

    for (n = 0; n < MPC5744P_CRC_CONTEXTS; n++) {
        s->cfg[n] = CFG_RESET;
        s->inp[n] = 0;
        s->cstat[n] = 0xFFFFFFFF;
    }
}

static void crc_init(Object *obj)
{
    MPC5744PCRCState *s = MPC5744P_CRC(obj);

    memory_region_init_io(&s->mmio, obj, &crc_ops, s, TYPE_MPC5744P_CRC,
                          MPC5744P_CRC_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
}

static const VMStateDescription vmstate_crc = {
    .name = TYPE_MPC5744P_CRC,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32_ARRAY(cfg, MPC5744PCRCState, MPC5744P_CRC_CONTEXTS),
        VMSTATE_UINT32_ARRAY(inp, MPC5744PCRCState, MPC5744P_CRC_CONTEXTS),
        VMSTATE_UINT32_ARRAY(cstat, MPC5744PCRCState,
                             MPC5744P_CRC_CONTEXTS),
        VMSTATE_END_OF_LIST()
    },
};

static void crc_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->desc = "MPC5744P cyclic redundancy check unit (e200 fork)";
    dc->vmsd = &vmstate_crc;
    device_class_set_legacy_reset(dc, crc_reset);
}

static const TypeInfo crc_info = {
    .name          = TYPE_MPC5744P_CRC,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PCRCState),
    .instance_init = crc_init,
    .class_init    = crc_class_init,
};

static void crc_register_types(void)
{
    type_register_static(&crc_info);
}

type_init(crc_register_types)
