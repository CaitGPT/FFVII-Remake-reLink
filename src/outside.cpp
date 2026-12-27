#include "outside.h"
#include "settings.h"
#include "../third_party/modbase/src/internal.h"
#include <windows.h>
#include <shobjidl.h>
#include <winhttp.h>
#include <atomic>
#include <mutex>
#include <thread>

namespace relink {
namespace {
constexpr wchar_t kRepository[] = L"CaitGPT/FFVII-Remake-reLink";
std::mutex lock;
std::wstring newer, chosen;
std::atomic<int> updates{-1};
std::atomic<bool> looking, choosing;
}  // namespace

bool Newer(const std::wstring& there, const std::wstring& here)
{
    const auto parts = [](const std::wstring& v, unsigned long* out) {
        const wchar_t* p = v.c_str();
        if (*p == L'v' || *p == L'V') ++p;
        for (int i = 0; i < 3; ++i) {
            if (!iswdigit(*p)) return i > 0;
            wchar_t* end;
            out[i] = wcstoul(p, &end, 10);
            p = *end == L'.' ? end + 1 : L"";
        }
        return true;
    };
    unsigned long a[3]{}, b[3]{};
    if (!parts(there, a) || !parts(here, b)) return false;
    for (int i = 0; i < 3; ++i) if (a[i] != b[i]) return a[i] > b[i];
    return false;
}
std::wstring Latest(const wchar_t* repository)
{
    // From System32 by its full name: some mods put a winhttp.dll of their own beside the game
    HMODULE h = LoadLibraryExW(L"winhttp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!h) return L"";
#define GET(name) const auto name = reinterpret_cast<decltype(&::name)>(GetProcAddress(h, #name))
    GET(WinHttpOpen); GET(WinHttpSetTimeouts); GET(WinHttpConnect); GET(WinHttpOpenRequest); GET(WinHttpSendRequest); GET(WinHttpReceiveResponse);
    GET(WinHttpQueryHeaders); GET(WinHttpReadData); GET(WinHttpCloseHandle);
#undef GET
    if (!WinHttpOpen || !WinHttpSetTimeouts || !WinHttpConnect || !WinHttpOpenRequest || !WinHttpSendRequest || !WinHttpReceiveResponse || !WinHttpQueryHeaders || !WinHttpReadData || !WinHttpCloseHandle) return L"";
    std::string text;
    HINTERNET session = WinHttpOpen(L"reLink", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0), server = nullptr, request = nullptr;
    if (session) { WinHttpSetTimeouts(session, 5000, 5000, 5000, 5000); server = WinHttpConnect(session, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0); }
    if (server) request = WinHttpOpenRequest(server, L"GET", (std::wstring(L"/repos/") + repository + L"/releases/latest").c_str(), nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE);
    DWORD status = 0, size = sizeof status;
    if (request && WinHttpSendRequest(request, L"Accept: application/vnd.github+json", DWORD(-1), nullptr, 0, 0, 0) && WinHttpReceiveResponse(request, nullptr) &&
        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size, nullptr) && status == 200) {
        char part[4096];
        for (DWORD got = 0; text.size() < 1 << 20 && WinHttpReadData(request, part, sizeof part, &got) && got;) text.append(part, got);
    }
    for (HINTERNET i : {request, server, session}) if (i) WinHttpCloseHandle(i);
    std::wstring version;
    try { if (!text.empty()) version = ParseJson(text).Str(L"tag_name"); } catch (const std::exception&) {}
    if (!version.empty() && (version[0] == L'v' || version[0] == L'V')) version.erase(0, 1);
    return version.size() <= 16 ? version : L"";
}
int Updates()
{
    if (updates < 0) { std::string s; ReadFile(DataFolder() + L"\\updates.txt", &s, 16); updates = !s.empty() && s[0] == '1'; }
    return updates;
}
void SetUpdates(int on)
{
    updates = on ? 1 : 0;
    MakeFolders(DataFolder());
    WriteFile(DataFolder() + L"\\updates.txt", on ? "1" : "0");
    if (on) LookForUpdate();
    else { std::lock_guard<std::mutex> hold(lock); newer.clear(); }
}
void LookForUpdate()
{
    if (!Updates() || looking.exchange(true)) return;
    std::thread([] {
        const std::wstring there = Latest(kRepository);
        rb::Log("latest version on GitHub: %s", there.empty() ? "no answer" : Utf8(there).c_str());
        if (Updates() && Newer(there, Wide(RELINK_VERSION))) { std::lock_guard<std::mutex> hold(lock); newer = there; }
        looking = false;
    }).detach();
}
std::wstring NewVersion() { std::lock_guard<std::mutex> hold(lock); return newer; }

void ChooseFolder()
{
    if (choosing.exchange(true)) return;
    HWND game = GetForegroundWindow();
    DWORD process = 0;
    GetWindowThreadProcessId(game, &process);
    if (process != GetCurrentProcessId()) game = nullptr;
    std::thread([game] {
        if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) {
            IFileOpenDialog* window = nullptr;
            IShellItem* item = nullptr;
            PWSTR path = nullptr;
            DWORD options = 0;
            if (SUCCEEDED(CoCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&window))) && SUCCEEDED(window->GetOptions(&options)) &&
                SUCCEEDED(window->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST)) && SUCCEEDED(window->Show(game)) && SUCCEEDED(window->GetResult(&item)) &&
                SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) { std::lock_guard<std::mutex> hold(lock); chosen = path; }
            if (path) CoTaskMemFree(path);
            if (item) item->Release();
            if (window) window->Release();
            CoUninitialize();
        }
        if (game) SetForegroundWindow(game);
        choosing = false;
    }).detach();
}
std::wstring ChosenFolder() { std::lock_guard<std::mutex> hold(lock); return std::exchange(chosen, {}); }
}  // namespace relink
