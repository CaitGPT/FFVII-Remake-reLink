// The installed mods: which there are, which are on, and in which order the game loads their archives. No game code here.
//
// Archives (.pak) are never touched: a switched-off one is refused when the game mounts it (mount.cpp). Plugins (End\Mods\<mod>\*.mod.dll)
// and UE4SS mods are started by their loaders from files, so those files get another name: X.mod.dll.off, enabled.txt.off.
// Packages whose manifest asks for it, and everything in the player's own mod folders outside the game, are mounted and started by us.
#pragma once
#include "settings.h"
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
    std::vector<std::wstring> extra;            // the player's mod folders outside the game; Library fills this in
};
struct Mod {
    enum Kind { Archive, Plugin, Ue4ss, Page } kind = Archive;
    std::wstring key;                           // stays the same across updates: "pak:~mods/x", "mod:x", "ue4ss:x", "page:id"
    std::wstring name, author, version, description, folder;
    std::wstring id, icon, banner;              // from its manifest
    std::vector<std::wstring> files;            // archives: relative to Paks or, for `ours`, whole paths, with /; the others: file names
    bool ours = false;                          // mounted or started by us, not by the game or the mod's own loader
    int order = 0;                              // archives: the place the game gives them without a load order of the player's
    std::wstring variant;                       // the one in use from the next start on
    Management management;
    std::vector<std::wstring> lacks, clashes;   // what it needs and isn't there or on; what it doesn't work with and is on
    bool Blocked() const { return !lacks.empty() || !clashes.empty(); }
    bool variant_waits = false;
    bool switchable = false;
    bool running = false;                       // on when the game started
    bool on = false;                            // on at the next start
    bool favorite = false;
    std::vector<std::wstring> overlaps;         // names of other archives that hold the same files
    bool Pending() const { return (on && !(ours && Blocked())) != running || variant_waits; }
};
struct Loadout {
    std::set<std::wstring> off;                 // keys
    std::vector<std::wstring> order;            // archives' keys, first loaded first; empty: the game's own order
    std::map<std::wstring, std::wstring> variants;
    bool own = false;                           // the mods' settings belong to this loadout alone
};
struct Extra { std::wstring path, key; int order; };                  // an archive for us to mount
struct Launch { std::wstring path, folder, key; enum { Starter, Plugin, Plain } way; bool early; };   // a plugin for us to start
struct Folder { std::wstring path; bool on; bool operator==(const Folder&) const = default; };

class Library {
public:
    // At the start of the game, before the first archive is mounted: which loadout, and the plugins it wants off
    void Start(const Places& where, bool safe_mode);
    const Places& Where() const { return places; }
    bool Safe() const { return safe; }
    const Loadout& Used() const { return then; }    // by this start; never changes
    // What to do with an archive ("~mods/x_P.pak"): refuse it, or the order it gets
    bool Refused(const std::wstring& relative) const;
    int Order(const std::wstring& relative, int games_order) const;
    void Mounted(const std::wstring& relative, bool ok);
    const std::vector<Extra>& Extras() const { return extras; }
    const std::vector<Launch>& Launches() const { return launches; }   // in the order they are to start in
    void Ran(const std::wstring& key, bool on, bool failed = false);    // a plugin of ours was started or stopped
    void Good() const;                          // the game runs well: what is on now can be restored later. Any thread
    bool CanRestore() const;                    // the last setup that ran well is another one than this
    bool Restore(std::wstring* why);            // as a new loadout

    std::vector<Mod> List() const;              // what is installed now
    bool Switch(const Mod& mod, bool on, std::wstring* why);
    bool SetVariant(const Mod& mod, const std::wstring& variant, std::wstring* why);
    bool Favorite(const std::wstring& key, bool on);
    bool IsFavorite(const std::wstring& key) const { return favorites.count(key) != 0; }

    const std::wstring& Current() const { return current; }     // the loadout in use from the next start on
    const std::wstring& Running() const { return started; }
    std::vector<std::wstring> Loadouts() const;                 // Default first
    bool Use(const std::wstring& name, std::wstring* why);
    bool Create(const std::wstring& name, bool copy, std::wstring* why);
    bool Remove(const std::wstring& name, std::wstring* why);   // not Default, not the one in use
    bool Own(const std::wstring& name) const { return name == current ? now.own : Read(name).own; }
    bool SetOwn(bool own, std::wstring* why);                   // of the loadout in use
    std::wstring SettingsFile(const std::wstring& name) const;  // where a loadout's settings are kept while another is in use; "": the shared ones

    const std::vector<Folder>& Folders() const { return folders; }
    bool SetFolders(const std::vector<Folder>& all, std::wstring* why);
    bool FoldersPending() const { return folders != folders_at_start; }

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
    std::vector<Extra> extras;
    std::vector<Launch> launches;
    std::vector<Folder> folders, folders_at_start;
    std::string good;                                           // what Good writes
    Loadout FromGood(bool* differs = nullptr) const;
    Loadout Read(const std::wstring& name) const;
    bool Write(const std::wstring& name, const Loadout& l, std::wstring* why);
};

std::vector<Mod> FindMods(const Places& places, const Loadout* loadout = nullptr);   // plugins with a loader of their own: on as on disk; ours: as in the loadout
void Judge(std::vector<Mod>& mods);                             // fills in lacks and clashes
std::wstring FullPath(const Places& places, const std::wstring& file);   // of one of an archive mod's files
std::wstring FolderProblem(const std::wstring& path, const Places& places);   // why it can't be a mod folder; "" when it can
std::wstring ArchiveKey(const std::wstring& relative);          // "~mods/folder/x.pak" -> "pak:~mods/folder"
bool GameArchive(const std::wstring& relative);                 // one of the game's own
std::vector<std::wstring> ArchiveFiles(const std::wstring& path);   // the files in a mod's .pak, "" when it can't be read
bool GoodLoadoutName(const std::wstring& name);
std::wstring DataPlace(const std::wstring& win64, const std::wstring& mod_folder);   // %LOCALAPPDATA%\reFramework\FF7Remake, or beside us
std::wstring Lower(std::wstring text);
}  // namespace relink
