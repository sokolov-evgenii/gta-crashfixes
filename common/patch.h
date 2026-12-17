/*
 * patch.h - the few memory helpers the fixes need. Header-only, x86, MSVC.
 * MIT License - see LICENSE.
 */
#ifndef GTAFIX_PATCH_H
#define GTAFIX_PATCH_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>

/* 1 if [addr, addr+n) is readable and equals want. Never faults. */
static int patch_bytes_are(DWORD addr, const void* want, unsigned n)
{
    int same = 0;
    __try { same = memcmp((const void*)(ULONG_PTR)addr, want, n) == 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { same = 0; }
    return same;
}

/* Write n bytes at addr, whatever the page protection; restores it afterwards. */
static int patch_write(DWORD addr, const void* src, unsigned n)
{
    DWORD old;
    if (!VirtualProtect((void*)(ULONG_PTR)addr, n, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memcpy((void*)(ULONG_PTR)addr, src, n);
    VirtualProtect((void*)(ULONG_PTR)addr, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void*)(ULONG_PTR)addr, n);
    return 1;
}

/* Put `opcode rel32` (0xE8 call / 0xE9 jmp) to `to` at addr, NOP-padded to len bytes (len >= 5). */
static int patch_branch(DWORD addr, unsigned char opcode, const void* to, unsigned len)
{
    unsigned char b[16];
    LONG rel;
    unsigned i;
    if (len < 5 || len > sizeof(b)) return 0;
    rel = (LONG)((DWORD)(ULONG_PTR)to - (addr + 5));
    b[0] = opcode;
    memcpy(b + 1, &rel, 4);
    for (i = 5; i < len; i++) b[i] = 0x90;
    return patch_write(addr, b, len);
}

#endif
