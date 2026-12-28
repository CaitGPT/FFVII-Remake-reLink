# How it works

## The game's Options screen

Remake is Unreal Engine 4.18. Its Options screen is `EndNewOptionsMenu` (blueprint `MainMenu_OptionsTop2_C`), for the main menu and the title screen, and it is made from data:

- a list of category numbers: the rows on the left
- a label per category
- a map from category to its page: a row per option with a label, a help text, and either value texts or a gauge's lowest and highest value

The game's own categories use the numbers 0 to 7 in the current versions and 0 to 6 in five older Steam versions, so ours take the numbers after the game's last label. A number the game doesn't know takes the plain path everywhere: a page of options without extras. The screen counts as filled when each row on the left has its label and its page; otherwise it is left alone.

So we add data and draw nothing (`src/menu.cpp`; what the rows say comes from `src/browser.cpp`):

1. After the game has filled the screen (`construct`), we add the category "Mods", and when it is opened, one category per row of our list, in memory from the game's allocator. The menu object frees it all like its own. A page gets its rows when it is chosen.
2. Choosing "Mods" only swaps the list of category numbers for the mods' numbers. Cancel swaps it back.
3. The game asks a function for each row's current value and calls another to change it. Both get our answer when the category or the option is ours; everything else goes to the game's function unchanged.
4. A change is written to the mod's settings file at once.

A pop-up list doesn't scroll, so one with more than 12 values shows ten and the rows "Previous" and "Next". The game opens a pop-up beside its row and has no list long enough to reach the bottom of the screen; ours are moved up until they fit.

Typing: while a text row is being edited, every key goes to us first, and the menu is told that it was dealt with. Submenus are the same page with other rows.

## Mods on and off, and their order

The game mounts every archive through one function, `FPakPlatformFile::Mount`. The starter runs us before any of the game's own code, so our hook is there first. It refuses the archives that are off, and gives the others an order above the game's own when the player has set one. The files stay where they are. Without a load order of the player's, the game's own values are passed on unchanged.

Plugins and UE4SS mods are started by their loaders from files, so for those a file gets another name. An update that puts the file back doesn't turn the mod on again.

State is in `%LOCALAPPDATA%\reFramework\FF7Remake`: settings of mods without a file of their own, and per installation the loadouts and favorites. An empty file `reFramework.portable` beside the game's EXE keeps it in `End\Mods\reLink\Data` instead.

Restart: the game is started once more, and that copy waits, before any game code runs, until the first one has ended. Then it asks Epic or Steam to start the game and ends itself. Epic's sign-in is good for one start only, so the same command line can't be used again.

`starting.txt` counts starts that never got going. It is deleted after a minute or when the game is closed. After two of them, the archives are left out once.

## The quick key

The game sends menu keys only to pages it opened itself, so the quick key opens the real menu. It looks at the keys once a frame, when the game asks Windows for messages, on the game's own thread. If the player can act in the field and no menu is open, it presses M, chooses the rows System and Options in the game's lists, and presses Enter for each; then it opens Mods. It stops if the game's window loses the focus or a page doesn't come.

The functions for this are the game's own script functions, found by their names and the names beside them (`src/field.cpp`). If one is missing in some version, only the quick key is left out.

## Pictures

The released game offers scripts no function that reads an image file. It does have the functions they draw with. So Windows reads the PNG on a thread of ours, and the picture is cut into rectangles in which the colour runs evenly between the corners, at most 4 of 255 steps off, down to single pixels where it has to be (`src/pictures.cpp`). Those are drawn once, as triangles, into a render target of the game. An image widget on the menu's own canvas shows it. Both are the game's own kinds (`EndImage`, `EndCanvasPanel`): an engine `Image` added there while the menu is open is never drawn. This drawing takes red and blue the other way round. The symbols follow the list's own scroll position.

The script functions are called without script code: the arguments lie in memory, with a description for each that the game asks for (`src/native.cpp`). Every one is found by its name and its neighbours' names.

## Plugins and folders

Archives of a package or of a folder outside the game are mounted right after the game's first own one, through the same function. Plugins start in the order of their packages, what is needed first: early ones before the game's own code, the others at its first frame.

## Finding the code

There are no addresses in the source. Eleven byte patterns are searched in the EXE file on disk when the game starts, on a thread of our own; each must match exactly once. The rest is read from the code they find. The patterns include the offsets of the menu's fields, so a version of the game with another layout doesn't match, and then nothing is changed and a message says so.

Checked offline on eight EXEs: the current Epic one and seven Steam versions.

## Loading

The starter is a small `d3d9.dll` beside the game's EXE, shared with our other mods. It passes everything on to Windows' own `d3d9.dll` and loads `End\Mods\*\*.mod.dll`. Hooks from `third_party/modbase` keep other mods' hooks on the same functions working.

## Dead ends

- `ImportFileAsTexture2D` for the pictures: that function is not in the game.
- A widget of our own: it would have to copy fonts, animations, sounds and controller handling that the data path gives for free.
- The list over live play: an Options screen we make ourselves shows in the field, but gets no menu keys.
- Opening the main menu with the game's `ShowPauseMenu`: such a menu hangs half closed after Cancel. Opened with M, it closes as usual.
- A new row type for text entry: the game has none in this screen. We show the typed text as the value of an ordinary row.
