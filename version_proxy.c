#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Defined in nt_fastcol.c */
extern void nt_fastcol_win_init(void);

/* ============================================================================
 * Transparent Windows System32\version.dll Proxy
 *
 * Lazily loads the real system version.dll on first API call (never inside
 * DllMain, respecting the Windows loader lock) and forwards all 16 standard
 * VERSION.dll exports transparently on both Windows and Wine/Proton.
 * ============================================================================ */

static HMODULE g_real_version = NULL;
static INIT_ONCE g_real_version_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK load_real_version_cb(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once; (void)param; (void)ctx;
    char sysdir[MAX_PATH];
    UINT n = GetSystemDirectoryA(sysdir, sizeof(sysdir) - 16);
    if (n > 0 && n < sizeof(sysdir) - 16) {
        if (sysdir[n - 1] != '\\') {
            sysdir[n++] = '\\';
            sysdir[n] = '\0';
        }
        strcat(sysdir, "version.dll");
        g_real_version = LoadLibraryA(sysdir);
    }
    return TRUE;
}

static void *resolve_real_ver(const char *name) {
    InitOnceExecuteOnce(&g_real_version_once, load_real_version_cb, NULL, NULL);
    return g_real_version ? (void *)(uintptr_t)GetProcAddress(g_real_version, name) : NULL;
}

/* Note: using explicit typed wrappers avoids fragile naked-asm differences
 * across MinGW/GCC/Wine and guarantees proper x64 unwind info & stack alignment. */

BOOL WINAPI GetFileVersionInfoA(LPCSTR lptstrFilename, DWORD dwHandle, DWORD dwLen, LPVOID lpData) {
    typedef BOOL (WINAPI *Fn)(LPCSTR, DWORD, DWORD, LPVOID);
    static Fn fn = NULL;
    if (!fn) fn = (Fn)resolve_real_ver("GetFileVersionInfoA");
    return fn ? fn(lptstrFilename, dwHandle, dwLen, lpData) : FALSE;
}

BOOL WINAPI GetFileVersionInfoW(LPCWSTR lptstrFilename, DWORD dwHandle, DWORD dwLen, LPVOID lpData) {
    typedef BOOL (WINAPI *Fn)(LPCWSTR, DWORD, DWORD, LPVOID);
    static Fn fn = NULL;
    if (!fn) fn = (Fn)resolve_real_ver("GetFileVersionInfoW");
    return fn ? fn(lptstrFilename, dwHandle, dwLen, lpData) : FALSE;
}

DWORD WINAPI GetFileVersionInfoSizeA(LPCSTR lptstrFilename, LPDWORD lpdwHandle) {
    typedef DWORD (WINAPI *Fn)(LPCSTR, LPDWORD);
    static Fn fn = NULL;
    if (!fn) fn = (Fn)resolve_real_ver("GetFileVersionInfoSizeA");
    return fn ? fn(lptstrFilename, lpdwHandle) : 0;
}

DWORD WINAPI GetFileVersionInfoSizeW(LPCWSTR lptstrFilename, LPDWORD lpdwHandle) {
    typedef DWORD (WINAPI *Fn)(LPCWSTR, LPDWORD);
    static Fn fn = NULL;
    if (!fn) fn = (Fn)resolve_real_ver("GetFileVersionInfoSizeW");
    return fn ? fn(lptstrFilename, lpdwHandle) : 0;
}

BOOL WINAPI GetFileVersionInfoExA(DWORD dwFlags, LPCSTR lpwstrFilename, DWORD dwHandle, DWORD dwLen, LPVOID lpData) {
    typedef BOOL (WINAPI *Fn)(DWORD, LPCSTR, DWORD, DWORD, LPVOID);
    static Fn fn = NULL;
    if (!fn) fn = (Fn)resolve_real_ver("GetFileVersionInfoExA");
    return fn ? fn(dwFlags, lpwstrFilename, dwHandle, dwLen, lpData) : FALSE;
}

BOOL WINAPI GetFileVersionInfoExW(DWORD dwFlags, LPCWSTR lpwstrFilename, DWORD dwHandle, DWORD dwLen, LPVOID lpData) {
    typedef BOOL (WINAPI *Fn)(DWORD, LPCWSTR, DWORD, DWORD, LPVOID);
    static Fn fn = NULL;
    if (!fn) fn = (Fn)resolve_real_ver("GetFileVersionInfoExW");
    return fn ? fn(dwFlags, lpwstrFilename, dwHandle, dwLen, lpData) : FALSE;
}

DWORD WINAPI GetFileVersionInfoSizeExA(DWORD dwFlags, LPCSTR lpwstrFilename, LPDWORD lpdwHandle) {
    typedef DWORD (WINAPI *Fn)(DWORD, LPCSTR, LPDWORD);
    static Fn fn = NULL;
    if (!fn) fn = (Fn)resolve_real_ver("GetFileVersionInfoSizeExA");
    return fn ? fn(dwFlags, lpwstrFilename, lpdwHandle) : 0;
}

DWORD WINAPI GetFileVersionInfoSizeExW(DWORD dwFlags, LPCWSTR lpwstrFilename, LPDWORD lpdwHandle) {
    typedef DWORD (WINAPI *Fn)(DWORD, LPCWSTR, LPDWORD);
    static Fn fn = NULL;
    if (!fn) fn = (Fn)resolve_real_ver("GetFileVersionInfoSizeExW");
    return fn ? fn(dwFlags, lpwstrFilename, lpdwHandle) : 0;
}

DWORD WINAPI GetFileVersionInfoByHandle(DWORD dwFlags, HANDLE hFile, LPVOID *lplpData, LPDWORD lpdwLen) {
    typedef DWORD (WINAPI *Fn)(DWORD, HANDLE, LPVOID *, LPDWORD);
    static Fn fn = NULL;
    if (!fn) fn = (Fn)resolve_real_ver("GetFileVersionInfoByHandle");
    return fn ? fn(dwFlags, hFile, lplpData, lpdwLen) : 0;
}

BOOL WINAPI VerQueryValueA(LPCVOID pBlock, LPCSTR lpSubBlock, LPVOID *lplpBuffer, PUINT puLen) {
    typedef BOOL (WINAPI *Fn)(LPCVOID, LPCSTR, LPVOID *, PUINT);
    static Fn fn = NULL;
    if (!fn) fn = (Fn)resolve_real_ver("VerQueryValueA");
    return fn ? fn(pBlock, lpSubBlock, lplpBuffer, puLen) : FALSE;
}

BOOL WINAPI VerQueryValueW(LPCVOID pBlock, LPCWSTR lpSubBlock, LPVOID *lplpBuffer, PUINT puLen) {
    typedef BOOL (WINAPI *Fn)(LPCVOID, LPCWSTR, LPVOID *, PUINT);
    static Fn fn = NULL;
    if (!fn) fn = (Fn)resolve_real_ver("VerQueryValueW");
    return fn ? fn(pBlock, lpSubBlock, lplpBuffer, puLen) : FALSE;
}

DWORD WINAPI VerFindFileA(DWORD uFlags, LPSTR szFileName, LPSTR szWinDir, LPSTR szAppDir,
                          LPSTR szCurDir, PUINT lpuCurDirLen, LPSTR szDestDir, PUINT lpuDestDirLen) {
    typedef DWORD (WINAPI *Fn)(DWORD, LPSTR, LPSTR, LPSTR, LPSTR, PUINT, LPSTR, PUINT);
    static Fn fn = NULL;
    if (!fn) fn = (Fn)resolve_real_ver("VerFindFileA");
    return fn ? fn(uFlags, szFileName, szWinDir, szAppDir, szCurDir, lpuCurDirLen, szDestDir, lpuDestDirLen) : 0;
}

DWORD WINAPI VerFindFileW(DWORD uFlags, LPWSTR szFileName, LPWSTR szWinDir, LPWSTR szAppDir,
                          LPWSTR szCurDir, PUINT lpuCurDirLen, LPWSTR szDestDir, PUINT lpuDestDirLen) {
    typedef DWORD (WINAPI *Fn)(DWORD, LPWSTR, LPWSTR, LPWSTR, LPWSTR, PUINT, LPWSTR, PUINT);
    static Fn fn = NULL;
    if (!fn) fn = (Fn)resolve_real_ver("VerFindFileW");
    return fn ? fn(uFlags, szFileName, szWinDir, szAppDir, szCurDir, lpuCurDirLen, szDestDir, lpuDestDirLen) : 0;
}

DWORD WINAPI VerInstallFileA(DWORD uFlags, LPSTR szSrcFileName, LPSTR szDestFileName,
                             LPSTR szSrcDir, LPSTR szDestDir, LPSTR szCurDir,
                             LPSTR szTmpFile, PUINT lpuTmpFileLen) {
    typedef DWORD (WINAPI *Fn)(DWORD, LPSTR, LPSTR, LPSTR, LPSTR, LPSTR, LPSTR, PUINT);
    static Fn fn = NULL;
    if (!fn) fn = (Fn)resolve_real_ver("VerInstallFileA");
    return fn ? fn(uFlags, szSrcFileName, szDestFileName, szSrcDir, szDestDir, szCurDir, szTmpFile, lpuTmpFileLen) : 0;
}

DWORD WINAPI VerInstallFileW(DWORD uFlags, LPWSTR szSrcFileName, LPWSTR szDestFileName,
                             LPWSTR szSrcDir, LPWSTR szDestDir, LPWSTR szCurDir,
                             LPWSTR szTmpFile, PUINT lpuTmpFileLen) {
    typedef DWORD (WINAPI *Fn)(DWORD, LPWSTR, LPWSTR, LPWSTR, LPWSTR, LPWSTR, LPWSTR, PUINT);
    static Fn fn = NULL;
    if (!fn) fn = (Fn)resolve_real_ver("VerInstallFileW");
    return fn ? fn(uFlags, szSrcFileName, szDestFileName, szSrcDir, szDestDir, szCurDir, szTmpFile, lpuTmpFileLen) : 0;
}

DWORD WINAPI VerLanguageNameA(DWORD wLang, LPSTR szLang, DWORD cchLang) {
    typedef DWORD (WINAPI *Fn)(DWORD, LPSTR, DWORD);
    static Fn fn = NULL;
    if (!fn) fn = (Fn)resolve_real_ver("VerLanguageNameA");
    return fn ? fn(wLang, szLang, cchLang) : 0;
}

DWORD WINAPI VerLanguageNameW(DWORD wLang, LPWSTR szLang, DWORD cchLang) {
    typedef DWORD (WINAPI *Fn)(DWORD, LPWSTR, DWORD);
    static Fn fn = NULL;
    if (!fn) fn = (Fn)resolve_real_ver("VerLanguageNameW");
    return fn ? fn(wLang, szLang, cchLang) : 0;
}

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved) {
    (void)lpvReserved;
    if (fdwReason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinstDLL);
        nt_fastcol_win_init();
    }
    return TRUE;
}
