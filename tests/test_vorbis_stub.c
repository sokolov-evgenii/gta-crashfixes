/*
 * Unit test for SAVorbisStubFix: the exception handler on made-up faults, and the silent stream on a made-up
 * Ogg file (no game needed).
 * MIT License - see LICENSE.
 */
#define GTAFIX_NO_DLLMAIN
#include "../fixes/SAVorbisStubFix/SAVorbisStubFix.c"
#include <stdio.h>

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); g_fail = 1; } } while (0)

typedef struct { EXCEPTION_RECORD er; CONTEXT ctx; EXCEPTION_POINTERS ep; DWORD stack[4]; } fault;

static void make_fault(fault* f, DWORD eip, DWORD ret)
{
    memset(f, 0, sizeof(*f));
    f->er.ExceptionCode = EXCEPTION_ACCESS_VIOLATION;
    f->er.NumberParameters = 2;
    f->er.ExceptionInformation[0] = 8;
    f->er.ExceptionInformation[1] = eip;
    f->stack[0] = ret;
    f->ctx.Eip = eip;
    f->ctx.Esp = (DWORD)(ULONG_PTR)f->stack;
    f->ep.ExceptionRecord = &f->er; f->ep.ContextRecord = &f->ctx;
}

/* ---- a made-up Ogg file in memory, read through ov_callbacks ---- */
static unsigned char g_file[200000];
static long g_size, g_pos;
static int g_closed;
static size_t __cdecl mem_read(void* p, size_t sz, size_t n, void* ds)
{
    size_t want = sz * n, left = (size_t)(g_size - g_pos);
    (void)ds;
    if (want > left) want = left;
    memcpy(p, g_file + g_pos, want); g_pos += (long)want;
    return want / sz;
}
static int __cdecl mem_seek(void* ds, __int64 off, int whence)
{
    (void)ds;
    g_pos = (long)(whence == 2 ? g_size + off : whence == 1 ? g_pos + off : off);
    return 0;
}
static int __cdecl mem_close(void* ds) { (void)ds; g_closed++; return 0; }
static long __cdecl mem_tell(void* ds) { (void)ds; return g_pos; }

static void put_page(long at, unsigned __int64 granule)
{
    memcpy(g_file + at, "OggS", 4);
    memcpy(g_file + at + 6, &granule, 8);
}

static void make_ogg(long size, int ch, long rate, unsigned __int64 last_granule)
{
    memset(g_file, 0, sizeof(g_file));
    put_page(0, 0);
    memcpy(g_file + 28, "\x01vorbis", 7);
    g_file[28 + 11] = (unsigned char)ch;
    memcpy(g_file + 28 + 12, &rate, 4);
    put_page(size / 2, last_granule / 2);
    put_page(size - 4000, last_granule);
    put_page(size - 100, ~0ull);              /* a page without a granule at the very end: skipped */
    g_size = size; g_pos = 0; g_closed = 0;
}

int main(void)
{
    fault f;
    unsigned i;
    unsigned char vf[0x2D0];                  /* the game's OggVorbis_File */
    ov_callbacks cb = { mem_read, mem_seek, mem_close, mem_tell };
    char pcm[4096];
    long got, total_bytes = 0;
    int bs = -1;

    /* 1. Each of the seven call sites continues in our function, stack untouched */
    for (i = 0; i < sizeof(k_sites) / sizeof(k_sites[0]); i++) {
        make_fault(&f, 0, k_sites[i].ret);
        CHECK(on_exception(&f.ep) == EXCEPTION_CONTINUE_EXECUTION);
        CHECK(f.ctx.Eip == (DWORD)(ULONG_PTR)k_sites[i].fn);
        CHECK(f.ctx.Esp == (DWORD)(ULONG_PTR)f.stack);
    }

    /* 2. Not ours */
    make_fault(&f, 0, 0x50250Fu);             CHECK(on_exception(&f.ep) == EXCEPTION_CONTINUE_SEARCH);
    make_fault(&f, 0x502509u, SA_OV_OPEN_RET); CHECK(on_exception(&f.ep) == EXCEPTION_CONTINUE_SEARCH);
    make_fault(&f, 0, SA_OV_OPEN_RET); f.er.ExceptionCode = EXCEPTION_ILLEGAL_INSTRUCTION;
    CHECK(on_exception(&f.ep) == EXCEPTION_CONTINUE_SEARCH);

    /* 3. A stereo 44.1 kHz track of 2 s (88200 samples), file bigger than the probe buffer */
    make_ogg(150000, 2, 44100, 88200);
    CHECK(my_ov_open_callbacks(NULL, vf, NULL, 0, cb) == 0);
    CHECK(((vorbis_info*)my_ov_info(vf, -1))->channels == 2);
    CHECK(((vorbis_info*)my_ov_info(vf, -1))->rate == 44100);
    CHECK(my_ov_time_total(vf, -1) == 2.0);
    while ((got = my_ov_read(vf, pcm, sizeof(pcm), 0, 2, 1, &bs)) > 0) {
        total_bytes += got;
        CHECK(pcm[0] == 0 && pcm[got - 1] == 0);
    }
    CHECK(total_bytes == 88200L * 4);         /* 16-bit stereo */
    CHECK(bs == 0);
    CHECK(my_ov_time_tell(vf) == 2.0);
    CHECK(my_ov_time_seek(vf, 0.5) == 0 && my_ov_time_tell(vf) == 0.5);
    CHECK(my_ov_clear(vf) == 0 && g_closed == 1);
    CHECK(my_ov_info(vf, -1) == NULL);        /* cleared */

    /* 4. A short mono file (smaller than the probe buffer) */
    make_ogg(20000, 1, 22050, 22050);
    CHECK(my_ov_open_callbacks(NULL, vf, NULL, 0, cb) == 0);
    CHECK(my_ov_time_total(vf, -1) == 1.0);
    my_ov_clear(vf);

    /* 5. Not Vorbis: rejected the way libvorbisfile rejects it */
    memset(g_file, 0x55, sizeof(g_file)); g_size = 50000; g_pos = 0;
    CHECK(my_ov_open_callbacks(NULL, vf, NULL, 0, cb) == OV_ENOTVORBIS);
    CHECK(my_ov_read(vf, pcm, sizeof(pcm), 0, 2, 1, &bs) == 0);
    CHECK(my_ov_clear(vf) == 0);

    printf(g_fail ? "test_vorbis_stub: FAILED\n" : "test_vorbis_stub: ok\n");
    return g_fail;
}
