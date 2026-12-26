// The installed mods: which there are, which are on, and in which order the game loads their archives. No game code here.
//
// Archives (.pak) are never touched: a switched-off one is refused when the game mounts it (mount.cpp). Plugins (End\Mods\<mod>\*.mod.dll)
// and UE4SS mods are started by their loaders from files, so those files get another name: X.mod.dll.off, enabled.txt.off.
#pragma once
#include <map>
#include <set>
#include <string>
#include <vector>

namespace relink {
struct Places {
    std::wstring paks;                          // End\Content\Paks
    std::wstring mods;                          // End\Mods
    std::vector<std::wstring> ue4ss;            // the Mods folders UE4SS may use
    std::wstring data;                          // our own files
};
struct Mod {
    enum Kind { Archive, Plugin, Ue4ss, Page } kind = Archive;
    std::wstring key;                           // stays the same across updates: "pak:~mods/x", "mod:x", "ue4ss:x", "page:id"
    std::wstring name, author, version, description, folder;
    std::vector<std::wstring> files;            // archives: relative to Paks, with /; the others: file names
    bool switchable = false;
    bool running = false;                       // on when the game started
    bool on = false;                            // on at the next start
    bool favorite = false;
    std::vector<std::wstring> overlaps;         // names of other archives that hold the same files
    bool Pending() const { return on != running; }
};
struct Loadout {
    std::set<std::wstring> off;                 // keys
    std::vector<std::wstring> order;            // archives' keys, first loaded first; empty: the game's own order
};

class Library {
public:
    // At the start of the game, before the first archive is mounted: which loadout, and the plugins it wants off
    void Start(const Places& where, bool safe_mode);
    const Places& Where() const { return places; }
    bool Safe() const { return safe; }
    // What to do with an archive ("~mods/x_P.pak"): refuse it, or the order it gets
    bool Refused(const std::wstring& relative) const;
    int Order(const std::wstring& relative, int games_order) const;
    void Mounted(const std::wstring& relative, bool ok);

    std::vector<Mod> List() const;              // what is installed now
    bool Switch(const Mod& mod, bool on, std::wstring* why);
    bool Favorite(const std::wstring& key, bool on);
    bool IsFavorite(const std::wstring& key) const { return favorites.count(key) != 0; }

    const std::wstring& Current() const { return current; }     // the loadout in use from the next start on
    const std::wstring& Running() const { return started; }
    std::vector<std::wstring> Loadouts() const;                 // Default first
    bool Use(const std::wstring& name, std::wstring* why);
    bool Create(const std::wstring& name, bool copy, std::wstring* why);
    bool Remove(const std::wstring& name, std::wstring* why);   // not Default, not the one in use

    std::vector<std::wstring> ArchiveOrder() const;             // keys of the installed archives, first loaded first
    bool SetOrder(const std::vector<std::wstring>& keys, std::wstring* why);   // empty: the game's own
    bool OrderPending() const;
    bool Failed(const std::wstring& key) const;                 // an archive the game could not use this time

private:
    Places places;
    bool safe = false;
    std::wstring current = L"Default", started = L"Default";
    Loadout now, then;                                          // from the next start on; of this start
    std::set<std::wstring> favorites, failed;
    std::set<std::wstring> at_start;                            // plugins and UE4SS mods that were on when the game started
    std::map<std::wstring, int> rank;                           // of this start
    Loadout Read(const std::wstring& name) const;
    bool Write(const std::wstring& name, const Loadout& l, std::wstring* why);
};

std::vector<Mod> FindMods(const Places& places);                // without the state of a loadout; plugins: on as on disk
std::wstring ArchiveKey(const std::wstring& relative);          // "~mods/folder/x.pak" -> "pak:~mods/folder"
bool GameArchive(const std::wstring& relative);                 // one of the game's own
std::vector<std::wstring> ArchiveFiles(const std::wstring& path);   // the files in a mod's .pak, "" when it can't be read
bool GoodLoadoutName(const std::wstring& name);
std::wstring DataPlace(const std::wstring& win64, const std::wstring& mod_folder);   // %LOCALAPPDATA%\reFramework\FF7Remake, or beside us
std::wstring Lower(std::wstring text);
}  // namespace relink
