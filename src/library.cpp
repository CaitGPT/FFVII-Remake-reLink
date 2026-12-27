#include "library.h"
#include "settings.h"
#include <windows.h>
#include <algorithm>
#include <mutex>
#include <stdexcept>

namespace relink {
std::wstring Lower(std::wstring text) { std::transform(text.begin(), text.end(), text.begin(), towlower); return text; }
namespace {
constexpr int kGamesOrder = 4;                  // what the game gives an archive in ~mods
constexpr int kOurOrder = 5000;                 // above what the game gives (4) and what a name ending in _P adds (100)
constexpr size_t kMostText = 1 << 20;
bool Exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }
template <class F> void Each(const std::wstring& folder, F f)   // f(name, is a folder)
{
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW((folder + L"\\*").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        const std::wstring name = d.cFileName;
        if (name != L"." && name != L"..") f(name, (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0);
    } while (FindNextFileW(h, &d));
    FindClose(h);
}
bool Ends(const std::wstring& name, const wchar_t* end)
{
    const size_t n = wcslen(end);
    return name.size() > n && !_wcsicmp(name.c_str() + name.size() - n, end);
}
void Archives(const std::wstring& paks, const std::wstring& below, int depth, std::vector<std::wstring>* out)
{
    Each(paks + (below.empty() ? L"" : L"\\" + below), [&](const std::wstring& name, bool folder) {
        const std::wstring path = below.empty() ? name : below + L"/" + name;
        if (folder) { if (depth < 8) Archives(paks, path, depth + 1, out); }
        else if (Ends(name, L".pak") && !GameArchive(path)) out->push_back(path);
    });
}
// "Better Hair-123-1-0-1700000000" -> "Better Hair": how Vortex names what it installs
std::wstring VortexName(std::wstring source)
{
    size_t end = source.size();
    int parts = 0;
    for (;;) {
        const size_t dash = source.rfind(L'-', end ? end - 1 : 0);
        if (dash == source.npos || dash == 0 || dash + 1 == end) break;
        if (std::any_of(source.begin() + ptrdiff_t(dash) + 1, source.begin() + ptrdiff_t(end), [](wchar_t c) { return !iswalnum(c) || (iswalpha(c) && !wcschr(L"vVabcABC", c)); })) break;
        if (std::none_of(source.begin() + ptrdiff_t(dash) + 1, source.begin() + ptrdiff_t(end), iswdigit)) break;
        end = dash;
        ++parts;
    }
    return parts >= 2 ? source.substr(0, end) : source;
}
std::map<std::wstring, std::wstring> VortexNames(const std::wstring& folder)   // a deployed file (lower case, with /) -> its mod
{
    std::map<std::wstring, std::wstring> names;
    Each(folder, [&](const std::wstring& name, bool is_folder) {
        if (is_folder || !Ends(name, L".json") || Lower(name).compare(0, 17, L"vortex.deployment")) return;
        std::string bytes;
        if (!ReadFile(folder + L"\\" + name, &bytes, 16 << 20)) return;
        try {
            const Json root = ParseJson(bytes);
            const Json* files = root.Get(L"files");
            if (files) for (const Json& f : files->items) {
                std::wstring path = Lower(f.Str(L"relPath"));
                std::replace(path.begin(), path.end(), L'\\', L'/');
                if (const std::wstring source = f.Str(L"source"); !source.empty()) names[path] = VortexName(source);
            }
        } catch (const std::exception&) {}
    });
    return names;
}
const std::set<std::wstring> kUe4ssOwn = {L"shared", L"actordumpermod", L"bpml_genericfunctions", L"bpmodloadermod", L"cheatmanagerenablermod", L"consolecommandsmod",
    L"consoleenablermod", L"jsbluaprofilermod", L"keybinds", L"linetracemod", L"splitscreenmod", L"eventviewermod", L"kismetdebuggermod"};

// The line "Mod : 1" of UE4SS's mods.txt: 1, 0, or -1 without one. With `set`: changes it and reports what it was.
int ListedTxt(std::string* text, const std::string& mod, int set = -1)
{
    for (size_t at = 0; at < text->size();) {
        const size_t end = std::min(text->find('\n', at), text->size());
        const size_t colon = text->find(':', at);
        if (colon < end) {
            size_t a = at, b = colon;
            while (a < b && isspace(uint8_t((*text)[a]))) ++a;
            while (b > a && isspace(uint8_t((*text)[b - 1]))) --b;
            size_t v = colon + 1;
            while (v < end && isspace(uint8_t((*text)[v]))) ++v;
            if (v < end && ((*text)[v] == '0' || (*text)[v] == '1') && !_stricmp(text->substr(a, b - a).c_str(), mod.c_str())) {
                const int was = (*text)[v] - '0';
                if (set >= 0) (*text)[v] = char('0' + set);
                return was;
            }
        }
        at = end + 1;
    }
    return -1;
}
int ListedJson(std::wstring* text, const std::wstring& mod, int set = -1)   // mods.json: [{"mod_name": "...", "mod_enabled": true}]
{
    try {
        const Json root = ParseJson(*text);
        for (const Json& item : root.items) {
            const Json* name = item.Get(L"mod_name");
            const Json* on = item.Get(L"mod_enabled");
            if (!name || !on || on->type != Json::Bool || _wcsicmp(name->text.c_str(), mod.c_str())) continue;
            const int was = on->truth;
            if (set >= 0) text->replace(on->start, on->end - on->start, set ? L"true" : L"false");
            return was;
        }
    } catch (const std::exception&) {}
    return -1;
}
bool Ue4ssOn(const std::wstring& place, const std::wstring& mod)
{
    if (Exists(place + L"\\" + mod + L"\\enabled.txt")) return true;
    std::string bytes;
    if (ReadFile(place + L"\\mods.json", &bytes, kMostText)) { std::wstring text = Wide(bytes); if (const int v = ListedJson(&text, mod); v >= 0) return v == 1; }
    return ReadFile(place + L"\\mods.txt", &bytes, kMostText) && ListedTxt(&bytes, Utf8(mod)) == 1;
}
bool Rename(const std::wstring& from, const std::wstring& to, std::wstring* why)
{
    if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
    if (why) *why = from.substr(from.find_last_of(L'\\') + 1) + L" can't be renamed (error " + std::to_wstring(GetLastError()) + L")";
    return false;
}
bool SwitchUe4ss(const std::wstring& folder, bool on, std::wstring* why)
{
    const size_t cut = folder.find_last_of(L'\\');
    const std::wstring place = folder.substr(0, cut), mod = folder.substr(cut + 1), mark = folder + L"\\enabled.txt";
    std::string bytes;
    bool listed = false;
    const auto fail = [&](const wchar_t* file) { if (why) *why = std::wstring(file) + L" can't be written"; return false; };
    if (ReadFile(place + L"\\mods.json", &bytes, kMostText)) {
        std::wstring text = Wide(bytes);
        const int was = ListedJson(&text, mod, on);
        listed |= was >= 0;
        if (was >= 0 && was != int(on) && !WriteFile(place + L"\\mods.json", Utf8(text))) return fail(L"mods.json");
    }
    if (ReadFile(place + L"\\mods.txt", &bytes, kMostText)) {
        const int was = ListedTxt(&bytes, Utf8(mod), on);
        listed |= was >= 0;
        if (was >= 0 && was != int(on) && !WriteFile(place + L"\\mods.txt", bytes)) return fail(L"mods.txt");
    }
    if (!on) return !Exists(mark) || Rename(mark, mark + L".off", why);
    if (Exists(mark)) return true;
    if (Exists(mark + L".off")) return Rename(mark + L".off", mark, why);
    return listed || WriteFile(mark, "") || fail(L"enabled.txt");
}
bool SwitchPlugin(const std::wstring& folder, bool on, std::wstring* why)
{
    std::vector<std::wstring> files;
    Each(folder, [&](const std::wstring& name, bool is_folder) { if (!is_folder && Ends(name, on ? L".mod.dll.off" : L".mod.dll")) files.push_back(name); });
    for (const auto& f : files) {
        const std::wstring from = folder + L"\\" + f, to = on ? from.substr(0, from.size() - 4) : from + L".off";
        if (on && Exists(to)) continue;         // an update has put a new one there
        if (!Rename(from, to, why)) return false;
    }
    return true;
}
bool SwitchFiles(const Mod& m, bool on, std::wstring* why)
{
    return m.ours ? true : m.kind == Mod::Plugin ? SwitchPlugin(m.folder, on, why) : m.kind == Mod::Ue4ss ? SwitchUe4ss(m.folder, on, why) : true;
}
std::vector<std::wstring> Texts(const Json& root, const wchar_t* key)
{
    std::vector<std::wstring> out;
    if (const Json* list = root.Get(key)) for (const Json& i : list->items) if (i.type == Json::String) out.push_back(i.text);
    return out;
}
template <class T> std::wstring TextList(const T& all)
{
    std::wstring out = L"[";
    for (const auto& t : all) out += (out.size() > 1 ? L",\n    " : L"\n    ") + Quote(t);
    return out + (out.size() > 1 ? L"\n  ]" : L"]");
}
}  // namespace

bool GameArchive(const std::wstring& relative)
{
    return relative.find(L'/') == relative.npos && !_wcsnicmp(relative.c_str(), L"pakchunk", 8) && Ends(relative, L"-WindowsNoEditor.pak");
}
std::wstring ArchiveKey(const std::wstring& relative)
{
    // Everything in one folder of ~mods or LogicMods is one mod
    const size_t first = relative.find(L'/'), second = first == relative.npos ? first : relative.find(L'/', first + 1);
    return L"pak:" + Lower(second == relative.npos ? relative.substr(0, relative.size() - 4) : relative.substr(0, second));
}
bool GoodLoadoutName(const std::wstring& name)
{
    if (name.empty() || name.size() > 24 || name.front() == L' ' || name.back() == L' ') return false;
    for (wchar_t c : name) if (!(c < 128 && (iswalnum(c) || c == L' ' || c == L'-' || c == L'_'))) return false;
    static const std::set<std::wstring> devices = {L"con", L"prn", L"aux", L"nul", L"_shared", L"_waiting"};   // and two files of ours
    const std::wstring low = Lower(name);
    return !devices.count(low) && !(low.size() == 4 && (!low.compare(0, 3, L"com") || !low.compare(0, 3, L"lpt")) && iswdigit(low[3]));
}
std::wstring DataPlace(const std::wstring& win64, const std::wstring& mod_folder)
{
    if (Exists(win64 + L"\\reFramework.portable")) return mod_folder + L"\\Data";
    wchar_t local[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    return n && n < MAX_PATH ? std::wstring(local) + L"\\reFramework\\FF7Remake" : mod_folder + L"\\Data";
}

// The files in an unencrypted UE 4.18 archive, from the index at its end. Nothing when it is another kind.
std::vector<std::wstring> ArchiveFiles(const std::wstring& path)
{
    std::vector<std::wstring> out;
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return out;
    LARGE_INTEGER size{};
    GetFileSizeEx(h, &size);
    const auto read = [&](int64_t at, void* to, uint32_t n) {
        LARGE_INTEGER p; p.QuadPart = at;
        DWORD done = 0;
        return at >= 0 && at + n <= size.QuadPart && SetFilePointerEx(h, p, nullptr, FILE_BEGIN) && ::ReadFile(h, to, n, &done, nullptr) && done == n;
    };
    std::vector<uint8_t> index;
    uint32_t version = 0;
    for (const int tail : {44, 45}) {           // magic, version, place, size, hash; the byte before it says whether the index is encrypted
        uint8_t b[45];
        if (!read(size.QuadPart - tail, b, uint32_t(tail)) ) continue;
        const uint8_t* f = b + tail - 44;
        uint32_t magic; int64_t at, bytes;
        memcpy(&magic, f, 4); memcpy(&version, f + 4, 4); memcpy(&at, f + 8, 8); memcpy(&bytes, f + 16, 8);
        if (magic != 0x5A6F12E1 || version < 1 || version > 7 || bytes <= 0 || bytes > 64 << 20) break;
        index.resize(size_t(bytes));
        if (!read(at, index.data(), uint32_t(bytes))) index.clear();
        break;
    }
    CloseHandle(h);
    size_t p = 0;
    bool good = true;
    const auto take = [&](void* to, size_t n) { if (p + n > index.size()) { good = false; return; } if (to) memcpy(to, index.data() + p, n); p += n; };
    const auto text = [&] {
        int32_t n = 0;
        std::wstring s;
        take(&n, 4);
        if (!good || n > 4096 || n < -4096) { good = false; return s; }
        if (n > 0) { std::string a(size_t(n), 0); take(a.data(), a.size()); a.resize(strlen(a.c_str())); s = Wide(a); }
        if (n < 0) { s.resize(size_t(-n)); take(s.data(), s.size() * 2); s.resize(wcslen(s.c_str())); }
        return s;
    };
    const std::wstring mount = text();
    int32_t count = 0;
    take(&count, 4);
    if (count < 0 || count > 1 << 20) good = false;
    for (int32_t i = 0; good && i < count; ++i) {
        const std::wstring name = text();
        uint32_t method = 0;
        take(nullptr, 24); take(&method, 4);
        if (version <= 1) take(nullptr, 8);
        take(nullptr, 20);
        if (version >= 3) {
            if (method) { int32_t blocks = 0; take(&blocks, 4); if (blocks < 0 || blocks > 1 << 20) good = false; else take(nullptr, size_t(blocks) * 16); }
            take(nullptr, 5);
        }
        if (good) out.push_back(Lower(mount + name));
    }
    return good ? out : std::vector<std::wstring>{};
}

namespace {
// Manifests are read on every visit to the list: only again when the file has changed
Page Manifest(const std::wstring& folder)
{
    static std::mutex lock;
    static std::map<std::wstring, std::pair<uint64_t, Page>> known;
    const std::wstring path = folder + L"\\reFramework.json";
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a)) return {};
    const uint64_t stamp = (uint64_t(a.ftLastWriteTime.dwHighDateTime) << 32 | a.ftLastWriteTime.dwLowDateTime) + a.nFileSizeLow;
    std::lock_guard<std::mutex> hold(lock);
    if (const auto at = known.find(path); at != known.end() && at->second.first == stamp) return at->second.second;
    std::string bytes;
    Page page;
    if (ReadFile(path, &bytes, 64 * 1024)) page = ReadManifest(bytes, folder);
    page.settings.clear();
    known[path] = {stamp, page};
    return page;
}
void Describe(Mod& m, const Page& page)
{
    if (page.id.empty() && page.name.empty()) return;
    m.id = page.id; m.icon = page.icon; m.banner = page.banner; m.management = page.management;
    if (!page.name.empty()) m.name = page.name;
    m.author = page.author; m.version = page.version; m.description = page.description;
}
std::vector<std::wstring> PaksIn(const std::wstring& folder)
{
    std::vector<std::wstring> out;
    Each(folder, [&](const std::wstring& name, bool is_folder) { if (!is_folder && Ends(name, L".pak")) out.push_back(folder + L"\\" + name); });
    for (auto& f : out) std::replace(f.begin(), f.end(), L'\\', L'/');
    return out;
}
}  // namespace

std::wstring FullPath(const Places& places, const std::wstring& file)
{
    std::wstring path = file.find(L':') == file.npos && file.compare(0, 2, L"//") ? places.paks + L"\\" + file : file;
    std::replace(path.begin(), path.end(), L'/', L'\\');
    return path;
}
std::wstring FolderProblem(const std::wstring& path, const Places& places)
{
    if (path.size() < 4 || path[1] != L':' || GetDriveTypeW(path.substr(0, 3).c_str()) == DRIVE_REMOTE) return L"Choose a folder on a drive of this computer, not the drive itself.";
    if (const DWORD a = GetFileAttributesW(path.c_str()); a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY)) return L"The folder isn't there.";
    const std::wstring low = Lower(path) + L"\\", game = Lower(places.mods.substr(0, places.mods.find_last_of(L'\\'))) + L"\\";
    if (!low.compare(0, game.size(), game) || !game.compare(0, low.size(), low)) return L"Choose a folder outside the game.";
    return L"";
}
std::vector<Mod> FindMods(const Places& places, const Loadout* loadout)
{
    std::vector<Mod> out;
    std::vector<std::wstring> archives;
    Archives(places.paks, L"", 0, &archives);
    std::map<std::wstring, std::map<std::wstring, std::wstring>> vortex;
    std::map<std::wstring, size_t> by_key;
    const auto on = [&](const std::wstring& key) { return !loadout || !loadout->off.count(key); };
    for (const std::wstring& a : archives) {
        const std::wstring key = ArchiveKey(a);
        const auto [at, fresh] = by_key.try_emplace(key, out.size());
        if (fresh) {
            Mod m;
            m.key = key; m.switchable = true;
            const size_t first = a.find(L'/'), second = first == a.npos ? first : a.find(L'/', first + 1);
            const std::wstring top = first == a.npos ? L"" : a.substr(0, first);
            m.name = second == a.npos ? a.substr(first == a.npos ? 0 : first + 1) : a.substr(first + 1, second - first - 1);
            if (second == a.npos) { m.name.resize(m.name.size() - 4); if (Ends(m.name, L"_P")) m.name.resize(m.name.size() - 2); }
            auto v = vortex.find(top);
            if (v == vortex.end()) v = vortex.emplace(top, VortexNames(places.paks + (top.empty() ? L"" : L"\\" + top))).first;
            if (const auto n = v->second.find(Lower(first == a.npos ? a : a.substr(first + 1))); n != v->second.end()) m.name = n->second;
            m.folder = places.paks + (second == a.npos ? (top.empty() ? L"" : L"\\" + top) : L"\\" + a.substr(0, second));
            std::replace(m.folder.begin(), m.folder.end(), L'/', L'\\');
            m.order = kGamesOrder;
            out.push_back(m);
        }
        out[at->second].files.push_back(a);
    }
    // Two single archives of one Vortex mod keep their file names apart
    std::map<std::wstring, int> names;
    for (const Mod& m : out) ++names[Lower(m.name)];
    for (Mod& m : out) if (names[Lower(m.name)] > 1 && m.files.size() == 1) {
        const std::wstring f = m.files[0].substr(m.files[0].find_last_of(L'/') + 1);
        m.name = f.substr(0, f.size() - 4);
    }
    const auto there = [&](const std::wstring& key) { return std::any_of(out.begin(), out.end(), [&](const Mod& o) { return o.key == key; }); };
    // The player's own folders hold what ~mods and End\\Mods would: a mod keeps its key when it is moved
    for (const std::wstring& root : places.extra) {
        std::vector<std::wstring> loose;
        Archives(root, L"", 0, &loose);
        std::set<std::wstring> before;
        for (const Mod& m : out) before.insert(m.key);
        for (const std::wstring& a : loose) {
            const size_t cut = a.find(L'/');
            if (cut != a.npos) {                              // a package, also one whose file can't be read: not all its variants at once
                const std::wstring folder = root + L"\\" + a.substr(0, cut);
                if (Manifest(folder).management.type == Management::Archive || (Exists(folder + L"\\reFramework.json") && Exists(folder + L"\\Packages"))) continue;
            }
            const std::wstring key = ArchiveKey(L"~mods/" + a);
            if (before.count(key)) continue;
            auto at = std::find_if(out.begin(), out.end(), [&](const Mod& o) { return o.key == key; });
            if (at == out.end()) {
                Mod m;
                m.key = key; m.switchable = m.ours = true; m.order = kGamesOrder; m.on = on(key);
                m.name = cut == a.npos ? a.substr(0, a.size() - 4) : a.substr(0, cut);
                if (cut == a.npos && Ends(m.name, L"_P")) m.name.resize(m.name.size() - 2);
                if (cut != a.npos) m.folder = root + L"\\" + a.substr(0, cut);   // a single file has none: other mods are beside it
                at = out.insert(out.end(), m);
            }
            std::wstring path = root + L"/" + a;
            std::replace(path.begin(), path.end(), L'\\', L'/');
            at->files.push_back(path);
        }
    }
    // What the author says about a single archive, in X_P.reFramework.json beside it
    for (Mod& m : out) if (m.files.size() == 1) {
        const std::wstring path = FullPath(places, m.files[0]);
        std::string bytes;
        Page card;
        if (ReadFile(path.substr(0, path.size() - 4) + L".reFramework.json", &bytes, 64 * 1024) && ReadCard(bytes, &card)) Describe(m, card);
    }
    std::vector<std::wstring> roots{places.mods};
    roots.insert(roots.end(), places.extra.begin(), places.extra.end());
    for (const std::wstring& root : roots) Each(root, [&](const std::wstring& name, bool folder) {
        if (!folder || name[0] == L'.' || !_wcsicmp(name.c_str(), L"reLink")) return;
        Mod m;
        m.kind = Mod::Plugin; m.key = L"mod:" + Lower(name); m.name = name; m.folder = root + L"\\" + name;
        if (there(m.key)) return;
        const Page page = Manifest(m.folder);
        if (page.management.type == Management::Archive) {
            Describe(m, page);
            m.kind = Mod::Archive; m.switchable = m.ours = true; m.on = on(m.key); m.order = 10 + page.management.order;
            const auto& all = page.management.variants;
            if (!all.empty()) {
                m.variant = all[0];
                if (loadout) if (const auto v = loadout->variants.find(m.key); v != loadout->variants.end() && std::find(all.begin(), all.end(), v->second) != all.end()) m.variant = v->second;
            }
            m.files = PaksIn(m.folder + L"\\Packages" + (m.variant.empty() ? L"" : L"\\" + m.variant));
            out.push_back(m);
            return;
        }
        bool off = false;
        Each(m.folder, [&](const std::wstring& f, bool sub) {
            if (sub) return;
            if (Ends(f, L".mod.dll")) { m.on = true; m.files.push_back(f); }
            else if (Ends(f, L".mod.dll.off")) { off = true; if (std::find(m.files.begin(), m.files.end(), f.substr(0, f.size() - 4)) == m.files.end()) m.files.push_back(f.substr(0, f.size() - 4)); }
        });
        m.switchable = m.on || off;
        if (root != places.mods) { m.ours = true; m.switchable = m.on; }
        if (!m.switchable && page.management.type == Management::Native && Exists(m.folder + L"\\" + page.management.binary)) { m.switchable = m.ours = true; m.files = {page.management.binary}; }
        if (m.ours) m.on = on(m.key);
        if (!m.switchable) return;
        Describe(m, page);
        out.push_back(m);
    });
    for (const std::wstring& place : places.ue4ss) Each(place, [&](const std::wstring& name, bool folder) {
        if (!folder || name[0] == L'.' || kUe4ssOwn.count(Lower(name))) return;
        Mod m;
        m.kind = Mod::Ue4ss; m.key = L"ue4ss:" + Lower(name); m.name = name; m.folder = place + L"\\" + name; m.switchable = true;
        if (!Exists(m.folder + L"\\Scripts\\main.lua") && !Exists(m.folder + L"\\dlls\\main.dll")) return;
        if (std::any_of(out.begin(), out.end(), [&](const Mod& o) { return o.key == m.key; })) return;
        m.on = Ue4ssOn(place, name);
        for (const auto& f : {m.folder, m.folder + L"\\Scripts", m.folder + L"\\dlls"}) if (const Page page = Manifest(f); !page.id.empty()) { Describe(m, page); break; }
        out.push_back(m);
    });
    return out;
}
void Judge(std::vector<Mod>& mods)
{
    const auto same = [](const std::wstring& a, const std::wstring& b) { return !a.empty() && !_wcsicmp(a.c_str(), b.c_str()); };
    const auto names = [&](const Mod& a, const Mod& b) { return std::any_of(a.management.conflicts.begin(), a.management.conflicts.end(), [&](const auto& id) { return same(b.id, id); }); };
    for (Mod& m : mods) {
        m.lacks.clear(); m.clashes.clear();
        for (const Mod& o : mods) if (&o != &m && m.on && o.on && (names(m, o) || names(o, m))) m.clashes.push_back(o.name);
    }
    // A mod is fine once all it needs is: so two that need each other never are
    std::set<const Mod*> fine;
    const auto provider = [&](const std::wstring& id) { const auto at = std::find_if(mods.begin(), mods.end(), [&](const Mod& o) { return same(o.id, id); }); return at == mods.end() ? nullptr : &*at; };
    const auto version = [](const Mod& m, const std::wstring& id) { const auto v = m.management.versions.find(id); return v == m.management.versions.end() ? std::wstring() : v->second; };
    const auto met = [&](const Mod& m, const std::wstring& id) { const Mod* p = provider(id); const auto v = version(m, id); return p && fine.count(p) && (v.empty() || v == p->version); };
    for (bool more = true; more;) {
        more = false;
        for (const Mod& m : mods)
            if (m.on && !fine.count(&m) && m.clashes.empty() && std::all_of(m.management.needs.begin(), m.management.needs.end(), [&](const auto& id) { return met(m, id); })) more = fine.insert(&m).second;
    }
    for (Mod& m : mods) if (m.on) for (const auto& id : m.management.needs) if (!met(m, id)) {
        const Mod* p = provider(id);
        const auto v = version(m, id);
        m.lacks.push_back((p ? p->name : id) + (v.empty() ? L"" : L" " + v));
    }
}

// ---- Loadouts ----
namespace {
std::wstring Text(const Loadout& l)
{
    std::wstring variants;
    for (const auto& [key, name] : l.variants) variants += (variants.empty() ? L" " : L", ") + Quote(key) + L": " + Quote(name);
    return L"{\n  \"off\": " + TextList(l.off) + L",\n  \"order\": " + TextList(l.order) + (variants.empty() ? L"" : L",\n  \"variants\": {" + variants + L" }") + (l.own ? L",\n  \"ownSettings\": true" : L"") + L"\n}\n";
}
}  // namespace
Loadout Library::Read(const std::wstring& name) const
{
    Loadout l;
    std::string bytes;
    if (!ReadFile(places.data + L"\\Profiles\\" + name + L".json", &bytes, kMostText)) return l;
    try {
        const Json root = ParseJson(bytes);
        for (const auto& k : Texts(root, L"off")) l.off.insert(k);
        l.order = Texts(root, L"order");
        if (const Json* v = root.Get(L"variants")) for (const auto& [key, variant] : v->members) l.variants[key] = variant.text;
        if (const Json* own = root.Get(L"ownSettings")) l.own = own->truth;
    } catch (const std::exception&) {}
    return l;
}
bool Library::Write(const std::wstring& name, const Loadout& l, std::wstring* why)
{
    const std::wstring folder = places.data + L"\\Profiles";
    if (MakeFolders(folder) && WriteFile(folder + L"\\" + name + L".json", Utf8(Text(l)))) return true;
    if (why) *why = folder + L" can't be written";
    return false;
}
namespace {
std::vector<std::wstring> Roots(const std::vector<Folder>& folders)     // Library\Mods, or the folder itself
{
    std::vector<std::wstring> out;
    for (const Folder& f : folders) if (f.on && Exists(f.path)) out.push_back(Exists(f.path + L"\\Mods") ? f.path + L"\\Mods" : f.path);
    return out;
}
}  // namespace
void Library::Start(const Places& where, bool safe_mode)
{
    places = where;
    safe = safe_mode;
    std::string bytes;
    if (ReadFile(places.data + L"\\profile.txt", &bytes, 256)) {
        std::wstring name = Wide(bytes);
        name.erase(name.find_last_not_of(L" \t\r\n") + 1);
        if (GoodLoadoutName(name) && (name == L"Default" || Exists(places.data + L"\\Profiles\\" + name + L".json"))) current = name;
    }
    started = current;
    now = then = Read(current);
    if (ReadFile(places.data + L"\\favorites.json", &bytes, kMostText)) {
        try { for (const auto& k : Texts(ParseJson(bytes), L"favorites")) favorites.insert(k); } catch (const std::exception&) {}
    }
    for (size_t i = 0; i < then.order.size(); ++i) rank[then.order[i]] = int(i) + 1;
    if (ReadFile(places.data + L"\\folders.json", &bytes, kMostText)) {
        try {
            const Json root = ParseJson(bytes);
            if (const Json* all = root.Get(L"folders")) for (const Json& f : all->items) if (const Json* on = f.Get(L"on"); !f.Str(L"path").empty()) folders.push_back({f.Str(L"path"), on && on->truth});
        } catch (const std::exception&) {}
    }
    folders_at_start = folders;
    places.extra = Roots(folders);
    std::vector<Mod> mods = FindMods(places, &then);
    for (Mod& m : mods) if (!m.ours) m.on = m.kind == Mod::Archive ? !then.off.count(m.key) : m.on && !then.off.count(m.key);
    Judge(mods);
    std::vector<const Mod*> starting;
    std::wstring list;
    for (const Mod& m : mods) {
        if (!m.on || (m.ours && m.Blocked())) continue;
        list += (list.empty() ? L"\n    " : L",\n    ") + Quote(m.key);
        if (!m.ours || safe) continue;
        if (m.kind == Mod::Plugin) starting.push_back(&m);
        else {
            at_start.insert(m.key);
            if (m.files.empty()) failed.insert(m.key);
        }
        if (m.kind == Mod::Archive) for (const auto& f : m.files) {
            const auto at = rank.find(m.key);
            extras.push_back({f, m.key, at == rank.end() ? m.order : kOurOrder + at->second - (Ends(f, L"_P.pak") ? 100 : 0)});
        }
    }
    good = Utf8(L"{\n  \"on\": [" + list + L"\n  ],\n  \"setup\": " + Text(then) + L"}\n");
    // Plugins: by their order, but never before one they need
    std::stable_sort(starting.begin(), starting.end(), [](const Mod* a, const Mod* b) { return a->management.order != b->management.order ? a->management.order < b->management.order : a->key < b->key; });
    for (std::set<std::wstring> begun; !starting.empty();) {
        const auto next = std::find_if(starting.begin(), starting.end(), [&](const Mod* m) {
            return std::none_of(starting.begin(), starting.end(), [&](const Mod* o) { return o != m && std::any_of(m->management.needs.begin(), m->management.needs.end(), [&](const auto& id) { return !_wcsicmp(id.c_str(), o->id.c_str()); }); });
        });
        const Mod& m = **(next == starting.end() ? starting.begin() : next);
        const bool starter = m.files[0] != m.management.binary || m.management.type != Management::Native;
        for (const auto& f : m.files) launches.push_back({m.folder + L"\\" + f, m.folder, m.key, starter ? Launch::Starter : m.management.plain ? Launch::Plain : Launch::Plugin, starter || m.management.early});
        starting.erase(next == starting.end() ? starting.begin() : next);
    }
    // Off stays off when an update or Vortex has put the file back
    for (const Mod& m : FindMods(places)) {
        if (m.ours) continue;
        if (m.kind != Mod::Plugin && m.kind != Mod::Ue4ss) continue;
        if (m.on) at_start.insert(m.key);
        if (m.on && now.off.count(m.key)) SwitchFiles(m, false, nullptr);
    }
}
bool Library::Refused(const std::wstring& relative) const { return !GameArchive(relative) && (safe || then.off.count(ArchiveKey(relative))); }
int Library::Order(const std::wstring& relative, int games_order) const
{
    if (safe || GameArchive(relative)) return games_order;
    const auto at = rank.find(ArchiveKey(relative));
    if (at == rank.end()) return games_order;
    return kOurOrder + at->second - (Ends(relative, L"_P.pak") ? 100 : 0);   // the game adds that 100 itself
}
void Library::Mounted(const std::wstring& relative, bool ok) { if (!ok) failed.insert(!relative.compare(0, 4, L"pak:") || !relative.compare(0, 4, L"mod:") ? relative : ArchiveKey(relative)); }
void Library::Ran(const std::wstring& key, bool on, bool bad)
{
    if (on) at_start.insert(key); else at_start.erase(key);
    if (bad) failed.insert(key); else failed.erase(key);
}
void Library::Good() const { if (!safe && !good.empty() && MakeFolders(places.data)) WriteFile(places.data + L"\\good.json", good); }
Loadout Library::FromGood(bool* differs) const
{
    Loadout l;
    std::string bytes;
    if (!ReadFile(places.data + L"\\good.json", &bytes, kMostText)) return now;
    try {
        const Json root = ParseJson(bytes);
        const auto on = Texts(root, L"on");
        if (const Json* setup = root.Get(L"setup")) {
            l.order = Texts(*setup, L"order");
            if (const Json* v = setup->Get(L"variants")) for (const auto& [key, name] : v->members) l.variants[key] = name.text;
        }
        for (const Mod& m : List()) {
            if (!m.switchable) continue;
            const bool was = std::find(on.begin(), on.end(), m.key) != on.end();
            if (!was && (m.on || now.off.count(m.key))) l.off.insert(m.key);   // not one that is off without us
            if (differs && was != m.on) *differs = true;
        }
        if (differs && (l.order != now.order || l.variants != now.variants)) *differs = true;
    } catch (const std::exception&) { return now; }
    return l;
}
bool Library::CanRestore() const
{
    if (!Exists(places.data + L"\\good.json")) return false;
    bool differs = false;
    FromGood(&differs);
    return differs;
}
bool Library::Restore(std::wstring* why)
{
    const Loadout l = FromGood();
    const auto all = Loadouts();
    for (int i = 1;; ++i) {
        const std::wstring name = L"Restored " + std::to_wstring(i);
        if (std::any_of(all.begin(), all.end(), [&](const auto& n) { return !_wcsicmp(n.c_str(), name.c_str()); })) continue;
        // One that worked and was turned off outside of reLink comes back on; in the loadout we leave it stays off
        const Loadout before = now;
        for (const Mod& m : List()) if (m.switchable && !m.on && !l.off.count(m.key)) now.off.insert(m.key);
        if (Write(current, now, why) && Write(name, l, why) && Use(name, why)) return true;
        now = before;
        return false;
    }
}
bool Library::Failed(const std::wstring& key) const { return failed.count(key) != 0; }

std::vector<Mod> Library::List() const
{
    std::vector<Mod> all = FindMods(places, &now);
    for (Mod& m : all) {
        m.favorite = favorites.count(m.key) != 0;
        if (m.ours) {
            m.running = at_start.count(m.key) != 0;
            const auto& names = m.management.variants;
            const auto v = then.variants.find(m.key);
            m.variant_waits = m.running && m.on && !m.variant.empty() && m.variant != (v == then.variants.end() || std::find(names.begin(), names.end(), v->second) == names.end() ? names[0] : v->second);
        } else if (m.kind == Mod::Archive) { m.on = !now.off.count(m.key); m.running = !safe && !then.off.count(m.key); }
        else m.running = at_start.count(m.key) != 0;
    }
    Judge(all);
    return all;
}
bool Library::Switch(const Mod& mod, bool on, std::wstring* why)
{
    if (!mod.switchable) return false;
    Loadout l = now;
    if (on) l.off.erase(mod.key); else l.off.insert(mod.key);
    if (!SwitchFiles(mod, on, why)) return false;
    if (!Write(current, l, why)) { SwitchFiles(mod, !on, nullptr); return false; }
    now = l;
    return true;
}
bool Library::SetVariant(const Mod& mod, const std::wstring& variant, std::wstring* why)
{
    Loadout l = now;
    l.variants[mod.key] = variant;
    if (!Write(current, l, why)) return false;
    now = l;
    return true;
}
bool Library::SetOwn(bool own, std::wstring* why)
{
    Loadout l = now;
    l.own = own;
    if (!Write(current, l, why)) return false;
    now = l;
    return true;
}
std::wstring Library::SettingsFile(const std::wstring& name) const { return places.data + L"\\Profiles\\" + (name.empty() ? L"_shared" : name) + L".settings.json"; }
bool Library::SetFolders(const std::vector<Folder>& all, std::wstring* why)
{
    std::wstring text;
    for (const Folder& f : all) text += (text.empty() ? L"\n    " : L",\n    ") + (L"{ \"path\": " + Quote(f.path)) + L", \"on\": " + (f.on ? L"true" : L"false") + L" }";
    if (!MakeFolders(places.data) || !WriteFile(places.data + L"\\folders.json", Utf8(L"{\n  \"folders\": [" + text + L"\n  ]\n}\n"))) { if (why) *why = L"folders.json can't be written"; return false; }
    folders = all;
    places.extra = Roots(folders);
    return true;
}
bool Library::Favorite(const std::wstring& key, bool on)
{
    auto f = favorites;
    if (on) f.insert(key); else f.erase(key);
    if (!MakeFolders(places.data) || !WriteFile(places.data + L"\\favorites.json", Utf8(L"{\n  \"favorites\": " + TextList(f) + L"\n}\n"))) return false;
    favorites = f;
    return true;
}
std::vector<std::wstring> Library::Loadouts() const
{
    std::vector<std::wstring> all;
    Each(places.data + L"\\Profiles", [&](const std::wstring& name, bool folder) {
        if (folder || !Ends(name, L".json")) return;
        const std::wstring n = name.substr(0, name.size() - 5);
        if (GoodLoadoutName(n) && _wcsicmp(n.c_str(), L"Default")) all.push_back(n);
    });
    std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
    all.insert(all.begin(), L"Default");
    return all;
}
bool Library::Use(const std::wstring& name, std::wstring* why)
{
    if (name == current) return true;
    const Loadout l = Read(name);
    std::vector<std::pair<Mod, bool>> done;
    for (const Mod& m : FindMods(places)) {
        if (m.kind == Mod::Archive || !m.switchable || m.ours) continue;
        const bool on = !l.off.count(m.key);
        // a mod that is off without us having done it (UE4SS mods come like that) stays off
        if (on == m.on || (on && !now.off.count(m.key))) continue;
        if (!SwitchFiles(m, on, why)) { for (const auto& [d, v] : done) SwitchFiles(d, !v, nullptr); return false; }
        done.emplace_back(m, on);
    }
    if (!MakeFolders(places.data) || !WriteFile(places.data + L"\\profile.txt", Utf8(name) + "\r\n")) {
        for (const auto& [d, v] : done) SwitchFiles(d, !v, nullptr);
        if (why) *why = L"profile.txt can't be written";
        return false;
    }
    current = name;
    now = l;
    return true;
}
bool Library::Create(const std::wstring& name, bool copy, std::wstring* why)
{
    if (!GoodLoadoutName(name)) { if (why) *why = L"1 to 24 letters A-Z, digits, spaces, - or _"; return false; }
    for (const auto& n : Loadouts()) if (!_wcsicmp(n.c_str(), name.c_str())) { if (why) *why = name + L" is there already"; return false; }
    return Write(name, copy ? now : Loadout{}, why) && (Exists(places.data + L"\\Profiles\\Default.json") || current != L"Default" || Write(L"Default", now, why));
}
bool Library::Remove(const std::wstring& name, std::wstring* why)
{
    if (name == L"Default" || name == current || !GoodLoadoutName(name)) return false;
    if (DeleteFileW((places.data + L"\\Profiles\\" + name + L".json").c_str())) { DeleteFileW(SettingsFile(name).c_str()); return true; }
    if (why) *why = name + L" can't be removed";
    return false;
}
std::vector<std::wstring> Library::ArchiveOrder() const
{
    // The game's own: by order, and among equals the later name wins. A mod of several archives counts as its last one.
    std::map<std::wstring, std::pair<int, std::wstring>> place;
    for (const Mod& m : FindMods(places)) if (m.kind == Mod::Archive) for (const auto& f : m.files) {
        auto& p = place[m.key];
        p = std::max(p, {m.order + (Ends(f, L"_P.pak") ? 100 : 0), Lower(f)});
    }
    std::map<std::wstring, size_t> ours;
    for (size_t i = 0; i < now.order.size(); ++i) ours[now.order[i]] = i + 1;
    std::vector<std::wstring> keys;
    for (const auto& p : place) keys.push_back(p.first);
    std::sort(keys.begin(), keys.end(), [&](const auto& a, const auto& b) {
        const size_t x = ours.count(a) ? ours[a] : 0, y = ours.count(b) ? ours[b] : 0;
        return x != y ? x < y : place[a] < place[b];
    });
    return keys;
}
bool Library::SetOrder(const std::vector<std::wstring>& keys, std::wstring* why)
{
    Loadout l = now;
    l.order = keys;
    if (!Write(current, l, why)) return false;
    now = l;
    return true;
}
bool Library::OrderPending() const { return now.order != then.order; }
}  // namespace relink
