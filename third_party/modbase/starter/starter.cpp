// The starter: d3d9.dll beside ff7rebirth_.exe, or ff7remake_.exe. It does two things.
//   1. Stands in for Windows' own d3d9.dll, which the game loads at start: every function goes on to the real one (exports.asm).
//   2. Starts our mods: loads End\Mods\<folder>\*.mod.dll and calls RebirthModStart (include/rebirth_starter.h).
//
// Every mod's zip holds the same file, so which copy wins doesn't matter. It is meant to stay as it is. If it ever has to change, a mod
// also ships End\Mods\<folder>\RebirthStarter.<version>.dll, and whichever d3d9.dll is installed hands over to the highest version it
// finds: an old copy put back by another mod's zip can't take a newer one's work away.
//
// When: Windows loads this file before the game's code, but a DLL can't be loaded safely from there. So the starter puts a jump at the
// EXE's entry point, in memory only. Windows comes to it once every DLL is ready; the starter puts the entry point back as it was,
// starts the mods, and goes on into the game.
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include "../include/rebirth_starter.h"

static const uint32_t kVersion = 1;
static wchar_t g_win64[MAX_PATH], g_mods[MAX_PATH];
static HANDLE g_log = INVALID_HANDLE_VALUE;

static void Log(const wchar_t* format, ...)
{
    if (g_log == INVALID_HANDLE_VALUE) return;
    wchar_t line[1200];
    va_list args;
    va_start(args, format);
    int n = _vsnwprintf_s(line, _countof(line), _TRUNCATE, format, args);
    va_end(args);
    if (n < 0) n = int(wcslen(line));
    char out[3700];
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, line, n, out, sizeof(out) - 2, nullptr, nullptr);
    if (bytes <= 0) return;
    out[bytes] = '\r';
    out[bytes + 1] = '\n';
    DWORD done;
    WriteFile(g_log, out, DWORD(bytes + 2), &done, nullptr);
}

// ---- 1. Windows' own d3d9.dll ----
enum { kExports = 17 };
static const char* const kNames[kExports] = {
    "D3DPERF_BeginEvent", "D3DPERF_EndEvent", "D3DPERF_GetStatus", "D3DPERF_QueryRepeatFrame", "D3DPERF_SetMarker", "D3DPERF_SetOptions",
    "D3DPERF_SetRegion", "DebugSetLevel", "DebugSetMute", "Direct3D9EnableMaximizedWindowedModeShim", "Direct3DCreate9", "Direct3DCreate9Ex",
    "Direct3DCreate9On12", "Direct3DCreate9On12Ex", "Direct3DShaderValidatorCreate9", "PSGPError", "PSGPSampleTexture"};
static INT_PTR Missing() { return 0; }
extern "C" void* g_real[kExports] = {};
extern "C" void* ResolveReal(size_t index)   // called by exports.asm the first time each function is used
{
    static HMODULE volatile real = nullptr;
    HMODULE module = real;
    if (!module) {
        wchar_t path[MAX_PATH + 16];
        const UINT n = GetSystemDirectoryW(path, MAX_PATH);
        if (n && n < MAX_PATH) {
            wcscat_s(path, L"\\d3d9.dll");
            module = LoadLibraryW(path);
        }
        real = module;
    }
    void* address = module ? reinterpret_cast<void*>(GetProcAddress(module, kNames[index])) : nullptr;
    if (!address) address = reinterpret_cast<void*>(&Missing);
    InterlockedExchangePointer(&g_real[index], address);
    return address;
}

// ---- 2. The mods ----
static DWORD StartOne(const wchar_t* path, const RebirthStarterInfo* info, const wchar_t** step)   // 0, or the error
{
    __try {
        *step = L"load";
        HMODULE module = LoadLibraryExW(path, nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!module) return GetLastError() ? GetLastError() : 1;
        *step = L"find RebirthModStart in";
        const auto start = reinterpret_cast<RebirthModStartFn>(GetProcAddress(module, REBIRTH_MOD_START_NAME));
        if (!start) return GetLastError() ? GetLastError() : 1;
        *step = L"start";
        start(info);
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return GetExceptionCode();
    }
}

struct Folder { wchar_t name[MAX_PATH]; };
static Folder* g_folders;
static int g_folder_count;
static int __cdecl ByName(const void* a, const void* b) { return _wcsicmp(static_cast<const Folder*>(a)->name, static_cast<const Folder*>(b)->name); }

static void ListFolders()
{
    wchar_t pattern[MAX_PATH + 8];
    swprintf_s(pattern, L"%s\\*", g_mods);
    WIN32_FIND_DATAW found;
    HANDLE search = FindFirstFileW(pattern, &found);
    if (search == INVALID_HANDLE_VALUE) return;
    const int most = 1024;
    g_folders = static_cast<Folder*>(HeapAlloc(GetProcessHeap(), 0, sizeof(Folder) * most));
    if (g_folders) do {
        if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || found.cFileName[0] == L'.' || g_folder_count == most) continue;
        wcscpy_s(g_folders[g_folder_count++].name, found.cFileName);
    } while (FindNextFileW(search, &found));
    FindClose(search);
    if (g_folders) qsort(g_folders, size_t(g_folder_count), sizeof(Folder), ByName);
}

static bool HandOver()   // to the newest RebirthStarter.<version>.dll above ours; true when it has done the work
{
    wchar_t best[MAX_PATH * 3] = L"";
    unsigned best_version = kVersion;
    for (int i = 0; i < g_folder_count; ++i) {
        wchar_t pattern[MAX_PATH * 3];
        swprintf_s(pattern, L"%s\\%s\\RebirthStarter.*.dll", g_mods, g_folders[i].name);
        WIN32_FIND_DATAW found;
        HANDLE search = FindFirstFileW(pattern, &found);
        if (search == INVALID_HANDLE_VALUE) continue;
        do {
            const unsigned version = unsigned(wcstoul(found.cFileName + 15, nullptr, 10));
            if (version <= best_version) continue;
            best_version = version;
            swprintf_s(best, L"%s\\%s\\%s", g_mods, g_folders[i].name, found.cFileName);
        } while (FindNextFileW(search, &found));
        FindClose(search);
    }
    if (!best[0]) return false;
    HMODULE module = LoadLibraryW(best);
    const auto run = module ? reinterpret_cast<void (*)()>(GetProcAddress(module, "RebirthStarterRun")) : nullptr;
    if (!run) { Log(L"%s can't be used (error %lu); carrying on with version %u", best, GetLastError(), kVersion); return false; }
    Log(L"handing over to %s", best);
    if (g_log != INVALID_HANDLE_VALUE) CloseHandle(g_log);
    g_log = INVALID_HANDLE_VALUE;
    run();
    return true;
}

static void StartMods()
{
    ListFolders();
    if (g_folder_count) {
        wchar_t path[MAX_PATH + 32];
        swprintf_s(path, L"%s\\RebirthStarter.log", g_mods);
        g_log = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    }
    Log(L"Rebirth starter, version %u", kVersion);
    if (!HandOver()) {
        for (int i = 0; i < g_folder_count; ++i) {
            wchar_t folder[MAX_PATH * 2], pattern[MAX_PATH * 3];
            swprintf_s(folder, L"%s\\%s", g_mods, g_folders[i].name);
            swprintf_s(pattern, L"%s\\*.mod.dll", folder);
            WIN32_FIND_DATAW found;
            HANDLE search = FindFirstFileW(pattern, &found);
            if (search == INVALID_HANDLE_VALUE) continue;
            do {
                const size_t length = wcslen(found.cFileName);   // Windows also matches longer endings and short names
                if (length < 9 || _wcsicmp(found.cFileName + length - 8, L".mod.dll") != 0) continue;
                wchar_t path[MAX_PATH * 3];
                swprintf_s(path, L"%s\\%s", folder, found.cFileName);
                const RebirthStarterInfo info = {sizeof(info), kVersion, folder, g_win64};
                const wchar_t* step = L"";
                const ULONGLONG before = GetTickCount64();
                const DWORD error = StartOne(path, &info, &step);
                if (error) Log(L"%s\\%s: could not %s it (error 0x%08lX)", g_folders[i].name, found.cFileName, step, error);
                else Log(L"%s\\%s: started in %llu ms", g_folders[i].name, found.cFileName, GetTickCount64() - before);
            } while (FindNextFileW(search, &found));
            FindClose(search);
        }
    }
    if (g_folders) HeapFree(GetProcessHeap(), 0, g_folders);
    g_folders = nullptr;
    if (g_log != INVALID_HANDLE_VALUE) CloseHandle(g_log);
    g_log = INVALID_HANDLE_VALUE;
}

// ---- The EXE's entry point ----
typedef int(WINAPI* EntryFn)(void*);
static BYTE* g_entry;
static BYTE g_entry_bytes[14];

static bool WriteEntry(const BYTE* bytes)
{
    DWORD old;
    if (!VirtualProtect(g_entry, sizeof(g_entry_bytes), PAGE_EXECUTE_READWRITE, &old)) return false;
    memcpy(g_entry, bytes, sizeof(g_entry_bytes));
    VirtualProtect(g_entry, sizeof(g_entry_bytes), old, &old);
    FlushInstructionCache(GetCurrentProcess(), g_entry, sizeof(g_entry_bytes));
    return true;
}
static int WINAPI Entry(void* argument)
{
    WriteEntry(g_entry_bytes);   // as it was; another loader's jump, if that is what was there
    StartMods();
    SetLastError(0);
    return reinterpret_cast<EntryFn>(g_entry)(argument);
}
static void TakeEntry()
{
    BYTE* base = reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr));
    const auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    if (!nt->OptionalHeader.AddressOfEntryPoint) return;
    g_entry = base + nt->OptionalHeader.AddressOfEntryPoint;
    memcpy(g_entry_bytes, g_entry, sizeof(g_entry_bytes));
    BYTE jump[14] = {0xFF, 0x25, 0, 0, 0, 0};   // jmp [rip+0]
    const EntryFn mine = &Entry;
    memcpy(jump + 6, &mine, 8);
    WriteEntry(jump);
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID)
{
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(self);
    // Only in the game itself, and only from the folder of its EXE. Anywhere else this file is just a d3d9.dll.
    wchar_t mine[MAX_PATH], exe[MAX_PATH];
    if (!GetModuleFileNameW(self, mine, MAX_PATH) || GetLastError() == ERROR_INSUFFICIENT_BUFFER) return TRUE;
    if (!GetModuleFileNameW(nullptr, exe, MAX_PATH) || GetLastError() == ERROR_INSUFFICIENT_BUFFER) return TRUE;
    wchar_t* mine_name = wcsrchr(mine, L'\\');
    wchar_t* exe_name = wcsrchr(exe, L'\\');
    if (!mine_name || !exe_name) return TRUE;
    *mine_name = *exe_name = 0;
    if (_wcsicmp(mine, exe) != 0 || (_wcsnicmp(exe_name + 1, L"ff7rebirth", 10) != 0 && _wcsnicmp(exe_name + 1, L"ff7remake", 9) != 0)) return TRUE;
    wcscpy_s(g_win64, exe);
    wchar_t end[MAX_PATH];
    wcscpy_s(end, exe);
    for (int up = 0; up < 2; ++up) {   // End\Binaries\Win64 -> End
        wchar_t* cut = wcsrchr(end, L'\\');
        if (!cut) return TRUE;
        *cut = 0;
    }
    if (swprintf_s(g_mods, L"%s\\Mods", end) < 0) return TRUE;
    TakeEntry();
    return TRUE;
}
