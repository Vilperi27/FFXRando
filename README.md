# FFXRando
Randomizer for many elements of the game Final Fantasy 10

# How to use
1. Install the [External File Loader](https://www.nexusmods.com/finalfantasyxx2hdremaster/mods/150): unpack it into the game's main folder, where `FFX.exe` is.
2. Close the game, then run FFXRando. On first start, select `FFX_Data.vbf` from your game's `data` folder. FFXRando reads the game files it needs from it and never changes it.
3. Choose your options, keep "Install into the game" checked, and hit Randomize. The result goes into the game's `data/mods` folder.
4. Play and have fun... hopefully.

Each Randomize replaces the previous run. "Uninstall" removes FFXRando's files from `data/mods` and leaves other mods alone.

## Using Fahrenheit instead
1. Check "Fahrenheit" and hit Randomize.
2. Copy the `FFXRando` folder from the "output" folder into Fahrenheit's `mods` folder.
3. Add `FFXRando` to the `loadorder` file in that folder.

If no VBF has been selected and an extracted `ffx_ps2` folder is already in the input folder, FFXRando uses that folder instead.

# Currently Supports
1. Field Item Randomization
2. Enemy Reward Randomization, including Gil, AP, Steal, Drop, Bribe, and Equipment.
3. Shop Randomization
4. Equipment Randomization
5. Player Stat Randomization
6. Aeon Stat Randomization
7. Starting overdrive mode Randomization
8. Enemy Elemental Affinity Randomization
9. Sphere Grid Randomization
10. Random Encounter Randomization
11. Gear customization item Randomization
12. Aeon Stat increase/ability learning item randomization
13. Enemy Ability randomization (experimental)
14. Enemies using random items on random targets (experimental)
15. Enemies summoning aeons: Valefor, Ifrit, Ixion, Shiva, Bahamut, Anima, Yojimbo or the Magus Sisters (experimental)
16. Necromancy: call fiends you have captured to fight on your side (experimental, see below)

## Necromancy
Killing a fiend captures it for the Monster Arena, whatever the weapon. In each random battle three fiends, picked when you randomize, wait to be called with the new Call command. A called fiend fights the enemies and leaves when the last enemy dies.

With the hook DLL installed, Call instead opens a list of the captured fiends that can fight as allies. The hook also:
- loads the chosen fiend into the battle in place of a waiting one, with its own model, stats, abilities and name;
- lets enemies attack the fiend, with single-target attacks and attacks on the whole party;
- keeps the party facing the enemies rather than the fiend;
- widens the battle camera and grows the arena around a fiend too tall for the game's camera shots.

To install the hook:
1. Install a module loader for the game that loads every DLL in the game's `modules` folder, such as ffgriever's FF10 module loader (`dinput8.dll` in the game's main folder).
2. Copy `ffxrando-hook.dll` into the game's `modules` folder.

The hook writes its log to `modules/ffxrando-hook.log`. Include that file when you report a crash.

# How to Build
**Currently only supports MSVC compilation**
1. Setup wxWidgets following the directions on their website.
2. Open FFXRando.sln in Visual Studio, or run msbuild on the .sln
3. If running from the command line, you may need to edit the project settings (vcxproj) to point to your wxWidgets directory.
4. If running in Visual Studio, make sure you setup your wxwidgets.props file in the property manager.
5. Compile the application and enjoy!

The hook DLL is a separate 32-bit project, since FFX.exe is 32-bit. It does not use wxWidgets:
```
msbuild FFXRandoHook.vcxproj -p:Configuration=Release -p:Platform=Win32
```

____
**Big shoutout to the wonderful folks in the [Cid's Salvage Ship](https://discord.gg/vEu5wkjXGv) discord for answering all my questions and giving suggestions while i was making this.**

**This would not have been possible without the data mapping already done by Karifean and their [Data Parser](https://github.com/Karifean/FFXDataParser) project , as well as the [Fahrenheit](https://github.com/peppy-enterprises/fahrenheit) team**

## External Libraries

This program uses the following external libraries.

json (https://github.com/nlohmann/json)

Copyright © 2013-2025 Niels Lohmann
MIT License (see LICENSE for more information).

wxWidgets (https://wxwidgets.org/)

Copyright (c) 1998-2005 Julian Smart, Robert Roebling et al
[wxWindows Library Licence](https://github.com/wxWidgets/wxWidgets/blob/master/docs/licence.txt)
