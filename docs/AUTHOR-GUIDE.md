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
| a text | `"control": "text"` | shown, but changed in the file |

## Good to know

- **Live changes:** a change is written to the INI at once. Read the file again when its time stamp changes, about once a second, and mark those settings `"live"`.
- **Your INI stays yours:** only the changed value is replaced. Comments, order and line ends stay. A key that isn't there counts as its default, and is added when the player changes it.
- **On/Off** is written the way your file has it: `1`/`0`, `true`/`false`, `on`/`off` or `yes`/`no`; `true`/`false` when the key is new.
- A text row whose value is empty in the file shows "-".
- A value that isn't among your choices is shown and kept until the player picks another.
- Lists of more than 12 values are shown ten at a time.
- Save the INI as UTF-8. The settings file must be an INI with a `[section]`, in the same folder as `reFramework.json`; 64 KB at most.
- **Older files:** when the section is missing, it is added at the end of the file with the changed key. If your INI had no section before, read the key in the section first, or a player's old line wins.
- **Lengths:** `name` 28 characters, `label` 40, `help` 160; longer ones are cut off. The help is one line on the screen, and the note about a restart follows it.
- The labels are shown as you wrote them. This mod's own words follow the game's language.
- A mistake in the file never stops the game: your page then shows what is wrong and in which line. `offline_test.exe reFramework.json` (from a build) checks a file without the game. `offline_test.exe --mods <a Mods folder>` checks all mods in it together, and tries every value on a copy of their INI files.

## Differences from reLink for REBIRTH

This version has settings pages only. `icon`, `group`, `page`, `visibleWhen` and `manager` are accepted and ignored: every setting is shown, in the order of the file. Every setting needs an INI file, and only `"control": "text"` is known. JSON settings files, profiles, load order and archives are not supported.
