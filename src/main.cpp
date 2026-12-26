// reLink for Remake: the start. Loaded by the starter (d3d9.dll), or by anything else that calls RebirthModStart.
#include "menu.h"
#include "mount.h"
#include "../third_party/modbase/src/internal.h"
#include "../third_party/modbase/include/rebirth_starter.h"
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <thread>

namespace rb {
static std::wstring log_path;
void Log(const char* format, ...)
{
    static SRWLOCK lock = SRWLOCK_INIT;
    char text[2048];
    SYSTEMTIME t;
    GetLocalTime(&t);
    int n = snprintf(text, sizeof(text), "%02d:%02d:%02d.%03d ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list args;
    va_start(args, format);
    vsnprintf(text + n, sizeof(text) - size_t(n) - 2, format, args);
    va_end(args);
    n = int(strlen(text));
    text[n++] = '\r'; text[n++] = '\n';
    AcquireSRWLockExclusive(&lock);
    static HANDLE file = CreateFileW(log_path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD done;
    if (file != INVALID_HANDLE_VALUE) WriteFile(file, text, DWORD(n), &done, nullptr);
    ReleaseSRWLockExclusive(&lock);
}
void Notice(const std::wstring& text)
{
    std::thread([text] { MessageBoxW(nullptr, text.c_str(), L"reLink for Remake", MB_OK | MB_ICONINFORMATION | MB_TOPMOST | MB_SETFOREGROUND); }).detach();
}
}  // namespace rb

namespace {
constexpr wchar_t kWaitFor[] = L"RELINK_WAIT_FOR";    // set for the game we start again: the process it has to wait for
std::wstring start_mark;                       // counts starts that never got going; gone once this one has

void Started()
{
    if (!start_mark.empty()) DeleteFileW(start_mark.c_str());
}
bool TwoFailedStarts()
{
    std::string count;
    relink::ReadFile(start_mark, &count, 16);
    const int before = count.empty() ? 0 : count[0] - '0';
    if (before >= 2) { Started(); start_mark.clear(); return true; }
    relink::WriteFile(start_mark, std::to_string(before + 1));
    return false;
}
BOOL CALLBACK CloseOurs(HWND window, LPARAM)
{
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    if (process == GetCurrentProcessId() && IsWindowVisible(window) && !GetWindow(window, GW_OWNER)) PostMessageW(window, WM_CLOSE, 0, 0);
    return TRUE;
}
void Restart()                                 // the same EXE with the same words; it waits in our start for this one to be gone
{
    wchar_t exe[2048];
    const DWORD n = GetModuleFileNameW(nullptr, exe, 2048);
    if (!n || n >= 2048) return;
    std::wstring words = GetCommandLineW();
    STARTUPINFOW info{sizeof(info)};
    PROCESS_INFORMATION made{};
    SetEnvironmentVariableW(kWaitFor, std::to_wstring(GetCurrentProcessId()).c_str());
    const BOOL ok = CreateProcessW(exe, words.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &info, &made);
    SetEnvironmentVariableW(kWaitFor, nullptr);
    rb::Log("restart: %s", ok ? "started again, closing this one" : "the game could not be started again");
    if (!ok) return;
    CloseHandle(made.hThread); CloseHandle(made.hProcess);
    EnumWindows(CloseOurs, 0);
}
void WaitForTheOther()
{
    wchar_t text[16];
    const DWORD n = GetEnvironmentVariableW(kWaitFor, text, 16);
    if (!n || n >= 16) return;
    SetEnvironmentVariableW(kWaitFor, nullptr);
    HANDLE other = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(_wtoi(text)));
    if (!other) return;
    if (WaitForSingleObject(other, 90000) == WAIT_TIMEOUT) ExitProcess(0);   // the player kept playing after all
    CloseHandle(other);
}

void Run(std::wstring game, relink::Library* library, std::vector<std::wstring> places)
{
    const ULONGLONG t0 = GetTickCount64();
    static relink::Browser browser(*library, places);
    browser.restart = Restart;
    browser.game = game.substr(0, game.find(L"\\End\\"));
    browser.game = browser.game.substr(browser.game.find_last_of(L'\\') + 1);
    wchar_t exe[2048];
    if (HMODULE steam = GetModuleHandleW(L"steam_api64.dll")) browser.game += L", Steam", (void)steam;
    WIN32_FILE_ATTRIBUTE_DATA file{};
    if (GetModuleFileNameW(nullptr, exe, 2048) < 2048 && GetFileAttributesExW(exe, GetFileExInfoStandard, &file)) browser.game += L", EXE of " + std::to_wstring(file.nFileSizeLow) + L" bytes";
    relink::Sites sites;
    std::string missing;
    if (!relink::FindSites(&sites, &missing)) {
        rb::Log("not found in this version of the game: %s", missing.c_str());
        rb::Notice(L"reLink for Remake does not work with this version of FINAL FANTASY VII REMAKE INTERGRADE yet.\n\n"
                   L"There is no Mods entry in Options. The game itself and your mods are not affected.");
        return;
    }
    if (!relink::FindKeyNames(&sites)) rb::Log("some key names were not found: their shortcuts are missing");
    if (!relink::StartMenu(sites, browser)) {
        rb::Notice(L"reLink for Remake could not add its Mods entry to Options.\n\nPlease send the file reLink.log from its folder with your report.");
        return;
    }
    rb::Log("ready (%llu ms)", GetTickCount64() - t0);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
    browser.Look();
    Sleep(60000);
    Started();
}
}  // namespace

extern "C" __declspec(dllexport) void RebirthModStart(const RebirthStarterInfo* info)
{
    if (!info || info->size < sizeof(RebirthStarterInfo)) return;
    WaitForTheOther();
    const std::wstring mod = info->mod_folder, game = info->game_folder;
    rb::log_path = mod + L"\\reLink.log";
    rb::Log("reLink for Remake " RELINK_VERSION);
    // One copy per game process, whoever loads it
    CreateMutexW(nullptr, TRUE, (L"Local\\reLinkRemake." + std::to_wstring(GetCurrentProcessId())).c_str());
    if (GetLastError() == ERROR_ALREADY_EXISTS) { rb::Log("another copy is running already: this one stays off"); return; }
    rb::exe = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const ULONGLONG t0 = GetTickCount64();
    const std::wstring end = game.substr(0, game.find_last_of(L'\\', game.find_last_of(L'\\') - 1));
    // The settings are shared by every copy of the game on this computer, the loadouts belong to this one
    const std::wstring data = relink::DataPlace(game, mod);
    relink::SetDataFolder(data);
    unsigned long long h = 0xcbf29ce484222325;
    for (wchar_t c : relink::Lower(game)) h = (h ^ c) * 0x100000001b3;
    wchar_t mine[32];
    swprintf_s(mine, L"\\Installations\\%016llx", h);
    const relink::Places where{end + L"\\Content\\Paks", end + L"\\Mods", {game + L"\\ue4ss\\Mods", game + L"\\Mods"}, data + mine};
    start_mark = where.data + L"\\starting.txt";
    const bool safe = relink::MakeFolders(where.data) && TwoFailedStarts();
    static relink::Library library;
    library.Start(where, safe);
    // Here, before the game's own code runs: the first archive is mounted right after
    const bool watched = relink::WatchArchives(library);
    rb::Log("loadout %s%s, archives %s (%llu ms)", relink::Utf8(library.Current()).c_str(), safe ? ", SAFE MODE" : "", watched ? "watched" : "NOT WATCHED: on/off and load order have no effect", GetTickCount64() - t0);
    if (safe) rb::Notice(L"The game did not start twice in a row, so reLink has left your archives (.pak) out this time.\n\n"
                         L"Options > Mods: turn off the mod you added last, then restart the game.");
    std::thread(Run, game, &library, std::vector<std::wstring>{where.mods, where.ue4ss[0], where.ue4ss[1]}).detach();
}
BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_DETACH) Started();   // the game was closed, not lost
    return TRUE;
}
