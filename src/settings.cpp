// Manifests and the settings files behind them. The format and its defaults are reLink's (ManifestDefaults.h, MIT, SkylerWallace).
#include "settings.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cwchar>
#include <set>
#include <stdexcept>

namespace relink {
std::string Utf8(const std::wstring& text)
{
    std::string out(size_t(WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr)), 0);
    WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), out.data(), int(out.size()), nullptr, nullptr);
    return out;
}
std::wstring Wide(const std::string& utf8)
{
    std::wstring out(size_t(MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), nullptr, 0)), 0);
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), out.data(), int(out.size()));
    return out;
}

// ---- Files ----
bool ReadFile(const std::wstring& path, std::string* bytes, size_t most)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(h, &size) && size_t(size.QuadPart) <= most;
    if (ok) {
        bytes->resize(size_t(size.QuadPart));
        DWORD done = 0;
        ok = ::ReadFile(h, bytes->data(), DWORD(bytes->size()), &done, nullptr) && done == bytes->size();
    }
    CloseHandle(h);
    return ok;
}
bool WriteFile(const std::wstring& path, const std::string& bytes)
{
    const std::wstring temp = path + L".relink-tmp";
    HANDLE h = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD done = 0;
    bool ok = ::WriteFile(h, bytes.data(), DWORD(bytes.size()), &done, nullptr) && done == bytes.size();
    CloseHandle(h);
    // A mod may be reading the file at this moment: try again for a tenth of a second
    for (int i = 0; ok && !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING); ++i) {
        if (i == 10) ok = false; else Sleep(10);
    }
    if (!ok) DeleteFileW(temp.c_str());
    return ok;
}

// ---- JSON ----
const Json* Json::Get(const wchar_t* key) const
{
    for (const auto& m : members) if (m.first == key) return &m.second;
    return nullptr;
}
std::wstring Json::Str(const wchar_t* key, const std::wstring& otherwise) const
{
    const Json* v = Get(key);
    if (!v) return otherwise;
    if (v->type != String) throw std::runtime_error(Utf8(key) + " must be text");
    return v->text;
}
namespace {
struct Parser {
    const std::wstring& s;
    size_t at = 0;
    [[noreturn]] void Fail(const char* what) const
    {
        throw std::runtime_error("line " + std::to_string(1 + std::count(s.begin(), s.begin() + ptrdiff_t(std::min(at, s.size())), L'\n')) + ": " + what);
    }
    void Space() { while (at < s.size() && (s[at] == L' ' || s[at] == L'\t' || s[at] == L'\r' || s[at] == L'\n')) ++at; }
    bool Take(wchar_t c) { Space(); if (at < s.size() && s[at] == c) { ++at; return true; } return false; }
    bool Word(const wchar_t* w) { const size_t n = wcslen(w); if (s.compare(at, n, w)) return false; at += n; return true; }
    std::wstring Quoted()
    {
        if (!Take(L'"')) Fail("expected \"text\"");
        std::wstring out;
        for (;;) {
            if (at >= s.size() || s[at] == L'\n') Fail("the text has no closing quote");
            const wchar_t c = s[at++];
            if (c == L'"') return out;
            if (c != L'\\') { out += c; continue; }
            const wchar_t e = at < s.size() ? s[at++] : 0;
            switch (e) {
            case L'"': case L'\\': case L'/': out += e; break;
            case L'n': out += L'\n'; break;
            case L't': out += L'\t'; break;
            case L'r': out += L'\r'; break;
            case L'b': out += L'\b'; break;
            case L'f': out += L'\f'; break;
            case L'u': {
                unsigned v = 0;
                for (int i = 0; i < 4; ++i, ++at) {
                    const wchar_t h = at < s.size() ? s[at] : 0;
                    const int d = h >= L'0' && h <= L'9' ? h - L'0' : h >= L'a' && h <= L'f' ? h - L'a' + 10 : h >= L'A' && h <= L'F' ? h - L'A' + 10 : -1;
                    if (d < 0) Fail("\\u needs four hexadecimal digits");
                    v = v * 16 + unsigned(d);
                }
                out += wchar_t(v);
                break;
            }
            default: Fail("unknown \\ in a text (write \\\\ for a backslash)");
            }
        }
    }
    Json Value(int depth)
    {
        if (depth > 32) Fail("too deeply nested");
        Space();
        if (at >= s.size()) Fail("the file ends too early");
        Json v;
        const wchar_t c = s[at];
        if (c == L'{') {
            ++at;
            v.type = Json::Object;
            if (Take(L'}')) return v;
            do {
                std::wstring key = Quoted();
                if (v.Get(key.c_str())) Fail(("\"" + Utf8(key) + "\" is there twice").c_str());
                if (!Take(L':')) Fail("expected :");
                v.members.emplace_back(std::move(key), Value(depth + 1));
            } while (Take(L','));
            if (!Take(L'}')) Fail("expected , or }");
        } else if (c == L'[') {
            ++at;
            v.type = Json::Array;
            if (Take(L']')) return v;
            do v.items.push_back(Value(depth + 1)); while (Take(L','));
            if (!Take(L']')) Fail("expected , or ]");
        } else if (c == L'"') {
            v.type = Json::String;
            v.text = Quoted();
        } else if (Word(L"true")) { v.type = Json::Bool; v.truth = true; }
        else if (Word(L"false")) v.type = Json::Bool;
        else if (Word(L"null")) {}
        else if (c == L'-' || (c >= L'0' && c <= L'9')) {
            std::string digits;
            while (at < s.size() && s[at] < 128 && strchr("+-.eE0123456789", char(s[at])) && s[at]) digits += char(s[at++]);
            char* end = nullptr;
            v.number = strtod(digits.c_str(), &end);
            if (*end || !std::isfinite(v.number)) Fail("not a number");
            v.type = Json::Number;
        } else Fail("expected a value");
        return v;
    }
};
}  // namespace
Json ParseJson(const std::string& utf8)
{
    const std::wstring text = Wide(utf8.compare(0, 3, "\xEF\xBB\xBF") ? utf8 : utf8.substr(3));
    Parser p{text};
    Json v = p.Value(0);
    p.Space();
    if (p.at != text.size()) p.Fail("something follows the end");
    return v;
}

// ---- Manifests ----
namespace {
std::wstring Cut(std::wstring text, size_t most)
{
    if (text.size() <= most) return text;
    text.resize(most - 1);
    if (text.back() >= 0xD800 && text.back() <= 0xDBFF) text.pop_back();
    return text + L'…';
}
std::wstring LabelFrom(std::wstring id)   // "author.quickCamera" -> "Quick Camera"
{
    if (const auto dot = id.rfind(L'.'); dot != id.npos && dot + 1 < id.size()) id.erase(0, dot + 1);
    std::wstring label;
    bool space = false, lower = false;
    for (wchar_t c : id) {
        if (c == L'_' || c == L'-' || c == L' ') { space = true; continue; }
        const bool upper = c >= L'A' && c <= L'Z';
        if (!label.empty() && (space || (lower && upper))) label += L' ';
        lower = c >= L'a' && c <= L'z';
        if (lower && (label.empty() || space)) c = wchar_t(c - L'a' + L'A');
        label += c;
        space = false;
    }
    return label;
}
std::wstring NumberText(double v)   // up to four decimals, none that aren't needed
{
    wchar_t b[64];
    swprintf_s(b, L"%.4f", v);
    std::wstring s = b;
    s.erase(s.find_last_not_of(L'0') + 1);
    if (s.back() == L'.') s.pop_back();
    return s == L"-0" ? L"0" : s;
}
double Num(const Json& item, const wchar_t* key, const double* otherwise = nullptr)
{
    const Json* v = item.Get(key);
    if (!v && otherwise) return *otherwise;
    if (!v || v->type != Json::Number) throw std::runtime_error(Utf8(key) + " must be a number");
    if (std::abs(v->number) > 100000) throw std::runtime_error(Utf8(key) + " must be between -100000 and 100000");
    return v->number;
}
void FileName(const std::wstring& name)
{
    if (name.empty() || name.size() > 128 || name[0] == L'.' || name.find_first_of(L"\\/:*?\"<>|") != name.npos)
        throw std::runtime_error("the settings file must be a file name in the mod's own folder");
    if (name.size() < 5 || _wcsicmp(name.c_str() + name.size() - 4, L".ini")) throw std::runtime_error("only INI settings files can be used");
}
Setting ReadSetting(const Json& item, const Json* config, const std::wstring& folder)
{
    if (item.type != Json::Object) throw std::runtime_error("must be an object");
    Setting s;
    s.id = item.Str(L"id");
    if (s.id.empty()) throw std::runtime_error("needs an id");
    s.label = Cut(item.Str(L"label", LabelFrom(s.id)), 40);
    s.help = Cut(item.Str(L"help", L"Configure " + item.Str(L"label", LabelFrom(s.id)) + L"."), 160);
    const std::wstring apply = item.Str(L"apply", L"restart");
    if (apply != L"live" && apply != L"restart") throw std::runtime_error("apply must be \"live\" or \"restart\"");
    s.live = apply == L"live";

    // where it is kept: the page's config, or a binding of its own
    std::wstring file, key, section;
    if (const Json* binding = item.Get(L"binding")) {
        if (binding->type != Json::Object) throw std::runtime_error("binding must be an object");
        if (config) throw std::runtime_error("use config or binding, not both");
        file = binding->Str(L"file"); section = binding->Str(L"section"); key = binding->Str(L"key", s.id);
    } else {
        if (!config) throw std::runtime_error("no settings file: add \"config\": {\"file\": \"MyMod.ini\", \"section\": \"MyMod\"}");
        file = config->Str(L"file"); section = item.Str(L"section", config->Str(L"section")); key = item.Str(L"key", s.id);
    }
    FileName(file);
    if (section.empty()) throw std::runtime_error("needs the [section] it is in");
    if ((section + key).find_first_of(L"[]=;#\r\n") != std::wstring::npos) throw std::runtime_error("section and key can't contain [ ] = ; #");
    s.file = folder + L"\\" + file; s.section = section; s.key = key;

    const Json* initial = item.Get(L"default");
    if (!initial) throw std::runtime_error("needs a default");
    const Json* choices = item.Get(L"choices");
    if (initial->type == Json::Bool) {
        if (choices || item.Get(L"min") || item.Get(L"max")) throw std::runtime_error("an on/off setting has no choices, min or max");
        s.kind = Setting::Toggle;
        s.values = {L"false", L"true"};
        s.initial = initial->truth;
    } else if (initial->type == Json::Number) {
        if (choices) throw std::runtime_error("a number has min and max, not choices");
        s.kind = Setting::Number;
        const double one = 1, low = Num(item, L"min"), high = Num(item, L"max"), step = Num(item, L"step", &one);
        if (!(step > 0) || !(high > low)) throw std::runtime_error("max must be above min, and step above 0");
        const double steps = (high - low) / step, at = (initial->number - low) / step;
        const int count = int(std::lround(steps));
        if (std::abs(steps - count) > 1e-6 || count > 1000) throw std::runtime_error("the step must divide the range, in 1000 steps or fewer");
        if (std::abs(at - std::round(at)) > 1e-6 || at < -1e-6 || at > count + 1e-6) throw std::runtime_error("the default must be one of the steps");
        for (int i = 0; i <= count; ++i) s.values.push_back(NumberText(low + step * i));
        s.initial = int(std::lround(at));
        s.gauge = step == 1 && low == std::floor(low) && count <= 10;
        s.low = int(low); s.high = int(high);
    } else if (initial->type == Json::String) {
        if (choices) {
            if (choices->type != Json::Array || choices->items.size() < 2 || choices->items.size() > 128) throw std::runtime_error("choices must be a list of 2 to 128 texts");
            s.kind = Setting::Choice;
            for (const Json& c : choices->items) {
                if (c.type != Json::String || c.text.empty()) throw std::runtime_error("every choice must be a text");
                if (std::find(s.values.begin(), s.values.end(), c.text) != s.values.end()) throw std::runtime_error("a choice is there twice");
                s.values.push_back(c.text);
            }
            const auto at = std::find(s.values.begin(), s.values.end(), initial->text);
            if (at == s.values.end()) throw std::runtime_error("the default must be one of the choices");
            s.initial = int(at - s.values.begin());
        } else if (item.Str(L"control") == L"text") {
            s.kind = Setting::Text;                          // shown, changed in the file
            s.values = {initial->text};
        } else throw std::runtime_error("a text needs choices");
    } else throw std::runtime_error("the default must be true or false, a number or a text");
    s.current = s.initial;
    s.own = s.values.size();
    return s;
}
}  // namespace

Page ReadManifest(const std::string& utf8, const std::wstring& folder)
{
    Page page;
    page.folder = folder;
    page.name = folder.substr(folder.find_last_of(L"\\/") + 1);
    try {
        const Json data = ParseJson(utf8);
        if (data.type != Json::Object) throw std::runtime_error("the file must be one { object }");
        page.id = data.Str(L"id");
        if (page.id.empty()) throw std::runtime_error("the mod needs an id");
        page.name = Cut(data.Str(L"name", LabelFrom(page.id)), 28);
        page.description = Cut(data.Str(L"description"), 128);
        const Json* settings = data.Get(L"settings");
        const Json* config = data.Get(L"config");
        if (config && config->type != Json::Object) throw std::runtime_error("config must be an object");
        if (!settings || settings->type != Json::Array || settings->items.empty()) throw std::runtime_error("there are no settings");
        if (settings->items.size() > 100) throw std::runtime_error("100 settings at most");
        std::set<std::wstring> ids;
        for (size_t i = 0; i < settings->items.size(); ++i) {
            const Json* id = settings->items[i].Get(L"id");
            try {
                page.settings.push_back(ReadSetting(settings->items[i], config, folder));
                if (!ids.insert(page.settings.back().id).second) throw std::runtime_error("the id is used twice");
            } catch (const std::exception& e) {
                throw std::runtime_error((id && id->type == Json::String ? Utf8(id->text) : "setting " + std::to_string(i + 1)) + ": " + e.what());
            }
        }
    } catch (const std::exception& e) {
        page.error = L"reFramework.json: " + Wide(e.what());
        page.settings.clear();
    }
    return page;
}

// ---- Values ----
namespace {
constexpr size_t kMostIni = 64 * 1024;
std::wstring OpenIni(const std::wstring& path)   // a file that isn't there yet is an empty one
{
    std::string bytes;
    if (!ReadFile(path, &bytes, kMostIni)) {
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return {};
        throw std::runtime_error("can't be read");
    }
    if (bytes.find('\0') != std::string::npos) throw std::runtime_error("must be saved as UTF-8");
    std::wstring text = Wide(bytes);
    if (Utf8(text) != bytes) throw std::runtime_error("must be saved as UTF-8");
    return text;
}
bool Same(const std::wstring& a, const wchar_t* b) { return !_wcsicmp(a.c_str(), b); }
int ToggleOf(const std::wstring& v)
{
    if (Same(v, L"1") || Same(v, L"true") || Same(v, L"on") || Same(v, L"yes")) return 1;
    if (Same(v, L"0") || Same(v, L"false") || Same(v, L"off") || Same(v, L"no")) return 0;
    return -1;
}
void Take(Setting& s, const std::wstring& value)
{
    s.values.resize(s.own);
    s.current = -1;
    if (s.kind == Setting::Toggle) { s.current = ToggleOf(value); if (s.current < 0) s.current = s.initial; return; }
    for (size_t i = 0; i < s.values.size() && s.current < 0; ++i) if (s.values[i] == value) s.current = int(i);
    for (size_t i = 0; i < s.values.size() && s.current < 0; ++i) if (Same(s.values[i], value.c_str())) s.current = int(i);
    if (s.kind == Setting::Number && s.current < 0) {
        wchar_t* end = nullptr;
        const double v = wcstod(value.c_str(), &end);
        for (size_t i = 0; end != value.c_str() && !*end && i < s.values.size(); ++i) if (std::abs(wcstod(s.values[i].c_str(), nullptr) - v) < 1e-6) s.current = int(i);
    }
    if (s.current >= 0) return;
    if (s.kind == Setting::Text && value.empty()) {          // left empty by the player, which isn't the default
        s.values.push_back(L"-");
        s.current = int(s.values.size() - 1);
        return;
    }
    if (s.gauge || value.empty()) { s.current = s.initial; return; }
    s.values.push_back(value);                              // the player's own value stays, and can be seen and kept
    s.current = int(s.values.size() - 1);
}
}  // namespace

void LoadValues(Page& page)
{
    if (page.settings.empty()) return;
    page.error.clear();
    std::map<std::wstring, std::wstring> files;
    for (Setting& s : page.settings) {
        try {
            auto [at, fresh] = files.try_emplace(s.file);
            if (fresh) at->second = OpenIni(s.file);
            std::wstring value;
            if (Ini(at->second).Get(s.section, s.key, &value)) Take(s, value);
            else { s.values.resize(s.own); s.current = s.initial; }
        } catch (const std::exception& e) {
            page.error = s.file.substr(s.file.find_last_of(L'\\') + 1) + L": " + Wide(e.what());
            return;
        }
    }
}

bool Save(Page& page, const std::vector<std::pair<size_t, int>>& changes, std::wstring* why)
{
    std::vector<std::wstring> files;
    for (const auto& [index, value] : changes) {
        if (index >= page.settings.size()) return false;
        const Setting& s = page.settings[index];
        if (value < 0 || size_t(value) >= s.values.size() || s.kind == Setting::Text) return false;
        if (std::find(files.begin(), files.end(), s.file) == files.end()) files.push_back(s.file);
    }
    bool ok = true;
    for (const std::wstring& file : files) {
        try {
            Ini ini(OpenIni(file));
            for (const auto& [index, value] : changes) {
                const Setting& s = page.settings[index];
                if (s.file != file) continue;
                std::wstring now, text = s.values[size_t(value)];
                if (s.kind == Setting::Toggle && ini.Get(s.section, s.key, &now)) {   // in the words the file uses
                    if (Same(now, L"1") || Same(now, L"0")) text = value ? L"1" : L"0";
                    else if (Same(now, L"on") || Same(now, L"off")) text = value ? L"on" : L"off";
                    else if (Same(now, L"yes") || Same(now, L"no")) text = value ? L"yes" : L"no";
                }
                ini.Set(s.section, s.key, text);
            }
            if (!WriteFile(file, Utf8(ini.Text()))) throw std::runtime_error("can't be written");
            for (const auto& [index, value] : changes) if (page.settings[index].file == file) page.settings[index].current = value;
        } catch (const std::exception& e) {
            if (why) *why = file.substr(file.find_last_of(L'\\') + 1) + L": " + Wide(e.what());
            ok = false;
        }
    }
    return ok;
}
bool Save(Page& page, size_t index, int value, std::wstring* why)
{
    return Save(page, std::vector<std::pair<size_t, int>>{{index, value}}, why);
}

std::vector<Page> FindPages(const std::vector<std::wstring>& places, std::vector<std::wstring>* log)
{
    std::vector<Page> pages;
    std::set<std::wstring> seen;
    for (const std::wstring& place : places) {
        WIN32_FIND_DATAW f;
        HANDLE h = FindFirstFileW((place + L"\\*").c_str(), &f);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || f.cFileName[0] == L'.') continue;
            const std::wstring mod = place + L"\\" + f.cFileName;
            for (const std::wstring& folder : {mod, mod + L"\\Scripts", mod + L"\\dlls"}) {
                const std::wstring path = folder + L"\\reFramework.json";
                if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
                std::string bytes;
                Page page;
                if (ReadFile(path, &bytes, 64 * 1024)) page = ReadManifest(bytes, folder);
                else { page.name = f.cFileName; page.error = L"reFramework.json can't be read"; }
                if (folder != mod && page.id.empty()) page.name = f.cFileName;
                std::wstring id = page.id.empty() ? path : page.id;
                std::transform(id.begin(), id.end(), id.begin(), towlower);
                const bool fresh = seen.insert(id).second;
                if (log) log->push_back((fresh ? L"page: " : L"left out, its id is already there: ") + page.name + L" (" + folder + L")" + (page.error.empty() ? L"" : L": " + page.error));
                if (fresh) pages.push_back(std::move(page));
                break;
            }
        } while (FindNextFileW(h, &f));
        FindClose(h);
    }
    std::stable_sort(pages.begin(), pages.end(), [](const Page& a, const Page& b) { return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0; });
    if (pages.size() > 100) pages.resize(100);
    return pages;
}
}  // namespace relink
