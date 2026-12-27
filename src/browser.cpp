#include "browser.h"
#include <windows.h>
#include <shellapi.h>
#include <algorithm>

namespace relink {
namespace {
const std::wstring kSearch = L"*search", kTools = L"*tools", kRestart = L"*restart", kOrder = L"order";
bool Holds(const std::wstring& text, const std::wstring& part) { return Lower(text).find(part) != std::wstring::npos; }
std::wstring LastPart(const std::wstring& path) { return path.substr(path.find_last_of(L"\\/") + 1); }
bool Below(const std::wstring& path, const std::wstring& parent)   // is `path` a submenu at or under `parent`
{
    return parent.empty() || path == parent || (path.size() > parent.size() && !path.compare(0, parent.size(), parent) && path[parent.size()] == L'/');
}
std::wstring Join(const std::vector<std::wstring>& all, size_t most)
{
    std::wstring out;
    for (size_t i = 0; i < all.size() && i < most; ++i) out += (i ? L", " : L"") + all[i];
    return all.size() > most ? out + L" +" + std::to_wstring(all.size() - most) : out;
}
std::wstring Id(const Setting& s) { return Lower(s.file) + L"|" + Lower(s.section) + L"|" + Lower(s.key); }
}  // namespace

void Browser::Look()
{
    std::map<std::wstring, std::vector<std::wstring>> found;
    const std::wstring paks = library.Where().paks;
    for (const Mod& m : FindMods(library.Where())) for (const auto& f : m.files) if (m.kind == Mod::Archive) {
        std::wstring path = paks + L"\\" + f;
        std::replace(path.begin(), path.end(), L'/', L'\\');
        auto& all = found[m.key];
        for (auto& name : ArchiveFiles(path)) all.push_back(std::move(name));
    }
    std::lock_guard<std::mutex> hold(lock);
    contents = std::move(found);
}
void Browser::Refresh()
{
    log.clear();
    pages = FindPages(places, &log);
    for (Page& p : pages) if (p.error.empty()) {
        LoadValues(p);
        for (const Setting& s : p.settings) if (!s.live && p.error.empty()) first_values.try_emplace(Id(s), s.values[size_t(s.current)]);
    }
    items.clear();
    std::vector<bool> used(pages.size());
    for (Mod& m : library.List()) {
        Item item{std::move(m)};
        for (size_t p = 0; p < pages.size(); ++p) {
            const std::wstring a = Lower(pages[p].folder), b = Lower(item.mod.folder);
            if (item.mod.kind == Mod::Archive || used[p] || a.compare(0, b.size(), b) || (a.size() > b.size() && a[b.size()] != L'\\')) continue;
            used[p] = true;
            item.page = int(p);
            item.mod.name = pages[p].name; item.mod.author = pages[p].author; item.mod.version = pages[p].version; item.mod.description = pages[p].description;
            break;
        }
        items.push_back(std::move(item));
    }
    for (size_t p = 0; p < pages.size(); ++p) if (!used[p]) {
        Item item;
        item.mod.kind = Mod::Page;
        item.mod.key = L"page:" + (pages[p].id.empty() ? Lower(LastPart(pages[p].folder)) : Lower(pages[p].id));
        item.mod.name = pages[p].name; item.mod.author = pages[p].author; item.mod.version = pages[p].version; item.mod.description = pages[p].description;
        item.mod.folder = pages[p].folder;
        item.mod.on = item.mod.running = true;
        item.mod.favorite = library.IsFavorite(item.mod.key);
        item.page = int(p);
        items.push_back(std::move(item));
    }
    // Archives with the same files
    std::lock_guard<std::mutex> hold(lock);
    std::map<std::wstring, std::vector<size_t>> owners;
    for (size_t i = 0; i < items.size(); ++i) if (const auto c = contents.find(items[i].mod.key); c != contents.end() && items[i].mod.kind == Mod::Archive)
        for (const auto& f : std::set<std::wstring>(c->second.begin(), c->second.end())) owners[f].push_back(i);
    std::set<std::pair<size_t, size_t>> pairs;
    for (const auto& [file, who] : owners) for (size_t a : who) for (size_t b : who) if (a != b) pairs.emplace(a, b);
    for (const auto& [a, b] : pairs) items[a].mod.overlaps.push_back(items[b].mod.name);
    std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
        return a.mod.favorite != b.mod.favorite ? a.mod.favorite : _wcsicmp(a.mod.name.c_str(), b.mod.name.c_str()) < 0;
    });
}
Browser::Item* Browser::Find(const std::wstring& id)
{
    for (Item& i : items) if (i.mod.key == id) return &i;
    return nullptr;
}
bool Browser::Waits(const Page& page) const
{
    if (!page.error.empty()) return false;
    for (const Setting& s : page.settings) if (!s.live) if (const auto f = first_values.find(Id(s)); f != first_values.end() && f->second != s.values[size_t(s.current)]) return true;
    return false;
}
bool Browser::Pending() const
{
    return library.OrderPending() || library.Current() != library.Running() || std::any_of(items.begin(), items.end(), [&](const Item& i) { return Waits(i); });
}
std::vector<const Browser::Item*> Browser::Matching() const
{
    std::vector<const Item*> out;
    const std::wstring part = Lower(search);
    for (const Item& i : items) {
        const Mod& m = i.mod;
        if (!part.empty() && !Holds(m.name, part) && !Holds(m.author, part) && !Holds(m.key, part) && !(i.page >= 0 && Holds(pages[size_t(i.page)].id, part))) continue;
        if (filter == On && !m.on) continue;
        if (filter == Off && m.on) continue;
        if (filter == Waiting && !Waits(i)) continue;
        if (filter == Shared && m.overlaps.empty()) continue;
        if (filter == Favorites && !m.favorite) continue;
        if (filter == WithSettings && (i.page < 0 || pages[size_t(i.page)].settings.empty())) continue;
        out.push_back(&i);
    }
    return out;
}
std::vector<Entry> Browser::Entries() const
{
    std::vector<Entry> out;
    const auto found = Matching();
    const bool narrowed = filter != All || !search.empty();
    out.push_back({kSearch, std::wstring(W(Say::Search)) + (narrowed ? L" (" + std::to_wstring(found.size()) + L")" : L""), W(Say::SearchHelp)});
    out.push_back({kTools, L"reLink", W(Say::ToolsHelp)});
    if (Pending()) out.push_back({kRestart, W(Say::Restart), W(Say::RestartHelp)});
    for (const Item* i : found) {
        if (out.size() >= most) break;
        const Mod& m = i->mod;
        std::wstring label = (m.favorite ? L"★ " : L"") + m.name;
        if (library.Failed(m.key)) label += std::wstring(L" [") + W(Say::Failed) + L"]";
        else if (Waits(*i)) label += std::wstring(L" [") + W(Say::Waiting) + L"]";
        else if (!m.on) label += std::wstring(L" [") + words->off + L"]";
        const std::wstring help = i->page >= 0 && !pages[size_t(i->page)].error.empty() ? pages[size_t(i->page)].error : m.description;
        out.push_back({m.key, label, help.empty() ? std::wstring(W(Say::ListKeys)) : help.size() < 70 ? help + L"  " + W(Say::ListKeys) : help});
    }
    return out;
}
std::wstring Browser::ToggleFavorite(const std::wstring& entry)
{
    Item* i = Find(entry);
    if (!i) return L"";
    if (!library.Favorite(entry, !i->mod.favorite)) return words->not_saved;
    Refresh();
    return L"";
}
std::wstring Browser::ToggleOn(const std::wstring& entry)
{
    Item* i = Find(entry);
    if (!i || !i->mod.switchable) return L"";
    std::wstring why;
    if (!library.Switch(i->mod, !i->mod.on, &why)) return std::wstring(words->not_saved) + L" " + why;
    Refresh();
    return L"";
}

// ---- Pages ----
Row Browser::Info(const std::wstring& label, const std::wstring& value, const std::wstring& help) const
{
    Row r;
    r.label = label; r.help = help; r.values = {value};
    return r;
}
std::wstring Browser::Change(size_t page, const std::vector<std::pair<size_t, int>>& changes)
{
    std::vector<std::pair<size_t, int>> changed;
    for (const auto& c : changes) if (c.second != pages[page].settings[c.first].current) changed.push_back(c);
    std::wstring why;
    if (changed.empty() || Save(pages[page], changed, &why)) return L"";
    return std::wstring(words->not_saved) + L" " + why;
}
Row Browser::SettingRow(size_t p, size_t n)
{
    const Setting& s = pages[p].settings[n];
    Row r;
    r.label = s.label;
    r.help = s.live ? s.help : s.help + L" " + words->restart;
    r.reset = [this, p, n] { return Change(p, {{n, pages[p].settings[n].initial}}); };
    if (s.typed) {
        r.does = Row::Type;
        r.draft = s.values[size_t(s.current)];
        r.values = {r.draft.empty() ? L"-" : r.draft};
        r.help += std::wstring(L" ") + W(Say::TypeKeys);
        r.type = [this, p, n](const std::wstring& text) {
            std::wstring why;
            return SaveTyped(pages[p], n, text, &why) ? L"" : std::wstring(words->not_saved) + L" " + why;
        };
        return r;
    }
    r.does = Row::Pick;
    if (s.kind == Setting::Toggle) {
        r.values = {words->on, words->off};
        r.current = s.current ? 0 : 1;
        r.pick = [this, p, n](int v) { return Change(p, {{n, v ? 0 : 1}}); };
    } else {
        r.values = s.values;
        r.current = s.current;
        r.gauge = s.gauge; r.low = s.low; r.high = s.high;
        r.pick = [this, p, n](int v) { return Change(p, {{n, v}}); };
    }
    return r;
}
void Browser::SettingRows(Screen& screen, size_t p, const std::wstring& submenu)
{
    const Page& page = pages[p];
    std::set<std::wstring> linked;
    std::wstring group;
    for (size_t n = 0; n < page.settings.size(); ++n) {
        const Setting& s = page.settings[n];
        if (!Below(s.page, submenu) || !Visible(page, n)) continue;
        if (s.page != submenu) {                              // a link to the next submenu on the way there
            const size_t from = submenu.empty() ? 0 : submenu.size() + 1, end = std::min(s.page.find(L'/', from), s.page.size());
            const std::wstring to = s.page.substr(0, end);
            if (!linked.insert(to).second) continue;
            Row r;
            r.does = Row::Open; r.label = to.substr(from); r.help = r.label; r.values = {L"›"}; r.submenu = to;
            screen.rows.push_back(r);
            group.clear();
            continue;
        }
        const std::wstring fold = page.id + L"|" + submenu + L"|" + s.group;
        if (s.group != group && !s.group.empty()) {
            Row r;
            r.does = Row::Press; r.label = s.group; r.help = W(Say::GroupHelp); r.values = {folded.count(fold) ? L"+" : L"-"};
            r.press = [this, fold] { if (!folded.erase(fold)) folded.insert(fold); return std::wstring(); };
            screen.rows.push_back(r);
        }
        group = s.group;
        if (!s.group.empty() && folded.count(fold)) continue;
        screen.rows.push_back(SettingRow(p, n));
    }
    screen.reset_all = [this, p, submenu] {
        std::vector<std::pair<size_t, int>> all;
        for (size_t n = 0; n < pages[p].settings.size(); ++n) if (Below(pages[p].settings[n].page, submenu)) all.emplace_back(n, pages[p].settings[n].initial);
        return Change(p, all);
    };
}
Screen Browser::ModScreen(Item& item, const std::wstring& submenu)
{
    const Mod& m = item.mod;
    Screen s;
    s.title = submenu.empty() ? m.name : submenu.substr(submenu.find_last_of(L'/') + 1);
    s.help = m.description;
    if (submenu.empty() && m.switchable) {
        Row r;
        r.does = Row::Pick; r.label = W(Say::Enabled); r.values = {words->on, words->off}; r.current = m.on ? 0 : 1;
        r.help = std::wstring(W(Say::EnabledHelp)) + L" " + words->restart;
        r.pick = [this, id = m.key](int v) { Item* i = Find(id); return i && i->mod.on != !v ? ToggleOn(id) : std::wstring(); };
        s.rows.push_back(r);
    }
    if (item.page >= 0) {
        const Page& page = pages[size_t(item.page)];
        if (page.error.empty()) SettingRows(s, size_t(item.page), submenu);
        else s.rows.push_back(Info(words->file, words->file_value, page.error));
    }
    if (!submenu.empty()) return s;
    Row f;
    f.does = Row::Pick; f.label = W(Say::Favorite); f.help = W(Say::FavoriteHelp); f.values = {words->on, words->off}; f.current = m.favorite ? 0 : 1;
    f.pick = [this, id = m.key](int v) { Item* i = Find(id); return i && i->mod.favorite != !v ? ToggleFavorite(id) : std::wstring(); };
    s.rows.push_back(f);
    const Say kind = m.kind == Mod::Archive ? Say::KindArchive : m.kind == Mod::Plugin ? Say::KindPlugin : m.kind == Mod::Ue4ss ? Say::KindUe4ss : Say::KindPage;
    std::wstring about = Join(m.files, 3);
    if (about.empty()) about = LastPart(m.folder);
    s.rows.push_back(Info(W(Say::Kind), W(kind), about));
    if (!m.version.empty()) s.rows.push_back(Info(W(Say::Version), m.version, m.name + L" " + m.version));
    if (!m.author.empty()) s.rows.push_back(Info(W(Say::Author), m.author, m.author));
    if (!m.overlaps.empty()) s.rows.push_back(Info(W(Say::SameFiles), m.overlaps.size() == 1 ? m.overlaps[0] : std::to_wstring(m.overlaps.size()), Join(m.overlaps, 4) + L". " + W(Say::SameFilesHelp)));
    if (library.Failed(m.key)) s.rows.push_back(Info(W(Say::Status), W(Say::Failed), W(Say::FailedHelp)));
    return s;
}
Screen Browser::SearchScreen()
{
    Screen s;
    s.title = W(Say::Search); s.help = W(Say::SearchHelp);
    Row r;
    r.does = Row::Type; r.label = W(Say::SearchText); r.draft = search; r.values = {search.empty() ? L"-" : search};
    r.help = std::wstring(W(Say::SearchTextHelp)) + L" " + W(Say::TypeKeys);
    r.type = [this](const std::wstring& t) { search = t; return std::wstring(); };
    r.reset = [this] { search.clear(); return std::wstring(); };
    s.rows.push_back(r);
    Row f;
    f.does = Row::Pick; f.label = W(Say::Filter); f.help = W(Say::FilterHelp); f.current = filter;
    f.values = {W(Say::FilterAll), W(Say::FilterOn), W(Say::FilterOff), W(Say::Waiting), W(Say::SameFiles), W(Say::FilterFavorites), W(Say::FilterSettings)};
    f.pick = [this](int v) { filter = v; return std::wstring(); };
    f.reset = [this] { filter = All; return std::wstring(); };
    s.rows.push_back(f);
    s.rows.push_back(Info(W(Say::Found), std::to_wstring(Matching().size()) + L" / " + std::to_wstring(items.size()), W(Say::FoundHelp)));
    s.reset_all = [this] { search.clear(); filter = All; return std::wstring(); };
    return s;
}
Screen Browser::ToolScreen()
{
    Screen s;
    s.title = L"reLink"; s.help = W(Say::ToolsHelp);
    const auto loadouts = library.Loadouts();
    Row l;
    l.does = Row::Pick; l.label = W(Say::Loadout); l.help = std::wstring(W(Say::LoadoutHelp)) + L" " + words->restart; l.values = loadouts;
    l.current = int(std::find(loadouts.begin(), loadouts.end(), library.Current()) - loadouts.begin());
    l.pick = [this, loadouts](int v) {
        std::wstring why;
        const bool ok = library.Use(loadouts[size_t(v)], &why);
        Refresh();
        return ok ? L"" : std::wstring(words->not_saved) + L" " + why;
    };
    s.rows.push_back(l);
    Row n;
    n.does = Row::Type; n.label = W(Say::NewLoadout); n.help = std::wstring(W(Say::NewLoadoutHelp)) + L" " + W(Say::TypeKeys); n.values = {L"…"};
    for (int i = int(loadouts.size()) + 1;; ++i) {
        n.draft = L"Loadout " + std::to_wstring(i);
        if (std::none_of(loadouts.begin(), loadouts.end(), [&](const auto& o) { return !_wcsicmp(o.c_str(), n.draft.c_str()); })) break;
    }
    n.type = [this](const std::wstring& name) {
        std::wstring why;
        const bool ok = library.Create(name, true, &why) && library.Use(name, &why);
        Refresh();
        return ok ? L"" : std::wstring(words->not_saved) + L" " + why;
    };
    s.rows.push_back(n);
    std::vector<std::wstring> removable{W(Say::Cancel)};
    for (const auto& o : loadouts) if (o != L"Default" && o != library.Current()) removable.push_back(o);
    if (removable.size() > 1) {
        Row d;
        d.does = Row::Pick; d.label = W(Say::RemoveLoadout); d.help = W(Say::RemoveLoadoutHelp); d.values = removable;
        d.pick = [this, removable](int v) { std::wstring why; return !v || library.Remove(removable[size_t(v)], &why) ? L"" : why; };
        s.rows.push_back(d);
    }
    Row o;
    o.does = Row::Open; o.label = W(Say::Order); o.help = W(Say::OrderHelp); o.values = {L"›"}; o.submenu = kOrder;
    if (std::any_of(items.begin(), items.end(), [](const Item& i) { return i.mod.kind == Mod::Archive; })) s.rows.push_back(o);
    Row b;
    b.does = Row::Pick; b.label = W(Say::Report); b.help = W(Say::ReportHelp); b.values = {W(Say::Cancel), W(Say::ReportMake)};
    b.pick = [this](int v) { return v ? Report() : std::wstring(); };
    s.rows.push_back(b);
    if (quick_key) {
        Row k;
        k.does = Row::Pick; k.label = W(Say::Quick); k.help = W(Say::QuickHelp); k.values = {words->off};
        for (int i = 1; i <= 12; ++i) k.values.push_back(L"F" + std::to_wstring(i));
        k.current = quick_key();
        k.pick = [this](int v) { set_quick_key(v); return std::wstring(); };
        k.reset = [this] { set_quick_key(8); return std::wstring(); };
        s.rows.push_back(k);
    }
    if (library.Safe()) s.rows.push_back(Info(W(Say::SafeMode), words->on, W(Say::SafeModeHelp)));
    s.rows.push_back(Info(W(Say::Version), Wide(RELINK_VERSION), L"reLink for Remake " + Wide(RELINK_VERSION) + L". Skyler Wallace, CaitGPT"));
    return s;
}
Screen Browser::OrderScreen()
{
    Screen s;
    s.title = W(Say::Order); s.help = W(Say::OrderHelp);
    const auto keys = library.ArchiveOrder();
    std::vector<std::wstring> numbers;
    for (size_t i = 0; i < keys.size(); ++i) numbers.push_back(std::to_wstring(i + 1));
    for (size_t i = 0; i < keys.size(); ++i) {
        const Item* item = Find(keys[i]);
        Row r;
        r.does = Row::Pick; r.current = int(i); r.values = numbers;
        r.label = item ? item->mod.name : keys[i];
        if (item && !item->mod.on) r.label += std::wstring(L" [") + words->off + L"]";
        r.help = (item && !item->mod.overlaps.empty() ? std::wstring(W(Say::SameFiles)) + L": " + Join(item->mod.overlaps, 3) + L". " : L"") + W(Say::OrderRowHelp) + L" " + words->restart;
        r.pick = [this, keys, i](int v) {
            auto moved = keys;
            const auto key = moved[i];
            moved.erase(moved.begin() + ptrdiff_t(i));
            moved.insert(moved.begin() + v, key);
            std::wstring why;
            return library.SetOrder(moved, &why) ? L"" : std::wstring(words->not_saved) + L" " + why;
        };
        s.rows.push_back(r);
    }
    s.reset_all = [this] { std::wstring why; return library.SetOrder({}, &why) ? L"" : std::wstring(words->not_saved) + L" " + why; };
    return s;
}
Screen Browser::RestartScreen()
{
    Screen s;
    s.title = W(Say::Restart); s.help = W(Say::RestartHelp);
    Row r;
    r.does = Row::Pick; r.label = W(Say::Restart); r.help = W(Say::RestartWarning); r.values = {W(Say::RestartLater), W(Say::RestartNow)};
    r.pick = [this](int v) { if (v && restart) restart(); return std::wstring(); };
    s.rows.push_back(r);
    std::vector<std::wstring> names;
    for (const Item& i : items) if (Waits(i)) names.push_back(i.mod.name);
    if (library.OrderPending()) names.push_back(W(Say::Order));
    if (library.Current() != library.Running()) names.push_back(std::wstring(W(Say::Loadout)) + L": " + library.Current());
    for (const auto& n : names) s.rows.push_back(Info(n, W(Say::Waiting), words->restart));
    return s;
}
Screen Browser::Show(const std::wstring& entry, const std::wstring& submenu)
{
    if (entry == kSearch) return SearchScreen();
    if (entry == kTools) return submenu == kOrder ? OrderScreen() : ToolScreen();
    if (entry == kRestart) return RestartScreen();
    if (Item* i = Find(entry)) return ModScreen(*i, submenu);
    return {};
}

// ---- The report ----
std::wstring Browser::Report() const
{
    std::wstring t = L"reLink for Remake " + Wide(RELINK_VERSION) + L"\r\n\r\nWhat happened, where in the game (chapter, place), and what you did just before:\r\n\r\n\r\n\r\n---- please leave the rest ----\r\n";
    t += L"Game: " + game + L"\r\nLoadout: " + library.Running() + (library.Current() != library.Running() ? L" -> " + library.Current() : L"") + (library.Safe() ? L"\r\nSafe mode" : L"") + L"\r\n\r\nMods:\r\n";
    const wchar_t* kinds[] = {L"archive", L"plugin", L"UE4SS", L"page"};
    for (const Item& i : items) {
        const Mod& m = i.mod;
        t += L"  " + m.name + (m.version.empty() ? L"" : L" " + m.version) + L" (" + kinds[m.kind] + L"): " + (m.running ? L"on" : L"off") + (m.Pending() ? (m.on ? L", on after a restart" : L", off after a restart") : L"") +
             (library.Failed(m.key) ? L", NOT USABLE" : L"") + (m.overlaps.empty() ? L"" : L", same files as " + Join(m.overlaps, 5)) + L"\r\n";
        if (i.page >= 0 && !pages[size_t(i.page)].error.empty()) t += L"    " + pages[size_t(i.page)].error + L"\r\n";
    }
    t += L"\r\nLoad order of the archives, the last one wins:\r\n";
    for (const auto& k : library.ArchiveOrder()) t += L"  " + k + L"\r\n";
    for (const std::wstring& f : {library.Where().mods + L"\\reLink\\reLink.log", library.Where().mods + L"\\RebirthStarter.log"}) {
        std::string bytes;
        if (!ReadFile(f, &bytes, 1 << 20)) continue;
        if (bytes.size() > 12000) bytes = bytes.substr(bytes.find('\n', bytes.size() - 12000) + 1);
        t += L"\r\n" + LastPart(f) + L":\r\n" + Wide(bytes);
    }
    wchar_t home[MAX_PATH];                                   // no names of people
    if (const DWORD n = GetEnvironmentVariableW(L"USERPROFILE", home, MAX_PATH); n && n < MAX_PATH) {
        const std::wstring h = Lower(home);
        for (size_t at; (at = Lower(t).find(h)) != t.npos;) t.replace(at, h.size(), L"<user>");
    }
    SYSTEMTIME now;
    GetLocalTime(&now);
    wchar_t name[64];
    swprintf_s(name, L"\\Report %04d-%02d-%02d %02d-%02d-%02d.txt", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    const std::wstring folder = library.Where().data + L"\\Reports", path = folder + name;
    if (!MakeFolders(folder) || !WriteFile(path, "\xEF\xBB\xBF" + Utf8(t))) return std::wstring(words->not_saved) + L" " + path;
    if (open_reports) ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return L"";
}
}  // namespace relink
