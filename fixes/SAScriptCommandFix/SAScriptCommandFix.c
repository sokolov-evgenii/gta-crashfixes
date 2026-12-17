/*
 * SAScriptCommandFix.asi - GTA San Andreas 1.0 US
 *
 * Symptom:  the game crashes a few seconds after loading a save (access violation at a tiny address such as
 *           0x00000000, 0x0000FFFF or 0x00000507; return address 0x469FF7 or 0x469EF7) when a CLEO script
 *           uses a command that the installed CLEO version, or a CLEO plugin the script needs, does not
 *           provide.
 * Cause:    the script interpreter calls the handler of each command through a table of function pointers:
 *             CRunningScript::Process          0x469FF5  call edx   (returns to 0x469FF7)
 *             CRunningScript::ProcessOneCommand 0x469EF5 call edx   (returns to 0x469EF7)
 *           For an unregistered command the slot is empty (0), or, for the second site, the command number
 *           indexes past the end of the game's own table and picks up garbage. The call jumps there.
 * Fix:      a vectored exception handler recognises exactly this fault (execution fault at an address below
 *           0x10000, return address one of the two sites above, ecx a script object with a sane instruction
 *           pointer) and, instead of letting the game die, stops that one script: its wake-up time is set to
 *           the maximum, so the interpreter never runs it again, and the call returns as the handler would
 *           (`ret 4`, al = 1: "stop processing this script for this frame"). The game and every other script
 *           keep running. The script name and the command number are written to SAScriptCommandFix.log so the
 *           player can see which mod needs a newer CLEO or a missing plugin.
 *
 * Only on San Andreas 1.0 US. Nothing in the game's code is changed; the handler is the only hook.
 * MIT License - see LICENSE.
 */
#include "../../common/patch.h"
#include "../../common/fixlog.h"
#include "../../gamedetect/gamedetect.h"

#define SA_PROCESS_RET     0x469FF7u   /* after `call edx` in CRunningScript::Process            */
#define SA_ONECMD_RET      0x469EF7u   /* after `call edx` in CRunningScript::ProcessOneCommand  */
#define SCRIPT_NAME        0x08u       /* CRunningScript: char name[8]       */
#define SCRIPT_BASE_IP     0x10u       /* CRunningScript: base of the script */
#define SCRIPT_CUR_IP      0x14u       /* CRunningScript: current IP         */
#define SCRIPT_WAKE_TIME   0xCCu       /* CRunningScript: wake-up time (ms)  */

static volatile LONG g_hits = 0;

/* one_cmd = 0: the Process loop (ecx == esi == script). one_cmd = 1: ProcessOneCommand (ecx = script,
 * esi = the command number just read). */
static int recover(EXCEPTION_POINTERS* ep, DWORD ret_site, int one_cmd)
{
    EXCEPTION_RECORD* er = ep->ExceptionRecord;
    CONTEXT* c = ep->ContextRecord;
    DWORD s = c->Ecx, ret = 0, base = 0, ip = 0, op = 0;
    char name[9];
    int i, frozen = 0;

    if (er->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || er->NumberParameters < 2) return 0;
    if (c->Eip >= 0x10000u || (DWORD)er->ExceptionInformation[1] != c->Eip) return 0;   /* a jump to a bad slot */
    if (s < 0x10000u || (!one_cmd && c->Esi != s)) return 0;
    memset(name, 0, sizeof(name));
    __try {
        ret  = *(volatile DWORD*)(ULONG_PTR)c->Esp;
        base = *(volatile DWORD*)(ULONG_PTR)(s + SCRIPT_BASE_IP);
        ip   = *(volatile DWORD*)(ULONG_PTR)(s + SCRIPT_CUR_IP);
        if (ip >= base + 2 && ip - base <= 0x1000000u) op = *(volatile WORD*)(ULONG_PTR)(ip - 2) & 0x7FFFu;
        for (i = 0; i < 8; i++) name[i] = *(volatile char*)(ULONG_PTR)(s + SCRIPT_NAME + i);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    if (ret != ret_site) return 0;
    if (base < 0x10000u || ip < base + 2 || ip - base > 0x1000000u) return 0;           /* not a script */
    if (one_cmd && (c->Esi & 0x7FFFu) != op) return 0;
    for (i = 0; i < 8 && name[i]; i++) if (name[i] < 32 || name[i] >= 127) name[i] = '_';
    __try {
        *(volatile DWORD*)(ULONG_PTR)(s + SCRIPT_WAKE_TIME) = 0xFFFFFFFFu;
        frozen = *(volatile DWORD*)(ULONG_PTR)(s + SCRIPT_WAKE_TIME) == 0xFFFFFFFFu;
    } __except (EXCEPTION_EXECUTE_HANDLER) { frozen = 0; }
    if (!frozen) return 0;
    c->Eip = ret;          /* the handler is __thiscall with one stack argument: return as `ret 4` */
    c->Esp += 8;
    c->Eax = 1;            /* al = 1: the interpreter stops this script for this frame */
    if (InterlockedIncrement(&g_hits) <= 16)
        fixlog("script '%s' used command %04X, which has no handler (needs a newer CLEO or a CLEO plugin) - "
               "this script was stopped, the game goes on", name, op);
    return 1;
}

static LONG WINAPI on_exception(EXCEPTION_POINTERS* ep)
{
    if (recover(ep, SA_PROCESS_RET, 0) || recover(ep, SA_ONECMD_RET, 1)) return EXCEPTION_CONTINUE_EXECUTION;
    return EXCEPTION_CONTINUE_SEARCH;
}

static void install(void)
{
    /* the two call sites: `push ecx; mov ecx, esi; call edx; test al, al` and `push esi; call edx; pop esi` */
    static const unsigned char site1[6] = { 0x51, 0x8B, 0xCE, 0xFF, 0xD2, 0x84 };
    static const unsigned char site2[4] = { 0x56, 0xFF, 0xD2, 0x5E };
    gd_info gi;
    if (!gd_detect_self(&gi) || gi.build != GD_SA_10US || gi.how != GD_HOW_CODE || !gi.confirmed) return;
    if (!patch_bytes_are(0x469FF2u, site1, sizeof(site1)) || !patch_bytes_are(0x469EF4u, site2, sizeof(site2))) {
        fixlog("not installed: the script interpreter is not the stock San Andreas 1.0 US code");
        return;
    }
    if (AddVectoredExceptionHandler(1, on_exception))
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
