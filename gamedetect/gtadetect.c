/*
 * gtadetect - command-line front end for gamedetect.
 *
 *   gtadetect <path-to-exe> [more exes...]
 *
 * Reads each file (never runs it) and prints one line per exe, e.g.
 *   gta_sa.exe: game=sa build=sa-1.0us variant=hoodlum how=code confirmed=1 ep=00424570 ...
 * Exit code: 0 if every file was identified, 1 if any was not, 2 on usage error.
 *
 * MIT License - see LICENSE.
 */
#include <stdio.h>
#include <wchar.h>
#include "gamedetect.h"

int wmain(int argc, wchar_t** argv)
{
    int i, unknown = 0;
    if (argc < 2) {
        fwprintf(stderr, L"usage: gtadetect <exe> [exe...]\n");
        return 2;
    }
    for (i = 1; i < argc; i++) {
        gd_info gi;
        if (!gd_detect_file(argv[i], &gi)) {
            wprintf(L"%ls: not a readable PE file\n", argv[i]);
            unknown = 1;
            continue;
        }
        wprintf(L"%ls: game=%hs build=%hs variant=%hs how=%hs confirmed=%d machine=%04X ep=%08X sections=%02X",
                argv[i], gd_game_name(gi.game), gd_build_name(gi.build), gd_variant_name(gi.variant),
                gd_how_name(gi.how), gi.confirmed, gi.machine, gi.entry_rva, gi.sections);
        if (gi.file_version[0] || gi.file_version[1] || gi.file_version[2] || gi.file_version[3])
            wprintf(L" version=%u.%u.%u.%u", gi.file_version[0], gi.file_version[1], gi.file_version[2], gi.file_version[3]);
        if (gi.stub_jump_va)
            wprintf(L" stub_jump=%08llX", (unsigned long long)gi.stub_jump_va);
        wprintf(L"\n");
        if (gi.build == GD_BUILD_UNKNOWN) unknown = 1;
    }
    return unknown;
}
