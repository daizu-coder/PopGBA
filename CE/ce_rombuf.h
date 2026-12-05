/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 daizu-coder */

/* ROM buffers sized to the ROM, leaving free memory - see ce_rombuf.c. */

#ifndef CE_ROMBUF_H
#define CE_ROMBUF_H

#include <wchar.h>

/* Free physical memory CeRomBuffersAlloc() leaves after its last block.
 * 10 MiB: the JIT's ROM cache grew by up to ~3 MB more during a long
 * game, and the PW-SH5 has once failed to start CeOpener again after
 * the "Program Memory is Low" screen - see CE/NOTES.md. */
#define CE_ROMBUF_RESERVE_BYTES (10u * 1024u * 1024u)
/* Fewer blocks than this (and fewer than the ROM needs): don't load. */
#define CE_ROMBUF_MIN_BLOCKS    4u

typedef struct CeRomBufInfo
{
    unsigned      want;         /* blocks the ROM needs (1..32) */
    unsigned      got;          /* blocks allocated */
    unsigned long reserve;      /* CE_ROMBUF_RESERVE_BYTES */
    unsigned long availBefore;  /* dwAvailPhys before the first block */
    unsigned long availAfter;   /* dwAvailPhys after the last block */
    const char   *stop;         /* "done", "reserve" or "malloc" */
} CeRomBufInfo;

unsigned CeRomBuffersBlocksFor(const wchar_t *romPath); /* 1..32 */
/* Frees the old ones; returns blocks got. Stops early when the next
 * block would leave less than CE_ROMBUF_RESERVE_BYTES free (the rest
 * of the ROM is then paged from the file). info may be NULL. */
unsigned CeRomBuffersAlloc(const wchar_t *romPath, CeRomBufInfo *info);
/* True when got is too few to run: fewer than the ROM needs and fewer
 * than CE_ROMBUF_MIN_BLOCKS. */
int CeRomBuffersTooFew(unsigned got, unsigned want);

#endif
