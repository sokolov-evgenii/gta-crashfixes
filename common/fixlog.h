/*
 * fixlog.h - a tiny log next to the plugin: <plugin name>.log, rewritten every game session, at most
 * FIXLOG_MAX_LINES lines. Only the first few events of each kind are worth writing; the callers cap them.
 * MIT License - see LICENSE.
 */
#ifndef GTAFIX_FIXLOG_H
#define GTAFIX_FIXLOG_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdarg.h>
#include <string.h>
#pragma comment(lib, "user32.lib")   /* wsprintfA */

#define FIXLOG_MAX_LINES 64

static char          g_fixlog_path[MAX_PATH];
static volatile LONG g_fixlog_lines = 0;
static volatile LONG g_fixlog_fresh = 0;

/* Call once from DllMain(DLL_PROCESS_ATTACH). */
static void fixlog_init(HMODULE self)
{
    DWORD n = GetModuleFileNameA(self, g_fixlog_path, MAX_PATH - 8);
    char* dot;
    if (!n || n >= MAX_PATH - 8) { g_fixlog_path[0] = 0; return; }
    dot = strrchr(g_fixlog_path, '.');
    if (dot && !strchr(dot, '\\')) *dot = 0;
    lstrcatA(g_fixlog_path, ".log");
}

static void fixlog(const char* fmt, ...)
{
    char line[1100];   /* wvsprintfA writes at most 1024 */
    va_list ap;
    HANDLE f;
    int len;
    DWORD w;
    SYSTEMTIME t;
    if (!g_fixlog_path[0] || InterlockedIncrement(&g_fixlog_lines) > FIXLOG_MAX_LINES) return;
    GetLocalTime(&t);
    len = wsprintfA(line, "%02u:%02u:%02u ", t.wHour, t.wMinute, t.wSecond);
    va_start(ap, fmt);
    len += wvsprintfA(line + len, fmt, ap);
    va_end(ap);
    line[len++] = '\r'; line[len++] = '\n';
    f = CreateFileA(g_fixlog_path, FILE_APPEND_DATA, FILE_SHARE_READ, NULL,
                    InterlockedExchange(&g_fixlog_fresh, 1) ? OPEN_ALWAYS : CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    WriteFile(f, line, (DWORD)len, &w, NULL);
    CloseHandle(f);
}

#endif
