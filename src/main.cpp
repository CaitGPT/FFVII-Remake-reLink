// reLink for Remake: the start. Loaded by the starter (d3d9.dll), or by anything else that calls RebirthModStart.
#include "menu.h"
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

static void Run(std::wstring game)
{
    rb::exe = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const ULONGLONG t0 = GetTickCount64();
    relink::Sites sites;
    std::string missing;
    if (!relink::FindSites(&sites, &missing)) {
        rb::Log("not found in this version of the game: %s", missing.c_str());
        rb::Notice(L"reLink for Remake does not work with this version of FINAL FANTASY VII REMAKE INTERGRADE yet.\n\n"
                   L"There is no Mods entry in Options. The game itself and your mods are not affected.");
        return;
    }
    // End\Mods\<mod>, and the mods of UE4SS
    const std::wstring end = game.substr(0, game.find_last_of(L'\\', game.find_last_of(L'\\') - 1));
    if (!relink::StartMenu(sites, {end + L"\\Mods", game + L"\\ue4ss\\Mods", game + L"\\Mods"})) {
        rb::Notice(L"reLink for Remake could not add its Mods entry to Options.\n\nPlease send the file reLink.log from its folder with your report.");
        return;
    }
    rb::Log("ready (%llu ms)", GetTickCount64() - t0);
}

extern "C" __declspec(dllexport) void RebirthModStart(const RebirthStarterInfo* info)
{
    if (!info || info->size < sizeof(RebirthStarterInfo)) return;
    rb::log_path = std::wstring(info->mod_folder) + L"\\reLink.log";
    rb::Log("reLink for Remake " RELINK_VERSION);
    // One copy per game process, whoever loads it
    CreateMutexW(nullptr, TRUE, (L"Local\\reLinkRemake." + std::to_wstring(GetCurrentProcessId())).c_str());
    if (GetLastError() == ERROR_ALREADY_EXISTS) { rb::Log("another copy is running already: this one stays off"); return; }
    std::thread(Run, std::wstring(info->game_folder)).detach();
}
BOOL WINAPI DllMain(HINSTANCE, DWORD, LPVOID) { return TRUE; }
