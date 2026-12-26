# Dragon Mode

Turn into a dragon. Walk through the streets, take off, fly, glide, hover, breathe fire, blow everything away with your wings, land on a roof, and be yourself again whenever you like.

![The dragon gliding](docs/dragon-gliding.jpg)

This is a mod for Windows. The dragon is drawn by the mod itself, with its own shadows, and it moves with 27 animations made for it. The program you start the game with is not changed.

The pictures here show the model alone.

## What you need

- A PC build that runs the game on Windows and that already loads mods through **ViceHook** (a file named `ViceHook.dll` in a folder named `mods`). If you use a mod menu, you most likely have it.
- Game version 1794606036. Other versions: the mod says so on screen and stays off.
- A graphics card with about 0.5 GB of free memory.

Dragon Mode does not include ViceHook. It was tested with version 0.3.2, built from its source.

## Install

1. Close the game.
2. Download `DragonMode-Windows-v1.0.5.zip` from the [releases page](https://github.com/PidgeonLover69/dragon-mode/releases/latest).
3. Open the zip and copy `DragonMode.asi` and the folder `DragonMode` into your `mods` folder, next to `ViceHook.dll`.
4. Start the game. The first time, a line at the top says which button opens the menu.

More help, also for "nothing happens": [INSTALL.md](INSTALL.md).

## Become the dragon

- Press **End**, or **LB** and **D-pad down** together.
- Or open the menu with **Delete**, or **LB** and **D-pad right** together, and pick *Become the Dragon*.

You have to be outdoors and on foot, with some room around you, and not in a mission. All these buttons can be changed: in the menu under *Buttons*.

| | Controller | Keyboard and mouse |
|---|---|---|
| Walk, steer | Left stick | W A S D |
| Look, aim the fire | Right stick | Mouse |
| Run; in the air: flap harder | RT | Shift |
| Glide; all the way: brake and hover | LT | Ctrl |
| Take off, land | A | Space |
| Fire (hold) | B or RB | Left mouse button |
| Gust | X | F |
| Roar | Y | R |
| Yourself again | View + D-pad down, or LB + D-pad down | H or End |
| Menu | LB + D-pad right | Delete |

In the air the left stick banks left and right; forward dives, back climbs. While you are the dragon, press View twice for the map.

On PlayStation controllers LB is L1, RB is R1, LT is L2, RT is R2, View is Create (Share), A is cross, B is circle, X is square and Y is triangle.

## Settings

Everything is in the menu: size, speed, turning, how much it does by itself, fire, gust, camera, sound, police, whether people run and whether you can be hurt.

The same settings are in `mods\DragonMode\DragonMode.ini`, with an explanation for each line. The mod creates the file at the first start and reads it again whenever you save it, also while you play. If a line cannot be read, the normal value is used and the screen says so. Delete the file to start over.

## Remove it

Close the game, then delete `DragonMode.asi` and the folder `DragonMode` from your `mods` folder. Nothing else was changed.

## Tested with

| PC build | Result |
|---|---|
| vodka 0.7.7, the official Windows release, unchanged | Works: flight, fire, gust, landing, day and night, 1440p to 4K with DLSS |
| A build based on LarpCity | Works: the same, with frame generation too; 20 minutes without a break with an earlier build |

Both on Windows 11 with a GeForce RTX 4090, driver 617.42, and ViceHook 0.3.2 built from its source. Other builds that load ViceHook should work, but nobody has tried them yet. AMD and Intel cards and changing the resolution while you play are not tested. If the mod does not understand a build, it says so and stays off.

Dragon Mode 1.0.4 and Snowfall 1.0.2 were also tested together on that card, with vodka 0.7.7: change, flight, fire, landing, snow off and on, in both loading orders and with all mods loaded again while playing. These were short runs of a few minutes, by day, without frame generation.

What it costs on that card: about 0.05 milliseconds for the dragon and 0.02 for each of its shadows, and on the processor about 0.4 milliseconds a frame while you are the dragon.

## Known faults

- The fire is made of the game's own effects and looks thin in bright sun.
- Under trees the camera can end up in the leaves, and under bridges so close that you see little of the dragon. Beside a wall or a post it can come closer with a jump, and a passing train can run right through it.
- The dragon's skin stays dry in the rain.
- Ray traced shadows do not know the dragon. Its normal shadows from the sun and from street lamps are always there.
- If you choose View for the menu, the map needs View twice.
- Other mods that turn the player into something else, or move the camera, should be off while you are the dragon.
- Loading a save while you are the dragon turns you back into yourself. You can become the dragon again right after.
- A quick press of LB may draw your weapon before the menu opens.
- If the first try does nothing right after loading, wait a few seconds: the dragon is still being prepared.
- With Snowfall: use Dragon Mode 1.0.4 and Snowfall 1.0.2 or newer together, not older ones. In a test with early versions of both, the graphics card stopped and the game closed. Other mods that draw into the picture themselves have not been tried.
- With Snowfall, snow also lies on the dragon, so in flight his back and wings are white from above.
- While you are the dragon the game does not save by itself. It does again when you are yourself.

## When something fails

The screen says "Dragon Mode was loaded too late"? Close the game and start it again. The mod has to be in the `mods` folder before the game starts.

[Open an issue](https://github.com/PidgeonLover69/dragon-mode/issues) and attach `mods\DragonMode\DragonMode.log`. It only says what the mod did. Please also say:

- which PC build you use and its version,
- your graphics card and driver version,
- what you did just before, and a picture if it looks wrong.

If the game does not start at all, take `DragonMode.asi` out of the `mods` folder and try again. If it starts then, please tell us.

## Make your own mod

The [modding guide](https://github.com/PidgeonLover69/modding-guide) shows step by step how to make mods like this one, or something quite different. It starts from nothing and has nine small example mods.

## Build it yourself

Install the Visual Studio 2022 C++ tools and a Windows SDK, then run `build.bat`. The result is `build\DragonMode.asi`. The model file `dragon.drg` is not in the repository, only in the download. `tests\run.bat` checks the drawing without the game.

## Licence and credits

Copyright (c) 2026 PidgeonLover. Dragon Mode is free software under the GNU General Public License 3.0, see [LICENSE](LICENSE).

The dragon is based on ["fire dragon"](https://sketchfab.com/3d-models/fire-dragon-cf745691e2734c94b7f416232c3d6955) by chengzijieczj, licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). It was changed for this mod. All third-party material is listed in [CREDITS.md](CREDITS.md).

Dragon Mode is made by a fan. It contains nothing from the game and is not connected to its makers.
