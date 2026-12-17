/*
 * VCExitCameraFix.asi - GTA Vice City 1.0
 *
 * Symptom:  the game crashes while quitting to the desktop (gta-vc.exe+DFAE3, access violation).
 * Cause:    at start-up the game registers TheCamera's destructor in its global-destructor chain with a
 *           12-byte node {next, destructor, object} at 0x703688 (object = TheCamera, 0x7E4688). On the
 *           affected machines the node's object field is overwritten while playing (it holds a small number
 *           instead of 0x7E4688). At exit the chain walker (0x645C00) calls the destructor with that bogus
 *           object and the camera's matrix destructor faults.
 * Fix:      the call from the exit path to the chain walker (0x66393F) is redirected through a stub that
 *           first checks the node and, if it was changed, puts back what the game registered. If the node's
 *           `next` field no longer points into the exe image (or to 0) it is cut to 0, so the walk ends
 *           there; everything after TheCamera in the chain is the game's own statics, and nothing is saved
 *           by them. The exit then completes normally.
 *
 * Only on Vice City 1.0, and only when the exact registration code and call bytes are present.
 * MIT License - see LICENSE.
 */
#include "../../common/patch.h"
#include "../../common/fixlog.h"
#include "../../gamedetect/gamedetect.h"

#define VC_REG_CODE     0x486EA0u   /* push 0x703688 / push 0x486F14 : TheCamera's static initializer       */
#define VC_NODE         0x703688u   /* {next, dtor, obj}                                                    */
#define VC_CAMERA_DTOR  0x486F14u
#define VC_THE_CAMERA   0x7E4688u
#define VC_EXIT_CALL    0x66393Fu   /* call <global destructor chain walker> on the exit path               */
#define VC_CHAIN_WALKER 0x645C00    /* no suffix: used in inline asm */

static DWORD g_image_lo, g_image_hi;

static void __cdecl repair_camera_node(void)
{
    volatile DWORD* n = (volatile DWORD*)(ULONG_PTR)VC_NODE;
    DWORD next, dtor, obj, old;
    int next_ok;
    __try { next = n[0]; dtor = n[1]; obj = n[2]; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    if (dtor == VC_CAMERA_DTOR && obj == VC_THE_CAMERA) return;           /* untouched: nothing to do */
    next_ok = next == 0 || (next >= g_image_lo && next < g_image_hi);
    if (!VirtualProtect((void*)(ULONG_PTR)VC_NODE, 12, PAGE_READWRITE, &old)) return;
    if (!next_ok) n[0] = 0;
    n[1] = VC_CAMERA_DTOR;
    n[2] = VC_THE_CAMERA;
    VirtualProtect((void*)(ULONG_PTR)VC_NODE, 12, old, &old);
    fixlog("TheCamera's exit node was overwritten (next=%08X dtor=%08X obj=%08X) - restored before the exit chain%s",
           next, dtor, obj, next_ok ? "" : ", chain cut after it");
}

/* Replaces the target of `call 0x645C00`: repair, then continue into the walker with the caller's
 * return address still on the stack. No register is changed. */
static __declspec(naked) void exit_chain_stub(void)
{
    __asm {
        pushfd
        pushad
        call repair_camera_node
        popad
        popfd
        push VC_CHAIN_WALKER
        ret
    }
}

static void install(void)
{
    static const unsigned char reg_code[10] = { 0x68, 0x88, 0x36, 0x70, 0x00, 0x68, 0x14, 0x6F, 0x48, 0x00 };
    static const unsigned char exit_call[5] = { 0xE8, 0xBC, 0x22, 0xFE, 0xFF };   /* call 0x645C00 */
    gd_info gi;
    IMAGE_DOS_HEADER* dos;
    IMAGE_NT_HEADERS* nt;

    if (!gd_detect_self(&gi) || gi.build != GD_VC_10 || gi.how != GD_HOW_CODE || !gi.confirmed) return;
    if (!patch_bytes_are(VC_REG_CODE, reg_code, sizeof(reg_code)) ||
        !patch_bytes_are(VC_EXIT_CALL, exit_call, sizeof(exit_call))) {
        fixlog("not installed: the code at the patch site is not the stock Vice City 1.0 code (another plugin?)");
        return;
    }
    dos = (IMAGE_DOS_HEADER*)GetModuleHandleW(NULL);
    nt = (IMAGE_NT_HEADERS*)((char*)dos + dos->e_lfanew);
    g_image_lo = (DWORD)(ULONG_PTR)dos;
    g_image_hi = g_image_lo + nt->OptionalHeader.SizeOfImage;
    if (patch_branch(VC_EXIT_CALL, 0xE8, (const void*)(ULONG_PTR)exit_chain_stub, 5))
        fixlog("installed (Vice City 1.0)");
}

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
