# reLink for Remake (working name)

A **Mods** entry in the Options screen of FINAL FANTASY VII REMAKE INTERGRADE. Each mod that has a small description file gets a page of settings there, made of the game's own rows, lists and gauges. It works with keyboard and controller, and changes are written to the mod's own INI file.

It is our Remake version of [reLink](https://github.com/SkylerWallace/reLink) by SkylerWallace, which does this for REBIRTH. The description file is the same, so a mod with versions for both games needs one description. The settings format, its defaults and the INI code come from reLink (MIT); the menu code is new, because the two games' menus are different.

It does not need UE4SS and runs beside it. It was written by an AI (Claude), directed by CaitGPT.

**State: 1.0.0 in testing, not released.** What has been tested is in [docs/TESTS.md](docs/TESTS.md).

## Install

Put the `End` folder of the zip into the game's folder. It holds:

| File | What it is |
| --- | --- |
| `End\Binaries\Win64\d3d9.dll` | the starter our mods share; keep it if you already have it from another one |
| `End\Mods\reLink\reLink.mod.dll` | this mod |

To remove it, delete `End\Mods\reLink`.

## Use

Options, then **Mods**, then the mod. "Reset All" puts that mod's page back to its defaults. Settings that need a restart say so in the help line at the bottom.

## Make a page for your mod

[docs/AUTHOR-GUIDE.md](docs/AUTHOR-GUIDE.md): one JSON file, no code.

## More

- [docs/HOW-IT-WORKS.md](docs/HOW-IT-WORKS.md)
- Build: `Build.ps1` (Visual Studio 2022 build tools, CMake, Ninja). It also runs the offline tests.
- Licence: MIT. The game belongs to Square Enix; there are no game files here.
