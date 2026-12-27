# A settings page for your mod: reLink for Remake

Put a file called `reFramework.json` next to your mod's INI file. That is all: there is no code to write and nothing to link against. It is the same file reLink uses for REBIRTH.

It is found in any of these, for each mod folder:

- `End\Mods\<your mod>\`
- `End\Binaries\Win64\ue4ss\Mods\<your mod>\`, and its `Scripts` or `dlls` folder

## Example

```json
{
    "schemaVersion": 2,
    "id": "yourname.your-mod",
    "name": "Your Mod",
    "description": "One line about it.",
    "config": { "file": "YourMod.ini", "section": "Settings" },
    "settings": [
        { "id": "Enabled", "label": "Enabled", "help": "Turn the mod on or off.", "default": true, "apply": "live" },
        { "id": "Mode", "label": "Mode", "default": "Normal", "choices": ["Slow", "Normal", "Fast"] },
        { "id": "Level", "label": "Level", "default": 3, "min": 1, "max": 10 },
        { "id": "Scale", "label": "Size", "default": 1, "min": 0.5, "max": 2, "step": 0.25 }
    ]
}
```

with `YourMod.ini`:

```ini
[Settings]
Enabled=1
Mode=Normal
```

## A setting

| Field | Meaning |
| --- | --- |
| `id` | required; also the key in the INI, unless `key` names another |
| `default` | required; decides the kind of row (below) |
| `label`, `help` | the row's name and the line at the bottom of the screen |
| `section`, `key` | where it is in the INI, when that differs from `config.section` and `id` |
| `apply` | `"live"` when your mod takes changes while the game runs. Without it the help line says that a restart is needed |

| `default` | Also needs | Row |
| --- | --- | --- |
| `true` or `false` | | On / Off |
| a text | `choices`, 2 to 128 | a list |
| a number | `min`, `max`, and `step` when it isn't 1 | a gauge for whole numbers with up to 10 steps, otherwise a list |
| a text | `"control": "text"` | typed by the player, up to 24 characters |
| a number | `"control": "number"` | typed by the player; the nearest step counts |

## JSON, or no file at all

- `"config": { "file": "YourMod.json" }` keeps the settings in a JSON file. `section` is then optional: one object at the top level. Everything else in the file stays as it is.
- Without `config`, the values are kept in `%LOCALAPPDATA%\reFramework\FF7Remake\Settings\mod-<id>\values.json`, for mods that read them there.

## Longer pages

| Field | Meaning |
| --- | --- |
| `group` | settings next to each other with the same `group` get a heading that opens and closes |
| `page` | a submenu, such as `"Camera/Framing"`; up to six levels |
| `visibleWhen` | `{ "mode": "Custom" }` shows the row only while an earlier setting has that value |

## Good to know

- **Live changes:** a change is written to the INI at once. Read the file again when its time stamp changes, about once a second, and mark those settings `"live"`.
- **Your INI stays yours:** only the changed value is replaced. Comments, order and line ends stay. A key that isn't there counts as its default, and is added when the player changes it.
- **On/Off** is written the way your file has it: `1`/`0`, `true`/`false`, `on`/`off` or `yes`/`no`; `true`/`false` when the key is new.
- Texts in an INI can't contain `;` or `#`, or start or end with a space. An empty one shows "-".
- A value that isn't among your choices is shown and kept until the player picks another.
- Lists of more than 12 values are shown ten at a time.
- Save the INI as UTF-8. The settings file must be in the same folder as `reFramework.json`; 64 KB at most.
- **Older files:** when the section is missing, it is added at the end of the file with the changed key. If your INI had no section before, read the key in the section first, or a player's old line wins.
- **Lengths:** `name` 28 characters, `label` 40, `help` 160; longer ones are cut off. The help is one line on the screen, and the note about a restart follows it.
- The labels are shown as you wrote them. This mod's own words follow the game's language.
- A mistake in the file never stops the game: your page then shows what is wrong and in which line. `offline_test.exe reFramework.json` (from a build) checks a file without the game. `offline_test.exe --mods <a Mods folder>` checks all mods in it together, and tries every value on a copy of their INI files.

## Pictures

| Field | Where it shows |
| --- | --- |
| `"icon": "camera"` | before the mod's name in the list |
| `"banner": true` | `banner.png` beside `reFramework.json`: at the top right, on the mod's row and on its page |
| `"preview": "big.png"` on a setting | in the banner's place while the player is on that row |

- PNG, 512 KB at most. Skyler's sizes fit: 512 x 160, 1024 x 320, or a square from 64 to 512. Larger ones are made smaller.
- Icon names are the ones of reLink for REBIRTH (`gameplay`, `combat`, `travel`, `fixes`, `ui`, `system`, `camera`, `music`, `voice`, `input`, `save`, `outfits`, `items`, `graphics` and so on); several share a symbol. The symbols are our own drawings.
- Pictures are drawn once from evenly coloured patches, so a photo with much grain takes a moment longer than a flat drawing.

## Other looks for a setting

`"control"`: `"checkbox"` (On/Off switched with one press), `"radio"` (every choice is a row), `"search"` (the choices on a page of their own that can be narrowed by typing), `"switch"` and `"slider"` (the usual rows), `"text"` and `"number"`.

## Packages: archives and plugins with a page

`"management"` tells reLink how your mod is started. A package needs no `settings`.

```json
{ "id": "you.hair", "name": "Hair", "management": { "type": "archive", "variants": ["short", "long"], "order": 5 } }
```

| Field | Meaning |
| --- | --- |
| `type` | `"archive"`: the `.pak` files in `Packages\` are loaded. `"native"`: a DLL is started |
| `variants` | archives only: 2 to 6 names, each a folder in `Packages\`. The player picks one on the page, from the next start |
| `order` | 0 to 9, later wins; 5 when it isn't there. The player's own load order comes after it |
| `requires`, `conflicts` | ids of other mods. A mod whose needs aren't met, or that doesn't go with another one that is on, is left out, and its page says why |
| `versions` | `{ "other.id": "1.2" }`: the exact version that a mod in `requires` must have |
| `binary` | native only: the DLL's name, `reFrameworkPlugin.dll` when it isn't there |
| `hot` | native only: can be turned on and off while the game runs |
| `phase` | native only: a name that begins with `pre` starts it before the game's own code, otherwise it starts at the first frame |
| `adapter` | `"loadLibrary"` for a DLL that has no `RF_Start`: it is only loaded, early |

For an archive in `~mods` without a folder of its own, put `<archive's name>.reFramework.json` beside it, with `name`, `author`, `version`, `icon` and `description`.

## Plugins that ask for settings

A plugin exports `RF_Start` and `RF_Stop` and gets a table with `read`, `subscribe` and `unsubscribe`: no INI to watch, and a call for every change. The headers are SkylerWallace's, in [sdk](../sdk). [examples/LivePlugin](../examples/LivePlugin) is a complete one. Other DLLs, such as a `.mod.dll`, find the same table through `RF_GetAPI`, exported by `reLink.mod.dll`.

Everything is called on the game's own thread. `RF_Stop` must take back every subscription. The DLL stays in memory after it.

## Differences from reLink for REBIRTH

The same file works in both. These parts belong to REBIRTH's engine and files and are not in this version: IoStore archives (`.utoc`, `.ucas`), merging Data Objects and other cooked files, Blueprint mods, `.uplugin` packages, icons named `native:...`, `RF_StartDual` and `autoStart`.
