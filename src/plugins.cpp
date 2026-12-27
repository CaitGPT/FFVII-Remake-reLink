#include "plugins.h"
#include "../sdk/reFramework.h"
#include "../third_party/modbase/include/rebirth_starter.h"
#include "../third_party/modbase/src/internal.h"
#include <windows.h>
#include <algorithm>

namespace relink {
namespace {
Library* library;
Browser* browser;
std::wstring game_folder;

// ---- What mods can ask for ----
struct Listener { uint64_t token; std::wstring mod; RF_Change call; void* context; };
std::vector<Listener> listeners;
uint64_t last_token;

RF_Value ValueOf(const Setting& s)
{
    RF_Value v{};
    const std::wstring& text = s.values[size_t(s.current)];
    wchar_t* end = nullptr;
    const double number = wcstod(text.c_str(), &end);
    if (s.kind == Setting::Toggle) { v.type = RF_BOOL; v.number = s.current; return v; }
    if (s.kind == Setting::Number && end != text.c_str() && !*end && number == int32_t(number)) { v.type = RF_INT; v.number = int32_t(number); return v; }
    v.type = RF_STRING;
    wcsncpy_s(v.text, text.c_str(), _TRUNCATE);
    return v;
}
int Read(const wchar_t* mod, const wchar_t* key, RF_Value* out)
{
    const Setting* s = mod && key && out && browser ? browser->Value(mod, key) : nullptr;
    if (s) *out = ValueOf(*s);
    return s != nullptr;
}
uint64_t Subscribe(const wchar_t* mod, RF_Change call, void* context)
{
    if (!mod || !call || listeners.size() >= 256) return 0;
    listeners.push_back({++last_token, mod, call, context});
    return last_token;
}
void Unsubscribe(uint64_t token) { std::erase_if(listeners, [&](const Listener& l) { return l.token == token; }); }
const RF_API api{RF_V1, sizeof(RF_API), Read, Subscribe, Unsubscribe};

bool Tell(RF_Change call, const wchar_t* key, const RF_Value* value, void* context)
{
    __try { call(key, value, context); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void Changed(const Page& page, const Setting& s)
{
    const RF_Value value = ValueOf(s);
    const std::wstring key = s.id, mod = page.id;
    const auto all = listeners;                               // one may leave during the call
    for (const Listener& l : all) {
        if (_wcsicmp(l.mod.c_str(), mod.c_str()) || std::none_of(listeners.begin(), listeners.end(), [&](const Listener& o) { return o.token == l.token; })) continue;
        if (!Tell(l.call, key.c_str(), &value, l.context)) { rb::Log("%s failed while it was told about %s: not told again", Utf8(mod).c_str(), Utf8(key).c_str()); Unsubscribe(l.token); }
    }
}

// ---- Starting and stopping ----
struct Running { std::wstring key; HMODULE module; int (*start)(const RF_API*); void (*stop)(); bool on; };
std::vector<Running> running;

int CallStart(int (*start)(const RF_API*)) { __try { return start(&api); } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; } }
bool CallStop(void (*stop)()) { __try { stop(); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
bool CallStarter(RebirthModStartFn start, const RebirthStarterInfo* info) { __try { start(info); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
HMODULE Load(const wchar_t* path, DWORD* error)
{
    __try {
        HMODULE m = LoadLibraryExW(path, nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        *error = m ? 0 : GetLastError();
        return m;
    } __except (EXCEPTION_EXECUTE_HANDLER) { *error = GetExceptionCode(); return nullptr; }
}
std::string Begin(const Launch& l)                            // what went wrong, or nothing
{
    const auto known = std::find_if(running.begin(), running.end(), [&](const Running& r) { return r.key == l.key; });
    if (l.way == Launch::Plugin && known != running.end()) {
        if (!known->on) known->on = CallStart(known->start) == 1;
        return known->on ? "" : "RF_Start failed";
    }
    if (l.way == Launch::Plain && GetModuleHandleW(l.path.substr(l.path.find_last_of(L'\\') + 1).c_str())) return "a DLL of that name is loaded already";
    DWORD error = 0;
    HMODULE module = Load(l.path.c_str(), &error);
    if (!module) return "can't be loaded, error " + std::to_string(error);
    if (l.way == Launch::Plain) return "";
    if (l.way == Launch::Starter) {
        const auto start = reinterpret_cast<RebirthModStartFn>(GetProcAddress(module, REBIRTH_MOD_START_NAME));
        const RebirthStarterInfo info{sizeof(info), 1, l.folder.c_str(), game_folder.c_str()};
        return !start ? "has no RebirthModStart" : CallStarter(start, &info) ? "" : "stopped with an error";
    }
    Running r{l.key, module, reinterpret_cast<int (*)(const RF_API*)>(GetProcAddress(module, "RF_Start")), reinterpret_cast<void (*)()>(GetProcAddress(module, "RF_Stop")), false};
    if (!r.start || !r.stop) return "has no RF_Start and RF_Stop";
    r.on = CallStart(r.start) == 1;
    running.push_back(r);
    return r.on ? "" : "RF_Start failed";
}
bool Start(const Launch& l)
{
    const std::string error = Begin(l);
    rb::Log("plugin %s: %s", Utf8(l.path.substr(l.folder.size() + 1) + L" of " + l.key).c_str(), error.empty() ? "started" : error.c_str());
    library->Ran(l.key, true, !error.empty());
    return error.empty();
}
bool Switch(const std::wstring& key, bool on)                 // from the menu: only plugins that say they can
{
    if (on) {
        for (const Mod& m : library->List()) if (m.key == key && m.ours && m.management.hot && !m.files.empty()) return Start({m.folder + L"\\" + m.files[0], m.folder, m.key, Launch::Plugin, false});
        return false;
    }
    for (Running& r : running) if (r.key == key && r.on) {
        r.on = false;                                         // its code stays: something may still return into it
        const bool ok = CallStop(r.stop);
        rb::Log("plugin %s: %s", Utf8(key).c_str(), ok ? "stopped" : "RF_Stop failed");
        library->Ran(key, false, !ok);
        return true;
    }
    return false;
}
}  // namespace

void StartPlugins(Library& l, Browser& b, const wchar_t* folder, bool early)
{
    library = &l; browser = &b; game_folder = folder;
    b.changed = Changed;
    b.run = Switch;
    for (const Launch& x : l.Launches()) if (x.early == early) {
        // what it needs may not have started after all
        const auto mods = l.List();
        const auto me = std::find_if(mods.begin(), mods.end(), [&](const Mod& m) { return m.key == x.key; });
        const Mod* missing = nullptr;
        if (me != mods.end()) for (const auto& id : me->management.needs) for (const Mod& m : mods) if (!_wcsicmp(m.id.c_str(), id.c_str()) && (!m.running || l.Failed(m.key))) missing = &m;
        if (!missing) { Start(x); continue; }
        rb::Log("plugin of %s: not started, %s isn't running", Utf8(x.key).c_str(), Utf8(missing->name).c_str());
        l.Ran(x.key, true, true);
    }
}
}  // namespace relink

#pragma comment(linker, "/EXPORT:RF_GetAPI")
extern "C" const RF_API* RF_GetAPI(uint32_t version) { return version == RF_V1 ? &relink::api : nullptr; }
