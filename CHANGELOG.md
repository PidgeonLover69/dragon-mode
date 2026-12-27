# Changelog

## 1.0.5

- Fixed: when a build or another loader brought the mod in at the very start of the game, before ViceHook knew the game, the mod took it for an unknown version and stayed off. It now waits and starts when the game is known.
- Fixed: after you were put down far away, the mod held you in place until the ground was loaded, even when the game itself moved you meanwhile (you died, a mission or a scene began, a save was loaded). The game now has the last word.
- Fixed: the gust of the wings passed over loose things. What lies or stands around loose is now blown away too, like people and cars.
- Fixed: a fault that could, rarely, crash the graphics driver and with it the game while the dragon is drawn.

## 1.0.4

- Works together with Snowfall, from version 1.0.2 of that mod on. The warning is gone.
- The way the mod puts itself between the game and the graphics driver is new. Two mods that draw into the picture could lead each other in a circle there; now each one leaves the other in its place.
- Fixed: when another mod had come first and both were loaded late, the mod could not find the game's graphics and said that it was loaded too late.

## 1.0.3

- Fixed: at some starts the mod was loaded a moment after the game had set up its graphics, waited for good and said "cannot be drawn on this setup". It now finds the graphics that are already there. This also helps when it is loaded while you play.
- When that is not possible it says so: "Dragon Mode was loaded too late. Close the game and start it again."
- The log names the graphics card, its driver, the program and the version of ViceHook.

## 1.0.2

- Fixed: the camera could jump right up to the body and stay there. The game had gone back to its own camera, which follows you inside the dragon. The mod now takes the picture back at once.
- Fixed: at the change you stood in the air for half a second before the dragon appeared. Now you stay where you stand until you are out of sight.
- After a wall the camera goes back to its distance a little faster.

## 1.0.1

- Fixed: a second dragon at a wrong place or size for a single picture, several times a second in flight. The mod sometimes took the camera of an earlier picture.
- Fixed: the light on the dragon and shadows on the ground flickered by day. The same mistake in the shadow maps.

## 1.0.0

First public version, for Windows.

- Become a dragon and back with one key or one controller combination, or from the menu.
- Walk, run, take off, flap, glide, bank, dive, hover, land on streets, roofs and water. 27 animations.
- Fire, gust and roar; people run, cars burn, the police come.
- The dragon is drawn by the mod itself, with shadows from the sun and from street lamps. The program you start the game with stays as it is.
- A small menu with all settings. The menu button can be changed there or in the settings file.
- The settings file is explained line by line and read again while you play.
