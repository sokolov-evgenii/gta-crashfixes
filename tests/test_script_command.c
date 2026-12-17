/*
 * Unit test for SAScriptCommandFix: feeds the exception handler made-up faults (no game needed).
 * MIT License - see LICENSE.
 */
#define GTAFIX_NO_DLLMAIN
#include "../fixes/SAScriptCommandFix/SAScriptCommandFix.c"
#include <stdio.h>

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); g_fail = 1; } } while (0)

typedef struct { EXCEPTION_RECORD er; CONTEXT ctx; EXCEPTION_POINTERS ep; DWORD stack[4]; } fault;

static void make_fault(fault* f, DWORD eip, DWORD ret, DWORD ecx, DWORD esi)
{
    memset(f, 0, sizeof(*f));
    f->er.ExceptionCode = EXCEPTION_ACCESS_VIOLATION;
    f->er.NumberParameters = 2;
    f->er.ExceptionInformation[0] = 8;                 /* execute */
    f->er.ExceptionInformation[1] = eip;
    f->stack[0] = ret;
    f->stack[1] = 0x0ADC;
    f->ctx.Eip = eip; f->ctx.Ecx = ecx; f->ctx.Esi = esi;
    f->ctx.Esp = (DWORD)(ULONG_PTR)f->stack;
    f->ep.ExceptionRecord = &f->er; f->ep.ContextRecord = &f->ctx;
}

int main(void)
{
    /* a fake CRunningScript and its bytecode, above 0x10000 */
    unsigned char* mem = (unsigned char*)VirtualAlloc(NULL, 0x10000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    DWORD s = (DWORD)(ULONG_PTR)mem, code = s + 0x1000;
    fault f;
    memcpy(mem + SCRIPT_NAME, "testscr", 8);
    *(DWORD*)(mem + SCRIPT_BASE_IP) = code;
    *(DWORD*)(mem + SCRIPT_CUR_IP) = code + 6;
    *(WORD*)(mem + 0x1000 + 4) = 0x0ADC;              /* the command just read */

    /* 1. Process loop, empty slot: recovered, script frozen, `ret 4` with al = 1 */
    make_fault(&f, 0, SA_PROCESS_RET, s, s);
    CHECK(on_exception(&f.ep) == EXCEPTION_CONTINUE_EXECUTION);
    CHECK(f.ctx.Eip == SA_PROCESS_RET);
    CHECK(f.ctx.Esp == (DWORD)(ULONG_PTR)f.stack + 8);
    CHECK((f.ctx.Eax & 0xFF) == 1);
    CHECK(*(DWORD*)(mem + SCRIPT_WAKE_TIME) == 0xFFFFFFFFu);

    /* 2. ProcessOneCommand, garbage slot 0xFFFF: ecx = script, esi = command */
    *(DWORD*)(mem + SCRIPT_WAKE_TIME) = 0;
    make_fault(&f, 0xFFFF, SA_ONECMD_RET, s, 0x0ADC);
    CHECK(on_exception(&f.ep) == EXCEPTION_CONTINUE_EXECUTION);
    CHECK(f.ctx.Eip == SA_ONECMD_RET);
    CHECK(*(DWORD*)(mem + SCRIPT_WAKE_TIME) == 0xFFFFFFFFu);

    /* 3. Not ours: another return address, a fault at a real code address, a non-script ecx,
     *    esi != command in ProcessOneCommand, a read fault (address != eip) */
    make_fault(&f, 0, 0x401234, s, s);                  CHECK(on_exception(&f.ep) == EXCEPTION_CONTINUE_SEARCH);
    make_fault(&f, 0x401000, SA_PROCESS_RET, s, s);     CHECK(on_exception(&f.ep) == EXCEPTION_CONTINUE_SEARCH);
    make_fault(&f, 0, SA_PROCESS_RET, 0x1234, 0x1234);  CHECK(on_exception(&f.ep) == EXCEPTION_CONTINUE_SEARCH);
    make_fault(&f, 0, SA_PROCESS_RET, s, s + 4);        CHECK(on_exception(&f.ep) == EXCEPTION_CONTINUE_SEARCH);
    make_fault(&f, 0, SA_ONECMD_RET, s, 0x0123);        CHECK(on_exception(&f.ep) == EXCEPTION_CONTINUE_SEARCH);
    make_fault(&f, 0, SA_PROCESS_RET, s, s); f.er.ExceptionInformation[1] = 0x10;
    CHECK(on_exception(&f.ep) == EXCEPTION_CONTINUE_SEARCH);

    /* 4. Script with a broken IP: not touched */
    *(DWORD*)(mem + SCRIPT_CUR_IP) = 0;
    *(DWORD*)(mem + SCRIPT_WAKE_TIME) = 0;
    make_fault(&f, 0, SA_PROCESS_RET, s, s);
    CHECK(on_exception(&f.ep) == EXCEPTION_CONTINUE_SEARCH);
    CHECK(*(DWORD*)(mem + SCRIPT_WAKE_TIME) == 0);

    printf(g_fail ? "test_script_command: FAILED\n" : "test_script_command: ok\n");
    return g_fail;
}
