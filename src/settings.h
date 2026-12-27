// The mods' settings pages: reLink's reFramework.json (short schema 2) and the settings files behind them. No game code here.
#pragma once
#include <map>
#include <string>
#include <vector>

namespace relink {

// ---- JSON (what a manifest needs; objects keep their order) ----
struct Json {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    bool truth = false;
    double number = 0;
    std::wstring text;
    std::vector<Json> items;                                  // Array
    std::vector<std::pair<std::wstring, Json>> members;       // Object
    size_t start = 0, end = 0;                                // where it is in the text
    const Json* Get(const wchar_t* key) const;                // null when there is none
    std::wstring Str(const wchar_t* key, const std::wstring& otherwise = L"") const;
};
Json ParseJson(const std::string& utf8);                      // throws std::runtime_error with the line
Json ParseJson(const std::wstring& text);
std::wstring Quote(const std::wstring& text);                 // as a JSON text
// Changes one value in the text of a JSON file and leaves the rest as it is. `literal`: true, 5, "text"
void SetJson(std::wstring* text, const std::wstring& section, const std::wstring& key, const std::wstring& literal);

// ---- INI (from reLink's Ini.cpp): other lines, comments and line ends stay as they are ----
class Ini {
    std::wstring text;
    struct Place { size_t start = 0, length = 0; bool section = false, found = false; };
    Place Find(const std::wstring& section, const std::wstring& key) const;   // throws on a doubled section or key
public:
    explicit Ini(std::wstring contents) : text(std::move(contents)) {}
    bool Get(const std::wstring& section, const std::wstring& key, std::wstring* value) const;
    void Set(const std::wstring& section, const std::wstring& key, const std::wstring& value);
    const std::wstring& Text() const { return text; }
};

// ---- Pages ----
struct Setting {
    enum Kind { Toggle, Choice, Number, Text } kind = Toggle;
    std::wstring id, label, help;
    std::wstring file, section, key;                          // file: the full path
    bool json = false;                                        // the file is JSON, not INI
    std::vector<std::wstring> values;                         // as in the file. Toggle: {"false", "true"}
    bool typed = false;                                       // the player types the value
    std::wstring group, page;                                 // the heading it is under, the submenu it is in ("Camera/Framing")
    std::vector<std::pair<size_t, std::wstring>> when;        // shown only while these earlier settings have these values
    size_t own = 0;                                           // values.size() without a value the player wrote that isn't one of them
    int initial = 0, current = 0;                             // indexes in values
    bool live = false;                                        // the mod takes changes while the game runs
    bool gauge = false;                                       // whole numbers with up to ten steps: the game's slider
    int low = 0, high = 0;                                    // gauge
    enum Control { Usual, Check, Radio, Search } control = Usual;   // Check: confirm switches it. Radio: every choice has a row. Search: a page with the choices
    std::wstring preview;                                     // a picture's full path, shown while the player is on this row
};
struct Management {                                           // how reLink is to load the package itself
    enum Type { None, Archive, Native } type = None;          // None: another loader does
    int order = 5;                                            // 0 to 9
    bool hot = false, early = false, plain = false;           // Native: can be switched in the game; starts before the game; is only loaded, without RF_Start
    std::wstring binary = L"reFrameworkPlugin.dll";
    std::vector<std::wstring> variants, needs, conflicts;     // Archive: folders in Packages; the others: ids of mods
    std::map<std::wstring, std::wstring> versions;            // id -> the version needed
};
struct Page {
    std::wstring id, name, description, author, version, folder;
    std::wstring icon, banner;                                // one of our symbols' names; a picture's full path
    Management management;
    std::vector<Setting> settings;
    std::wstring error;                                       // set: the page can't be used, and this says why
};
std::string Problem(const std::wstring& id);                  // of a mod's id as a folder's name; empty when it is fine
bool ReadCard(const std::string& utf8, Page* page);           // X_P.reFramework.json beside X_P.pak: only what the list shows
Page ReadManifest(const std::string& utf8, const std::wstring& folder);   // never throws; see Page::error
void LoadValues(Page& page);                                  // reads the INI files; a problem goes to page.error
bool Save(Page& page, size_t setting, int value, std::wstring* why);      // the file first, then current
bool SaveTyped(Page& page, size_t setting, std::wstring text, std::wstring* why);   // a text, or a number: the nearest step
bool Visible(const Page& page, size_t setting);
void SetDataFolder(const std::wstring& folder);               // where the settings of mods without a file of their own are kept
const std::wstring& DataFolder();
bool MakeFolders(const std::wstring& folder);
bool Save(Page& page, const std::vector<std::pair<size_t, int>>& changes, std::wstring* why);   // each file is written once
std::vector<Page> FindPages(const std::vector<std::wstring>& places, std::vector<std::wstring>* log);   // places: folders that hold mod folders

bool ReadFile(const std::wstring& path, std::string* bytes, size_t most);
bool WriteFile(const std::wstring& path, const std::string& bytes);       // whole or not at all
std::string Utf8(const std::wstring& text);
std::wstring Wide(const std::string& utf8);

// A pop-up list has no scrolling, so a long one is shown in parts with a row before and a row after
struct Window {
    static constexpr int kMost = 12, kPart = 10;
    int start = 0;
    static bool Needed(size_t values) { return values > kMost; }
    void Show(int value) { start = value < 0 ? 0 : value / kPart * kPart; }
    void Turn(int direction, size_t values)
    {
        const int parts = int((values + kPart - 1) / kPart);
        start = ((start / kPart + direction + parts) % parts) * kPart;
    }
    int Count(size_t values) const { return values - size_t(start) < size_t(kPart) ? int(values) - start : kPart; }
};
}  // namespace relink
