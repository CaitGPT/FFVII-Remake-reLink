// The mod library, the page builder and the newer page features, on folders made for the test.
#include "../src/browser.h"
#include "../third_party/modbase/src/internal.h"
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
using namespace relink;
static int failed = 0;
static void Check(const char* what, bool ok) { if (!ok) ++failed; printf("%s %s\n", ok ? "ok  " : "FAIL", what); }
namespace rb {
void Log(const char* format, ...) { va_list a; va_start(a, format); printf("     "); vprintf(format, a); printf("\n"); va_end(a); }
void Notice(const std::wstring&) {}
}
static std::wstring dir;
static void Put(const std::wstring& path, const std::string& bytes) { std::filesystem::create_directories(std::filesystem::path(dir + path).parent_path()); relink::WriteFile(dir + path, bytes); }
static std::string Get(const std::wstring& path) { std::string s; if (!relink::ReadFile(dir + path, &s, 1 << 20)) return "(none)"; return s; }
static bool Is(const std::wstring& path) { return GetFileAttributesW((dir + path).c_str()) != INVALID_FILE_ATTRIBUTES; }
static std::string Pak(const std::vector<std::string>& files, uint32_t version = 4)
{
    std::string index;
    const auto num = [&](auto v) { index.append(reinterpret_cast<const char*>(&v), sizeof(v)); };
    const auto text = [&](const std::string& s) { num(int32_t(s.size() + 1)); index += s; index += '\0'; };
    text("../../../"); num(int32_t(files.size()));
    for (size_t i = 0; i < files.size(); ++i) {
        text(files[i]); num(int64_t(0)); num(int64_t(10)); num(int64_t(20)); num(uint32_t(i % 2)); index.append(20, 'h');
        if (i % 2) { num(int32_t(1)); num(int64_t(0)); num(int64_t(10)); }
        num(uint8_t(0)); num(uint32_t(65536));
    }
    std::string out = "data", foot;
    const auto put = [&](auto v) { foot.append(reinterpret_cast<const char*>(&v), sizeof(v)); };
    foot += '\0'; put(uint32_t(0x5A6F12E1)); put(version); put(int64_t(4)); put(int64_t(index.size())); foot.append(20, 'h');
    return out + index + foot;
}
static const Mod* Of(const std::vector<Mod>& all, const wchar_t* key) { for (const Mod& m : all) if (m.key == key) return &m; return nullptr; }

int wmain()
{
    SetPriorityClass(GetCurrentProcess(), IDLE_PRIORITY_CLASS);
    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    dir = std::wstring(temp) + L"relink-library-" + std::to_wstring(GetCurrentProcessId());
    Put(L"\\Paks\\pakchunk0_s1-WindowsNoEditor.pak", "the game's");
    Put(L"\\Paks\\~mods\\Hair_P.pak", Pak({"End/Content/A.uasset", "End/Content/Hair.uasset"}));
    Put(L"\\Paks\\~mods\\Zed.pak", Pak({"End/Content/a.UASSET", "End/Content/B.uasset"}));
    Put(L"\\Paks\\~mods\\Pack\\one_P.pak", Pak({"End/Content/One.uasset"}));
    Put(L"\\Paks\\~mods\\Pack\\deep\\two_P.pak", Pak({"End/Content/Two.uasset"}));
    Put(L"\\Paks\\~mods\\bad.pak", "not an archive at all, but long enough to have an end that could be read as one");
    Put(L"\\Paks\\LogicMods\\Logic.pak", Pak({"L.uasset"}));
    Put(L"\\Paks\\~mods\\vortex.deployment.x.json", R"({"files":[{"relPath":"Hair_P.pak","source":"Better Hair-123-1-0-1700000000"},{"relPath":"Zed.pak","source":"Zed-Mod"}]})");
    Put(L"\\Mods\\Plug\\Plug.mod.dll", "dll"); Put(L"\\Mods\\reLink\\reLink.mod.dll", "us"); Put(L"\\Mods\\Notes\\readme.txt", "x");
    Put(L"\\Mods\\Plug\\reFramework.json", R"({"id":"me.plug","name":"The Plug","author":"Somebody","version":"1.2","settings":[{"id":"On","default":true,"apply":"live"},{"id":"Slow","default":false}]})");
    Put(L"\\ue\\mods.txt", "; list\r\nListed : 1\r\nKeybinds : 1\r\nOffOne : 0\r\n");
    Put(L"\\ue\\Listed\\Scripts\\main.lua", ""); Put(L"\\ue\\Marked\\Scripts\\main.lua", ""); Put(L"\\ue\\Marked\\enabled.txt", ""); Put(L"\\ue\\OffOne\\dlls\\main.dll", "");
    Put(L"\\ue\\Keybinds\\Scripts\\main.lua", ""); Put(L"\\ue\\empty\\x.txt", "");
    const Places where{dir + L"\\Paks", dir + L"\\Mods", {dir + L"\\ue", dir + L"\\nowhere"}, dir + L"\\data"};
    SetDataFolder(dir + L"\\data");

    // What is installed
    Library lib;
    lib.Start(where, false);
    auto all = lib.List();
    Check("nine mods, without the game's, ours and UE4SS's own", all.size() == 9);
    for (const Mod& m : all) printf("     %s = %s%s\n", Utf8(m.key).c_str(), Utf8(m.name).c_str(), m.on ? "" : " (off)");
    Check("names from Vortex", Of(all, L"pak:~mods/hair_p") && Of(all, L"pak:~mods/hair_p")->name == L"Better Hair" && Of(all, L"pak:~mods/zed") && Of(all, L"pak:~mods/zed")->name == L"Zed-Mod");
    Check("a folder is one mod", Of(all, L"pak:~mods/pack") && Of(all, L"pak:~mods/pack")->files.size() == 2);
    Check("UE4SS: listed, marked, off", Of(all, L"ue4ss:listed")->on && Of(all, L"ue4ss:marked")->on && !Of(all, L"ue4ss:offone")->on);
    const auto inside = ArchiveFiles(dir + L"\\Paks\\~mods\\Hair_P.pak");
    Check("what an archive holds", inside.size() == 2 && inside[0] == L"../../../end/content/a.uasset" && ArchiveFiles(dir + L"\\Paks\\~mods\\bad.pak").empty());

    // On and off
    std::wstring why;
    Check("nothing written so far", !Is(L"\\data"));
    Check("archive off", lib.Switch(*Of(all, L"pak:~mods/zed"), false, &why) && !lib.Refused(L"~mods/Zed.pak") && Of(lib.List(), L"pak:~mods/zed")->Pending());
    Check("plugin off", lib.Switch(*Of(all, L"mod:plug"), false, &why) && Is(L"\\Mods\\Plug\\Plug.mod.dll.off") && !Is(L"\\Mods\\Plug\\Plug.mod.dll") && Of(lib.List(), L"mod:plug")->Pending());
    Check("UE4SS mods off", lib.Switch(*Of(all, L"ue4ss:listed"), false, &why) && lib.Switch(*Of(all, L"ue4ss:marked"), false, &why) &&
          Get(L"\\ue\\mods.txt") == "; list\r\nListed : 0\r\nKeybinds : 1\r\nOffOne : 0\r\n" && Is(L"\\ue\\Marked\\enabled.txt.off") && !Is(L"\\ue\\Marked\\enabled.txt"));
    Check("one that was off, on", lib.Switch(*Of(all, L"ue4ss:offone"), true, &why) && Get(L"\\ue\\mods.txt").find("OffOne : 1") != std::string::npos);
    Library next;
    next.Start(where, false);
    Check("at the next start the archive is refused", next.Refused(L"~mods/Zed.pak") && !next.Refused(L"~mods/Hair_P.pak") && !next.Refused(L"pakchunk0_s1-WindowsNoEditor.pak"));
    Check("and nothing waits any more", !Of(next.List(), L"pak:~mods/zed")->Pending() && !Of(next.List(), L"mod:plug")->Pending());
    Put(L"\\Mods\\Plug\\Plug.mod.dll", "newer");
    Library after;
    after.Start(where, false);
    Check("an update doesn't turn it on again", !Is(L"\\Mods\\Plug\\Plug.mod.dll") && Get(L"\\Mods\\Plug\\Plug.mod.dll.off") == "newer");
    Check("on again", after.Switch(*Of(after.List(), L"mod:plug"), true, &why) && Get(L"\\Mods\\Plug\\Plug.mod.dll") == "newer" && after.Switch(*Of(after.List(), L"ue4ss:marked"), true, &why) && Is(L"\\ue\\Marked\\enabled.txt"));
    Library careful;
    careful.Start(where, true);
    Check("safe mode refuses every mod's archive", careful.Refused(L"~mods/Hair_P.pak") && !careful.Refused(L"pakchunk0-WindowsNoEditor.pak"));

    // Load order
    Library l3;
    l3.Start(where, false);
    const std::vector<std::wstring> own{L"pak:logicmods/logic", L"pak:~mods/bad", L"pak:~mods/zed", L"pak:~mods/hair_p", L"pak:~mods/pack"};
    Check("the game's own order", l3.ArchiveOrder() == own && l3.Order(L"~mods/Zed.pak", 3) == 3);
    Check("another", l3.SetOrder({own[0], own[1], own[3], own[4], own[2]}, &why) && l3.OrderPending() && l3.ArchiveOrder().back() == own[2]);
    Library l4;
    l4.Start(where, false);
    Check("as the game will see it", l4.Order(L"~mods/Zed.pak", 3) > l4.Order(L"~mods/Pack/one_P.pak", 3) + 100 && l4.Order(L"~mods/Pack/one_P.pak", 3) > l4.Order(L"~mods/Hair_P.pak", 3) && l4.Order(L"~mods/New.pak", 3) == 3 && l4.Order(L"pakchunk0-WindowsNoEditor.pak", 4) == 4);

    // Loadouts
    Check("a new loadout", l4.Create(L"Test 1", true, &why) && !l4.Create(L"test 1", true, &why) && !l4.Create(L"..\\x", true, &why) && !l4.Create(L"con", true, &why) && l4.Loadouts().size() == 2);
    Check("used", l4.Use(L"Test 1", &why) && l4.Current() == L"Test 1" && l4.Running() == L"Default");
    Check("a change only in it", l4.Switch(*Of(l4.List(), L"mod:plug"), false, &why) && l4.Use(L"Default", &why) && Is(L"\\Mods\\Plug\\Plug.mod.dll") && l4.Use(L"Test 1", &why) && !Is(L"\\Mods\\Plug\\Plug.mod.dll"));
    Library l5;
    l5.Start(where, false);
    Check("kept", l5.Current() == L"Test 1" && l5.Refused(L"~mods/zed.PAK"));
    Check("removing", !l5.Remove(L"Test 1", &why) && l5.Use(L"Default", &why) && l5.Remove(L"Test 1", &why) && l5.Loadouts().size() == 1);

    // The list and its pages
    Library l6;
    l6.Start(where, false);
    Browser b(l6, {where.mods, where.ue4ss[0]});
    b.open_reports = false;
    b.Look(); b.Refresh();
    auto rows = b.Entries();
    for (const Entry& e : rows) printf("     %s\n", Utf8(e.label).c_str());
    Check("the list", rows.size() == 11 && rows[1].label == L"reLink");
    Check("same files", b.Show(L"pak:~mods/zed", L"").rows.back().values[0] == L"Better Hair");
    b.ToggleFavorite(L"ue4ss:marked");
    Check("a favorite comes first", b.Entries()[2].id == L"ue4ss:marked" && b.Entries()[2].label == L"★ Marked");
    Screen find = b.Show(L"*search", L"");
    find.rows[0].type(L"SOMEBODY");
    Check("search by author", b.Entries().size() == 3 && b.Entries()[2].id == L"mod:plug" && b.Entries()[0].label == L"Search & Filter (1)");
    find.reset_all(); find.rows[1].pick(4);
    Check("filter: same files", b.Entries().size() == 4);
    find.reset_all();
    Screen plug = b.Show(L"mod:plug", L"");
    Check("a page: enabled, settings, favorite, about", plug.title == L"The Plug" && plug.rows.size() == 7 && plug.rows[0].label == L"Enabled" && plug.rows[1].label == L"On" && !b.Pending());
    plug.rows[2].pick(0);
    Check("a setting without a file of the mod's", Get(L"\\data\\Settings\\mod-me.plug\\values.json") == "{\n  \"Slow\": true\n}\n" && b.Pending() && b.Entries()[2].id == L"*restart");
    b.Refresh();
    Check("still waiting after another visit", b.Pending());
    b.Show(L"mod:plug", L"").rows[2].pick(1);
    Check("put back: nothing waits", !b.Pending());
    b.ToggleOn(L"pak:~mods/bad");
    Check("off, waiting", b.Pending() && b.Show(L"pak:~mods/bad", L"").rows[0].current == 1);
    b.ToggleOn(L"pak:~mods/bad");
    Screen order = b.Show(L"*tools", L"order");
    order.rows[0].pick(4);
    Check("load order by hand", l6.ArchiveOrder()[4] == b.Show(L"*tools", L"order").rows[4].label.substr(0, 0) + own[0]);
    Screen tools = b.Show(L"*tools", L"");
    Check("new loadout from the menu", tools.rows[1].type(tools.rows[1].draft).empty() && l6.Current() == L"Loadout 2" && !tools.rows[1].type(L"a/b").empty());
    const auto report = std::find_if(tools.rows.begin(), tools.rows.end(), [](const Row& r) { return r.label == L"Bug Report"; });
    Check("the report", report != tools.rows.end() && report->pick(1).empty());
    for (const auto& f : std::filesystem::directory_iterator(dir + L"\\data\\Reports")) {
        std::string text;
        relink::ReadFile(f.path().wstring(), &text, 1 << 20);
        wchar_t home[MAX_PATH]; GetEnvironmentVariableW(L"USERPROFILE", home, MAX_PATH);
        Check("with the mods, without the player's name", text.find("The Plug 1.2 (plugin): off") != text.npos ? false : text.find("The Plug 1.2 (plugin): on") != text.npos && Lower(Wide(text)).find(Lower(home)) == std::wstring::npos);
    }

    // Pages: JSON, groups, submenus, conditions, typed values
    Put(L"\\p\\s.json", "{\r\n  \"other\": [1, 2, {\"a\": null}],\r\n  \"hud\": { \"mode\": \"Big\", \"size\": 1.50 }\r\n}\r\n");
    Page p = ReadManifest(R"({"id":"p","config":{"file":"s.json","section":"hud"},"settings":[
        {"id":"mode","default":"Small","choices":["Small","Big"]},{"id":"size","default":1,"min":0,"max":3,"step":0.5,"control":"number"},
        {"id":"show","default":false,"group":"More","visibleWhen":{"mode":"Big"}},{"id":"deep","default":true,"page":"A/B","visibleWhen":{"show":true}},{"id":"name","default":"x","control":"text","page":"A"}]})", dir + L"\\p");
    LoadValues(p);
    Check("JSON values", p.error.empty() && p.settings.size() == 5 && p.settings[0].current == 1 && p.settings[1].values[size_t(p.settings[1].current)] == L"1.5" && !p.settings[1].gauge);
    if (!p.error.empty()) printf("     %s\n", Utf8(p.error).c_str());
    Check("JSON changes keep the rest", Save(p, 0, 0, &why) && SaveTyped(p, 1, L"2,1", &why) && Save(p, 2, 1, &why) && SaveTyped(p, 4, L"a \"b\" \u00e9", &why) &&
          Get(L"\\p\\s.json") == "{\r\n  \"other\": [1, 2, {\"a\": null}],\r\n  \"hud\": { \"mode\": \"Small\", \"size\": 2,\r\n    \"show\": true,\r\n    \"name\": \"a \\\"b\\\" \xC3\xA9\" }\r\n}\r\n");
    printf("     %s", Get(L"\\p\\s.json").c_str());
    Check("not a number", !SaveTyped(p, 1, L"big", &why) && !why.empty());
    Check("conditions follow each other", !Visible(p, 2) && !Visible(p, 3) && Save(p, 0, 1, &why) && Visible(p, 2) && Visible(p, 3));
    Put(L"\\p\\s.json", "{ broken"); LoadValues(p);
    Check("a broken JSON file", p.error.find(L"line 1") != p.error.npos && !Save(p, 0, 0, &why) && Get(L"\\p\\s.json") == "{ broken");
    Put(L"\\Mods\\Deep\\reFramework.json", R"({"id":"deep","settings":[{"id":"a","default":true},{"id":"b","default":true,"group":"G"},{"id":"c","default":true,"page":"X/Y"},{"id":"d","default":true,"page":"X"}]})");
    b.Refresh();
    Screen d = b.Show(L"page:deep", L"");
    Check("group and submenu rows", d.rows.size() == 6 && d.rows[1].label == L"G" && d.rows[1].does == Row::Press && d.rows[3].does == Row::Open && d.rows[3].submenu == L"X");
    d.rows[1].press();
    Check("folded", b.Show(L"page:deep", L"").rows.size() == 5);
    Check("inside", b.Show(L"page:deep", L"X").rows.size() == 2 && b.Show(L"page:deep", L"X").rows[0].submenu == L"X/Y" && b.Show(L"page:deep", L"X/Y").rows.size() == 1 && b.Show(L"page:deep", L"X/Y").title == L"Y");
    b.Show(L"page:deep", L"X/Y").rows[0].pick(1); b.Show(L"page:deep", L"").rows[0].pick(1);
    b.Show(L"page:deep", L"X").reset_all();
    Check("reset stays in the submenu", b.Show(L"page:deep", L"X/Y").rows[0].current == 0 && b.Show(L"page:deep", L"").rows[0].current == 1);
    for (const Words& w : kWords) for (size_t i = 0; i < size_t(Say::Count); ++i) if (!w.say[i] || !*w.say[i]) Check("every word is there", false);
    std::error_code ignored;
    std::filesystem::remove_all(dir, ignored);
    printf(failed ? "%d FAILED\n" : "all passed\n", failed);
    return failed != 0;
}
