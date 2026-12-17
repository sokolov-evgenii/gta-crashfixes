/*
 * SAVorbisStubFix.asi - GTA San Andreas 1.0 US
 *
 * Symptom:  the game crashes when the radio, a cutscene, a mission audio stream or a user track starts
 *           (access violation at address 0, return address 0x50250E). Typical setup: an ASI loader installed
 *           as vorbisFile.dll.
 * Cause:    an ASI loader that takes the place of vorbisFile.dll forwards the game's Ogg Vorbis calls to the
 *           original library, which it expects to find renamed as vorbisHooked.dll. Without that file its
 *           ov_* exports are `jmp [pointer]` stubs whose pointer stays 0, so every ov_* call of the game's
 *           Vorbis decoder (CAEVorbisDecoder) jumps to 0.
 * Fix:      a vectored exception handler recognises exactly this fault (execution fault at an address below
 *           0x10000, the return address of one of the decoder's seven ov_* call sites on the stack) and
 *           continues in our own cdecl implementation of that function, as if it had been called; the stack
 *           is left as it is. Our functions serve a SILENT stream of the track's real length: the open reads
 *           the Ogg headers through the game's own callbacks (channels and sample rate from the identification
 *           header, the length from the granule position of the last page), ov_read hands out zeros up to
 *           that length, and the time functions follow it. Cutscenes and missions keep their timing (a
 *           cutscene waits for its audio track to finish); only the sound is missing. The log says why, so
 *           the player can restore vorbisHooked.dll.
 *
 * Only on San Andreas 1.0 US. Nothing in the game's code is changed; the handler is the only hook.
 * MIT License - see LICENSE.
 */
#include "../../common/patch.h"
#include "../../common/fixlog.h"
#include "../../gamedetect/gamedetect.h"

/* return addresses of CAEVorbisDecoder's ov_* calls */
#define SA_OV_OPEN_RET   0x50250Eu   /* ov_open_callbacks */
#define SA_OV_CLEAR_RET  0x502428u   /* ov_clear          */
#define SA_OV_INFO_RET   0x502520u   /* ov_info           */
#define SA_OV_READ_RET   0x5024ADu   /* ov_read           */
#define SA_OV_TTOT_RET   0x502628u   /* ov_time_total     */
#define SA_OV_TTELL_RET  0x502656u   /* ov_time_tell      */
#define SA_OV_TSEEK_RET  0x50269Eu   /* ov_time_seek      */
#define OV_ENOTVORBIS    (-132)

/* libvorbisfile's public types, as far as the game uses them */
typedef struct {
    size_t (__cdecl* read_func)(void* ptr, size_t size, size_t n, void* ds);
    int    (__cdecl* seek_func)(void* ds, __int64 off, int whence);
    int    (__cdecl* close_func)(void* ds);
    long   (__cdecl* tell_func)(void* ds);
} ov_callbacks;
typedef struct { int version, channels; long rate, bitrate_upper, bitrate_nominal, bitrate_lower, bitrate_window; void* codec; } vorbis_info;

/* Our state, kept inside the game's OggVorbis_File (0x2D0 bytes, allocated by the decoder, only touched
 * through ov_* calls). */
typedef struct { unsigned magic; void* ds; int (__cdecl* close_func)(void*); vorbis_info vi; unsigned __int64 total, pos; } silent_stream;
#define SILENT_MAGIC 0x4C43534Cu

static volatile LONG g_hits = 0;

static int find_bytes(const unsigned char* b, int n, const char* pat, int pn, int backwards)
{
    int i;
    if (backwards) { for (i = n - pn; i >= 0; --i) if (!memcmp(b + i, pat, pn)) return i; }
    else           { for (i = 0; i + pn <= n; ++i) if (!memcmp(b + i, pat, pn)) return i; }
    return -1;
}

/* Channels, rate and length (samples per channel) of the Ogg Vorbis stream behind the callbacks. */
static int probe_ogg(void* ds, const ov_callbacks* cb, int* ch, long* rate, unsigned __int64* total)
{
    static unsigned char buf[65536];     /* the decoder opens one stream at a time, on its streaming thread */
    size_t n;
    int at, tn, end;
    if (!cb->read_func) return 0;
    n = cb->read_func(buf, 1, sizeof(buf), ds);
    if (n < 64 || n > sizeof(buf)) return 0;
    at = find_bytes(buf, (int)n, "\x01vorbis", 7, 0);                 /* identification header */
    if (at < 0 || at + 16 > (int)n) return 0;
    *ch = buf[at + 11];
    memcpy(rate, buf + at + 12, 4);
    if (*ch < 1 || *ch > 8 || *rate < 4000 || *rate > 192000) return 0;
    tn = (int)n;
    if (n == sizeof(buf) && cb->seek_func && cb->tell_func && cb->seek_func(ds, 0, 2) == 0) {   /* SEEK_END */
        long size = cb->tell_func(ds);
        if (size > (long)sizeof(buf)) {
            size_t m;
            if (cb->seek_func(ds, (__int64)(size - (long)sizeof(buf)), 0) != 0) return 0;
            m = cb->read_func(buf, 1, sizeof(buf), ds);
            if (m < 27 || m > sizeof(buf)) return 0;
            tn = (int)m;
        }
    }
    for (end = tn; end > 0;) {                                         /* the last page with a granule position */
        int p = find_bytes(buf, end, "OggS", 4, 1);
        if (p < 0) break;
        if (p + 14 <= tn) {
            unsigned __int64 g;
            memcpy(&g, buf + p + 6, 8);
            if (g != ~0ull) { *total = g; return g <= (unsigned __int64)*rate * 3600ull * 4ull; }
        }
        end = p;
    }
    *total = 0;                          /* no page end found: an empty track rather than a stuck one */
    return 1;
}

static int __cdecl my_ov_open_callbacks(void* ds, void* vf, const char* initial, long ibytes, ov_callbacks cb)
{
    silent_stream* s = (silent_stream*)vf;
    int ch = 0; long rate = 0; unsigned __int64 total = 0;
    (void)initial; (void)ibytes;
    if (!s) return OV_ENOTVORBIS;
    memset(s, 0, sizeof(*s));
    if (!probe_ogg(ds, &cb, &ch, &rate, &total)) return OV_ENOTVORBIS;
    s->magic = SILENT_MAGIC; s->ds = ds; s->close_func = cb.close_func;
    s->vi.channels = ch; s->vi.rate = rate; s->total = total; s->pos = 0;
    if (InterlockedIncrement(&g_hits) <= 4)
        fixlog("vorbisFile.dll forwards to nothing (an ASI loader in its place without the original saved as "
               "vorbisHooked.dll) - this audio stream plays as %u s of silence, the game goes on", (unsigned)(total / (unsigned)rate));
    return 0;
}

static int __cdecl my_ov_clear(void* vf)
{
    silent_stream* s = (silent_stream*)vf;
    if (s && s->magic == SILENT_MAGIC) {
        if (s->close_func) s->close_func(s->ds);    /* libvorbisfile's ov_clear closes the datasource too */
        memset(s, 0, sizeof(*s));
    }
    return 0;
}

static void* __cdecl my_ov_info(void* vf, int link)
{
    silent_stream* s = (silent_stream*)vf;
    (void)link;
    return (s && s->magic == SILENT_MAGIC) ? (void*)&s->vi : NULL;
}

static long __cdecl my_ov_read(void* vf, char* buf, int len, int big, int word, int sgned, int* bitstream)
{
    silent_stream* s = (silent_stream*)vf;
    unsigned frame;
    unsigned __int64 left, want;
    (void)big; (void)word; (void)sgned;
    if (bitstream) *bitstream = 0;
    if (!s || s->magic != SILENT_MAGIC || !buf || len <= 0) return 0;
    frame = (unsigned)s->vi.channels * 2u;
    left = s->total > s->pos ? s->total - s->pos : 0;
    want = (unsigned)len / frame;
    if (want > left) want = left;
    if (!want) return 0;                             /* end of the track */
    memset(buf, 0, (size_t)(want * frame));
    s->pos += want;
    return (long)(want * frame);
}

static double __cdecl my_ov_time_total(void* vf, int link)
{
    silent_stream* s = (silent_stream*)vf;
    (void)link;
    return (s && s->magic == SILENT_MAGIC && s->vi.rate) ? (double)s->total / (double)s->vi.rate : -1.0;
}

static double __cdecl my_ov_time_tell(void* vf)
{
    silent_stream* s = (silent_stream*)vf;
    return (s && s->magic == SILENT_MAGIC && s->vi.rate) ? (double)s->pos / (double)s->vi.rate : -1.0;
}

static int __cdecl my_ov_time_seek(void* vf, double t)
{
    silent_stream* s = (silent_stream*)vf;
    unsigned __int64 p;
    if (!s || s->magic != SILENT_MAGIC || t < 0) return -1;
    p = (unsigned __int64)(t * (double)s->vi.rate);
    s->pos = p > s->total ? s->total : p;
    return 0;
}

static const struct { DWORD ret; const void* fn; } k_sites[] = {
    { SA_OV_OPEN_RET,  (const void*)my_ov_open_callbacks },
    { SA_OV_CLEAR_RET, (const void*)my_ov_clear },
    { SA_OV_INFO_RET,  (const void*)my_ov_info },
    { SA_OV_READ_RET,  (const void*)my_ov_read },
    { SA_OV_TTOT_RET,  (const void*)my_ov_time_total },
    { SA_OV_TTELL_RET, (const void*)my_ov_time_tell },
    { SA_OV_TSEEK_RET, (const void*)my_ov_time_seek },
};

static LONG WINAPI on_exception(EXCEPTION_POINTERS* ep)
{
    EXCEPTION_RECORD* er = ep->ExceptionRecord;
    CONTEXT* c = ep->ContextRecord;
    DWORD ret = 0;
    unsigned i;
    if (er->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || er->NumberParameters < 2) return EXCEPTION_CONTINUE_SEARCH;
    if (c->Eip >= 0x10000u || (DWORD)er->ExceptionInformation[1] != c->Eip) return EXCEPTION_CONTINUE_SEARCH;
    __try { ret = *(volatile DWORD*)(ULONG_PTR)c->Esp; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return EXCEPTION_CONTINUE_SEARCH; }
    for (i = 0; i < sizeof(k_sites) / sizeof(k_sites[0]); i++)
        if (k_sites[i].ret == ret) {
            c->Eip = (DWORD)(ULONG_PTR)k_sites[i].fn;     /* as if the game had called it: stack untouched */
            return EXCEPTION_CONTINUE_EXECUTION;
        }
    return EXCEPTION_CONTINUE_SEARCH;
}

/* At start-up: say so in the log if the ov_open_callbacks import already leads to an empty forward. */
static void check_import(void)
{
    DWORD fn = 0, target = 1;
    char path[MAX_PATH] = "?";
    HMODULE m;
    __try {
        const volatile unsigned char* b;
        fn = *(volatile DWORD*)(ULONG_PTR)0x85835Cu;              /* the import slot in 1.0 US */
        b = (const volatile unsigned char*)(ULONG_PTR)fn;
        if (!fn) target = 0;
        else if (b[0] == 0xFF && b[1] == 0x25) target = **(volatile DWORD* volatile*)(ULONG_PTR)(fn + 2);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    if (target) return;
    m = GetModuleHandleA("vorbisFile.dll");
    if (m) GetModuleFileNameA(m, path, MAX_PATH);
    fixlog("%s forwards ov_open_callbacks to nothing (vorbisHooked.dll missing?) - audio streams will play as silence", path);
}

static void install(void)
{
    static const unsigned char call_op = 0xE8;     /* every site is a direct call (to the import thunk) */
    gd_info gi;
    unsigned i;
    if (!gd_detect_self(&gi) || gi.build != GD_SA_10US || gi.how != GD_HOW_CODE || !gi.confirmed) return;
    for (i = 0; i < sizeof(k_sites) / sizeof(k_sites[0]); i++)
        if (!patch_bytes_are(k_sites[i].ret - 5, &call_op, 1)) {
            fixlog("not installed: the audio decoder is not the stock San Andreas 1.0 US code");
            return;
        }
    if (AddVectoredExceptionHandler(1, on_exception)) {
        fixlog("installed (San Andreas 1.0 US)");
        check_import();
    }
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
