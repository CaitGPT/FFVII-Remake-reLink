// The parts that need no game: manifests, settings files, long lists, the menu's page map; and the patterns on EXEs given as arguments.
#include "../src/layout.h"
#include "../src/mount.h"
#include "../src/field.h"
#include "../src/native.h"
#include "../src/pictures.h"
#include "../src/outside.h"
#include "../src/settings.h"
#include "../src/sites.h"
#include "../src/words.h"
#include "../third_party/modbase/src/internal.h"
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <set>
#include <windows.h>
#include <objbase.h>

using namespace relink;
static int failed = 0;
static bool Check(const char* what, bool ok) { if (!ok) ++failed; printf("%s %s\n", ok ? "ok  " : "FAIL", what); return ok; }
namespace rb {
void Log(const char* format, ...) { va_list a; va_start(a, format); printf("     "); vprintf(format, a); printf("\n"); va_end(a); }
void Notice(const std::wstring&) {}
}
static std::wstring dir;
static std::string Read(const std::wstring& p) { std::string s; relink::ReadFile(p, &s, 1 << 20); return s; }
static std::string Bad(const char* json) { return Utf8(ReadManifest(json, dir).error); }
static std::string One(const std::string& setting) { return Utf8(ReadManifest("{\"id\":\"a.b\",\"config\":{\"file\":\"t.ini\",\"section\":\"S\"},\"settings\":[" + setting + "]}", dir).error); }

static void Manifests()
{
    Page p = ReadManifest(R"({"id":"author.quickCamera_mod","config":{"file":"t.ini","section":"Camera"},"settings":[
        {"id":"Enabled","default":true,"apply":"live"},
        {"id":"FieldOfView","default":90,"min":60,"max":120,"step":5},
        {"id":"Level","default":3,"min":1,"max":10},
        {"id":"Speed","default":0.5,"min":0,"max":2,"step":0.25},
        {"id":"Mode","default":"Fast","choices":["Slow","Fast"],"label":"Way","help":"H"},
        {"id":"Note","default":"x","control":"text"}]})", dir);
    Check("a page", p.error.empty() && p.settings.size() == 6 && p.name == L"Quick Camera Mod");
    if (p.settings.size() != 6) { printf("%s\n", Utf8(p.error).c_str()); return; }
    Check("on/off", p.settings[0].kind == Setting::Toggle && p.settings[0].live && p.settings[0].initial == 1 && p.settings[0].help == L"Configure Enabled.");
    Check("a list of numbers", p.settings[1].values.size() == 13 && !p.settings[1].gauge && p.settings[1].values[6] == L"90" && p.settings[1].initial == 6 && p.settings[1].label == L"Field Of View" && !p.settings[1].live);
    Check("a gauge", p.settings[2].gauge && p.settings[2].low == 1 && p.settings[2].high == 10 && p.settings[2].initial == 2);
    Check("decimals", p.settings[3].values.size() == 9 && p.settings[3].values[1] == L"0.25" && p.settings[3].values[8] == L"2");
    Check("choices", p.settings[4].initial == 1 && p.settings[4].label == L"Way");
    Check("text", p.settings[5].kind == Setting::Text);

    const auto has = [](const std::string& error, const char* part) { const bool ok = error.find(part) != error.npos; if (!ok) printf("     got: %s\n", error.c_str()); return ok; };
    Check("not JSON, with its line", has(Bad("{\n\"id\": 'a'}"), "line 2"));
    Check("cut off", has(Bad("{\"id\":\"a\""), "expected , or }"));
    Check("empty", has(Bad(""), "ends too early"));
    Check("trailing comma", !Bad("{\"id\":\"a\",}").empty());
    Check("deep", has(Bad(std::string(5000, '[').c_str()), "nested"));
    Check("no settings", has(Bad("{\"id\":\"a\"}"), "no settings"));
    Check("no id", has(Bad("{}"), "needs an id"));
    Check("byte order mark", Bad("\xEF\xBB\xBF{}").find("line") == std::string::npos);
    Check("escapes", ReadManifest(R"({"id":"a","name":"é\n\"\\","settings":[]})", dir).name == L"é\n\"\\");
    Check("default missing", has(One(R"({"id":"x"})"), "x: needs a default"));
    Check("default not a choice", has(One(R"({"id":"x","default":"c","choices":["a","b"]})"), "one of the choices"));
    Check("no range", has(One(R"({"id":"x","default":1})"), "min must be a number"));
    Check("bad step", has(One(R"({"id":"x","default":1,"min":0,"max":10,"step":3})"), "divide"));
    Check("too many steps", has(One(R"({"id":"x","default":1,"min":0,"max":100000})"), "1000"));
    Check("outside", has(One(R"({"id":"x","default":11,"min":0,"max":10})"), "default"));
    Check("twice", has(One(R"({"id":"x","default":true},{"id":"x","default":true})"), "used twice"));
    Check("other folder", has(Bad(R"({"id":"a","config":{"file":"..\\x.ini","section":"S"},"settings":[{"id":"x","default":true}]})"), "own folder"));
    Check("other kind of file", has(Bad(R"({"id":"a","config":{"file":"x.txt","section":"S"},"settings":[{"id":"x","default":true}]})"), "only INI"));
    Check("negative gauge", One(R"({"id":"x","default":0,"min":-5,"max":5})").empty());
}

static void Files()
{
    const std::wstring ini = dir + L"\\t.ini";
    const std::string manifest = R"({"id":"a","config":{"file":"t.ini","section":"S"},"settings":[
        {"id":"On","default":true},{"id":"Word","default":true},{"id":"Mode","default":"Ally","choices":["Ally","Own","Off"]},{"id":"Size","default":20,"min":0,"max":100},{"id":"New","default":false},{"id":"Level","default":3,"min":1,"max":10}]})";
    const std::string before = "; my file\r\n[Other]\r\nOn=0\r\n[s]\r\nOn = 0   ; keep this\r\nWord=yes\r\nmode=own\r\nSize=33.0\r\nLevel=77\r\n\r\n[After]\r\nx=1";
    WriteFile(ini, before);
    Page p = ReadManifest(manifest, dir);
    LoadValues(p);
    Check("values", p.error.empty() && p.settings[0].current == 0 && p.settings[1].current == 1 && p.settings[2].current == 1 && p.settings[3].current == 33 && p.settings[4].current == 0);
    Check("a gauge with a value out of range", p.settings[5].current == 2);
    Check("reading writes nothing", Read(ini) == before);
    std::wstring why;
    Check("save", Save(p, 0, 1, &why) && Save(p, 1, 0, &why) && Save(p, 2, 2, &why) && Save(p, 3, 34, &why) && Save(p, 4, 1, &why));
    std::string want = "; my file\r\n[Other]\r\nOn=0\r\n[s]\r\nNew=true\r\nOn = 1   ; keep this\r\nWord=no\r\nmode=Off\r\nSize=34\r\nLevel=77\r\n\r\n[After]\r\nx=1";
    Check("only the values changed", Read(ini) == want);
    WriteFile(ini, "[S]\nMode=Sideways\nMode2=1");
    LoadValues(p);
    Check("the player's own value is kept", p.settings[2].values.size() == 4 && p.settings[2].current == 3 && p.settings[2].values[3] == L"Sideways");
    Check("and can be left", Save(p, 2, 0, &why) && Read(ini) == "[S]\nMode=Ally\nMode2=1");
    LoadValues(p);
    Check("and is gone then", p.settings[2].values.size() == 3);
    WriteFile(ini, "[S]\nOn=1\nOn=0\n");
    LoadValues(p);
    Check("doubled key", p.error.find(L"twice") != p.error.npos);
    WriteFile(ini, std::string("\xFF\xFE[\0S\0", 6));
    LoadValues(p);
    Check("UTF-16", p.error.find(L"UTF-8") != p.error.npos);
    DeleteFileW(ini.c_str());
    LoadValues(p);
    Check("no file: the defaults", p.error.empty() && p.settings[2].current == 0 && p.settings[3].current == 20);
    Check("and a new one", Save(p, 0, 0, &why) && Read(ini) == "[S]\r\nOn=false\r\n");
    SetFileAttributesW(ini.c_str(), FILE_ATTRIBUTE_READONLY);
    Check("read-only file: told, not changed", !Save(p, 0, 1, &why) && !why.empty() && p.settings[0].current == 0);
    SetFileAttributesW(ini.c_str(), FILE_ATTRIBUTE_NORMAL);
    // Folders
    const auto put = [&](const wchar_t* folder, const std::string& json) { CreateDirectoryW((dir + folder).c_str(), nullptr); WriteFile(dir + folder + L"\\reFramework.json", json); };
    CreateDirectoryW((dir + L"\\mods").c_str(), nullptr);
    CreateDirectoryW((dir + L"\\mods\\B").c_str(), nullptr);
    put(L"\\mods\\B\\Scripts", R"({"id":"b","name":"Zed","settings":[{"id":"x","default":true}]})");
    put(L"\\mods\\C", "{ broken");
    put(L"\\mods\\D", R"({"id":"B","settings":[]})");
    std::vector<std::wstring> log;
    const auto pages = FindPages({dir + L"\\nowhere", dir + L"\\mods"}, &log);
    Check("folders: Scripts, a broken one, a doubled id", pages.size() == 2 && pages[0].name == L"C" && !pages[0].error.empty() && pages[1].name == L"Zed" && log.size() == 3);
}

static int live_blocks = 0;
static void* Take(size_t n) { ++live_blocks; return malloc(n); }
static void Give(void* p) { if (p) { --live_blocks; free(p); } }
static bool GameFinds(const PageMap& m, uint8_t key)   // as the game's code looks a page up
{
    if (m.num == m.free_count) return false;
    const int32_t* h = m.buckets ? m.buckets : &m.bucket;
    for (int32_t i = h[(m.bucket_count - 1) & key]; i != -1; i = m.data[i].next) if (m.data[i].key == key) return true;
    return false;
}
static void Maps()
{
    const Memory mem{Take, Give};
    PageMap map{};
    map.data = static_cast<Element*>(Take(sizeof(Element) * 9));
    memset(static_cast<void*>(map.data), 0xCD, sizeof(Element) * 9);
    map.num = map.max = 9; map.bit_count = 9; map.bit_max = 128; map.bits[0] = 0x1EF;   // place 4 is free
    map.free_count = 1; map.first_free = 4;
    for (int i = 0; i < 9; ++i) if (i != 4) { Element e{}; e.key = uint8_t(i > 4 ? i - 1 : i); e.page.help = MakeString(mem, L"old"); map.data[i] = e; }
    map.buckets = static_cast<int32_t*>(Take(16)); map.bucket_count = 4;
    std::vector<std::pair<uint8_t, PageData>> more;
    for (int i = 0; i < 101; ++i) more.emplace_back(uint8_t(8 + i), PageData{});
    Check("pages added", AddPages(mem, map, more) && map.num == 109);
    bool all = true;
    for (int i = 0; i < 109; ++i) all &= GameFinds(map, uint8_t(i));
    Check("the game finds each", all && !GameFinds(map, 109) && !GameFinds(map, 200));
    Check("too many is refused", !AddPages(mem, map, {more.begin(), more.begin() + 20}) && map.num == 109);
    for (int i = 0; i < map.num; ++i) Drop(mem, map.data[i].page.help);
    Give(map.data); Give(map.buckets);
    Array<String> labels = MakeStrings(mem, {L"a", L"b"});
    Append(mem, labels, {MakeString(mem, L"c")});
    Check("labels", labels.num == 3 && std::wstring(labels.data[2].data) == L"c" && std::wstring(labels.data[0].data) == L"a");
    Drop(mem, labels);
    Check("nothing lost", live_blocks == 0);
}
static void Lists()
{
    Window w;
    Check("short lists stay whole", !Window::Needed(12) && Window::Needed(13));
    w.Show(26);
    Check("the part with the value", w.start == 20 && w.Count(27) == 7);
    w.Turn(1, 27); Check("round to the first", w.start == 0 && w.Count(27) == 10);
    w.Turn(-1, 27); Check("and back", w.start == 20);
    std::set<std::wstring> codes; std::set<unsigned long long> prints;
    bool full = true;
    for (const Words& l : kWords) {
        codes.insert(l.code); prints.insert(l.print);
        for (const wchar_t* s : {l.mods, l.mods_help, l.on, l.off, l.before, l.after, l.more_help, l.restart, l.file, l.file_value, l.text_help, l.not_saved}) full &= s && *s;
    }
    Check("eleven languages", codes.size() == 11 && prints.size() == 11 && full && &WordsFor(L"Manette") == &kWords[3] && &WordsFor(L"?") == &kWords[0]);
}
static void Exe(const wchar_t* path)
{
    rb::exe = reinterpret_cast<uintptr_t>(LoadLibraryExW(path, nullptr, DONT_RESOLVE_DLL_REFERENCES));
    if (!Check("EXE loads", rb::exe != 0)) return;
    Sites s;
    std::string missing;
    const bool ok = FindSites(&s, &missing);
    if (!ok) printf("     missing: %s\n", missing.c_str());
    Check("all found", ok);
    std::string field;
    Check("the quick key", FindField(&field));
    std::string pictures;
    if (!Check("pictures", FindPictures(&pictures))) printf("     missing: %s\n", pictures.c_str());
    if (!field.empty()) printf("     missing: %s\n", field.c_str());
    const uintptr_t mount = FindMount();
    Check("the archive function", mount && rb::Movable(mount));
    const uintptr_t* v = &s.construct;
    printf("    ");
    for (size_t i = 0; i < sizeof(s) / 8; ++i) printf(" %llx", v[i] ? v[i] - rb::exe : 0);
    printf("\n");
    bool movable = ok;
    for (size_t i = 0; ok && i < 9; ++i) movable &= rb::Movable(v[i]);
    Check("all can be hooked", movable);
}
void EmptyText()
{
    Page p = ReadManifest(R"({"id":"a.b","config":{"file":"e.ini","section":"S"},"settings":[{"id":"K","default":"O","control":"text"},{"id":"M","default":"A","choices":["A","B"]}]})", dir);
    auto shown = [&](const char* ini) { relink::WriteFile(dir + L"\\e.ini", ini); LoadValues(p); return p.error.empty() ? p.settings[0].values[size_t(p.settings[0].current)] : std::wstring(L"error"); };
    Check("text row: set, empty, missing", shown("[S]\nK=F6\n") == L"F6" && shown("[S]\nK=\n") == L"" && shown("[S]\n") == L"O");
    shown("[S]\nM=\n");
    Check("an empty list value is the default", p.settings[1].current == 0);
}
// All mods in one or more Mods folders together: what the list and the pages show, and every value of every row written to a copy of
// the INI, read back and put back. Nothing in the folders is changed.
int Together(int n, wchar_t** folders)
{
    std::vector<std::wstring> places(folders, folders + n), log;
    std::vector<Page> pages = FindPages(places, &log);
    for (const auto& l : log) printf("%s\n", Utf8(l).c_str());
    for (Page& p : pages) {
        LoadValues(p);
        printf("\n== %s (%zu rows): %s\n", Utf8(p.name).c_str(), p.settings.size(), Utf8(p.description).c_str());
        Check("no error", p.error.empty());
        if (!p.error.empty()) { printf("     %s\n", Utf8(p.error).c_str()); continue; }
        for (const Setting& s : p.settings) {
            const bool text = s.kind == Setting::Text;
            const wchar_t* row = text ? L"text" : s.kind == Setting::Toggle ? L"on/off" : s.gauge ? L"gauge" : L"list";
            std::wstring now;
            std::string bytes;
            const bool there = relink::ReadFile(s.file, &bytes, 65536) && Ini(Wide(bytes)).Get(s.section, s.key, &now);
            printf("  %-6ls %-7s %s = %s%s | %s\n", row, s.live ? "live" : "restart", Utf8(s.label).c_str(), Utf8(s.values[size_t(s.current)]).c_str(), there ? "" : " (NOT IN THE FILE)", Utf8(s.help).c_str());
            const size_t line = s.help.size() + (text || s.live ? 0 : 42);
            if (line > 150) printf("     LONG: %zu characters at the bottom of the screen\n", line);
            if (s.label.size() > 28) printf("     LONG: label of %zu characters\n", s.label.size());
            if (s.help.ends_with(L"\u2026") || s.label.ends_with(L"\u2026")) printf("     CUT OFF\n");
            if (there && s.current != s.initial) printf("     the file's value is not the default (%s)\n", Utf8(s.values[size_t(s.initial)]).c_str());
        }
        // on a copy
        const std::wstring real = p.settings[0].file, copy = dir + L"\\copy.ini";
        std::string before, after;
        const bool exists = relink::ReadFile(real, &before, 65536);
        if (!exists) printf("     no INI in this folder: the defaults, and it is made at the first change\n");
        if (std::any_of(p.settings.begin(), p.settings.end(), [&](const Setting& s) { return s.file != real; })) { printf("     several INI files: values not tried\n"); continue; }
        DeleteFileW(copy.c_str());
        if (exists) relink::WriteFile(copy, before);
        for (Setting& s : p.settings) s.file = copy;
        bool written = true, back = true, same = exists;
        size_t tried = 0;
        for (size_t i = 0; i < p.settings.size(); ++i) {
            if (p.settings[i].kind == Setting::Text) continue;
            const int was = p.settings[i].current;
            const size_t values = p.settings[i].own;             // a value of the player's own that isn't on the list goes when another is picked
            const bool own = size_t(was) >= values;
            same &= !own;
            for (size_t v = 0; v < values + !own; ++v) {
                const int want = v < values ? int(v) : was;
                std::wstring why;
                written &= Save(p, i, want, &why);
                LoadValues(p);
                back &= p.error.empty() && p.settings[i].current == want;
                ++tried;
            }
        }
        printf("     %zu changes tried\n", tried);
        Check("every value is written and read back", written && back);
        relink::ReadFile(copy, &after, 65536);
        if (same) Check("the file is the same again at the end", before == after);
    }
    printf(failed ? "%d FAILED\n" : "all passed\n", failed);
    return failed != 0;
}
// A function of the game takes its arguments like this
static void Take(uint8_t* frame, void* to)
{
    auto*& p = *reinterpret_cast<uint8_t**>(frame + 0x80);
    uint8_t* me = p;
    p = *reinterpret_cast<uint8_t**>(me + 0x28);
    if (*reinterpret_cast<uint64_t*>(me + 0x38) & 0x100) { Check("no out list", false); return; }
    uint8_t* from = *reinterpret_cast<uint8_t**>(frame + 0x28) + *reinterpret_cast<int32_t*>(me + 0x44);
    *reinterpret_cast<uint8_t**>(frame + 0x38) = from;
    (*reinterpret_cast<void (***)(void*, void*, void*)>(me))[0x57](me, to, from);
}
static bool native_ok;
static void Fake(void* self, void* f, void* result)
{
    auto* frame = static_cast<uint8_t*>(f);
    int a = 0; uint8_t b = 0; float c[2]{}; Array<double> d{}; void* e = nullptr;
    Take(frame, &a); Take(frame, &b); Take(frame, c); Take(frame, &d); Take(frame, &e);
    native_ok = a == 7 && b == 9 && c[0] == 1.5f && c[1] == -2 && d.num == 2 && d.data[1] == 4.25 && !e && self == &native_ok;
    free(d.data);
    **reinterpret_cast<void***>(frame + 0x38) = self;       // an argument that is given back
    *static_cast<uint64_t*>(result) = 42;
}
static void Pictures()
{
    SetNativeMemory([](size_t n) { return malloc(n); });
    const double two[] = {1, 4.25};
    struct { float x, y; } point{1.5f, -2};
    Args a;
    a.Add(7).Add(uint8_t(9)).Add(point).List(two, 2).Add(static_cast<void*>(nullptr));
    Check("a call into the game", a.Call(Fake, &native_ok) == 42 && native_ok && a.Get<void*>(4) == &native_ok);

    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::set<std::wstring> symbols;
    for (const wchar_t* n : {L"combat", L"map", L"qol", L"hud", L"misc", L"camera", L"music", L"voice", L"input", L"mouse", L"save", L"outfits", L"items", L"visuals", L"archive", L"plugin", L"script", L"search", L"restart"}) {
        const wchar_t* s = Symbol(n);
        Pixels p;
        if (s && ReadPng(std::wstring(L"*") + s, &p) && p.width == 48 && p.height == 48) symbols.insert(s);
    }
    Check("every symbol is there", symbols.size() == 19 && !Symbol(L"native:U_Icon") && !Symbol(L""));
    Pixels p;
    Check("not a picture", !ReadPng(dir + L"\\nothing.png", &p) && !ReadPng(L"*nothing", &p));

    // A soft sky, hard edges and noise: what the patches show has to be what was there
    p.width = 333; p.height = 160; p.rgba.resize(333 * 160 * 4);
    for (int y = 0; y < 160; ++y) for (int x = 0; x < 333; ++x) {
        uint8_t* c = &p.rgba[size_t(y * 333 + x) * 4];
        c[0] = uint8_t(x / 2); c[1] = uint8_t(y); c[2] = uint8_t(255 - x / 4); c[3] = 255;
        if ((x - 80) * (x - 80) + (y - 80) * (y - 80) < 1600) c[0] = 240, c[3] = 100;
        if (x > 250) c[1] = uint8_t((x * 7919 + y * 104729) >> 3);
    }
    const auto patches = Patches(p);
    std::vector<int> seen(333 * 160);
    for (const Patch& q : patches) for (int j = q.y; j < q.y + q.h; ++j) for (int i = q.x; i < q.x + q.w; ++i) ++seen[size_t(j * 333 + i)];
    Check("every pixel once", std::all_of(seen.begin(), seen.end(), [](int n) { return n == 1; }));
    printf("     %zu patches for %d pixels\n", patches.size(), 333 * 160);
    Check("far fewer patches than pixels", patches.size() < 333 * 160 / 2);
    int worst = 0;
    for (const Patch& q : patches) if (q.w * q.h > 1) for (int k = 0; k < 2; ++k) { uint32_t v; memcpy(&v, &p.rgba[size_t((q.y + (k ? q.h - 1 : 0)) * 333 + q.x + (k ? q.w - 1 : 0)) * 4], 4); worst += v != q.colors[k ? 3 : 0]; }
    Check("its corners are the picture's", !worst);

    Check("versions", Newer(L"v1.10.0", L"1.9.2") && Newer(L"2.0", L"1.9.9") && !Newer(L"1.2.0", L"1.2.0") && !Newer(L"1.1.9", L"1.2.0") && !Newer(L"soon", L"1.2.0") && !Newer(L"", L"1.2.0"));
}
int wmain(int n, wchar_t** args)
{
    SetPriorityClass(GetCurrentProcess(), IDLE_PRIORITY_CLASS);
    if (n == 3 && std::wstring(args[1]) == L"--latest") { printf("%s\n", Utf8(Latest(args[2])).c_str()); return 0; }   // asks GitHub
    if (n == 2 && std::wstring(args[1]).ends_with(L".json")) {      // check one manifest, for authors
        std::string bytes;
        const std::wstring path = args[1];
        if (!relink::ReadFile(path, &bytes, 65536)) { printf("can't be read\n"); return 1; }
        const Page p = ReadManifest(bytes, path.substr(0, path.find_last_of(L"\\/")));
        if (!p.error.empty()) { printf("%s\n", Utf8(p.error).c_str()); return 1; }
        for (const Setting& s : p.settings) printf("%s [%s] %s: %zu values, default %s\n", Utf8(s.label).c_str(), Utf8(s.section).c_str(), Utf8(s.key).c_str(), s.values.size(), Utf8(s.values[size_t(s.initial)]).c_str());
        return 0;
    }
    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    dir = std::wstring(temp) + L"relink-test-" + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(dir.c_str(), nullptr);
    if (n > 2 && std::wstring(args[1]) == L"--mods") {
        const int bad = Together(n - 2, args + 2);
        std::error_code ignored;
        std::filesystem::remove_all(dir, ignored);
        return bad;
    }
    Manifests(); Files(); Maps(); Lists(); EmptyText(); Pictures();
    for (int i = 1; i < n; ++i) { printf("%ls\n", args[i]); Exe(args[i]); }
    std::error_code ignored;
    std::filesystem::remove_all(dir, ignored);
    printf(failed ? "%d FAILED\n" : "all passed\n", failed);
    return failed != 0;
}
