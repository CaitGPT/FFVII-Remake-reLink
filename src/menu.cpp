// Puts the mods' pages into the game's own Options screen.
//
// The screen is made from data: a list of category numbers, their labels, and a page of options for each. We add a category "Mods" and one
// category per mod after the game has filled the screen, and only swap which numbers the left list shows. The rows, pop-ups, gauges, help
// line and sounds are the game's. Everything here runs on the game's thread, inside its own calls to the menu.
#include "menu.h"
#include "layout.h"
#include "settings.h"
#include "words.h"
#include "../third_party/modbase/include/rb.h"
#include <algorithm>

namespace relink {
namespace {
constexpr uint8_t kOurOption = 0xC8;           // the game's settings stop far below
constexpr int kMostPages = 100;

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
std::vector<std::wstring> places;
std::vector<Page> pages;                       // of the menu that is open
std::vector<std::vector<Window>> windows;      // per page and setting: which part of a long list is shown
const Words* words = &kWords[0];
int first = 0;                                 // the number of the category "Mods"; the mods' own follow
Menu current = nullptr;                        // the menu our pages are in
bool inside = false;                           // the left list shows the mods
std::vector<uint8_t> main_ids;
int main_row = 0;
enum { Nothing, OpenMods, LeaveMods } pending = Nothing;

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
int PageOf(int id) { return id > first && id <= first + int(pages.size()) ? id - first - 1 : -1; }
int CategoryId(Menu m) { const auto& ids = Ids(m); const int r = CategoryRow(m); return r >= 0 && r < ids.num ? ids.data[r] : -1; }
Page* OpenPage(Menu m) { const int p = m == current ? PageOf(CategoryId(m)) : -1; return p < 0 ? nullptr : &pages[size_t(p)]; }
OptionInfo* Row(Menu m, int row)
{
    Element* e = FindPage(Pages(m), uint8_t(CategoryId(m)));
    return e && row >= 0 && row < e->page.infos.num ? &e->page.infos.data[row] : nullptr;
}
bool Fixed(const Setting& s) { return s.kind == Setting::Text; }

// The pop-up of a setting: which value each row stands for; kBefore and kAfter turn the pages of a long list
constexpr int kBefore = -1, kAfter = -2;
std::vector<int> Rows(const Setting& s, const Window& w)
{
    std::vector<int> rows;
    if (s.kind == Setting::Toggle) return {1, 0};              // On, Off
    const int n = int(s.values.size());
    if (!Window::Needed(s.values.size())) { for (int i = 0; i < n; ++i) rows.push_back(i); return rows; }
    rows.push_back(kBefore);
    for (int i = 0; i < w.Count(s.values.size()); ++i) rows.push_back(w.start + i);
    rows.push_back(kAfter);
    return rows;
}
std::wstring ValueText(const Setting& s, int row)
{
    if (row == kBefore) return words->before;
    if (row == kAfter) return words->after;
    if (s.kind == Setting::Toggle) return row ? words->on : words->off;
    return s.values[size_t(row)];
}
void FillValues(OptionInfo& info, const Setting& s, const Window& w)
{
    std::vector<std::wstring> texts, helps;
    for (int row : Rows(s, w)) {
        texts.push_back(ValueText(s, row));
        helps.push_back(row < 0 ? words->more_help : s.help);
    }
    Drop(memory, info.values);
    Drop(memory, info.value_helps);
    info.values = MakeStrings(memory, texts);
    info.value_helps = MakeStrings(memory, helps);
}
std::wstring Help(const Setting& s)
{
    if (Fixed(s)) return std::wstring(words->text_help) + L" " + s.file.substr(s.file.find_last_of(L'\\') + 1);
    return s.live ? s.help : s.help + L" " + words->restart;
}
PageData MakePage(const Page& page, const std::vector<Window>& w)
{
    PageData out{};
    out.help = MakeString(memory, page.error.empty() ? page.description : page.error);
    std::vector<OptionInfo> infos;
    if (!page.error.empty()) {
        OptionInfo i{};
        i.option = kOurOption;
        i.text = MakeString(memory, words->file);
        i.help = MakeString(memory, page.error);
        i.values = MakeStrings(memory, {words->file_value});
        i.value_helps = MakeStrings(memory, {page.error});
        infos.push_back(i);
    } else for (size_t n = 0; n < page.settings.size(); ++n) {
        const Setting& s = page.settings[n];
        OptionInfo i{};
        i.kind = s.gauge;
        i.option = kOurOption;
        i.text = MakeString(memory, s.label);
        i.help = MakeString(memory, Help(s));
        i.low = s.low; i.high = s.high;
        if (!s.gauge) FillValues(i, s, w[n]);
        infos.push_back(i);
    }
    Append(memory, out.infos, infos);
    return out;
}

void ShowRows(Menu m, const std::vector<uint8_t>& ids, int row)
{
    Array<uint8_t> list{};
    Append(memory, list, ids);
    if (Ids(m).data) Free(Ids(m).data);
    Ids(m) = list;
    void* box = Categories(m);
    if (!box) return;
    // The list scrolls when it may not show every row at once: the same three fields the game sets for a long page of options
    const int32_t most = ids.size() > 15 ? 15 : 0;
    uint8_t* inner = At<uint8_t*>(box, 0x7D8);
    if (inside || most || At<int32_t>(box, 0x75C) == 15) {
        At<int32_t>(box, 0x75C) = most;
        if (inner) {
            At<int32_t>(inner, 0x734) = most;
            if (uint8_t* list_box = At<uint8_t*>(inner, 0x4F8)) At<int32_t>(list_box, 0x46C) = most;
        }
    }
    Call<void (*)(void*, int32_t)>(sites.set_count, box, int32_t(ids.size()));
    Call<void (*)(void*)>(sites.refresh, box);
    CategoryRow(m) = row;
    Call<void (*)(void*, int32_t, int32_t, uint32_t, uint8_t, void*)>(sites.select, box, 0, row, 0u, uint8_t(0), nullptr);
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
void Change(Menu m, Page& page, const std::vector<std::pair<size_t, int>>& changes)
{
    std::vector<std::pair<size_t, int>> changed;
    for (const auto& c : changes) if (c.second != page.settings[c.first].current) changed.push_back(c);
    if (changed.empty()) return;
    std::wstring why;
    Save(page, changed, &why);
    for (const auto& [n, value] : changed) {
        const Setting& s = page.settings[n];
        const bool ok = s.current == value;
        rb::Log("%s: %s = %s%s%s", Utf8(page.name).c_str(), Utf8(s.key).c_str(), Utf8(s.values[size_t(value)]).c_str(), ok ? "" : " NOT SAVED: ", ok ? "" : Utf8(why).c_str());
        if (OptionInfo* info = Row(m, int(n))) {
            Drop(memory, info->help);
            info->help = MakeString(memory, ok ? Help(s) : std::wstring(words->not_saved) + L" " + why);
        }
    }
}
// The game opens a pop-up beside its row and has no lists long enough to leave the screen there. Ours move up until they fit.
void OpenPopup(Menu m, int32_t row)
{
    option(m, row);
    const OptionInfo* info = Row(m, row);
    void* tree = At<void*>(m, 0x198);
    if (!info || State(m) != 4 || !tree) return;
    void* popup = Call<void* (*)(void*, uintptr_t)>(sites.find_widget, tree, sites.popup_name);
    const float lowest = 500.0f - 52.0f * float(info->values.num);     // a row is 52 high; this ends the box above the help line
    if (!popup || At<float>(popup, 0x94) <= lowest) return;
    At<float>(popup, 0x94) = lowest;
    Call<void (*)(void*)>(sites.place, popup);
}

// ---- The game's calls, with ours around them ----
void OnConstruct(Menu m)
{
    construct(m);
    LARGE_INTEGER t0, t1, f;
    QueryPerformanceCounter(&t0);
    current = nullptr;
    inside = false;
    pending = Nothing;
    if (!Ids(m).data || Ids(m).num < 3 || !Labels(m).data || Labels(m).num < 8 || !Pages(m).data || Pages(m).num < 5) {
        rb::Log("the Options screen is not filled as expected (%d categories, %d labels, %d pages): left alone", Ids(m).num, Labels(m).num, Pages(m).num);
        return;
    }
    if (!first) first = Labels(m).num;
    if (first + 1 + kMostPages > 255) return;
    words = &WordsFor(GameText(L"$menu_options_0001_0006"));

    // The game makes a new menu on each visit. In one it uses again, our pages of the last time are still there: those are filled anew.
    std::vector<std::wstring> log;
    static bool logged = false;
    pages = FindPages(places, &log);
    if (!logged) for (const auto& l : log) rb::Log("%s", Utf8(l).c_str());
    logged = true;
    if (pages.empty()) return;
    for (Page& p : pages) if (p.error.empty()) {
        LoadValues(p);
        if (!p.error.empty()) rb::Log("%s: %s", Utf8(p.name).c_str(), Utf8(p.error).c_str());
    }
    windows.assign(pages.size(), {});
    for (size_t p = 0; p < pages.size(); ++p)
        for (const Setting& s : pages[p].settings) { windows[p].emplace_back(); windows[p].back().Show(s.current); }

    PageMap& map = Pages(m);
    std::vector<std::pair<uint8_t, PageData>> add;
    std::vector<String> labels;
    const auto put = [&](int id, const std::wstring& label, PageData page) {
        if (Element* e = FindPage(map, uint8_t(id))) std::swap(e->page, page);   // the old page's memory is lost, a few kilobytes
        else add.emplace_back(uint8_t(id), page);
        if (id < Labels(m).num) { Drop(memory, Labels(m).data[id]); Labels(m).data[id] = MakeString(memory, label); }
        else labels.push_back(MakeString(memory, label));
    };
    PageData mods{};
    mods.help = MakeString(memory, words->mods_help);
    put(first, words->mods, mods);
    for (size_t p = 0; p < pages.size(); ++p) put(first + 1 + int(p), pages[p].name, MakePage(pages[p], windows[p]));
    if (!AddPages(memory, map, add)) { rb::Log("no room for the pages"); return; }
    Append(memory, Labels(m), labels);

    current = m;
    main_ids.assign(Ids(m).data, Ids(m).data + Ids(m).num);
    main_ids.push_back(uint8_t(first));
    ShowRows(m, main_ids, std::max(0, CategoryRow(m)));
    QueryPerformanceCounter(&t1);
    QueryPerformanceFrequency(&f);
    rb::Log("Options opened: %d mod pages, language %s, %.2f ms", int(pages.size()), Utf8(words->code).c_str(), double(t1.QuadPart - t0.QuadPart) * 1000 / double(f.QuadPart));
}
void OnCategory(Menu m, int32_t row, bool b)
{
    if (m != current || row < 0 || row >= Ids(m).num) return category(m, row, b);
    if (Ids(m).data[row] == first) {
        main_row = row;
        pending = OpenMods;                    // not in the middle of the row's own click
        return;
    }
    category(m, row, b);
    if (Page* page = OpenPage(m)) Title(m, page->name);
}
void OnTick(Menu m, void* geometry, float seconds)
{
    tick(m, geometry, seconds);
    if (m != current || pending == Nothing || State(m) != 1) return;
    const auto what = pending;
    pending = Nothing;
    if (what == OpenMods) {
        std::vector<uint8_t> ids;
        for (size_t p = 0; p < pages.size(); ++p) ids.push_back(uint8_t(first + 1 + int(p)));
        inside = true;
        ShowRows(m, ids, 0);
    } else {
        ShowRows(m, main_ids, main_row);
        inside = false;
    }
}
void* OnKeyDown(Menu m, void* reply, void* geometry, uint8_t* event)
{
    if (m != current) return key_down(m, reply, geometry, event);
    const uint8_t before = State(m);
    const bool cancel = At<uint64_t>(event, 0x20) == *reinterpret_cast<const uint64_t*>(sites.cancel_key) && !event[0x10];
    if (inside && before == 1 && cancel) {
        // In a state it doesn't know, the game plays the cancel sound, says the key is dealt with and does nothing else
        State(m) = 0xFF;
        void* r = key_down(m, reply, geometry, event);
        State(m) = 1;
        pending = LeaveMods;
        return r;
    }
    void* r = key_down(m, reply, geometry, event);
    if (before == 4 && State(m) == 2) {        // a pop-up was left: back to the part of the list that holds the value in use
        Page* page = OpenPage(m);
        const size_t n = size_t(OptionRow(m));
        if (page && n < page->settings.size() && Window::Needed(page->settings[n].values.size())) {
            const Setting& s = page->settings[n];
            Window& w = windows[size_t(page - pages.data())][n];
            const int shown = w.start;
            w.Show(s.current);
            if (OptionInfo* info = Row(m, int(n)); info && w.start != shown) { FillValues(*info, s, w); RefreshOptions(m); }
        }
    }
    return r;
}
void OnOption(Menu m, int32_t row)
{
    if (Page* page = OpenPage(m)) {
        if (!page->error.empty() || row < 0 || size_t(row) >= page->settings.size() || Fixed(page->settings[size_t(row)])) return;   // only to read
    }
    if (OpenPage(m)) OpenPopup(m, row); else option(m, row);
}
void OnApply(Menu m, int32_t row)
{
    Page* page = OpenPage(m);
    const size_t n = size_t(OptionRow(m));
    if (page && n < page->settings.size()) {
        const Setting& s = page->settings[n];
        Window& w = windows[size_t(page - pages.data())][n];
        const auto rows = Rows(s, w);
        if (row < 0 || size_t(row) >= rows.size()) return;
        if (rows[size_t(row)] < 0) {           // Previous or Next: the same pop-up again, with other values
            w.Turn(rows[size_t(row)] == kAfter ? 1 : -1, s.values.size());
            if (OptionInfo* info = Row(m, int(n))) { FillValues(*info, s, w); State(m) = 2; OpenPopup(m, int32_t(n)); }
            return;
        }
    }
    apply(m, row);
}
int32_t OnGet(Menu m, uint8_t id, int32_t row)
{
    const int p = m == current ? PageOf(id) : -1;
    if (p < 0) return get(m, id, row);
    const Page& page = pages[size_t(p)];
    if (row < 0 || size_t(row) >= page.settings.size() || !page.error.empty()) return 0;
    const Setting& s = page.settings[size_t(row)];
    if (s.gauge) return s.low + s.current;
    const auto rows = Rows(s, windows[size_t(p)][size_t(row)]);
    const auto it = std::find(rows.begin(), rows.end(), s.current);
    return it == rows.end() ? -1 : int32_t(it - rows.begin());
}
void OnSet(Menu m, uint8_t what, int32_t value)
{
    if (what != kOurOption) return set(m, what, value);
    Page* page = OpenPage(m);
    const size_t n = size_t(OptionRow(m));
    if (!page || n >= page->settings.size()) return;
    const Setting& s = page->settings[n];
    if (s.gauge) { if (value >= s.low && value <= s.high) Change(m, *page, {{n, value - s.low}}); return; }
    const auto rows = Rows(s, windows[size_t(page - pages.data())][n]);
    if (value >= 0 && size_t(value) < rows.size() && rows[size_t(value)] >= 0) Change(m, *page, {{n, rows[size_t(value)]}});
}
void OnReset(Menu m)
{
    Page* page = OpenPage(m);
    if (!page) return reset(m);
    if (!page->error.empty()) return;
    rb::Log("%s: back to the defaults", Utf8(page->name).c_str());
    std::vector<std::pair<size_t, int>> defaults;
    for (size_t n = 0; n < page->settings.size(); ++n) if (!Fixed(page->settings[n])) defaults.emplace_back(n, page->settings[n].initial);
    Change(m, *page, defaults);
    for (size_t n = 0; n < page->settings.size(); ++n) {
        const Setting& s = page->settings[n];
        if (Fixed(s)) continue;
        Window& w = windows[size_t(page - pages.data())][n];
        w.Show(s.current);
        if (OptionInfo* info = Row(m, int(n)); info && Window::Needed(s.values.size())) FillValues(*info, s, w);
    }
    RefreshOptions(m);
}
}  // namespace

bool StartMenu(const Sites& found, const std::vector<std::wstring>& mod_places)
{
    sites = found;
    places = mod_places;
    // The one that adds our pages goes last: without it the others only pass calls on
    return rb::Hook("Get", sites.get, OnGet, &get) && rb::Hook("Set", sites.set, OnSet, &set) && rb::Hook("Reset", sites.reset, OnReset, &reset) &&
           rb::Hook("Apply", sites.apply, OnApply, &apply) && rb::Hook("Option", sites.option, OnOption, &option) &&
           rb::Hook("KeyDown", sites.key_down, OnKeyDown, &key_down) && rb::Hook("Category", sites.category, OnCategory, &category) &&
           rb::Hook("Tick", sites.tick, OnTick, &tick) && rb::Hook("Construct", sites.construct, OnConstruct, &construct);
}
}  // namespace relink
