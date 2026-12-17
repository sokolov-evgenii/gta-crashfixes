/*
 * SAFrameUnlinkFix.asi - GTA San Andreas 1.0 US
 *
 * Symptom:  a random crash while driving or flying around the map (gta_sa.exe+3F05D8, reading address 0x9C
 *           or garbage+0x9C). Not tied to any one mod.
 * Cause:    RwFrameRemoveChild (0x7F05A0) unlinks a frame from its parent by walking the parent's child
 *           list (parent+0x98, then child->next at +0x9C) until it meets the frame. It is reached from
 *           CEntity::DeleteRwObject when the renderer drops a far-away entity. In the crashing cases the
 *           frame's parent (+0x04) points at memory that was already freed and reused, so the walk reads
 *           garbage or runs off the end of a list that never held the frame.
 * Fix:      the function's first instruction is replaced by a jump to a guard that does the same walk
 *           under an exception handler first. If the frame is found (the normal case), the original code
 *           runs unchanged. If it is not (the parent does not list it, the list loops, or the parent is
 *           unreadable), the parent is left alone and the frame is detached the way the original code
 *           detaches it after a successful unlink (continue at 0x7F05FA: parent = next = 0, root = self,
 *           children re-rooted). A dirty-list link of the frame that can no longer be read is dropped
 *           together with its dirty bits.
 *
 * Only on San Andreas 1.0 US, and only when the function's prologue is the stock one.
 * MIT License - see LICENSE.
 */
#include "../../common/patch.h"
#include "../../common/fixlog.h"
#include "../../gamedetect/gamedetect.h"

#define RW_FRAME_REMOVE_CHILD  0x7F05A0u
#define RW_AFTER_PROLOGUE      0x7F05A5    /* push esi / push <lock> / call ...              */
#define RW_AFTER_UNLINK        0x7F05FA    /* parent = next = 0, root = self, re-root children */
#define RW_LOCK_OBJECT         0x8E2270 
#define RW_LOCK_CALL           0x808740 
#define FRAME_PARENT           0x04u
#define FRAME_CHILD            0x98u
#define FRAME_NEXT             0x9Cu

static volatile LONG g_hits = 0;

/* 1 = the frame is on its parent's child list (or has no parent): run the stock code.
 * 0 = detach the frame without touching the parent. */
static int __cdecl frame_unlink_ok(char* frame)
{
    int why = 0, drop_dirty = 0, i;
    DWORD parent_val = 0;
    __try {
        char* parent = *(char**)(frame + FRAME_PARENT);
        char* cur;
        parent_val = (DWORD)(ULONG_PTR)parent;
        if (!parent) return 1;
        cur = *(char**)(parent + FRAME_CHILD);
        for (i = 0; i < 65536; i++) {
            if (!cur) { why = 1; break; }
            if (cur == frame) return 1;
            cur = *(char**)(cur + FRAME_NEXT);
        }
        if (!why) why = 2;
    } __except (EXCEPTION_EXECUTE_HANDLER) { why = 3; }
    if (why == 3 && !parent_val) return 1;                 /* the frame itself is unreadable: stock code */
    __try {
        if (*(unsigned char*)(frame + 3) & 3) {            /* on the dirty list: are its links readable? */
            char* a = *(char**)(frame + 0x0C);
            char* b = *(char**)(frame + 0x08);
            volatile char* t1 = *(char* volatile*)a;
            volatile char* t2 = *(char* volatile*)(b + 4);
            (void)t1; (void)t2;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { drop_dirty = 1; }
    if (drop_dirty) {
        __try { *(unsigned char*)(frame + 3) &= 0xFC; }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    if (InterlockedIncrement(&g_hits) <= 8)
        fixlog("frame %08X: its parent %08X %s - detached without touching the parent%s",
               (DWORD)(ULONG_PTR)frame, parent_val,
               why == 1 ? "does not list it" : why == 2 ? "has a looping child list" : "is no longer readable (freed)",
               drop_dirty ? ", stale dirty-list link dropped" : "");
    return 0;
}

/* Entered by `jmp` from 0x7F05A0 with [esp] = return address, [esp+4] = the frame. */
static __declspec(naked) void frame_unlink_guard(void)
{
    __asm {
        push esi                    /* the stock prologue: push esi / mov esi, [esp+8] */
        mov  esi, [esp+8]
        pushad
        push esi
        call frame_unlink_ok
        add  esp, 4
        mov  [esp+28], eax          /* into pushad's eax slot */
        popad
        test eax, eax
        jz   detach
        push RW_AFTER_PROLOGUE      /* found: the stock code from the next instruction on */
        ret
    detach:
        push esi                    /* the stock lock call, as at 0x7F05A5 */
        push RW_LOCK_OBJECT
        mov  eax, RW_LOCK_CALL
        call eax
        add  esp, 8
        xor  edx, edx
        push RW_AFTER_UNLINK        /* skip the unlink, keep the rest of the stock detach */
        ret
    }
}

static void install(void)
{
    /* push esi / mov esi,[esp+8] / push esi / push 0x8E2270 */
    static const unsigned char prologue[11] = { 0x56, 0x8B, 0x74, 0x24, 0x08, 0x56, 0x68, 0x70, 0x22, 0x8E, 0x00 };
    gd_info gi;
    if (!gd_detect_self(&gi) || gi.build != GD_SA_10US || gi.how != GD_HOW_CODE || !gi.confirmed) return;
    if (!patch_bytes_are(RW_FRAME_REMOVE_CHILD, prologue, sizeof(prologue))) {
        fixlog("not installed: RwFrameRemoveChild is not the stock code (hooked by another plugin?)");
        return;
    }
    if (patch_branch(RW_FRAME_REMOVE_CHILD, 0xE9, (const void*)(ULONG_PTR)frame_unlink_guard, 5))
        fixlog("installed (San Andreas 1.0 US)");
}

#ifndef GTAFIX_NO_DLLMAIN   /* the unit tests include this file */
BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(self);
        fixlog_init(self);
        install();
    }
    return TRUE;
}
#endif
