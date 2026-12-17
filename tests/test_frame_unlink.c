/*
 * Unit test for SAFrameUnlinkFix: the decision "is this frame on its parent's child list?" on made-up
 * frames (no game needed). The asm stub and the patch itself can only be checked in the game.
 * MIT License - see LICENSE.
 */
#define GTAFIX_NO_DLLMAIN
#include "../fixes/SAFrameUnlinkFix/SAFrameUnlinkFix.c"
#include <stdio.h>

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); g_fail = 1; } } while (0)

#define FRAME_SIZE 0xB0
static void set_ptr(char* at, const void* p) { *(char**)at = (char*)p; }

int main(void)
{
    char* mem = (char*)VirtualAlloc(NULL, 0x10000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    char* parent = mem, *a = mem + 0x100, *b = mem + 0x200, *orphan = mem + 0x300;
    char* freed = (char*)VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);

    /* parent -> a -> b */
    set_ptr(parent + FRAME_CHILD, a);
    set_ptr(a + FRAME_NEXT, b);
    set_ptr(a + FRAME_PARENT, parent);
    set_ptr(b + FRAME_PARENT, parent);
    CHECK(frame_unlink_ok(a) == 1);                    /* first child   */
    CHECK(frame_unlink_ok(b) == 1);                    /* later child   */

    set_ptr(orphan + FRAME_PARENT, NULL);
    CHECK(frame_unlink_ok(orphan) == 1);               /* no parent: stock code */

    set_ptr(orphan + FRAME_PARENT, parent);
    CHECK(frame_unlink_ok(orphan) == 0);               /* parent does not list it */

    set_ptr(b + FRAME_NEXT, a);                        /* a -> b -> a ... */
    CHECK(frame_unlink_ok(orphan) == 0);               /* looping list */
    set_ptr(b + FRAME_NEXT, NULL);

    set_ptr(orphan + FRAME_PARENT, freed);
    VirtualFree(freed, 0, MEM_RELEASE);
    orphan[3] = 3;                                     /* on the dirty list, with unreadable links */
    set_ptr(orphan + 0x08, (void*)0x10);
    set_ptr(orphan + 0x0C, (void*)0x10);
    CHECK(frame_unlink_ok(orphan) == 0);               /* parent freed */
    CHECK((orphan[3] & 3) == 0);                       /* stale dirty bits dropped */

    printf(g_fail ? "test_frame_unlink: FAILED\n" : "test_frame_unlink: ok\n");
    return g_fail;
}
