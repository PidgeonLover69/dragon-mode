# Installing Dragon Mode on Windows

## Step by step

1. **Download** `DragonMode-Windows-v1.0.5.zip` from https://github.com/PidgeonLover69/dragon-mode/releases/latest.
2. **Close the game.**
3. **Find your `mods` folder.** It is the folder with `ViceHook.dll` in it. Where it is depends on the PC build you use:
   - usually it is beside the program that starts the game, or one folder above it;
   - some builds keep it under your user profile: press Windows + R, type `%LOCALAPPDATA%` and look for the folder with the name of your build.
   - Not found? Search the folder of your build for `ViceHook.dll`.
4. **Open the zip** and copy these two into the `mods` folder:
   - `DragonMode.asi`
   - the folder `DragonMode` (with `dragon.drg` in it)

   It has to look like this:

   ```
   mods
     ViceHook.dll
     DragonMode.asi
     DragonMode
       dragon.drg
   ```
5. **Start the game** and load into the world. A few seconds later a line on the screen says which button opens the menu.
6. Go outdoors, on foot, and press **End**, or **LB** and **D-pad down** together.

Other mods can stay where they are. If you use Snowfall too, it has to be version 1.0.2 or newer.

## No ViceHook yet?

Dragon Mode needs ViceHook, and ViceHook needs a small loader file for your build. Both come with the mod menus made for these builds; follow the install steps of your build or menu first and check that its menu opens. Take ViceHook only from the project you trust, never from a re-upload.

## Change the menu button

**In the game**

1. Open the menu (**Delete**, or **LB** and **D-pad right** together).
2. Go to **Buttons**. The first rows are *Menu Key* and *Menu Controller Buttons*, below them the same for becoming the dragon.
3. Select a row, then press the new key, or hold the new controller buttons together for a moment.

It works at once and is saved. Escape or B alone leaves it as it was. *Reset to Default* brings the first buttons back. Keys that steer the dragon are refused, and so is Insert, because ViceHook uses it to load all mods again; with keys that other mods often use you get a warning. If you choose View, the map needs View twice from then on.

**In the file**

Open `mods\DragonMode\DragonMode.ini` with Notepad. The buttons are at the top:

```
menu_key = Num 5
menu_pad = LB + LS
```

Save, and it counts at once, also while you play.

## Updating

Close the game and copy the new `DragonMode.asi` and the folder `DragonMode` over the old ones. Your settings stay. Loading the mods again while the game runs (the Insert key in ViceHook) is not enough for a new version.

## Removing

Close the game and delete `DragonMode.asi` and the folder `DragonMode`.

## If something is wrong

| What you see | What to do |
|---|---|
| No line about Dragon Mode at all | ViceHook is not running. Is there a new `ViceHook.log` in the `mods` folder? If not, set up ViceHook first. If there is one, is `DragonMode.asi` really beside `ViceHook.dll`? |
| "The file dragon.drg is missing" or "damaged" | Copy the folder `DragonMode` from the zip again, the whole folder. |
| "This version of the game is not supported" | The mod knows one version of the game and stays off with any other. |
| "Dragon Mode was loaded too late" | Close the game and start it again. The mod has to be in the `mods` folder before the game starts. |
| "The dragon cannot be drawn on this setup" | Your build works in a way the mod does not know. It stays off so that nothing breaks. Please [send the log](https://github.com/PidgeonLover69/dragon-mode/issues). |
| "Too narrow here" | Step into the open, or make the dragon smaller in the menu. |
| The menu button does something else too | Change it, see above. |
| "DragonMode.ini has a line that cannot be used" | The line named there is misspelt. The normal value is used until you mend it. Delete the file to start over. |
| The controller buttons do nothing | Press both at the same moment, not one long after the other. |

The log is `mods\DragonMode\DragonMode.log`. It is written anew at every start.
