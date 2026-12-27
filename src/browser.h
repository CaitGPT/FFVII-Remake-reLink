// What the Mods list and its pages show, and what each row does. No game code here: menu.cpp puts it on the screen.
#pragma once
#include "library.h"
#include "settings.h"
#include "words.h"
#include <functional>
#include <memory>
#include <mutex>

namespace relink {
struct Row {
    enum Does { Read, Pick, Press, Open, Type } does = Read;
    std::wstring label, help;
    std::vector<std::wstring> values;                         // Pick: what the pop-up offers; the others: one, as shown
    int current = 0;
    bool gauge = false;
    int low = 0, high = 0;
    std::wstring submenu;                                     // Open
    std::wstring draft;                                       // Type: what is there at first
    std::wstring picture;                                     // a PNG shown while the player is on this row; empty: the screen's
    // Each returns what went wrong, or nothing
    std::function<std::wstring(int)> pick;
    std::function<std::wstring()> press, reset;
    std::function<std::wstring(const std::wstring&)> type;
};
struct Screen {
    std::wstring title, help, picture, icon;
    std::vector<Row> rows;
    std::function<std::wstring()> reset_all;
};
struct Entry { std::wstring id, label, help, icon, picture; };

class Browser {
public:
    Browser(Library& library, std::vector<std::wstring> places) : library(library), places(std::move(places)) {}
    void Look(Places where);                                           // which files the archives hold; any thread, may take a moment
    void Refresh();                                           // reads everything from disk again
    std::vector<Entry> Entries() const;
    Screen Show(const std::wstring& entry, const std::wstring& submenu);
    std::wstring ToggleFavorite(const std::wstring& entry);
    std::wstring ToggleOn(const std::wstring& entry);
    bool Pending() const;                                     // something waits for a restart
    const Words* words = &kWords[0];
    std::vector<std::wstring> log;                            // of the last Refresh
    std::function<int()> quick_key;                    // the key for the menu over the running game; empty when this version of the game has none
    std::function<void(int)> set_quick_key;
    std::function<void()> restart;
    std::function<bool(const std::wstring& key, bool on)> run;   // starts or stops a plugin of ours in the running game
    std::function<void()> choose_folder;               // asks the player for a mod folder; it arrives at AddFolder. Empty: not possible
    std::function<std::wstring()> chosen_folder;       // once, when the player has chosen one
    std::wstring AddFolder(const std::wstring& path);
    std::function<int()> updates;                      // whether to look for a newer version: 0 no, 1 yes
    std::function<void(int)> set_updates;
    std::function<std::wstring()> newer;               // the newer version there is, or nothing
    // For other mods (sdk\reFramework.h). On the game's thread
    const Setting* Value(const std::wstring& mod, const std::wstring& setting);
    std::function<void(const Page& page, const Setting& setting)> changed;   // saved, and the mod wants to know at once
    std::wstring game;                                        // for the report
    bool open_reports = true;                                 // in the player's text editor (off in the tests)
    size_t most = 118;                                        // entries the screen has room for

private:
    enum Filter { All, On, Off, Waiting, Shared, Favorites, WithSettings, kFilters };
    struct Item { Mod mod; int page = -1; };
    Library& library;
    std::vector<std::wstring> places;
    std::vector<Page> pages;
    std::vector<Item> items;
    std::wstring search, choice_filter, choice_page;          // of the list; of a setting's page of choices
    int filter = All;
    std::set<std::wstring> folded;
    std::map<std::wstring, std::wstring> first_values;        // of settings that need a restart, when this game first saw them
    mutable std::mutex lock;
    std::map<std::wstring, std::vector<std::wstring>> contents;   // archive -> files

    const wchar_t* W(Say what) const { return words->say[size_t(what)]; }
    Item* Find(const std::wstring& id);
    bool Waits(const Page& page) const;
    bool Waits(const Item& item) const { return (item.mod.switchable && item.mod.Pending()) || (item.page >= 0 && Waits(pages[size_t(item.page)])); }
    std::vector<const Item*> Matching() const;
    std::wstring Change(size_t page, const std::vector<std::pair<size_t, int>>& changes);
    Row SettingRow(size_t page, size_t index);
    void SettingRows(Screen& screen, size_t page, const std::wstring& submenu);
    void ChoiceRows(Screen& screen, size_t page, size_t index);
    Row ChoiceRow(size_t page, size_t index, int value);
    std::wstring Snapshot(const std::wstring& loadout);       // the mods' settings as they are now, kept for that loadout
    std::wstring Bring(const std::wstring& loadout, const std::wstring& from);   // and back; until now the files held those of `from`
    using Kept = std::map<std::wstring, std::map<std::wstring, std::wstring>>;   // mod -> setting -> value
    bool ReadKept(const std::wstring& loadout, Kept* out, std::wstring* error) const;
    bool WriteKept(const std::wstring& loadout, const Kept& kept) const;
    static std::map<std::wstring, std::wstring> Values(const Page& page);
    std::wstring Put(size_t page, const std::map<std::wstring, std::wstring>& kept);
    void Catch();                                             // mods that weren't there when the loadout changed
    std::wstring UseLoadout(const std::wstring& name);
    std::wstring OwnSettings(bool on);
    Screen FolderScreen();
    Row Info(const std::wstring& label, const std::wstring& value, const std::wstring& help) const;
    Screen SearchScreen(), ToolScreen(), OrderScreen(), RestartScreen(), ModScreen(Item& item, const std::wstring& submenu);
    std::wstring Report() const;
};
}  // namespace relink
