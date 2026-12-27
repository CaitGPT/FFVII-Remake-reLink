# reLink for Remake

Native mod manager and mod settings for FINAL FANTASY VII REMAKE INTERGRADE. Open **Options → Mods** at the title screen or **System → Options → Mods** in game.

This is the Remake counterpart of [reLink](https://github.com/SkylerWallace/reLink) by SkylerWallace, the mod manager for REBIRTH ([Nexus](https://www.nexusmods.com/finalfantasy7rebirth/mods/2635)). SkylerWallace is the original author and co-owner of this version. A mod's page comes from the same kind of file, `reFramework.json`.

[Download](https://github.com/CaitGPT/FFVII-Remake-reLink/releases/latest) · [Nexus Mods](https://www.nexusmods.com/finalfantasy7remake/mods/2333) · [Report a bug](https://github.com/CaitGPT/FFVII-Remake-reLink/issues)

## What it does

- Adds **Mods** as the last row of Options. Each mod with a page has a row there.
- On/Off, lists and gauges are the game's own. Keyboard and controller work as in the rest of the menu.
- A change is written to the mod's own INI file at once. The help line says when a setting needs a restart.
- **Reset All** puts one mod's page back to its defaults; R / Triangle / Y puts back a single setting.
- The list holds every installed mod: archives (`.pak`), plugins and UE4SS mods, also those without a page. **Search & Filter** narrows it, G / Square / X marks a favorite.
- **Enabled** turns a mod on or off from the next start. **reLink → Load Order** decides which archive wins when two change the same file, and a mod's page names the mods it shares files with.
- **Loadouts** keep several sets of mods and their order.
- **Restart Needed** appears while a change waits for a restart, and can restart the game.
- **Bug Report** writes a text file about your mods. Nothing is sent.
- **Quick key:** hold F8 in the field, or both sticks of an Xbox type controller, to go straight to the list. Another key, or none, can be chosen under reLink. It opens the main menu with M, so it doesn't work if you gave the menu another key.
- **Pictures:** symbols in the list, and a mod's banner or a setting's preview at the top right.
- **Separate Settings:** a loadout can keep the mods' settings of its own.
- **Last Working Setup** brings back the mods and their order as they were when the game last ran for a minute.
- **Mod Folders** adds folders outside the game; reLink loads the archives and plugins in them.
- **Check for Updates** looks on GitHub for a newer reLink, once per start. It is off until you turn it on; nothing is downloaded.
- Mods can come in variants, need other mods, or not go with some. What is missing is said on the mod's page.
- If the game fails to start twice in a row, the archives are left out once, so that you can turn off the one that broke it.

Archives are never renamed or moved: the game is told not to load them. A plugin that is off is renamed to `.mod.dll.off`; for a UE4SS mod it is `enabled.txt`, or its line in `mods.txt`.

Not in this version: a settings menu over live play (reLink's hold Pause; our quick key opens the main menu instead, so the game is paused), and the parts of reLink made for REBIRTH's files, such as merging Data Objects.

**Mods with a page:** [Combat Shortcuts](https://www.nexusmods.com/finalfantasy7remake/mods/2325), [Hide Field Icons](https://www.nexusmods.com/finalfantasy7remake/mods/2319), [Natural Chatter](https://www.nexusmods.com/finalfantasy7remake/mods/2320) and [OG Summoning Mechanics](https://www.nexusmods.com/finalfantasy7remake/mods/2330), from version 1.1.0.

## Install

Needs no UE4SS and runs beside it. Individual mods can still need their own loader.

Close the game. Put the `End` folder of the zip into the game's folder and merge it. The zip also has instructions for Vortex.

| File | What it is |
| --- | --- |
| `End\Binaries\Win64\d3d9.dll` | the starter; if another mod's `d3d9.dll` is already there, only one of the two can be used |
| `End\Mods\reLink\reLink.mod.dll` | this mod |

To remove it, delete `End\Mods\reLink`. Delete `d3d9.dll` too, unless another of our mods uses it. Your mods keep their settings.

## Tested

Epic Games version, 25 to 27 December 2026, with keyboard and with controllers made in software, with and without UE4SS 4.0.0, and with six of our mods together. The code it needs was also found in seven Steam versions of the game's EXE, but it has not been run on Steam. Not tested: a real controller, INTERmission, and the game in a language other than English. Details: [docs/TESTS.md](docs/TESTS.md).

## Make a page for your mod

[docs/AUTHOR-GUIDE.md](docs/AUTHOR-GUIDE.md): one JSON file, no code. Plugins can also be told about changes: [sdk](sdk), [example](examples/LivePlugin).

## More

- [How it works](docs/HOW-IT-WORKS.md)
- Build: `Build.ps1` (Visual Studio 2022 build tools, CMake, Ninja). It also runs the offline tests. `Pack.py` makes the zip.
- Written and tested by an AI (Claude, by Anthropic), directed by CaitGPT. The menu code and the loader are ours; the settings format, its defaults and the INI code come from reLink.
- Licence: MIT. The game belongs to Square Enix. There are no game files here.
