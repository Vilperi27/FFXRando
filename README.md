# FFXRando
Randomizer for many elements of the game Final Fantasy 10

# How to use
1. Close the game, then run the executable. On first start, select `FFX_Data.vbf` from your game's `data` folder. FFXRando reads the game files it needs straight from it.
2. Choose your options, keep "Install into game VBF" checked, and hit Randomize. The result is written directly into `FFX_Data.vbf`.
3. Play and have fun... hopefully.

FFXRando keeps a small backup (`FFX_Data.vbf.ffxrando-backup`) next to the VBF. Each Randomize replaces the previous run, and "Restore original VBF" removes FFXRando's changes. Verifying the game files in Steam also restores the original. After a game update, verify the files in Steam and delete the backup before randomizing again.

## Using a mod loader instead
Uncheck "Install into game VBF" and hit Randomize. Then:
- For the FFX/X2 External File Loader mod, place the ffx_ps2 directory from the "output" folder into the `/data/mods/` folder in your games directory. **OR**
- For the Fahrenheit Mod Loader, place the FFXRando directory (located in the "output" folder) into the `/fahrenheit/modules` folder. Dont forget to edit your loadorder file to include "FFXRando"!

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

# How to Build
**Currently only supports MSVC compilation**
1. Setup wxWidgets following the directions on their website.
2. Open FFXRando.sln in Visual Studio, or run msbuild on the .sln
3. If running from the command line, you may need to edit the project settings (vcxproj) to point to your wxWidgets directory.
4. If running in Visual Studio, make sure you setup your wxwidgets.props file in the property manager.
5. Compile the application and enjoy!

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
