// Puts the mods' pages into the game's own Options screen.
//
// The screen is made from data: a list of category numbers, their labels, and a page of options for each. We add a category "Mods" after the
// game has filled the screen, and one category per mod when it is opened, and only swap which numbers the left list shows. The rows,
// pop-ups, gauges, help line and sounds are the game's. What the rows say and do comes from browser.cpp. Everything here runs on the
// game's thread, inside its own calls to the menu.
#include "menu.h"
#include "layout.h"
#include "field.h"
#include "native.h"
#include "pictures.h"
#include "../third_party/modbase/include/rb.h"
#include <windows.h>
#include <shellapi.h>
#include <algorithm>

namespace relink {
namespace {
constexpr uint8_t kOurOption = 0xC8;           // the game's settings stop far below

struct Name { uint64_t value; };
using Menu = uint8_t*;
template <class T> T& At(void* p, size_t offset) { return *reinterpret_cast<T*>(static_cast<uint8_t*>(p) + offset); }
template <class F, class... A> auto Call(uintptr_t f, A... a) { return reinterpret_cast<F>(f)(a...); }

// The menu's fields
uint8_t& State(Menu m) { return At<uint8_t>(m, 0x360); }                // 1 categories, 2 options, 4 pop-up list, 5 gauge
void* Categories(Menu m) { return At<void*>(m, 0x368); }
void* Options(Menu m) { return At<void*>(m, 0x370); }
int32_t& CategoryRow(Menu m) { return At<int32_t>(m, 0x3A8); }
int32_t& OptionRow(Menu m) { return At<int32_t>(m, 0x3AC); }
Array<uint8_t>& Ids(Menu m) { return At<Array<uint8_t>>(m, 0x468); }
Array<String>& Labels(Menu m) { return At<Array<String>>(m, 0x4B8); }
PageMap& Pages(Menu m) { return At<PageMap>(m, 0x4C8); }

Sites sites;
Browser* browser = nullptr;
std::vector<Entry> entries;                    // the rows of the left list while it shows the mods
Screen screen;                                 // the page that is open
std::vector<Window> windows;                   // per row: which part of a long list is shown
struct Level { std::wstring submenu; int row; };
std::vector<Level> levels;                     // the way back out of submenus; the last one's submenu is the one shown
std::wstring open_entry, notice;               // the mod whose page is open; what went wrong with the last change
bool stale = false;                            // the page is to be made anew
struct { bool on = false, fresh = false; int row = 0; uint64_t since = 0; std::wstring text; } typing;
struct { uint32_t code = 0; uint64_t since = 0; } held;     // the game reports one press several times, once for each thing the key does in menus
int first = 0;                                 // the number of the category "Mods"; the rows of the mod list follow
Menu current = nullptr;                        // the menu our pages are in
bool inside = false;                           // the left list shows the mods
std::vector<uint8_t> main_ids;
int main_row = 0;
enum { Nothing, OpenMods, LeaveMods, Relist } pending = Nothing;

void (*construct)(Menu);
void (*tick)(Menu, void*, float);
void* (*key_down)(Menu, void*, void*, uint8_t*);
void (*category)(Menu, int32_t, bool);
void (*option)(Menu, int32_t);
void (*apply)(Menu, int32_t);
int32_t (*get)(Menu, uint8_t, int32_t);
void (*set)(Menu, uint8_t, int32_t);
void (*reset)(Menu);

void* Alloc(size_t size)
{
    void* a = *reinterpret_cast<void**>(sites.allocator);
    return (*reinterpret_cast<void* (***)(void*, size_t, uint32_t)>(a))[2](a, size, 0);
}
void Free(void* p) { Call<void (*)(void*)>(sites.free, p); }
const Memory memory{Alloc, Free};

std::wstring GameText(const wchar_t* id)
{
    const int32_t n = int32_t(wcslen(id) + 1);
    const String from{const_cast<wchar_t*>(id), n, n}, language{};
    alignas(16) uint8_t out[0x100]{};
    Call<void* (*)(void*, const String*, const String*)>(sites.localise, static_cast<void*>(out), &from, &language);
    String& s = At<String>(out, 0);
    const std::wstring text = s.data && s.num > 1 ? std::wstring(s.data, size_t(s.num) - 1) : L"";
    if (s.data) Free(s.data);
    return text;
}

// ---- A page's rows ----
bool Ours(int id) { return id > first && id <= first + int(entries.size()); }
int CategoryId(Menu m) { const auto& ids = Ids(m); const int r = CategoryRow(m); return r >= 0 && r < ids.num ? ids.data[r] : -1; }
bool Open(Menu m) { return m == current && inside && State(m) != 1 && Ours(CategoryId(m)); }
::relink::Row* At(int row) { return row >= 0 && size_t(row) < screen.rows.size() ? &screen.rows[size_t(row)] : nullptr; }
OptionInfo* Info(Menu m, int row)
{
    Element* e = FindPage(Pages(m), uint8_t(CategoryId(m)));
    return e && row >= 0 && row < e->page.infos.num ? &e->page.infos.data[row] : nullptr;
}
// The pop-up of a row: which value each line stands for; kBefore and kAfter turn the pages of a long list
constexpr int kBefore = -1, kAfter = -2;
std::vector<int> Lines(const ::relink::Row& r, const Window& w)
{
    std::vector<int> lines;
    const int n = int(r.values.size());
    if (!Window::Needed(r.values.size())) { for (int i = 0; i < n; ++i) lines.push_back(i); return lines; }
    lines.push_back(kBefore);
    for (int i = 0; i < w.Count(r.values.size()); ++i) lines.push_back(w.start + i);
    lines.push_back(kAfter);
    return lines;
}
void FillValues(OptionInfo& info, const ::relink::Row& r, const Window& w)
{
    std::vector<std::wstring> texts, helps;
    for (int line : Lines(r, w)) {
        texts.push_back(line == kBefore ? browser->words->before : line == kAfter ? browser->words->after : r.values[size_t(line)]);
        helps.push_back(line < 0 ? browser->words->more_help : r.help);
    }
    Drop(memory, info.values);
    Drop(memory, info.value_helps);
    info.values = MakeStrings(memory, texts);
    info.value_helps = MakeStrings(memory, helps);
}
void DropRows(PageData& page)
{
    for (int32_t i = 0; i < page.infos.num; ++i) {
        OptionInfo& o = page.infos.data[i];
        Drop(memory, o.text); Drop(memory, o.help); Drop(memory, o.values); Drop(memory, o.value_helps);
    }
    if (page.infos.data) Free(page.infos.data);
    page.infos = {};
}
void FillPage(Menu m)                          // the open page, from `screen`
{
    Element* e = FindPage(Pages(m), uint8_t(CategoryId(m)));
    if (!e) return;
    DropRows(e->page);
    windows.assign(screen.rows.size(), {});
    std::vector<OptionInfo> infos;
    for (size_t n = 0; n < screen.rows.size(); ++n) {
        const auto& r = screen.rows[n];
        windows[n].Show(r.current);
        OptionInfo i{};
        i.kind = r.gauge;
        i.option = kOurOption;
        i.text = MakeString(memory, r.label);
        i.help = MakeString(memory, r.help);
        i.low = r.low; i.high = r.high;
        if (!r.gauge) FillValues(i, r, windows[n]);
        infos.push_back(i);
    }
    Append(memory, e->page.infos, infos);
}
void SetHelp(Menu m, int row, const std::wstring& text)
{
    if (OptionInfo* info = Info(m, row)) { Drop(memory, info->help); info->help = MakeString(memory, text); }
}

constexpr float kRow = 51;                     // the height of a row
// A list scrolls when it may not show every row at once: the same three fields the game sets for a long page of options
void Rows(void* box, int count)
{
    const int32_t most = count > 15 ? 15 : 0;
    if (inside || most || At<int32_t>(box, 0x75C) == 15) {
        At<int32_t>(box, 0x75C) = most;
        if (uint8_t* inner = At<uint8_t*>(box, 0x7D8)) {
            At<int32_t>(inner, 0x734) = most;
            if (uint8_t* list_box = At<uint8_t*>(inner, 0x4F8)) {
                At<int32_t>(list_box, 0x46C) = most;
                // The game lets the left list draw 50 above and 200 below its place: rows that scrolled out would be seen there
                for (float* extra : {&At<float>(box, 0x780), &At<float>(list_box, 0x1C)})
                    if (extra[0] == 50 && extra[2] == 0 && ((extra[1] == 50 && extra[3] == 200) || (extra[1] == 2 && extra[3] == 2))) { extra[1] = most ? 2.0f : 50.0f; extra[3] = most ? 2.0f : 200.0f; }
            }
        }
    }
    Call<void (*)(void*, int32_t)>(sites.set_count, box, int32_t(count));
}
void ShowRows(Menu m, const std::vector<uint8_t>& ids, int row)
{
    Array<uint8_t> list{};
    Append(memory, list, ids);
    if (Ids(m).data) Free(Ids(m).data);
    Ids(m) = list;
    CategoryRow(m) = row;
    void* box = Categories(m);
    if (!box) return;
    Rows(box, int(ids.size()));
    Call<void (*)(void*)>(sites.refresh, box);
    Call<void (*)(void*, int32_t, int32_t, uint32_t, uint8_t, void*)>(sites.select, box, 0, row, 0u, uint8_t(0), nullptr);
    // The list stays scrolled as it was: far enough to see the row again
    if (uint8_t* inner = At<uint8_t*>(box, 0x7D8)) {
        float& down = At<float>(inner, 0x4F0);
        const int count = int(ids.size()), last = std::max(0, count - 15), least = std::clamp(row - 14, 0, last), most = std::clamp(row, 0, last);
        down = std::clamp(down, float(least) * kRow, float(most) * kRow);
    }
}
// The list of mods, on the row of the entry it showed before
void ShowMods(Menu m, const std::wstring& at)
{
    browser->most = size_t(std::min(255 - first, 128 - Pages(m).num + int(entries.size())) - 1);
    const size_t had = entries.size();
    entries = browser->Entries();
    std::vector<std::pair<uint8_t, PageData>> add;
    std::vector<String> labels;
    std::vector<uint8_t> ids;
    int row = std::min(CategoryRow(m), int(entries.size()) - 1);
    for (size_t n = 0; n < entries.size(); ++n) {
        const int id = first + 1 + int(n);
        ids.push_back(uint8_t(id));
        if (entries[n].id == at) row = int(n);
        if (Element* e = FindPage(Pages(m), uint8_t(id))) { DropRows(e->page); Drop(memory, e->page.help); e->page.help = MakeString(memory, entries[n].help); }
        else { PageData p{}; p.help = MakeString(memory, entries[n].help); add.emplace_back(uint8_t(id), p); }
        if (id < Labels(m).num) { Drop(memory, Labels(m).data[id]); Labels(m).data[id] = MakeString(memory, entries[n].label); }
        else labels.push_back(MakeString(memory, entries[n].label));
    }
    if (!add.empty() && !AddPages(memory, Pages(m), add)) { rb::Log("no room for the pages"); entries.resize(had); return; }
    Append(memory, Labels(m), labels);
    inside = true;
    ShowRows(m, ids, std::max(0, row));
}
void RefreshOptions(Menu m)
{
    void* box = Options(m);
    if (!box) return;
    Call<void (*)(void*)>(sites.refresh, box);
    Call<void (*)(void*, int32_t, int32_t, uint32_t, uint8_t, void*)>(sites.select, box, 0, OptionRow(m), 0u, uint8_t(0), nullptr);
}
void Title(Menu m, const std::wstring& text)
{
    void* tree = At<void*>(m, 0x198);
    void* widget = tree ? Call<void* (*)(void*, uintptr_t)>(sites.find_widget, tree, sites.title_name) : nullptr;
    if (!widget) return;
    String s = MakeString(memory, text);
    Call<void (*)(void*, String*)>(sites.set_text, widget, &s);      // it frees the text itself
}
// The open page again, after a change
void Remake(Menu m)
{
    stale = false;
    screen = browser->Show(open_entry, levels.empty() ? L"" : levels.back().submenu);
    OptionRow(m) = std::clamp(OptionRow(m), 0, std::max(0, int(screen.rows.size()) - 1));
    if (!notice.empty()) { if (auto* r = At(OptionRow(m))) r->help = notice; rb::Log("%s", Utf8(notice).c_str()); }
    notice.clear();
    FillPage(m);
    if (void* box = Options(m)) Rows(box, int(screen.rows.size()));
    RefreshOptions(m);
    Title(m, screen.title);
}
void Settle(Menu m) { if (stale && m == current && State(m) == 2 && !typing.on) Remake(m); }
void Did(const std::wstring& what, const std::wstring& error)
{
    rb::Log("%s: %s%s", Utf8(screen.title).c_str(), Utf8(what).c_str(), error.empty() ? "" : " NOT DONE");
    notice = error;
    stale = true;
}

// ---- Typing ----
void ShowTyping(Menu m)
{
    OptionInfo* info = Info(m, typing.row);
    if (!info) return;
    Drop(memory, info->values);
    info->values = MakeStrings(memory, {typing.on ? typing.text + L"_" : screen.rows[size_t(typing.row)].values[0]});
    RefreshOptions(m);
}
void StopTyping(Menu m, bool take)
{
    if (!typing.on) return;
    typing.on = false;
    typing.since = GetTickCount64();
    auto* r = At(typing.row);
    if (take && r) Did(r->label + L" = " + typing.text, r->type(typing.text));
    else ShowTyping(m);
}
bool pad_used = false;                         // the last key came from a controller
void StartTyping(Menu m, int row)
{
    typing = {};
    typing.on = typing.fresh = true;
    typing.row = row;
    typing.since = GetTickCount64();
    typing.text = screen.rows[size_t(row)].draft;
    ShowTyping(m);
    if (pad_used && GetModuleHandleW(L"gameoverlayrenderer64.dll")) ShellExecuteW(nullptr, L"open", L"steam://open/keyboard", nullptr, nullptr, SW_SHOWNOACTIVATE);
}
std::wstring Characters(uint32_t key)
{
    BYTE keys[256]{};
    for (int k : {VK_SHIFT, VK_CONTROL, VK_MENU, VK_LSHIFT, VK_RSHIFT, VK_LCONTROL, VK_RMENU}) if (GetAsyncKeyState(k) & 0x8000) keys[k] = 0x80;
    if (GetKeyState(VK_CAPITAL) & 1) keys[VK_CAPITAL] = 1;
    wchar_t out[8];
    const int n = ToUnicode(key, MapVirtualKeyW(key, MAPVK_VK_TO_VSC), keys, out, 8, 4);
    std::wstring text;
    for (int i = 0; i < n; ++i) if (out[i] >= 32 && out[i] != 127) text += out[i];
    return text;
}

bool LetterDown()                              // E confirms in the game's menus too
{
    if (GetAsyncKeyState(VK_RETURN) & 0x8000) return false;
    if (held.code >= ' ' && held.code <= 'Z') return true;
    for (int k = ' '; k <= 'Z'; ++k) if ((k == ' ' || k >= '0') && GetAsyncKeyState(k) & 0x8000) return true;
    return false;
}

// The game opens a pop-up beside its row and has no lists long enough to leave the screen there. Ours move up until they fit.
void OpenPopup(Menu m, int32_t row)
{
    option(m, row);
    const OptionInfo* info = Info(m, row);
    void* tree = At<void*>(m, 0x198);
    if (!info || State(m) != 4 || !tree) return;
    void* popup = Call<void* (*)(void*, uintptr_t)>(sites.find_widget, tree, sites.popup_name);
    const float lowest = 500.0f - 52.0f * float(info->values.num);     // a row is 52 high; this ends the box above the help line
    if (!popup || At<float>(popup, 0x94) <= lowest) return;
    At<float>(popup, 0x94) = lowest;
    Call<void (*)(void*)>(sites.place, popup);
}

// ---- The game's calls, with ours around them ----
bool IsKey(const uint8_t* event, uintptr_t name) { return name && At<uint64_t>(const_cast<uint8_t*>(event), 0x20) == *reinterpret_cast<const uint64_t*>(name); }
// In a state it doesn't know, the game plays the cancel sound for the cancel key, says the key is dealt with and does nothing else
void* Swallow(Menu m, void* reply, void* geometry, uint8_t* event)
{
    const uint8_t state = State(m);
    State(m) = 0xFF;
    void* r = key_down(m, reply, geometry, event);
    State(m) = state;
    return r;
}
void OnConstruct(Menu m)
{
    construct(m);
    current = nullptr;
    inside = stale = false;
    typing.on = false;
    pending = Nothing;
    if (!Filled(Ids(m), Labels(m), Pages(m))) {
        rb::Log("the Options screen is not filled as expected (%d categories, %d labels, %d pages): left alone", Ids(m).num, Labels(m).num, Pages(m).num);
        return;
    }
    if (!first || !FindPage(Pages(m), uint8_t(first))) first = Labels(m).num;   // the number after the game's own ones
    if (first > 120) return;
    browser->words = &WordsFor(GameText(L"$menu_options_0001_0006"));
    PicturesFor(m, FindPage(Pages(m), uint8_t(first)) != nullptr);
    // The game makes a new menu on each visit. In one it uses again, our rows of the last time are still there: those are filled anew.
    entries.clear();
    while (FindPage(Pages(m), uint8_t(first + 1 + int(entries.size())))) entries.emplace_back();
    if (!FindPage(Pages(m), uint8_t(first))) {
        PageData mods{};
        mods.help = MakeString(memory, browser->words->mods_help);
        if (!AddPages(memory, Pages(m), {{uint8_t(first), mods}})) { rb::Log("no room for the pages"); return; }
        Append(memory, Labels(m), {MakeString(memory, browser->words->mods)});
    }
    current = m;
    main_ids.assign(Ids(m).data, Ids(m).data + Ids(m).num);
    main_ids.push_back(uint8_t(first));
    ShowRows(m, main_ids, std::max(0, CategoryRow(m)));
}
void OnCategory(Menu m, int32_t row, bool b)
{
    if (m != current || row < 0 || row >= Ids(m).num) return category(m, row, b);
    if (Ids(m).data[row] == first) {
        main_row = row;
        pending = OpenMods;                    // not in the middle of the row's own click
        return;
    }
    if (inside && size_t(row) < entries.size()) {
        StopTyping(m, false);
        CategoryRow(m) = row;
        open_entry = entries[size_t(row)].id;
        levels.clear();
        stale = false;
        screen = browser->Show(open_entry, L"");
        FillPage(m);
    }
    category(m, row, b);
    if (Open(m)) Title(m, screen.title);
}
// The symbols of the rows that can be seen, and the picture of the row the player is on
float Scrolled(Menu m)
{
    void* box = Categories(m);
    uint8_t* inner = box ? At<uint8_t*>(box, 0x7D8) : nullptr;
    uint8_t* list_box = inner ? At<uint8_t*>(inner, 0x4F8) : nullptr;
    const float down = list_box ? At<float>(list_box, 0x338) : 0;              // where it is now, on its way to the place at +4F0
    return down > 0.5f && down < kRow * 256 ? down : 0;
}
void Pictures(Menu m)
{
    Shown s;
    if (inside) {
        s.dim = State(m) != 1;
        const float down = Scrolled(m);
        const int top = int(down / kRow);
        s.up = down - float(top) * kRow;
        for (int i = top; i < top + 16 && size_t(i) < entries.size(); ++i) { const wchar_t* symbol = Symbol(entries[size_t(i)].icon); s.icons.push_back(symbol ? symbol : L"sliders"); }
        if (!s.dim) { const int r = CategoryRow(m); if (r >= 0 && size_t(r) < entries.size()) s.picture = entries[size_t(r)].picture; }
        else { const auto* r = At(OptionRow(m)); s.picture = r && !r->picture.empty() ? r->picture : screen.picture; }
    }
    ShowPictures(m, s);
}
void OnTick(Menu m, void* geometry, float seconds)
{
    tick(m, geometry, seconds);
    if (m == current && !inside && pending == Nothing && State(m) == 1 && QuickArrived()) OnCategory(m, Ids(m).num - 1, true);
    if (held.code && !(GetAsyncKeyState(int(held.code)) & 0x8000)) held.code = 0;
    if (typing.on && m == current) {
        if (State(m) != 2) StopTyping(m, false);
        else if (OptionRow(m) != typing.row) { OptionRow(m) = typing.row; RefreshOptions(m); }   // W, S, the arrow keys and the mouse still move the cursor
    }
    if (m == current && browser->chosen_folder && !typing.on && pending == Nothing && (State(m) == 1 || State(m) == 2))   // the pages get new numbers
        if (const std::wstring path = browser->chosen_folder(); !path.empty()) { Did(path, browser->AddFolder(path)); if (inside && State(m) == 1) pending = Relist; }
    Settle(m);
    if (m == current) Pictures(m);
    if (m != current || pending == Nothing || State(m) != 1) return;
    const auto what = pending;
    pending = Nothing;
    if (what == LeaveMods) {
        ShowRows(m, main_ids, main_row);
        inside = false;
        return;
    }
    if (what == OpenMods) {
        LARGE_INTEGER t0, t1, f;
        QueryPerformanceCounter(&t0);
        browser->Refresh();
        static bool logged = false;
        if (!logged) for (const auto& l : browser->log) rb::Log("%s", Utf8(l).c_str());
        logged = true;
        CategoryRow(m) = 0;
        ShowMods(m, L"");
        QueryPerformanceCounter(&t1);
        QueryPerformanceFrequency(&f);
        rb::Log("Mods opened: %d rows, language %s, %.2f ms", int(entries.size()), Utf8(browser->words->code).c_str(), double(t1.QuadPart - t0.QuadPart) * 1000 / double(f.QuadPart));
        return;
    }
    ShowMods(m, open_entry);
}
void* OnKeyDown(Menu m, void* reply, void* geometry, uint8_t* event)
{
    if (m != current) return key_down(m, reply, geometry, event);
    const uint8_t before = State(m);
    const bool cancel = IsKey(event, sites.cancel_key) && !event[0x10];
    const uint32_t code = At<uint32_t>(event, 0x3C);
    pad_used = code >= VK_GAMEPAD_A && code <= VK_GAMEPAD_RIGHT_THUMBSTICK_LEFT;
    const uint64_t now = GetTickCount64();
    const bool again = code && code == held.code;
    if (!again) held = {code, now};
    if (typing.on) {
        if (again && now - held.since < 450) return Swallow(m, reply, geometry, event);
        if (cancel) StopTyping(m, false);
        else if (code == VK_RETURN || code == VK_GAMEPAD_A) StopTyping(m, true);
        else if (code == VK_BACK) {
            typing.fresh = false;
            if (!typing.text.empty()) typing.text.pop_back();
            ShowTyping(m);
        } else if (code) {
            if (const std::wstring c = Characters(code); !c.empty()) {
                if (typing.fresh) typing.text.clear();
                typing.fresh = false;
                if (typing.text.size() + c.size() <= 24) typing.text += c;
                ShowTyping(m);
            }
        }
        void* r = Swallow(m, reply, geometry, event);
        Settle(m);
        return r;
    }
    const bool x = code == 'G' || code == VK_GAMEPAD_X, y = code == 'R' || code == VK_GAMEPAD_Y;
    if (inside && before == 1 && (cancel || x || y)) {
        if (cancel) pending = LeaveMods;
        else if (again) {}
        else if (const int row = CategoryRow(m); row >= 0 && size_t(row) < entries.size()) {
            open_entry = entries[size_t(row)].id;
            const std::wstring error = x ? browser->ToggleFavorite(open_entry) : browser->ToggleOn(open_entry);
            rb::Log("%s: %s %s", Utf8(entries[size_t(row)].label).c_str(), x ? "favorite" : "on or off", Utf8(error).c_str());
            pending = Relist;
        }
        return Swallow(m, reply, geometry, event);
    }
    if (Open(m) && before == 2) {
        if (cancel && !levels.empty()) {       // out of a submenu
            OptionRow(m) = levels.back().row;
            levels.pop_back();
            stale = true;
            void* r = Swallow(m, reply, geometry, event);
            Settle(m);
            return r;
        }
        if (auto* row = At(OptionRow(m)); y && row && row->reset) {
            if (!again) Did(row->label + L" reset", row->reset());
            void* r = Swallow(m, reply, geometry, event);
            Settle(m);
            return r;
        }
    }
    void* r = key_down(m, reply, geometry, event);
    if (inside && before == 2 && State(m) == 1) pending = Relist;   // names may have changed their marks
    if (before == 4 && State(m) == 2 && Open(m) && !stale) {   // a pop-up was left: back to the part of the list that holds the value in use
        const int n = OptionRow(m);
        if (auto* row = At(n); row && Window::Needed(row->values.size())) {
            Window& w = windows[size_t(n)];
            const int shown = w.start;
            w.Show(row->current);
            if (OptionInfo* info = Info(m, n); info && w.start != shown) { FillValues(*info, *row, w); RefreshOptions(m); }
        }
    }
    Settle(m);
    return r;
}
void OnOption(Menu m, int32_t row)
{
    if (!Open(m)) return option(m, row);
    if (typing.on) {                           // Enter and a click arrive here, not as a key
        if (row != typing.row) StopTyping(m, false);
        else if (GetTickCount64() - typing.since > 250 && !LetterDown()) { StopTyping(m, true); Settle(m); }
        return;
    }
    auto* r = At(row);
    if (!r) return;
    switch (r->does) {
    case ::relink::Row::Read: return;
    case ::relink::Row::Pick: return OpenPopup(m, row);
    case ::relink::Row::Press: Did(r->label, r->press()); return;
    case ::relink::Row::Open: levels.push_back({r->submenu, row}); OptionRow(m) = 0; stale = true; return;
    case ::relink::Row::Type: if (GetTickCount64() - typing.since < 250) return; OptionRow(m) = row; StartTyping(m, row); return;
    }
}
void OnApply(Menu m, int32_t line)
{
    const int n = OptionRow(m);
    if (auto* r = Open(m) ? At(n) : nullptr) {
        Window& w = windows[size_t(n)];
        const auto lines = Lines(*r, w);
        if (line < 0 || size_t(line) >= lines.size()) return;
        if (lines[size_t(line)] < 0) {         // Previous or Next: the same pop-up again, with other values
            w.Turn(lines[size_t(line)] == kAfter ? 1 : -1, r->values.size());
            if (OptionInfo* info = Info(m, n)) { FillValues(*info, *r, w); State(m) = 2; OpenPopup(m, n); }
            return;
        }
    }
    apply(m, line);
    Settle(m);
}
int32_t OnGet(Menu m, uint8_t id, int32_t row)
{
    if (m != current || !inside || !Ours(id)) return get(m, id, row);
    const auto* r = At(row);
    if (!r || id != CategoryId(m) || size_t(row) >= windows.size()) return 0;
    if (r->gauge) return r->low + r->current;
    const auto lines = Lines(*r, windows[size_t(row)]);
    const auto it = std::find(lines.begin(), lines.end(), r->current);
    return it == lines.end() ? -1 : int32_t(it - lines.begin());
}
void OnSet(Menu m, uint8_t what, int32_t value)
{
    if (what != kOurOption) return set(m, what, value);
    const int n = OptionRow(m);
    auto* r = Open(m) ? At(n) : nullptr;
    if (!r || !r->pick) return;
    if (r->gauge) value -= r->low;
    else {
        const auto lines = Lines(*r, windows[size_t(n)]);
        value = value >= 0 && size_t(value) < lines.size() ? lines[size_t(value)] : -1;
    }
    if (value < 0 || size_t(value) >= r->values.size()) return;
    if (value == r->current && r->values.size() > 1 && r->does == ::relink::Row::Pick) return;
    const std::wstring what_text = r->label + L" = " + r->values[size_t(value)];
    r->current = value;
    Did(what_text, r->pick(value));
}
void OnReset(Menu m)
{
    if (!Open(m)) return reset(m);
    if (screen.reset_all) Did(L"back to the defaults", screen.reset_all());
}
}  // namespace

bool StartMenu(const Sites& found, Browser& mods)
{
    sites = found;
    browser = &mods;
    SetNativeMemory(Alloc);
    if (std::string missing; !FindPictures(&missing)) rb::Log("no pictures in this version: %s", missing.c_str());
    // The one that adds our pages goes last: without it the others only pass calls on
    return rb::Hook("Get", sites.get, OnGet, &get) && rb::Hook("Set", sites.set, OnSet, &set) && rb::Hook("Reset", sites.reset, OnReset, &reset) &&
           rb::Hook("Apply", sites.apply, OnApply, &apply) && rb::Hook("Option", sites.option, OnOption, &option) &&
           rb::Hook("KeyDown", sites.key_down, OnKeyDown, &key_down) && rb::Hook("Category", sites.category, OnCategory, &category) &&
           rb::Hook("Tick", sites.tick, OnTick, &tick) && rb::Hook("Construct", sites.construct, OnConstruct, &construct);
}
}  // namespace relink
