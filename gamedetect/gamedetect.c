/*
 * gamedetect - see gamedetect.h. MIT License - see LICENSE.
 *
 * Where the numbers come from: the start-up probe addresses for III / VC / SA are the same ones the
 * open-source plugin-sdk uses (shared/GameVersion.cpp); the rest (second witnesses, entry points of
 * packed builds, section names) was collected from real game copies. No game code is copied here: each
 * probe is one dword or one short string compared at a known address.
 */
#include "gamedetect.h"
#include <string.h>

/* ------------------------------------------------------------------------------------------------ */
/* Tables                                                                                           */
/* ------------------------------------------------------------------------------------------------ */

/* 1) The build's C runtime start. SA: `mov edi, 0x94` at start+0xC (the OSVERSIONINFO size).
 *    III / VC: `push ebp; mov ebp, esp; push ebx` at start. SA Steam: its own pair. First hit wins. */
typedef struct { gd_build build; uint32_t va; uint32_t dword; } gd_probe;
static const gd_probe k_probes[] = {
    { GD_SA_10US,    0x82457Cu, 0x000094BFu },
    { GD_SA_10EU,    0x8245BCu, 0x000094BFu },
    { GD_SA_101US,   0x8252FCu, 0x000094BFu },
    { GD_SA_101EU,   0x82533Cu, 0x000094BFu },
    { GD_SA_STEAM,   0x858D51u, 0x3539F633u },
    { GD_SA_STEAM,   0x858C61u, 0x3539F633u },
    { GD_VC_10,      0x667BF0u, 0x53E58955u },
    { GD_VC_11,      0x667C40u, 0x53E58955u },
    { GD_VC_STEAM,   0x666BA0u, 0x53E58955u },
    { GD_III_10,     0x5C1E70u, 0x53E58955u },
    { GD_III_11,     0x5C2130u, 0x53E58955u },
    { GD_III_STEAM,  0x5C6FD0u, 0x53E58955u },
};

/* 2) A second, independent witness: a data string at its address in that build. Data rather than code,
 *    because by the time a plugin looks another plugin may already have hooked any function prologue. */
typedef struct { gd_build build; uint32_t va; const char* text; unsigned n; } gd_witness;
static const gd_witness k_witness[] = {
    { GD_SA_10US,   0x858BE4u, "CollisionFiles",   15 },
    { GD_VC_10,     0x6DB994u, "models\\gta3.img", 16 },
    { GD_VC_11,     0x6DB984u, "models\\gta3.img", 16 },
    { GD_VC_STEAM,  0x6DA97Cu, "models\\gta3.img", 16 },
    { GD_III_10,    0x618284u, "models\\gta3.img", 16 },
    { GD_III_11,    0x61794Cu, "models\\gta3.img", 16 },
};

/* 3) Entry points (RVA). Used only to NAME a build whose code is not readable yet. */
typedef struct { uint32_t ep; gd_build build; gd_variant variant; } gd_entry;
static const gd_entry k_entries[] = {
    { 0x424570u, GD_SA_10US,   GD_VAR_PLAIN   },
    { 0xEFFE40u, GD_SA_10US,   GD_VAR_SECUROM },
    { 0x4245B0u, GD_SA_10EU,   GD_VAR_PLAIN   },
    { 0x4252F0u, GD_SA_101US,  GD_VAR_PLAIN   },
    { 0x425330u, GD_SA_101EU,  GD_VAR_PLAIN   },
    { 0x458EA8u, GD_SA_STEAM,  GD_VAR_PLAIN   },
    { 0x458DB8u, GD_SA_STEAM,  GD_VAR_PLAIN   },
    { 0x267BF0u, GD_VC_10,     GD_VAR_PLAIN   },
    { 0x267C40u, GD_VC_11,     GD_VAR_PLAIN   },
    { 0x266BA0u, GD_VC_STEAM,  GD_VAR_PLAIN   },
    { 0x6402EDu, GD_VC_STEAM,  GD_VAR_PACKED  },
    { 0x1C1E70u, GD_III_10,    GD_VAR_PLAIN   },
    { 0x1C2130u, GD_III_11,    GD_VAR_PLAIN   },
    { 0x1C6FD0u, GD_III_STEAM, GD_VAR_PLAIN   },
    { 0x585240u, GD_III_11,    GD_VAR_PACKED  },   /* UPX over III 1.1 */
};

/* The canonical start (RVA) of each build: an entry point elsewhere means a stub runs first. */
static uint32_t canonical_ep(gd_build b)
{
    switch (b) {
    case GD_SA_10US:  return 0x424570u;  case GD_SA_10EU:  return 0x4245B0u;
    case GD_SA_101US: return 0x4252F0u;  case GD_SA_101EU: return 0x425330u;
    case GD_VC_10:    return 0x267BF0u;  case GD_VC_11:    return 0x267C40u;  case GD_VC_STEAM:  return 0x266BA0u;
    case GD_III_10:   return 0x1C1E70u;  case GD_III_11:   return 0x1C2130u;  case GD_III_STEAM: return 0x1C6FD0u;
    default:          return 0;
    }
}

/* ------------------------------------------------------------------------------------------------ */
/* Names                                                                                            */
/* ------------------------------------------------------------------------------------------------ */

const char* gd_build_name(gd_build b)
{
    switch (b) {
    case GD_III_10:     return "iii-1.0";
    case GD_III_11:     return "iii-1.1";
    case GD_III_STEAM:  return "iii-steam";
    case GD_VC_10:      return "vc-1.0";
    case GD_VC_11:      return "vc-1.1";
    case GD_VC_STEAM:   return "vc-steam";
    case GD_SA_10US:    return "sa-1.0us";
    case GD_SA_10EU:    return "sa-1.0eu";
    case GD_SA_101US:   return "sa-1.01us";
    case GD_SA_101EU:   return "sa-1.01eu";
    case GD_SA_STEAM:   return "sa-steam";
    case GD_SA_RGL:     return "sa-rgl";
    case GD_V_LEGACY:   return "v-legacy";
    case GD_V_ENHANCED: return "v-enhanced";
    default:            return "unknown";
    }
}

const char* gd_game_name(gd_game g)
{
    switch (g) {
    case GD_GAME_III: return "iii";
    case GD_GAME_VC:  return "vc";
    case GD_GAME_SA:  return "sa";
    case GD_GAME_V:   return "v";
    default:          return "unknown";
    }
}

const char* gd_variant_name(gd_variant v)
{
    switch (v) {
    case GD_VAR_HOODLUM:   return "hoodlum";
    case GD_VAR_COMPACT:   return "compact";
    case GD_VAR_SECUROM:   return "securom";
    case GD_VAR_PACKED:    return "packed";
    case GD_VAR_ENCRYPTED: return "encrypted";
    default:               return "plain";
    }
}

const char* gd_how_name(gd_how h)
{
    switch (h) {
    case GD_HOW_CODE:    return "code";
    case GD_HOW_ENTRY:   return "entry";
    case GD_HOW_VERSION: return "version";
    default:             return "none";
    }
}

gd_game gd_game_of(gd_build b)
{
    if (b >= GD_III_10 && b <= GD_III_STEAM) return GD_GAME_III;
    if (b >= GD_VC_10 && b <= GD_VC_STEAM)   return GD_GAME_VC;
    if (b >= GD_SA_10US && b <= GD_SA_RGL)   return GD_GAME_SA;
    if (b == GD_V_LEGACY || b == GD_V_ENHANCED) return GD_GAME_V;
    return GD_GAME_UNKNOWN;
}

/* ------------------------------------------------------------------------------------------------ */
/* Helpers                                                                                          */
/* ------------------------------------------------------------------------------------------------ */

static uint16_t u16(const unsigned char* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t u32(const unsigned char* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

static int dword_at(gd_read_fn rd, void* ctx, uint64_t va, uint32_t want)
{
    unsigned char b[4];
    return rd(ctx, va, b, 4) && u32(b) == want;
}

static int bytes_at(gd_read_fn rd, void* ctx, uint64_t va, const char* want, unsigned n)
{
    char buf[32];
    if (n > sizeof(buf) || !rd(ctx, va, buf, n)) return 0;
    return memcmp(buf, want, n) == 0;
}

/* Section name compare, case-insensitive, 8 bytes max. */
static int sec_name_is(const unsigned char* nm, const char* s)
{
    int i;
    for (i = 0; i < 8; i++) {
        char c = (char)nm[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != s[i]) return 0;
        if (!s[i]) return 1;
    }
    return s[8] == 0;
}

/* Find UTF-16LE text (given as ASCII) in a buffer. */
static int find_utf16(const unsigned char* buf, unsigned n, const char* ascii)
{
    unsigned len = (unsigned)strlen(ascii), i, j;
    if (len * 2 > n) return 0;
    for (i = 0; i + len * 2 <= n; i += 2) {
        for (j = 0; j < len; j++) {
            char c = (char)buf[i + j * 2], w = ascii[j];
            if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
            if (w >= 'A' && w <= 'Z') w = (char)(w - 'A' + 'a');
            if (c != w || buf[i + j * 2 + 1]) break;
        }
        if (j == len) return 1;
    }
    return 0;
}

/* Read the RT_VERSION resource (first name, first language) into buf. Returns its size, 0 if none. */
static unsigned read_version_block(gd_read_fn rd, void* ctx, uint64_t base, uint32_t rsrc_rva,
                                   unsigned char* buf, unsigned cap)
{
    unsigned char dir[16], ent[8], data[16];
    uint32_t off = 0;  /* offset of the current directory from the resource root */
    unsigned level, i, n;
    if (!rsrc_rva) return 0;
    for (level = 0; level < 3; level++) {
        if (!rd(ctx, base + rsrc_rva + off, dir, 16)) return 0;
        n = (unsigned)u16(dir + 12) + u16(dir + 14);
        if (n > 512) return 0;
        for (i = 0; i < n; i++) {
            if (!rd(ctx, base + rsrc_rva + off + 16 + i * 8, ent, 8)) return 0;
            if (level == 0 && u32(ent) != 16u) continue;     /* type: RT_VERSION */
            break;                                           /* name / language: the first one */
        }
        if (i == n) return 0;
        if (level < 2) {
            if (!(u32(ent + 4) & 0x80000000u)) return 0;     /* must be a subdirectory */
            off = u32(ent + 4) & 0x7FFFFFFFu;
        } else {
            uint32_t data_rva, size;
            if (u32(ent + 4) & 0x80000000u) return 0;        /* must be a data entry */
            if (!rd(ctx, base + rsrc_rva + (u32(ent + 4) & 0x7FFFFFFFu), data, 16)) return 0;
            data_rva = u32(data); size = u32(data + 4);
            if (!size) return 0;
            if (size > cap) size = cap;
            while (size >= 64 && !rd(ctx, base + data_rva, buf, size)) size /= 2;
            return size >= 64 ? size : 0;
        }
    }
    return 0;
}

/* ------------------------------------------------------------------------------------------------ */
/* Detection                                                                                        */
/* ------------------------------------------------------------------------------------------------ */

int gd_detect(gd_read_fn rd, void* ctx, uint64_t load_base, gd_info* out)
{
    unsigned char hdr[0x1000];  /* the whole header page: e_lfanew is 0x880 on gta-vc.exe, 0xD40 on SecuROM SA */
    const unsigned char* nt;
    const unsigned char* opt;
    uint32_t lfanew, nsec, opt_size, sec_off, rsrc_rva = 0, i;
    uint64_t pref_base, base;
    int pe64;
    unsigned char ver[4096];
    unsigned vn, hdr_len;

    memset(out, 0, sizeof(*out));
    if (!rd(ctx, load_base, hdr, 0x400)) return 0;
    if (hdr[0] != 'M' || hdr[1] != 'Z') return 0;
    lfanew = u32(hdr + 0x3C);
    if (lfanew < 0x40 || lfanew > sizeof(hdr) - 0x108) return 0;
    if (rd(ctx, load_base, hdr, sizeof(hdr))) hdr_len = sizeof(hdr);
    else if (rd(ctx, load_base, hdr, lfanew + 0x108)) hdr_len = lfanew + 0x108;
    else return 0;
    nt = hdr + lfanew;
    if (nt[0] != 'P' || nt[1] != 'E' || nt[2] || nt[3]) return 0;
    out->machine = u16(nt + 4);
    nsec = u16(nt + 6);
    opt_size = u16(nt + 20);
    opt = nt + 24;
    pe64 = u16(opt) == 0x20B;
    if (!pe64 && u16(opt) != 0x10B) return 0;
    out->entry_rva = u32(opt + 16);
    if (pe64) {
        pref_base = (uint64_t)u32(opt + 24) | ((uint64_t)u32(opt + 28) << 32);
        if (opt_size >= 112 + 3 * 8) rsrc_rva = u32(opt + 112 + 2 * 8);
    } else {
        pref_base = u32(opt + 28);
        if (opt_size >= 96 + 3 * 8) rsrc_rva = u32(opt + 96 + 2 * 8);
    }
    out->size_of_image = u32(opt + 56);
    out->image_base = pref_base;
    base = load_base ? load_base : pref_base;

    /* Sections */
    sec_off = lfanew + 24 + opt_size;
    for (i = 0; i < nsec && i < 64; i++) {
        unsigned char sh[40];
        if (sec_off + i * 40 + 40 <= hdr_len) memcpy(sh, hdr + sec_off + i * 40, 40);
        else if (!rd(ctx, base + sec_off + i * 40, sh, 40)) break;
        if (sec_name_is(sh, ".hoodlum"))                                out->sections |= GD_SEC_HOODLUM;
        else if (sec_name_is(sh, ".securom"))                           out->sections |= GD_SEC_SECUROM;
        else if (sec_name_is(sh, ".rkstr"))                             out->sections |= GD_SEC_RKSTR;
        else if (sec_name_is(sh, ".dev1") || sec_name_is(sh, ".dev2"))  out->sections |= GD_SEC_DEV;
        else if (sec_name_is(sh, ".aspack") || sec_name_is(sh, ".adata") || !sh[0] ||
                 (sh[0] == 'U' && sh[1] == 'P' && sh[2] == 'X') ||
                 sec_name_is(sh, ".mpress1") || sec_name_is(sh, ".mpress2"))
            out->sections |= GD_SEC_PACKER;
    }

    /* Version resource (both architectures; III/VC/SA usually have none) */
    vn = read_version_block(rd, ctx, base, rsrc_rva, ver, sizeof(ver));
    if (vn) {
        for (i = 0; i + 52 <= vn; i += 4) {
            if (u32(ver + i) != 0xFEEF04BDu) continue;          /* VS_FIXEDFILEINFO signature */
            out->file_version[0] = u16(ver + i + 10);
            out->file_version[1] = u16(ver + i + 8);
            out->file_version[2] = u16(ver + i + 14);
            out->file_version[3] = u16(ver + i + 12);
            break;
        }
    }

    /* ---- GTA V (x64) ---- */
    if (pe64) {
        if (out->machine != 0x8664u || !vn) return 1;
        if (!find_utf16(ver, vn, "Grand Theft Auto V") && !find_utf16(ver, vn, "GTA5")) return 1;
        if (find_utf16(ver, vn, "GTA5_Enhanced")) out->build = GD_V_ENHANCED;
        else if (find_utf16(ver, vn, "GTA5.exe")) out->build = GD_V_LEGACY;
        else return 1;
        out->game = GD_GAME_V;
        out->how = GD_HOW_VERSION;        /* confirmed stays 0: there is no second witness for GTA V */
        return 1;
    }

    /* ---- III / VC / SA (x86) ---- every address below is absolute; none of these builds relocates */
    if (pref_base != 0x400000u || base != 0x400000u) return 1;

    /* a) Rockstar Games Launcher SA: named by its stub section (part of .text is ciphertext on disk). */
    if (out->sections & GD_SEC_RKSTR) {
        out->build = GD_SA_RGL; out->game = GD_GAME_SA; out->variant = GD_VAR_ENCRYPTED; out->how = GD_HOW_ENTRY;
        return 1;
    }

    /* b) The start-up code. */
    for (i = 0; i < sizeof(k_probes) / sizeof(k_probes[0]); i++) {
        if (!dword_at(rd, ctx, k_probes[i].va, k_probes[i].dword)) continue;
        out->build = k_probes[i].build;
        out->how = GD_HOW_CODE;
        break;
    }

    /* c) Not readable yet: a packer stub's final jump to a known start, else the entry point, names it. */
    if (!out->build) {
        if (out->entry_rva && out->entry_rva < out->size_of_image) {
            unsigned char stub[0x600];
            unsigned n = sizeof(stub), k;
            while (n >= 0x40 && !rd(ctx, base + out->entry_rva, stub, n)) n /= 2;
            if (n < 0x40) n = 0;
            for (k = 0; k + 5 <= n && !out->stub_jump_va; k++) {
                int b;
                uint32_t at, to;
                if (stub[k] != 0xE9) continue;
                at = (uint32_t)base + out->entry_rva + k;
                to = at + 5 + u32(stub + k + 1);
                for (b = GD_III_10; b <= GD_SA_RGL; b++) {
                    uint32_t c = canonical_ep((gd_build)b);
                    if (!c || to != (uint32_t)base + c || out->entry_rva == c) continue;
                    out->build = (gd_build)b; out->variant = GD_VAR_PACKED; out->how = GD_HOW_ENTRY; out->stub_jump_va = at;
                    break;
                }
            }
            if (out->stub_jump_va) { out->game = gd_game_of(out->build); return 1; }
        }
        for (i = 0; i < sizeof(k_entries) / sizeof(k_entries[0]); i++) {
            if (k_entries[i].ep != out->entry_rva) continue;
            out->build = k_entries[i].build;
            out->variant = k_entries[i].variant;
            out->how = GD_HOW_ENTRY;
            break;
        }
        out->game = gd_game_of(out->build);
        if (out->sections & GD_SEC_SECUROM)      out->variant = GD_VAR_SECUROM;
        else if (out->sections & GD_SEC_PACKER)  out->variant = GD_VAR_PACKED;
        else if (out->sections & GD_SEC_HOODLUM) out->variant = GD_VAR_HOODLUM;
        return 1;
    }

    out->game = gd_game_of(out->build);
    for (i = 0; i < sizeof(k_witness) / sizeof(k_witness[0]); i++)
        if (k_witness[i].build == out->build)
            out->confirmed = bytes_at(rd, ctx, k_witness[i].va, k_witness[i].text, k_witness[i].n);

    /* d) The variant */
    if (out->sections & GD_SEC_SECUROM)      out->variant = GD_VAR_SECUROM;
    else if (out->sections & GD_SEC_HOODLUM) out->variant = GD_VAR_HOODLUM;
    else if (out->sections & GD_SEC_PACKER)  out->variant = GD_VAR_PACKED;
    else if (out->build == GD_SA_10US) {
        /* No protection section: is the code in place? The first function of .text starts with
         * `push ebp; mov ebp, esp; push ebx` when it is; a crack puts a jump there. */
        out->variant = bytes_at(rd, ctx, 0x401000u, "\x55\x8B\xEC\x53", 4) ? GD_VAR_COMPACT : GD_VAR_PLAIN;
    } else {
        uint32_t c = canonical_ep(out->build);
        out->variant = (c && out->entry_rva != c) ? GD_VAR_PACKED : GD_VAR_PLAIN;
    }
    return 1;
}

/* ------------------------------------------------------------------------------------------------ */
/* Windows readers                                                                                  */
/* ------------------------------------------------------------------------------------------------ */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

/* File reader: maps virtual addresses to file offsets the way the loader maps sections. Bytes of a
 * section past its raw data read as zero, as they would in memory. */
typedef struct {
    HANDLE   f;
    uint64_t base;
    uint32_t hdr_size;
    unsigned nsec;
    struct { uint32_t va, vsize, raw, rsize; } sec[96];
} gd_file_ctx;

static int file_read_raw(HANDLE f, uint32_t off, void* out, unsigned n)
{
    LARGE_INTEGER p; DWORD got = 0;
    p.QuadPart = off;
    if (!SetFilePointerEx(f, p, NULL, FILE_BEGIN)) return 0;
    return ReadFile(f, out, n, &got, NULL) && got == n;
}

static int file_read(void* vctx, uint64_t va, void* out, unsigned n)
{
    gd_file_ctx* c = (gd_file_ctx*)vctx;
    unsigned char* o = (unsigned char*)out;
    uint64_t rva64;
    uint32_t rva;
    unsigned i;
    if (va < c->base) return 0;
    rva64 = va - c->base;
    if (rva64 > 0xFFFFFFFFull) return 0;
    rva = (uint32_t)rva64;
    if (rva < c->hdr_size) {                          /* the header page: file bytes, then zeros */
        uint32_t from_file = c->hdr_size - rva < n ? c->hdr_size - rva : n;
        if (!file_read_raw(c->f, rva, o, from_file)) return 0;
        memset(o + from_file, 0, n - from_file);
        return 1;
    }
    for (i = 0; i < c->nsec; i++) {
        uint32_t span = c->sec[i].vsize > c->sec[i].rsize ? c->sec[i].vsize : c->sec[i].rsize;
        uint32_t in, from_file;
        if (rva < c->sec[i].va || (uint64_t)rva + n > (uint64_t)c->sec[i].va + span) continue;
        in = rva - c->sec[i].va;
        from_file = in >= c->sec[i].rsize ? 0 : (c->sec[i].rsize - in < n ? c->sec[i].rsize - in : n);
        if (from_file && !file_read_raw(c->f, c->sec[i].raw + in, o, from_file)) return 0;
        memset(o + from_file, 0, n - from_file);
        return 1;
    }
    return 0;
}

int gd_detect_file(const wchar_t* path, gd_info* out)
{
    gd_file_ctx c;
    unsigned char h[0x1000];
    DWORD got = 0;
    uint32_t lfanew, opt_size, nsec, i;
    int ok = 0;

    memset(out, 0, sizeof(*out));
    memset(&c, 0, sizeof(c));
    c.f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (c.f == INVALID_HANDLE_VALUE) return 0;
    memset(h, 0, sizeof(h));
    if (!ReadFile(c.f, h, sizeof(h), &got, NULL) || got < 0x200 || h[0] != 'M' || h[1] != 'Z') goto done;
    lfanew = u32(h + 0x3C);
    if (lfanew < 0x40 || lfanew > sizeof(h) - 0x108 || memcmp(h + lfanew, "PE\0\0", 4)) goto done;
    nsec = u16(h + lfanew + 6);
    opt_size = u16(h + lfanew + 20);
    if (u16(h + lfanew + 24) == 0x20B)
        c.base = (uint64_t)u32(h + lfanew + 24 + 24) | ((uint64_t)u32(h + lfanew + 24 + 28) << 32);
    else
        c.base = u32(h + lfanew + 24 + 28);
    c.hdr_size = u32(h + lfanew + 24 + 60);           /* SizeOfHeaders */
    if (c.hdr_size > got) c.hdr_size = got;
    for (i = 0; i < nsec && c.nsec < sizeof(c.sec) / sizeof(c.sec[0]); i++) {
        unsigned char sh[40];
        uint32_t so = lfanew + 24 + opt_size + i * 40;
        if (so + 40 <= got) memcpy(sh, h + so, 40);
        else if (!file_read_raw(c.f, so, sh, 40)) break;
        c.sec[c.nsec].vsize = u32(sh + 8);
        c.sec[c.nsec].va    = u32(sh + 12);
        c.sec[c.nsec].rsize = u32(sh + 16);
        c.sec[c.nsec].raw   = u32(sh + 20);
        c.nsec++;
    }
    ok = gd_detect(file_read, &c, c.base, out);
done:
    CloseHandle(c.f);
    return ok;
}

/* Memory reader for the current process: a fault on any byte means "not readable". */
static int self_read(void* ctx, uint64_t va, void* out, unsigned n)
{
    int ok = 1;
    (void)ctx;
    if (va > (uint64_t)(uintptr_t)-1 - n) return 0;
    __try { memcpy(out, (const void*)(uintptr_t)va, n); }
    __except (EXCEPTION_EXECUTE_HANDLER) { ok = 0; }
    return ok;
}

int gd_detect_self(gd_info* out)
{
    return gd_detect(self_read, NULL, (uint64_t)(uintptr_t)GetModuleHandleW(NULL), out);
}
#endif /* _WIN32 */
