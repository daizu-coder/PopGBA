/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 daizu-coder */

/* ROM buffers sized to the ROM, leaving free memory (v1.3.1).
 *
 * Upstream's init_gamepak_buffer() (gba_memory.c) always mallocs
 * ROM_BUFFER_SIZE (32) blocks of 1 MiB, whatever the ROM's size, and on
 * Windows CE that memory is backed by physical RAM as soon as it is
 * allocated. On the PW-SH2/SH5 that left only 3-6 MB free, and the JIT's
 * translation cache growing during play then brought up the "Program
 * Memory is Low" screen (CE/NOTES.md).
 *
 * CE/Makefile builds the core with ROM_BUFFER_SIZE=0, so the
 * init_gamepak_buffer() inside retro_init() allocates nothing, and
 * CeRomBuffersAlloc() is called right before every retro_load_game():
 * it frees whatever the previous ROM had (memory_term()) and allocates
 * just the blocks load_gamepak_raw() will read - ceil(file size rounded
 * up to 32 KiB / 1 MiB), at least 1 (load_gamepak() reads the header
 * from gamepak_buffers[0], and the 1 MiB "mini" ROM path copies its
 * first MiB there), at most 32 (upstream's maximum; bigger ROMs page
 * from the file as before). Then it resets the ROM page LRU queue the
 * same way init_gamepak_buffer() does, for that many blocks.
 *
 * Before each block GlobalMemoryStatus() is read; if taking the block
 * would leave less than CE_ROMBUF_RESERVE_BYTES of physical memory free,
 * it stops there and the core pages the rest of the ROM from the file
 * (gamepak_must_swap(), as upstream does on the PS2 and others). Taking
 * blocks until malloc failed left 0.64 MB free with a 32 MiB ROM on the
 * PW-SH5 from CeOpener, and the load hung at "Loading...".
 *
 * No core file is changed. The queue's element type is an anonymous
 * struct in gba_memory.c, so it is redeclared here with the same layout
 * (u16 next_lru, s16 phy_rom). The 4 MiB the 1 MiB "mini" ROM path
 * mallocs later is not counted in the reserve (such a ROM leaves ~30 MB
 * free). */

#include <windows.h>
#include <stdlib.h>
#include <string.h>

#include "ce_rombuf.h"

#define CE_ROMBUF_BLOCK   (1024u * 1024u)
#define CE_ROMBUF_MAX     32u

extern unsigned char *gamepak_buffers[32];
extern unsigned int   gamepak_buffer_count;
extern unsigned short gamepak_lru_head;
extern unsigned short gamepak_lru_tail;
extern struct {
  unsigned short next_lru;
  short          phy_rom;
} gamepak_blk_queue[1024];

void memory_term(void);

unsigned CeRomBuffersBlocksFor(const wchar_t *romPath)
{
    WIN32_FILE_ATTRIBUTE_DATA fad;
    unsigned long raw;
    unsigned blocks;

    if (!romPath || !GetFileAttributesExW(romPath, GetFileExInfoStandard, &fad))
        return CE_ROMBUF_MAX; /* can't tell: same as upstream */
    if (fad.nFileSizeHigh != 0 || fad.nFileSizeLow > CE_ROMBUF_MAX * CE_ROMBUF_BLOCK)
        return CE_ROMBUF_MAX;

    raw = (fad.nFileSizeLow + 0x7FFFu) & ~0x7FFFu;   /* load_gamepak_raw()'s rounding */
    blocks = (unsigned)((raw + CE_ROMBUF_BLOCK - 1) / CE_ROMBUF_BLOCK);
    if (blocks < 1)
        blocks = 1;
    if (blocks > CE_ROMBUF_MAX)
        blocks = CE_ROMBUF_MAX;
    return blocks;
}

static unsigned long AvailPhys(void)
{
    MEMORYSTATUS ms;
    memset(&ms, 0, sizeof(ms));
    ms.dwLength = sizeof(ms);
    GlobalMemoryStatus(&ms);
    return (unsigned long)ms.dwAvailPhys;
}

int CeRomBuffersTooFew(unsigned got, unsigned want)
{
    return got < want && got < CE_ROMBUF_MIN_BLOCKS;
}

unsigned CeRomBuffersAlloc(const wchar_t *romPath, CeRomBufInfo *info)
{
    unsigned want = CeRomBuffersBlocksFor(romPath);
    unsigned i;
    unsigned long avail;
    const char *stop = "done";

    /* Previous ROM's file, buffers and mini ROM go first, so the old and
     * new buffers are never allocated at the same time. */
    memory_term();

    avail = AvailPhys();
    if (info)
        info->availBefore = avail;

    gamepak_buffer_count = 0;
    while (gamepak_buffer_count < want)
    {
        void *ptr;

        /* Keep CE_ROMBUF_RESERVE_BYTES free after this block. */
        if (avail < CE_ROMBUF_RESERVE_BYTES + CE_ROMBUF_BLOCK)
        {
            stop = "reserve";
            break;
        }
        ptr = malloc(CE_ROMBUF_BLOCK);
        if (!ptr)
        {
            stop = "malloc"; /* fewer blocks: the core pages from the file, as upstream does */
            break;
        }
        gamepak_buffers[gamepak_buffer_count++] = (unsigned char *)ptr;
        avail = AvailPhys();
    }

    /* Same as the end of init_gamepak_buffer(). */
    for (i = 0; i < 1024; i++)
    {
        gamepak_blk_queue[i].next_lru = (unsigned short)(i + 1);
        gamepak_blk_queue[i].phy_rom = -1;
    }
    gamepak_lru_head = 0;
    gamepak_lru_tail = (unsigned short)(gamepak_buffer_count ? 32 * gamepak_buffer_count - 1 : 0);

    if (info)
    {
        info->want = want;
        info->got = gamepak_buffer_count;
        info->reserve = CE_ROMBUF_RESERVE_BYTES;
        info->availAfter = avail;
        info->stop = stop;
    }
    return gamepak_buffer_count;
}
