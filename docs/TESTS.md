# Tests

| What | How | Result |
| --- | --- | --- |
| Description files, INI reading and writing, long lists, the page map | `offline_test` | passed |
| The menu code against a stand-in for the game's screen, with the 8 categories of the current versions and the 7 of older Steam ones | `menu_test 8`, `menu_test 7` | passed. No version with 7 categories has been run |
| All patterns, each found once, and every function can be hooked | `offline_test <exe>` on the current Epic EXE and seven Steam versions | passed |
| Mods on and off, load order, loadouts, search, newer page features | `library_test` | passed |
| In the running game, 2026-12-25 | Epic version, beside UE4SS 4.0.0, with the zip's files | passed, see below |

## In the running game

Seen on screen, from the title screen and from System in the main menu:

- "Mods" as the last row of Options, the list of mods, and a page per mod that looks like the game's own pages
- On/Off, choices, whole numbers and decimals in a list, gauges (also from -5 to 5), a text row, a page with more rows than fit, a list of 61 numbers with Previous and Next
- Leaving a list without choosing changes nothing. Back goes one step at a time and returns to the right row
- Reset All asks first, with No selected, and resets only that mod's page
- A broken description file shows its error with the line; the other mods' pages still work
- Keyboard, and PS4 and Xbox type controllers made in software; the button hints follow
- Combat Shortcuts took each change within a second, and the comments in its INI stayed
- Eight openings of Options in one session: 2.4 to 4 ms each (38 ms for the first one in the first session). Two normal closes, no crash

Without UE4SS (its loader set aside, one start): the menu was ready in 0.2 s. From the title screen, both pages opened, values were changed by keyboard and by an Xbox type controller made in software, and Reset All and going back worked. Not opened from the main menu in that session.

Found and fixed there: a long list on a low row ran off the screen; Reset All wrote the file once per setting.

## With six mods, 2026-12-26

Epic version, UE4SS 4.0.0, four starts, keyboard and an Xbox type controller made in software. Mods: Combat Shortcuts 1.1.0, Hide Field Icons 1.1.0, Natural Chatter 1.1.0 (test build), OG Summoning Mechanics 1.1.0, and Mastering Materia 1.0.0 and Materia Loadouts 1.0.0, which have no page.

- All six started together without errors. The first opening of Options with four pages took 68 ms
- Every on/off and list row was changed on its page and written to the INI. Three mods took changes within about a second, with Options still open; Hide Field Icons after a restart, as its page says
- Key and button rows only show their text
- OG Summoning's own settings window and its page showed the same values after a change on either side
- Reset All, tried on Combat Shortcuts, left the other mods' files alone
- All values were kept after a restart. Settings from the mods' older versions were carried over
- Without reLink the mods worked with their own keys and windows
- Four normal closes, no crash

Not tested: a fight with changed settings, a Materia reaching its top level, saving or applying a loadout.

## Version 1.1.0, 2026-12-27

Epic version, UE4SS 4.0.0, the six mods above, four small test archives (one of them broken on purpose) and two test pages. Keyboard and an Xbox type controller made in software.

- The list shows every installed mod. Search ("test": 6 of 14), the "Off" filter, favorites, and turning mods on and off from the list and from a mod's page
- After a restart an archive that was off was not loaded, a UE4SS mod that was off did not start, and the game's own list of archives in memory had them in the chosen order
- A broken archive doesn't stop the game and is marked in the list
- Groups, submenus, a row that depends on another, typed text, resetting one setting, JSON settings files
- A new loadout with a typed name
- Restart from the menu, through the Epic launcher
- Safe Mode after two starts that were ended within seconds
- The same in a loaded save, with the controller
- Quick key in the field: F8 went straight to the list and Esc back to the game, 4 of 4 times in one session; both sticks of the controller 2 of 2. With F7 chosen, F8 did nothing and F7 worked. On the title screen it does nothing
- Bug report: written and opened

Found and fixed there: typed letters came twice, E confirmed the text while typing, G and R did nothing in the list, the restart ended at once because Epic's sign-in is good for one start only, and the quick key left Enter pressed, so that the player's first Enter was lost.

Not tested in the game: the quick key in a fight, in a cutscene or on a keyboard with another layout, removing a loadout or using it after a restart, a plugin turned off, the Steam keyboard, Vortex names, words with accents.

## Version 1.2.0, 2026-12-27

Epic version, beside UE4SS 4.0.0 and twice without it, eleven starts. Combat Shortcuts, Hide Field Icons and up to 16 test mods, so up to 23 rows in the list. Keyboard, and an Xbox type controller made in software for a few steps.

- Symbols, a banner and previews: right colours, dimmed behind an open page, in place while the list scrolls. A picture that is missing leaves the place empty
- One-press On/Off, a row per choice, and a page of choices that is narrowed by typing
- The other variant of a mod, a folder outside the game (chosen in the window reLink opens) and a new load order were all in effect after Restart Now
- A mod that needs a missing one is marked Blocked and names it
- The example plugin: started, told of each change at once, stopped and started from its page
- Separate Settings: a value changed in a second loadout, the old value back after switching to the first one
- Last Working Setup brought back mods turned off since, as a new loadout, which was in use after a restart
- Update notice: shown with a test build that looked at another, public repository. Our own can't be asked while it is private
- In a loaded save: the quick key, the list, a page; ten openings in a row, 12 to 14 ms each, memory did not grow
- The zip's files, without UE4SS: list, banner, previews, controller. Three normal closes, no crash

Found and fixed there: no pictures at all, red and blue swapped, symbols that did not dim or stood half a row off, rows drawn outside the frame with more than 15 mods, and a list that stayed scrolled away from the chosen row.

Not tested in the game: the quick key in a fight, in a cutscene or on a keyboard with another layout, removing a loadout, the Steam keyboard, installing with Vortex, words with accents, wide screens.

Not tested in any session: Steam, a real controller, another text language than English in the game, INTERmission.

## Version 1.2.1, 2026-12-28

Epic version, beside UE4SS 4.0.0, with Combat Shortcuts and Hide Field Icons. Keyboard. Four starts: two with the release build, two with a test build that takes the game's eighth category (Streamlined Progression) away, so that the menu has the 7 of older Steam versions.

- Both: Mods in Options at the title screen and in a loaded save, a mod's page, F8 in the field, a setting changed and written to its file, one of the game's own pages, Options opened again, a normal close
- The release build does the same as 1.2.0
- The first test build showed Mods twice when Options was opened again: it took the category out of the game's list the first time only. Older versions never have it in that list. With the test build corrected, Mods was there once each time

Not tested: a real older Steam version. Those EXEs can't be started here.
