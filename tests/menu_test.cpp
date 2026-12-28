// Plays the menu code against a small stand-in for the game's Options screen, with the game's memory layout and its order of calls.
#include "../src/layout.h"
#include "../src/menu.h"
#include "../src/settings.h"
#include "../third_party/modbase/src/internal.h"
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <windows.h>

using namespace relink;
static int failed = 0;
static void Check(const char* what, bool ok) { if (!ok) ++failed; printf("%s %s\n", ok ? "ok  " : "FAIL", what); }
namespace rb {
void Log(const char* format, ...) { va_list a; va_start(a, format); printf("     "); vprintf(format, a); printf("\n"); va_end(a); }
void Notice(const std::wstring&) {}
}
static std::wstring dir;
static int own = 8;                             // the game's own categories: 8 in the current versions, 7 in older Steam ones
static int blocks = 0, cancels = 0;
static std::wstring title;
static uint8_t menu[0x600], left_box[0x800], option_box[0x800], left_inner[0x800], left_list[0x800];
static uint64_t cancel_name = 0x1234, popup_name = 0x5678;
static uint8_t popup[0x200];
static float& Shift() { return *reinterpret_cast<float*>(popup + 0x94); }
template <class T> static T& M(size_t o) { return *reinterpret_cast<T*>(menu + o); }

#define GAME extern "C" __declspec(noinline)
static void* __stdcall VAlloc(void*, size_t n, uint32_t) { ++blocks; return malloc(n); }
static const void* vtable[6] = {nullptr, nullptr, reinterpret_cast<const void*>(VAlloc)};
static const void* const* allocator_object = vtable;
static const void* allocator_pointer = &allocator_object;
static volatile int sink;
#define BODY sink = sink + 1; sink = sink + 2; sink = sink + 3
GAME void GFree(void* p) { BODY; if (p) { --blocks; free(p); } }
static const Memory mem{[](size_t n) -> void* { ++blocks; return malloc(n); }, [](void* p) { GFree(p); }};
GAME void GSetCount(uint8_t* box, int n) { BODY; *reinterpret_cast<int*>(box + 0x758) = n; }
GAME void GRefresh(uint8_t*) { BODY; }
GAME void GSelect(uint8_t*, int, int, uint32_t, uint8_t, void*) { BODY; }
GAME void* GFind(void* tree, uint64_t* name) { BODY; return name == &popup_name ? popup : tree; }
static int placed = 0;
GAME void GPlace(uint8_t*) { BODY; ++placed; }
GAME void GSetText(void*, String* s) { BODY; title = s->data ? s->data : L""; GFree(s->data); }
GAME void* GLocalise(void* out, const String*, const String*) { BODY; *static_cast<String*>(out) = MakeString(mem, L"Manette"); return out; }
GAME void GConstruct(uint8_t* m)
{
    BODY;
    auto& ids = *reinterpret_cast<Array<uint8_t>*>(m + 0x468);
    if (ids.data) GFree(ids.data);
    ids = {};
    Append(mem, ids, own == 8 ? std::vector<uint8_t>{0, 7, 1, 4, 2, 3, 5, 6} : std::vector<uint8_t>{0, 1, 4, 2, 3, 5, 6});
    m[0x360] = 1;
    *reinterpret_cast<int*>(m + 0x3A8) = 0;
}
GAME void GTick(uint8_t*, void*, float) { BODY; }
GAME int GGet(uint8_t*, uint8_t, int) { BODY; return 5; }
static int game_sets = 0, game_resets = 0;
GAME void GSet(uint8_t*, uint8_t, int) { BODY; ++game_sets; }
GAME void GReset(uint8_t*) { BODY; ++game_resets; }
static OptionInfo* Info()
{
    const int id = M<Array<uint8_t>>(0x468).data[M<int>(0x3A8)];
    Element* e = FindPage(M<PageMap>(0x4C8), uint8_t(id));
    return e && M<int>(0x3AC) < e->page.infos.num ? &e->page.infos.data[M<int>(0x3AC)] : nullptr;
}
static int CurrentId() { return M<Array<uint8_t>>(0x468).data[M<int>(0x3A8)]; }
GAME void GCategory(uint8_t* m, int, bool) { BODY; m[0x360] = 2; *reinterpret_cast<int*>(m + 0x3AC) = 0; title = L""; }
static int shown_row = 0;
static int (*volatile call_get)(uint8_t*, uint8_t, int) = GGet;
static void (*volatile call_set)(uint8_t*, uint8_t, int) = GSet;
GAME void GOption(uint8_t* m, int) { BODY; if (m[0x360] != 2) return; *reinterpret_cast<int*>(m + 0x3B0) = call_get(m, uint8_t(CurrentId()), M<int>(0x3AC)); m[0x360] = Info()->kind ? 5 : 4; Shift() = float(52 * shown_row - 280); }
GAME void GApply(uint8_t* m, int v) { BODY; call_set(m, Info()->option, v); m[0x360] = 2; }
GAME void* GKey(uint8_t* m, void* reply, void*, uint8_t* e)
{
    BODY;
    if (*reinterpret_cast<uint64_t*>(e + 0x20) == cancel_name && !e[0x10]) {
        ++cancels;
        if (m[0x360] == 1) m[0x360] = 8; else if (m[0x360] == 2) m[0x360] = 1; else if (m[0x360] == 4 || m[0x360] == 5) m[0x360] = 2;
    }
    return reply;
}
static void (*volatile Construct)(uint8_t*) = GConstruct;
static void (*volatile TickF)(uint8_t*, void*, float) = GTick;
static void* (*volatile Key)(uint8_t*, void*, void*, uint8_t*) = GKey;
static void (*volatile Category)(uint8_t*, int, bool) = GCategory;
static void (*volatile Option)(uint8_t*, int) = GOption;
static void (*volatile ApplyF)(uint8_t*, int) = GApply;
static void (*volatile ResetF)(uint8_t*) = GReset;

static std::wstring Shown(int i) { OptionInfo* o = Info(); return i >= 0 && i < o->values.num ? o->values.data[i].data : L"-"; }
static void Press(uint64_t key, uint32_t code = 0) { uint8_t e[0x40]{}; memcpy(e + 0x20, &key, 8); memcpy(e + 0x3C, &code, 4); int r; if (Key(menu, &r, nullptr, e) != &r) Check("the key's reply", false); }
static void Twice(uint32_t code) { Press(0x90D0, code); Press(0x906D, code); }     // as the game does
static void Pick(int row) { M<int>(0x3A8) = row; Category(menu, row, false); TickF(menu, nullptr, 0.016f); }
static std::string File() { std::string s; ReadFile(dir + L"\\Mods\\A\\a.ini", &s, 65536); return s; }

int wmain(int argc, wchar_t** argv)
{
    if (argc > 1) own = _wtoi(argv[1]);
    printf("%d categories\n", own);
    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    dir = std::wstring(temp) + L"relink-menu-" + std::to_wstring(GetCurrentProcessId());
    std::filesystem::create_directories(dir + L"\\Mods\\A");
    std::filesystem::create_directories(dir + L"\\Mods\\B");
    std::string keys;
    for (char c = 'A'; c <= 'Z'; ++c) keys += std::string(",\"") + c + "\"";
    WriteFile(dir + L"\\Mods\\A\\reFramework.json", R"({"id":"a","name":"Alpha","config":{"file":"a.ini","section":"S"},"settings":[
        {"id":"On","default":true,"apply":"live"},{"id":"Key","default":"U","choices":["off")" + keys + R"(]},{"id":"Level","default":3,"min":1,"max":10,"apply":"live"},{"id":"Note","default":"n","control":"text","page":"Sub","apply":"live"}]})");
    WriteFile(dir + L"\\Mods\\A\\a.mod.dll", "");
    WriteFile(dir + L"\\Mods\\A\\a.ini", "[S]\nOn=1\nKey=C\nLevel=4\n");
    WriteFile(dir + L"\\Mods\\B\\reFramework.json", "{ broken");

    rb::exe = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    Sites s;
    const auto at = [](auto f) { return reinterpret_cast<uintptr_t>(f); };
    s.construct = at(GConstruct); s.tick = at(GTick); s.key_down = at(GKey); s.category = at(GCategory); s.option = at(GOption); s.apply = at(GApply);
    s.get = at(GGet); s.set = at(GSet); s.reset = at(GReset); s.set_count = at(GSetCount); s.refresh = at(GRefresh); s.select = at(GSelect);
    s.find_widget = at(GFind); s.set_text = at(GSetText); s.title_name = at(&cancel_name); s.cancel_key = at(&cancel_name);
    s.popup_name = at(&popup_name); s.place = at(GPlace);
    s.localise = at(GLocalise); s.free = at(GFree); s.allocator = at(&allocator_pointer);
    SetDataFolder(dir + L"\\data");
    Library library;
    library.Start({dir + L"\\Paks", dir + L"\\Mods", {}, dir + L"\\data"}, false);
    Browser browser(library, {dir + L"\\Mods"});
    if (!StartMenu(s, browser)) { printf("FAIL hooks\n"); return 1; }

    // a menu as the game leaves it
    M<void*>(0x198) = menu; M<void*>(0x368) = left_box; M<void*>(0x370) = option_box;
    *reinterpret_cast<void**>(left_box + 0x7D8) = left_inner; *reinterpret_cast<void**>(left_inner + 0x4F8) = left_list;
    std::vector<std::wstring> names;
    for (int i = 0; i < own; ++i) names.push_back(std::to_wstring(i));
    std::vector<std::pair<uint8_t, PageData>> game;
    for (int i = 0; i < own; ++i) { PageData p{}; Append(mem, p.infos, std::vector<OptionInfo>(3)); game.emplace_back(uint8_t(i), p); }

    auto& ids = M<Array<uint8_t>>(0x468);
    const auto label = [&](int row) { return std::wstring(M<Array<String>>(0x4B8).data[ids.data[row]].data); };
    const auto tick = [] { TickF(menu, nullptr, 0.016f); };
    // Not filled: no labels and pages, then a page too few, then a label too few. Nothing may be added.
    const auto alone = [&](int labels, int pages) { Construct(menu); return ids.num == own && M<Array<String>>(0x4B8).num == labels && M<PageMap>(0x4C8).num == pages; };
    Check("an empty screen is left alone", alone(0, 0));
    M<Array<String>>(0x4B8) = MakeStrings(mem, {names.begin(), names.end() - 1});
    AddPages(mem, M<PageMap>(0x4C8), {game.begin(), game.end() - 1});
    Check("a page and a label too few", alone(own - 1, own - 1));
    AddPages(mem, M<PageMap>(0x4C8), {game.back()});
    Check("a label too few", alone(own - 1, own));
    Append(mem, M<Array<String>>(0x4B8), {MakeString(mem, names.back())});
    for (int visit = 0; visit < 3; ++visit) {
        Construct(menu);
        Check("Mods is the last row", ids.num == own + 1 && ids.data[own] == own && M<Array<String>>(0x4B8).num == own + 1 && *reinterpret_cast<int*>(left_box + 0x758) == own + 1);
        Check("its page is there once", M<PageMap>(0x4C8).num == own + 1 && FindPage(M<PageMap>(0x4C8), uint8_t(own)));
    }
    Check("in the game's language", std::wstring(M<Array<String>>(0x4B8).data[own].data) == L"Mods");
    Pick(2);
    Check("the game's own pages are left alone", menu[0x360] == 2 && title.empty() && call_get(menu, 1, 0) == 5);
    Option(menu, 0); ApplyF(menu, 1);
    Check("and its own settings", game_sets == 1 && menu[0x360] == 2);
    ResetF(menu); Check("and its own reset", game_resets == 1);
    Press(cancel_name);
    Pick(own);
    Check("the list: search, reLink, two mods", ids.num == 4 && ids.data[0] == own + 1 && menu[0x360] == 1 && label(1) == L"reLink" && label(2) == L"Alpha" && label(3) == L"B");
    Pick(2);
    const uint8_t page = uint8_t(CurrentId());
    Check("Alpha's page: enabled, three settings, a submenu, favorite, type", menu[0x360] == 2 && title == L"Alpha" && FindPage(M<PageMap>(0x4C8), page)->page.infos.num == 7);
    const auto row = [](int n) { M<int>(0x3AC) = n; };
    row(1);
    Check("On is on", Shown(call_get(menu, page, 1)) == L"Oui" && Shown(1) == L"Non");
    Option(menu, 1); ApplyF(menu, 1);
    Check("off, in the file", File() == "[S]\nOn=0\nKey=C\nLevel=4\n" && call_get(menu, page, 1) == 1 && M<int>(0x3AC) == 1);
    Twice(VK_GAMEPAD_Y);
    Check("this one setting back to its default", File() == "[S]\nOn=1\nKey=C\nLevel=4\n" && call_get(menu, page, 1) == 0 && menu[0x360] == 2);
    row(2);
    Check("a long list", Info()->values.num == 12 && Info()->value_helps.num == 12 && Shown(call_get(menu, page, 2)) == L"C");
    shown_row = 3; Option(menu, 2);
    Check("a pop-up that fits stays beside its row", Shift() == -124 && placed == 0);
    Press(cancel_name); shown_row = 14; Option(menu, 2);
    Check("one that doesn't moves up", Shift() == -124 && placed == 1);
    ApplyF(menu, 11);
    Check("Next", Shift() == -124 && placed == 2 && menu[0x360] == 4 && Shown(1) == L"J" && M<int>(0x3B0) == -1 && File().find("Key=C") != std::string::npos);
    Press(cancel_name);
    Check("left without a choice", menu[0x360] == 2 && Shown(call_get(menu, page, 2)) == L"C");
    Option(menu, 2); ApplyF(menu, 0);
    Check("Previous goes to the end", Shown(1) == L"T" && Info()->values.num == 9);
    ApplyF(menu, 2);
    Check("U", menu[0x360] == 2 && File().find("Key=U") != std::string::npos && Shown(call_get(menu, page, 2)) == L"U");
    row(3);
    Option(menu, 3);
    Check("the gauge", menu[0x360] == 5 && M<int>(0x3B0) == 4 && Info()->low == 1 && Info()->high == 10);
    call_set(menu, Info()->option, 7);
    Check("its value", File().find("Level=7") != std::string::npos);
    Press(cancel_name);
    // The submenu and typing
    row(4); Option(menu, 4); tick();
    Check("a submenu", title == L"Sub" && M<int>(0x3AC) == 0 && FindPage(M<PageMap>(0x4C8), page)->page.infos.num == 1 && Shown(0) == L"n");
    Sleep(260); Option(menu, 0);
    Check("typing", Shown(0) == L"n_" && menu[0x360] == 2);
    Press(1, 'A'); Press(2, 'B'); Press(3, VK_BACK); Press(4, '7');
    Check("letters", Shown(0) == L"a7_" || Shown(0) == L"A7_");
    Press(cancel_name);
    Check("cancel leaves it as it was", Shown(0) == L"n" && title == L"Sub" && File().find("Note") == std::string::npos);
    Sleep(260); Option(menu, 0); Press(1, 'Q'); Press(9, 'Q'); Press(5, VK_RETURN); tick();
    Check("Enter takes it", File().find("Note=") != std::string::npos && (Shown(0) == L"q" || Shown(0) == L"Q"));
    Sleep(260); Option(menu, 0); Twice(VK_GAMEPAD_A);
    Check("the controller's button too", menu[0x360] == 2 && Shown(0).size() == 1);
    Press(cancel_name); tick();
    Check("back out of the submenu, on its row", title == L"Alpha" && M<int>(0x3AC) == 4 && menu[0x360] == 2);
    ResetF(menu); tick();
    Check("defaults, also in the submenu", game_resets == 1 && File().find("On=1") != std::string::npos && File().find("Key=U") != std::string::npos && File().find("Level=3") != std::string::npos && File().find("Note=n") != std::string::npos);
    Press(cancel_name); tick();
    Check("back in the list, the changed one is marked and a restart offered", menu[0x360] == 1 && ids.num == 5 && label(2) == L"Redémarrage requis" && label(3) == L"Alpha [Redémarrage]" && M<int>(0x3A8) == 3);
    M<int>(0x3A8) = 4; Twice(VK_GAMEPAD_X); tick();
    Check("a favorite goes to the top and stays chosen", label(3) == L"★ B" && M<int>(0x3A8) == 3);
    M<int>(0x3A8) = 4; Twice(VK_GAMEPAD_Y); tick();
    Check("off from the list", std::filesystem::exists(dir + L"\\Mods\\A\\a.mod.dll.off"));
    Twice(VK_GAMEPAD_Y); tick();
    Check("and on", std::filesystem::exists(dir + L"\\Mods\\A\\a.mod.dll"));
    Pick(3);
    Check("the broken one says why", title == L"B" && Info()->help.data && std::wstring(Info()->help.data).find(L"line 1") != std::wstring::npos);
    Sleep(260); Option(menu, 0);
    Check("and opens nothing", menu[0x360] == 2);
    ResetF(menu);
    Press(cancel_name); tick();
    const int c = cancels, listed = ids.num;
    Press(77); Check("other keys", menu[0x360] == 1 && ids.num == listed);
    Press(cancel_name); tick();
    Check("back in the main list, with the game's sound", cancels == c + 1 && menu[0x360] == 1 && ids.num == own + 1 && M<int>(0x3A8) == own);
    Press(cancel_name);
    Check("and out", menu[0x360] == 8);
    for (int i = 0; i < 2; ++i) { Construct(menu); Pick(own); Pick(3); Press(cancel_name); tick(); Press(cancel_name); tick(); }
    const int before = blocks;
    for (int i = 0; i < 5; ++i) { Construct(menu); Pick(own); Pick(3); Press(cancel_name); tick(); Press(cancel_name); tick(); }
    Check("five more visits take no more memory", blocks == before);
    std::error_code ignored;
    std::filesystem::remove_all(dir, ignored);
    printf(failed ? "%d FAILED\n" : "all passed\n", failed);
    return failed != 0;
}
