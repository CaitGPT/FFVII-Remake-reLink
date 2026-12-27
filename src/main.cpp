// reLink for Remake: the start. Loaded by the starter (d3d9.dll), or by anything else that calls RebirthModStart.
#include "menu.h"
#include "mount.h"
#include "field.h"
#include "outside.h"
#include "plugins.h"
#include "../third_party/modbase/src/internal.h"
#include "../third_party/modbase/include/rebirth_starter.h"
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <thread>
#include <objbase.h>
#include <shellapi.h>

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
constexpr wchar_t kStore[] = L"RELINK_STORE";          // and what then starts the game
DWORD main_thread;                             // the game's own: it runs our start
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
// Epic's sign-in code works for one start only, so the store has to start the game. Its address, or "" for the EXE itself.
std::wstring StoreAddress()
{
    const auto plain = [](std::wstring id) { for (wchar_t c : id) if (c >= 128 || !iswalnum(c)) return std::wstring(); return id; };
    const std::wstring words = GetCommandLineW(), key = L"-epicapp=";
    if (size_t at = relink::Lower(words).find(key); at != words.npos) {
        at += key.size();
        const std::wstring id = plain(words.substr(at, words.find_first_of(L" \"", at) - at));
        if (!id.empty()) return L"com.epicgames.launcher://apps/" + id + L"?action=launch&silent=true";
    }
    wchar_t id[32];
    const DWORD n = GetEnvironmentVariableW(L"SteamAppId", id, 32);
    if (n && n < 32 && !plain(id).empty()) return std::wstring(L"steam://rungameid/") + id;
    return L"";
}
void Restart()                                 // the same EXE with the same words; it waits in our start for this one to be gone
{
    wchar_t exe[2048];
    const DWORD n = GetModuleFileNameW(nullptr, exe, 2048);
    if (!n || n >= 2048) return;
    std::wstring words = GetCommandLineW();
    const std::wstring store = StoreAddress();
    STARTUPINFOW info{sizeof(info)};
    PROCESS_INFORMATION made{};
    SetEnvironmentVariableW(kWaitFor, std::to_wstring(GetCurrentProcessId()).c_str());
    SetEnvironmentVariableW(kStore, store.empty() ? nullptr : store.c_str());
    const BOOL ok = CreateProcessW(exe, words.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &info, &made);
    SetEnvironmentVariableW(kWaitFor, nullptr);
    SetEnvironmentVariableW(kStore, nullptr);
    rb::Log("restart: %s", !ok ? "the game could not be started again" : store.empty() ? "started again, closing this one" : relink::Utf8(L"closing, then " + store).c_str());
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
    if (other) {
        if (WaitForSingleObject(other, 90000) == WAIT_TIMEOUT) ExitProcess(0);   // the player kept playing after all
        CloseHandle(other);
    }
    wchar_t store[300];
    const DWORD length = GetEnvironmentVariableW(kStore, store, 300);
    SetEnvironmentVariableW(kStore, nullptr);
    if (!length || length >= 300) return;
    Sleep(4000);                               // the store has to notice that the game has ended
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", store, nullptr, nullptr, SW_SHOWNORMAL)) > 32) ExitProcess(0);
}

relink::Browser* the_browser;
relink::Library* the_library;
std::wstring game_folder;
void Menu()
{
    const ULONGLONG t0 = GetTickCount64();
    relink::Browser& browser = *the_browser;
    const std::wstring& game = game_folder;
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
                   L"There is no Mods entry in Options. The game itself is not affected, and your mods are loaded as before.");
        return;
    }
    if (!relink::StartMenu(sites, browser)) {
        rb::Notice(L"reLink for Remake could not add its Mods entry to Options.\n\nPlease send the file reLink.log from its folder with your report.");
        return;
    }
    std::string field;
    if (relink::FindField(&field)) {
        relink::StartField(sites.select);
        browser.quick_key = relink::QuickKey; browser.set_quick_key = relink::SetQuickKey; }
    else rb::Log("no quick key in this version: %s", field.c_str());
    rb::Log("ready (%llu ms)", GetTickCount64() - t0);
}
void Run()
{
    // What reLink starts doesn't depend on the menu
    relink::first_frame = [] { relink::StartPlugins(*the_library, *the_browser, game_folder.c_str(), false); };
    if (!relink::HookFrames(main_thread)) rb::Log("the plugins can't be started in this version");
    Menu();
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
    relink::LookForUpdate();
    the_browser->Look(the_library->Where());
    Sleep(60000);
    Started();
    the_library->Good();
}
}  // namespace

extern "C" __declspec(dllexport) void RebirthModStart(const RebirthStarterInfo* info)
{
    if (!info || info->size < sizeof(RebirthStarterInfo)) return;
    main_thread = GetCurrentThreadId();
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
    static relink::Browser browser(library, std::vector<std::wstring>{where.mods, where.ue4ss[0], where.ue4ss[1]});
    the_browser = &browser; the_library = &library; game_folder = game;
    browser.choose_folder = relink::ChooseFolder; browser.chosen_folder = relink::ChosenFolder;
    browser.updates = relink::Updates; browser.set_updates = relink::SetUpdates; browser.newer = relink::NewVersion;
    relink::StartPlugins(library, browser, game_folder.c_str(), true);
    std::thread(Run).detach();
}
BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_DETACH) Started();   // the game was closed, not lost
    return TRUE;
}
