#include "browser.h"
#include <windows.h>
#include <shellapi.h>
#include <algorithm>

namespace relink {
namespace {
const std::wstring kSearch = L"*search", kTools = L"*tools", kRestart = L"*restart", kOrder = L"order", kFolders = L"folders";
constexpr wchar_t kChoices = L'?';               // the submenu "?2" holds the choices of the third setting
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

void Browser::Look(Places where)
{
    std::map<std::wstring, std::vector<std::wstring>> found;
    for (const Mod& m : FindMods(where, &library.Used())) for (const auto& f : m.files) if (m.kind == Mod::Archive) {
        auto& all = found[m.key];
        for (auto& name : ArchiveFiles(FullPath(where, f))) all.push_back(std::move(name));
    }
    std::lock_guard<std::mutex> hold(lock);
    contents = std::move(found);
}
void Browser::Refresh()
{
    log.clear();
    std::vector<std::wstring> all = places;
    all.insert(all.end(), library.Where().extra.begin(), library.Where().extra.end());
    pages = FindPages(all, &log);
    for (Page& p : pages) if (p.error.empty()) {
        LoadValues(p);
        for (const Setting& s : p.settings) if (!s.live && p.error.empty()) first_values.try_emplace(Id(s), s.values[size_t(s.current)]);
    }
    Catch();
    items.clear();
    std::vector<bool> used(pages.size());
    for (Mod& m : library.List()) {
        Item item{std::move(m)};
        for (size_t p = 0; p < pages.size(); ++p) {
            const std::wstring a = Lower(pages[p].folder), b = Lower(item.mod.folder);
            if ((item.mod.kind == Mod::Archive && !item.mod.ours) || used[p] || b.empty() || a.compare(0, b.size(), b) || (a.size() > b.size() && a[b.size()] != L'\\')) continue;
            used[p] = true;
            if (pages[p].settings.empty() && pages[p].error.empty()) break;   // it only says who made it, and the mod has that already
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
        item.mod.id = pages[p].id; item.mod.icon = pages[p].icon; item.mod.banner = pages[p].banner;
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
    return library.OrderPending() || library.FoldersPending() || library.Current() != library.Running() || std::any_of(items.begin(), items.end(), [&](const Item& i) { return Waits(i); });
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
    out.push_back({kSearch, std::wstring(W(Say::Search)) + (narrowed ? L" (" + std::to_wstring(found.size()) + L")" : L""), W(Say::SearchHelp), L"search"});
    const std::wstring newest = newer ? newer() : L"";
    out.push_back({kTools, newest.empty() ? std::wstring(L"reLink") : L"reLink [" + newest + L"]", newest.empty() ? W(Say::ToolsHelp) : W(Say::NewVersionHelp), L"utility"});
    if (Pending()) out.push_back({kRestart, W(Say::Restart), W(Say::RestartHelp), L"restart"});
    for (const Item* i : found) {
        if (out.size() >= most) break;
        const Mod& m = i->mod;
        std::wstring label = (m.favorite ? L"★ " : L"") + m.name;
        if (library.Failed(m.key)) label += std::wstring(L" [") + W(Say::Failed) + L"]";
        else if (m.ours && m.on && m.Blocked()) label += std::wstring(L" [") + W(Say::Blocked) + L"]";
        else if (Waits(*i)) label += std::wstring(L" [") + W(Say::Waiting) + L"]";
        else if (!m.on) label += std::wstring(L" [") + words->off + L"]";
        const std::wstring help = i->page >= 0 && !pages[size_t(i->page)].error.empty() ? pages[size_t(i->page)].error : m.description;
        out.push_back({m.key, label, help.empty() ? std::wstring(W(Say::ListKeys)) : help.size() < 70 ? help + L"  " + W(Say::ListKeys) : help,
                       !m.icon.empty() ? m.icon : m.kind == Mod::Archive ? L"archive" : m.kind == Mod::Plugin ? L"plugin" : m.kind == Mod::Ue4ss ? L"script" : L"gameplay", m.banner});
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
    const Mod before = i->mod;
    if (!library.Switch(before, !before.on, &why)) return std::wstring(words->not_saved) + L" " + why;
    Refresh();
    // A plugin that can come and go does so at once, and those that need it with it
    if (run) for (int again = 0; again < 8; ++again) {
        bool any = false;
        const auto needs = [](const Mod& a, const Mod& b) { return std::any_of(a.management.needs.begin(), a.management.needs.end(), [&](const auto& id) { return !_wcsicmp(id.c_str(), b.id.c_str()); }); };
        for (const Item& o : items) {
            const Mod& m = o.mod;
            if (!m.ours || !m.management.hot || !m.Pending() || library.Failed(m.key)) continue;
            // starts after what it needs, stops before it
            if (std::any_of(items.begin(), items.end(), [&](const Item& x) { return m.running ? x.mod.running && needs(x.mod, m) : !x.mod.running && needs(m, x.mod); })) continue;
            any |= run(m.key, !m.running);
        }
        if (!any) break;
        Refresh();
    }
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
    std::vector<std::pair<size_t, int>> now;
    for (const auto& c : changes) if (c.second != pages[page].settings[c.first].current) now.push_back(c);
    std::wstring why;
    if (now.empty()) return L"";
    const bool ok = Save(pages[page], now, &why);
    if (changed) for (const auto& [n, v] : now) if (const Setting& s = pages[page].settings[n]; s.live && s.current == v) changed(pages[page], s);
    if (ok) return L"";
    return std::wstring(words->not_saved) + L" " + why;
}
Row Browser::SettingRow(size_t p, size_t n)
{
    const Setting& s = pages[p].settings[n];
    Row r;
    r.label = s.label;
    r.help = s.live ? s.help : s.help + L" " + words->restart;
    r.reset = [this, p, n] { return Change(p, {{n, pages[p].settings[n].initial}}); };
    r.picture = s.preview;
    if (s.typed) {
        r.does = Row::Type;
        r.draft = s.values[size_t(s.current)];
        r.values = {r.draft.empty() ? L"-" : r.draft};
        r.help += std::wstring(L" ") + W(Say::TypeKeys);
        r.type = [this, p, n](const std::wstring& text) {
            std::wstring why;
            if (!SaveTyped(pages[p], n, text, &why)) return std::wstring(words->not_saved) + L" " + why;
            if (changed && pages[p].settings[n].live) changed(pages[p], pages[p].settings[n]);
            return std::wstring();
        };
        return r;
    }
    if (s.control == Setting::Check) {
        r.does = Row::Press;
        r.values = {s.current ? words->on : words->off};
        r.press = [this, p, n] { return Change(p, {{n, !pages[p].settings[n].current}}); };
        return r;
    }
    if (s.control == Setting::Search) {
        r.does = Row::Open;
        r.values = {s.values[size_t(s.current)] + L"  ›"};
        r.submenu = kChoices + std::to_wstring(n);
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
Row Browser::ChoiceRow(size_t p, size_t n, int v)            // one choice as a row of its own
{
    const Setting& s = pages[p].settings[n];
    Row r;
    r.does = Row::Press;
    r.values = {(s.current == v ? L"● " : L"○ ") + s.values[size_t(v)]};
    r.help = s.live ? s.help : s.help + L" " + words->restart;
    r.picture = s.preview;
    r.press = [this, p, n, v] { return Change(p, {{n, v}}); };
    r.reset = [this, p, n] { return Change(p, {{n, pages[p].settings[n].initial}}); };
    return r;
}
void Browser::ChoiceRows(Screen& screen, size_t p, size_t n)
{
    if (n >= pages[p].settings.size()) return;
    const Setting& s = pages[p].settings[n];
    const std::wstring here = pages[p].id + L"|" + s.id;
    if (choice_page != here) { choice_page = here; choice_filter.clear(); }
    screen.title = s.label;
    Row f;
    f.does = Row::Type; f.label = W(Say::SearchText); f.draft = choice_filter; f.values = {choice_filter.empty() ? L"-" : choice_filter};
    f.help = std::wstring(W(Say::ChoiceHelp)) + L" " + W(Say::TypeKeys);
    f.type = [this](const std::wstring& t) { choice_filter = t; return std::wstring(); };
    f.reset = [this] { choice_filter.clear(); return std::wstring(); };
    f.picture = s.preview;
    screen.rows.push_back(f);
    for (size_t v = 0; v < s.values.size(); ++v) if (choice_filter.empty() || Holds(s.values[v], Lower(choice_filter))) screen.rows.push_back(ChoiceRow(p, n, int(v)));
    screen.reset_all = [this, p, n] { return Change(p, {{n, pages[p].settings[n].initial}}); };
}
void Browser::SettingRows(Screen& screen, size_t p, const std::wstring& submenu)
{
    if (!submenu.empty() && submenu[0] == kChoices) return ChoiceRows(screen, p, size_t(_wtoi(submenu.c_str() + 1)));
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
        if (s.control != Setting::Radio) { screen.rows.push_back(SettingRow(p, n)); continue; }
        for (size_t v = 0; v < s.values.size(); ++v) {
            screen.rows.push_back(ChoiceRow(p, n, int(v)));
            if (!v) screen.rows.back().label = s.label;
        }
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
    s.picture = m.banner;
    if (submenu.empty() && m.switchable) {
        Row r;
        r.does = Row::Pick; r.label = W(Say::Enabled); r.values = {words->on, words->off}; r.current = m.on ? 0 : 1;
        r.help = m.management.hot && m.ours ? std::wstring(W(Say::EnabledHelp)) : std::wstring(W(Say::EnabledHelp)) + L" " + words->restart;
        r.pick = [this, id = m.key](int v) { Item* i = Find(id); return i && i->mod.on != !v ? ToggleOn(id) : std::wstring(); };
        s.rows.push_back(r);
    }
    if (submenu.empty() && !m.lacks.empty()) s.rows.push_back(Info(W(Say::Needs), Join(m.lacks, 1), Join(m.lacks, 4) + L". " + W(Say::NeedsHelp)));
    if (submenu.empty() && !m.clashes.empty()) s.rows.push_back(Info(W(Say::Clashes), Join(m.clashes, 1), Join(m.clashes, 4) + L". " + W(Say::ClashesHelp)));
    if (submenu.empty() && !m.variant.empty()) {
        Row r;
        const auto& all = m.management.variants;
        r.does = Row::Pick; r.label = W(Say::Variant); r.values = all; r.current = int(std::find(all.begin(), all.end(), m.variant) - all.begin());
        r.help = std::wstring(W(Say::VariantHelp)) + L" " + words->restart;
        const auto pick = [this, id = m.key](int v) {
            Item* i = Find(id);
            std::wstring why;
            if (!i || library.SetVariant(i->mod, i->mod.management.variants[size_t(v)], &why)) { Refresh(); return std::wstring(); }
            return std::wstring(words->not_saved) + L" " + why;
        };
        r.pick = pick;
        r.reset = [pick] { return pick(0); };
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
    std::vector<std::wstring> files;
    for (const auto& file : m.files) files.push_back(m.ours ? LastPart(file) : file);
    std::wstring about = Join(files, 3);
    if (about.empty()) about = m.folder.empty() && !m.files.empty() ? m.files[0] : LastPart(m.folder);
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
    l.pick = [this, loadouts](int v) { return UseLoadout(loadouts[size_t(v)]); };
    s.rows.push_back(l);
    Row w;
    w.does = Row::Pick; w.label = W(Say::Own); w.help = W(Say::OwnHelp); w.values = {words->on, words->off}; w.current = library.Own(library.Current()) ? 0 : 1;
    w.pick = [this](int v) { return OwnSettings(!v); };
    s.rows.push_back(w);
    Row n;
    n.does = Row::Type; n.label = W(Say::NewLoadout); n.help = std::wstring(W(Say::NewLoadoutHelp)) + L" " + W(Say::TypeKeys); n.values = {L"…"};
    for (int i = int(loadouts.size()) + 1;; ++i) {
        n.draft = L"Loadout " + std::to_wstring(i);
        if (std::none_of(loadouts.begin(), loadouts.end(), [&](const auto& o) { return !_wcsicmp(o.c_str(), n.draft.c_str()); })) break;
    }
    n.type = [this](const std::wstring& name) {
        std::wstring why;
        if (!library.Create(name, true, &why)) return std::wstring(words->not_saved) + L" " + why;
        return UseLoadout(name);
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
    if (library.Safe() || library.CanRestore()) {
        Row g;
        g.does = Row::Pick; g.label = W(Say::Restore); g.help = std::wstring(W(Say::RestoreHelp)) + L" " + words->restart; g.values = {W(Say::Cancel), W(Say::RestoreNow)};
        g.pick = [this](int v) {
            std::wstring why, error;
            if (!v) return std::wstring();
            const std::wstring from = library.Own(library.Current()) ? library.Current() : L"";
            if (!from.empty()) error = Snapshot(from);
            if (error.empty() && !library.Restore(&why)) error = std::wstring(words->not_saved) + L" " + why;
            if (error.empty() && !from.empty()) error = Bring(L"", from);
            Refresh();
            return error;
        };
        s.rows.push_back(g);
    }
    if (choose_folder || !library.Folders().empty()) {
        Row d;
        d.does = Row::Open; d.label = W(Say::Folders); d.help = W(Say::FoldersHelp); d.submenu = kFolders;
        d.values = {(library.Folders().empty() ? L"" : std::to_wstring(library.Folders().size()) + L"  ") + std::wstring(L"›")};
        s.rows.push_back(d);
    }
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
    if (updates) {
        Row u;
        u.does = Row::Pick; u.label = W(Say::Updates); u.help = W(Say::UpdatesHelp); u.values = {words->on, words->off}; u.current = updates() ? 0 : 1;
        u.pick = [this](int v) { set_updates(!v); return std::wstring(); };
        u.reset = [this] { set_updates(0); return std::wstring(); };
        s.rows.push_back(u);
    }
    if (const std::wstring v = newer ? newer() : L""; !v.empty()) s.rows.push_back(Info(W(Say::NewVersion), v, W(Say::NewVersionHelp)));
    if (library.Safe()) s.rows.push_back(Info(W(Say::SafeMode), words->on, W(Say::SafeModeHelp)));
    s.rows.push_back(Info(W(Say::Version), Wide(RELINK_VERSION), L"reLink for Remake " + Wide(RELINK_VERSION) + L". Skyler Wallace, CaitGPT"));
    return s;
}
// ---- Settings that belong to one loadout ----
// The mods' files always hold the settings in use. What another loadout has is kept beside it, and put into those files when it is used.
// A mod that isn't there at that moment, or whose file can't be written, still holds another loadout's settings. `waiting` says whose; it is put
// right as soon as the mod is back.
const wchar_t* const kWaiting = L"_waiting";
bool Browser::ReadKept(const std::wstring& loadout, Kept* out, std::wstring* error) const   // none yet: true and empty
{
    out->clear();
    std::string bytes;
    const std::wstring path = library.SettingsFile(loadout);
    if (!ReadFile(path, &bytes, 8 << 20)) {
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES && GetLastError() != ERROR_ACCESS_DENIED) return true;
        *error = std::wstring(words->not_saved) + L" " + LastPart(path);
        return false;
    }
    try {
        for (const auto& [id, values] : ParseJson(bytes).members) for (const auto& [key, v] : values.members) if (v.type == Json::String) (*out)[id][key] = v.text;
    } catch (const std::exception&) {                          // set aside, not lost
        out->clear();
        MoveFileExW(path.c_str(), (path + L".broken").c_str(), MOVEFILE_REPLACE_EXISTING);
    }
    return true;
}
bool Browser::WriteKept(const std::wstring& loadout, const Kept& kept) const
{
    const std::wstring path = library.SettingsFile(loadout);
    std::wstring text;
    for (const auto& [id, values] : kept) {
        std::wstring all;
        for (const auto& [key, v] : values) all += (all.empty() ? L" " : L", ") + Quote(key) + L": " + Quote(v);
        text += (text.empty() ? L"\n  " : L",\n  ") + Quote(id) + L": {" + all + L" }";
    }
    return MakeFolders(path.substr(0, path.find_last_of(L'\\'))) && WriteFile(path, Utf8(L"{" + text + L"\n}\n"));
}
std::map<std::wstring, std::wstring> Browser::Values(const Page& p)
{
    std::map<std::wstring, std::wstring> all;
    for (const Setting& s : p.settings) all[s.id] = s.values[size_t(s.current)];
    return all;
}
std::wstring Browser::Put(size_t p, const std::map<std::wstring, std::wstring>& kept)
{
    std::vector<std::pair<size_t, int>> changes;
    for (size_t n = 0; n < pages[p].settings.size(); ++n) {
        Setting& s = pages[p].settings[n];
        const auto v = kept.find(s.id);
        if (v == kept.end()) continue;
        auto at = std::find(s.values.begin(), s.values.end(), v->second);
        if (at == s.values.end()) {                           // what the player typed, or had written there; not one that an update of the mod took away
            if (s.kind == Setting::Toggle || s.gauge || (s.kind == Setting::Text && !s.typed)) continue;
            at = s.values.insert(s.values.end(), v->second);
        }
        changes.emplace_back(n, int(at - s.values.begin()));
    }
    return Change(p, changes);
}
std::wstring Browser::Snapshot(const std::wstring& loadout)
{
    Kept kept, waiting;
    std::wstring error;
    if (!ReadKept(loadout, &kept, &error) || !ReadKept(kWaiting, &waiting, &error)) return error;
    for (Page& p : pages) if (p.error.empty() && !p.id.empty() && !p.settings.empty() && !waiting.count(p.id)) {
        LoadValues(p);
        if (p.error.empty()) kept[p.id] = Values(p);
    }
    return WriteKept(loadout, kept) ? L"" : std::wstring(words->not_saved) + L" " + LastPart(library.SettingsFile(loadout));
}
std::wstring Browser::Bring(const std::wstring& loadout, const std::wstring& from)
{
    Kept kept, waiting;
    std::wstring error;
    if (!ReadKept(loadout, &kept, &error) || !ReadKept(kWaiting, &waiting, &error)) return error;
    for (const auto& [id, values] : kept) {
        size_t p = 0;
        while (p < pages.size() && !(pages[p].error.empty() && pages[p].id == id)) ++p;
        const std::wstring e = p < pages.size() ? Put(p, values) : L"";
        if (!e.empty()) error = e;
        if (p < pages.size() && e.empty()) waiting.erase(id);
        else waiting[id].try_emplace(L"from", from);
    }
    if (!WriteKept(kWaiting, waiting) && error.empty()) error = std::wstring(words->not_saved) + L" " + LastPart(library.SettingsFile(kWaiting));
    return error;
}
void Browser::Catch()
{
    Kept waiting, kept, theirs;
    std::wstring error;
    if (!ReadKept(kWaiting, &waiting, &error) || waiting.empty()) return;
    const std::wstring now = library.Own(library.Current()) ? library.Current() : L"";
    if (!ReadKept(now, &kept, &error)) return;
    bool any = false;
    for (size_t p = 0; p < pages.size(); ++p) {
        const auto w = pages[p].error.empty() ? waiting.find(pages[p].id) : waiting.end();
        if (w == waiting.end()) continue;
        const std::wstring from = w->second[L"from"];
        if (from != now) {
            const bool there = GetFileAttributesW(library.SettingsFile(from).c_str()) != INVALID_FILE_ATTRIBUTES;   // or that loadout was removed
            if (there && !ReadKept(from, &theirs, &error)) continue;
            theirs[pages[p].id] = Values(pages[p]);
            if (there && !WriteKept(from, theirs)) continue;
            if (const auto k = kept.find(pages[p].id); k != kept.end() && !Put(p, k->second).empty()) continue;
        }
        waiting.erase(w);
        any = true;
    }
    if (any) WriteKept(kWaiting, waiting);
}
std::wstring Browser::UseLoadout(const std::wstring& name)
{
    const std::wstring was = library.Current();
    if (name == was) return L"";
    const bool from = library.Own(was), to = library.Own(name);
    std::wstring why, error;
    if (Kept kept; (from || to) && !ReadKept(to ? name : L"", &kept, &error)) return error;   // before anything changes
    if (from || to) error = Snapshot(from ? was : L"");
    if (error.empty() && !library.Use(name, &why)) error = std::wstring(words->not_saved) + L" " + why;
    else if (error.empty() && (from || to)) error = Bring(to ? name : L"", from ? was : L"");
    Refresh();
    return error;
}
std::wstring Browser::OwnSettings(bool on)
{
    const std::wstring name = library.Current();
    if (library.Own(name) == on) return L"";
    std::wstring why, error = Snapshot(on ? L"" : name);
    if (error.empty() && !library.SetOwn(on, &why)) error = std::wstring(words->not_saved) + L" " + why;
    else if (error.empty()) error = Bring(on ? name : L"", on ? L"" : name);
    Refresh();
    return error;
}
const Setting* Browser::Value(const std::wstring& mod, const std::wstring& setting)
{
    if (pages.empty()) Refresh();
    for (const Page& p : pages) if (p.error.empty() && !_wcsicmp(p.id.c_str(), mod.c_str())) for (const Setting& s : p.settings) if (s.id == setting) return &s;
    return nullptr;
}

// ---- Mod folders outside the game ----
std::wstring Browser::AddFolder(const std::wstring& path)
{
    std::wstring why = FolderProblem(path, library.Where());
    auto all = library.Folders();
    for (const Folder& f : all) if (!_wcsicmp(f.path.c_str(), path.c_str())) return L"";
    if (why.empty() && all.size() >= 16) why = L"16 folders at most.";
    all.push_back({path, true});
    if (!why.empty() || !library.SetFolders(all, &why)) return std::wstring(words->not_saved) + L" " + why;
    Refresh();
    return L"";
}
Screen Browser::FolderScreen()
{
    Screen s;
    s.title = W(Say::Folders); s.help = W(Say::FoldersHelp);
    const auto all = library.Folders();
    for (size_t i = 0; i < all.size(); ++i) {
        Row r;
        r.does = Row::Pick; r.label = LastPart(all[i].path); r.values = {words->on, words->off, W(Say::Remove)}; r.current = all[i].on ? 0 : 1;
        r.help = all[i].path + L"  " + W(Say::FolderHelp) + L" " + words->restart;
        r.pick = [this, all, i](int v) {
            auto next = all;
            if (v == 2) next.erase(next.begin() + ptrdiff_t(i)); else next[i].on = !v;
            std::wstring why;
            const bool ok = library.SetFolders(next, &why);
            Refresh();
            return ok ? L"" : std::wstring(words->not_saved) + L" " + why;
        };
        s.rows.push_back(r);
    }
    if (choose_folder) {
        Row a;
        a.does = Row::Press; a.label = W(Say::FolderAdd); a.help = W(Say::FolderAddHelp); a.values = {L"…"};
        a.press = [this] { choose_folder(); return std::wstring(); };
        s.rows.push_back(a);
    }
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
    if (library.FoldersPending()) names.push_back(W(Say::Folders));
    if (library.Current() != library.Running()) names.push_back(std::wstring(W(Say::Loadout)) + L": " + library.Current());
    for (const auto& n : names) s.rows.push_back(Info(n, W(Say::Waiting), words->restart));
    return s;
}
Screen Browser::Show(const std::wstring& entry, const std::wstring& submenu)
{
    if (entry == kSearch) return SearchScreen();
    if (entry == kTools) return submenu == kOrder ? OrderScreen() : submenu == kFolders ? FolderScreen() : ToolScreen();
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
             (library.Failed(m.key) ? L", NOT USABLE" : L"") + (m.ours ? L", started by reLink" : L"") + (m.variant.empty() ? L"" : L", variant " + m.variant) +
             (m.lacks.empty() ? L"" : L", needs " + Join(m.lacks, 5)) + (m.clashes.empty() ? L"" : L", conflicts with " + Join(m.clashes, 5)) + (m.overlaps.empty() ? L"" : L", same files as " + Join(m.overlaps, 5)) + L"\r\n";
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
