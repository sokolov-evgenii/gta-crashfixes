/*
 * gamedetect - tell which Grand Theft Auto game and which build an executable is.
 *
 * Covers GTA III, Vice City and San Andreas (x86) and GTA V Legacy / Enhanced (x64).
 *
 * III / VC / SA are identified by the code at each build's C runtime start (one dword at a fixed
 * address), backed by a second witness for the main builds (a data string at its known address), and,
 * when the code is not there yet (packed or encrypted exe), named by the PE entry point or by the
 * packer stub's final jump. GTA V builds are identified by the PE32+ version resource.
 *
 * Everything is read through a callback, so the same code works on:
 *   - an exe file on disk (gd_detect_file: sections are mapped the way the Windows loader maps them),
 *   - the running process (gd_detect_self: for an .asi plugin that must check the build before patching),
 *   - anything else you can read virtual addresses from.
 *
 * MIT License - see LICENSE.
 */
#ifndef GAMEDETECT_H
#define GAMEDETECT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Read n bytes at virtual address va into out. Return 1 if the whole range was readable, else 0. */
typedef int (*gd_read_fn)(void* ctx, uint64_t va, void* out, unsigned n);

typedef enum gd_game {
    GD_GAME_UNKNOWN = 0,
    GD_GAME_III,
    GD_GAME_VC,
    GD_GAME_SA,
    GD_GAME_V
} gd_game;

typedef enum gd_build {
    GD_BUILD_UNKNOWN = 0,
    GD_III_10, GD_III_11, GD_III_STEAM,
    GD_VC_10, GD_VC_11, GD_VC_STEAM,
    GD_SA_10US, GD_SA_10EU, GD_SA_101US, GD_SA_101EU, GD_SA_STEAM, GD_SA_RGL,
    GD_V_LEGACY, GD_V_ENHANCED,
    GD_BUILD_COUNT
} gd_build;

typedef enum gd_variant {
    GD_VAR_PLAIN = 0,    /* the build's code at its own entry point                                */
    GD_VAR_HOODLUM,      /* SA: has a .hoodlum section (code bodies moved there)                   */
    GD_VAR_COMPACT,      /* SA 1.0 US: protection sections removed, original code in place         */
    GD_VAR_SECUROM,      /* has a .securom section: the code is decrypted only at run time         */
    GD_VAR_PACKED,       /* an exe packer's stub runs first (UPX, ASPack, ...)                     */
    GD_VAR_ENCRYPTED     /* SA Rockstar Games Launcher build: part of .text encrypted on disk      */
} gd_variant;

typedef enum gd_how {
    GD_HOW_NONE = 0,     /* not identified                                                         */
    GD_HOW_CODE,         /* the build's start-up code was found at its address                     */
    GD_HOW_ENTRY,        /* only NAMED: by the entry point, a packer stub's jump or a section name */
    GD_HOW_VERSION       /* GTA V: by the version resource                                         */
} gd_how;

/* Section bits */
#define GD_SEC_HOODLUM  0x01u
#define GD_SEC_SECUROM  0x02u
#define GD_SEC_RKSTR    0x04u   /* Rockstar Games Launcher stub section                 */
#define GD_SEC_DEV      0x08u   /* .dev1 / .dev2                                         */
#define GD_SEC_PACKER   0x10u   /* .aspack / .adata / UPX* / .MPRESS* / nameless section */

typedef struct gd_info {
    gd_game    game;
    gd_build   build;
    gd_variant variant;
    gd_how     how;
    int        confirmed;      /* 1 = an independent second signature agreed (data string at its address) */
    uint16_t   machine;        /* PE machine: 0x14C x86, 0x8664 x64                                       */
    uint64_t   image_base;     /* preferred image base from the PE header                                 */
    uint32_t   entry_rva;
    uint32_t   size_of_image;
    uint32_t   sections;       /* GD_SEC_* */
    uint64_t   stub_jump_va;   /* packed exe: VA of the stub's final jump to the game's own start, else 0 */
    uint16_t   file_version[4];/* from the version resource when the exe has one, else zeros              */
} gd_info;

/* Detect from a reader. load_base is where the image is (or would be) mapped; for a file pass the
 * preferred base, or 0 to take it from the header. Returns 1 if the PE headers were readable (out is
 * filled, build may still be GD_BUILD_UNKNOWN), 0 if this is not a PE image. */
int gd_detect(gd_read_fn rd, void* ctx, uint64_t load_base, gd_info* out);

#ifdef _WIN32
/* Detect from an exe file on disk (never runs it). Returns 0 if the file cannot be read or is not PE. */
int gd_detect_file(const wchar_t* path, gd_info* out);
/* Detect the exe of the current process, from memory. */
int gd_detect_self(gd_info* out);
#endif

const char* gd_game_name(gd_game g);        /* "iii", "vc", "sa", "v", "unknown"             */
const char* gd_build_name(gd_build b);      /* "sa-1.0us", "vc-steam", "v-enhanced", ...     */
const char* gd_variant_name(gd_variant v);  /* "plain", "hoodlum", ...                        */
const char* gd_how_name(gd_how h);          /* "none", "code", "entry", "version"             */
gd_game     gd_game_of(gd_build b);

#ifdef __cplusplus
}
#endif

#endif /* GAMEDETECT_H */
