<picture>
  <source media="(prefers-color-scheme: dark)" srcset="art/octane-logo-dark.png">
  <img alt="Octane" src="art/octane-logo-light.png" width="480">
</picture>

# Octane

A trainer for GTA VI story mode (build 1.0.2.1), on [ViceHook](https://github.com/0x000NULL/vicehook). Version 2 is written from
scratch. It has only been tried on jaxe so far.

**[Download the latest version](https://github.com/isolyrc/Octane/releases/latest)**

**F12** opens the menu, or **R1 (RB) + D-pad Left** on a pad. Xbox pads, DualSense and DualShock 4 work. Arrows move and change, Enter picks, Backspace goes back. While it is open the game gets no buttons, so nothing is fired or pressed by mistake; you can still walk, look around and drive.

- **Search:** a box at the top of Home finds any option on any page by part of its name, and uses it right there
- **Player:** god mode, heal, armor (with a vest if you have none on), clean up (you and your clothes), health regen, stamina, focus, no ragdoll, everyone ignores you, never wanted, clear wanted (the stars and what the police keep on you), your wanted level up and down from none to six stars, and a lock that keeps it, noclip (Page Up, or R1 / RB + a button you pick on the pad), a full wallet, money for BuckMe
- **Rewind** (under Player > Movement): hold a button of your choice and you, or the vehicle you drive, go back along the way you came, up to
  30 seconds; let go and carry on from there, as fast as you were. Only you and the vehicle go back, not the traffic or the police. Off in
  missions and races
- **Weapons:** every weapon in the game, infinite ammo (with or without reloading), refill (giving weapons needs ViceHook 0.6.0 or newer);
  suppressors and **attachments** for the gun in your hands (scopes, magazines, barrels, grips, stocks, lights and more, on 55 guns), remembered
  for each gun and never written to your save
- **Mod Shop:** 250 colors for each layer of paint, shown by color, 18 finishes, 11 neon colors on every side or one at a time, headlights and tints, 475 rims
  and their colors, body parts, upgrades, interior, stickers, tracker off, and back to stock (needs ViceHook 0.9.0)
- **Armor** (in the Mod Shop): the game's own bulletproof glass and tires and four levels of body armor on any vehicle, one by one or all at once.
  My Garage keeps them with the car
- **Wardrobe:** every piece of clothing in the game by kind or by name, accessories, hairstyles, makeup and tattoos, put on at once, and outfits
  you save (`Octane\outfits.txt`). Jason and Lucia each have their own. The game dresses you its way again after a load and for some missions; Keep My
  Clothes On puts yours back
- **License Plate** (in the Mod Shop): your own text, up to 8 letters and digits, on the vehicle you're in or on every one you drive
- **My Garage:** save the vehicle you're in with every part on it and your own plate, name it, and spawn it again any time (`Octane\garage.txt`)
- **Vehicle:** a spawner with over 300 vehicles, repair, wash, flip upright, unbreakable, infinite fuel, infinite boost (nitrous, and that of electric cars), never fall off bikes, auto repair, no key needed, brake power (1.25x to 5x, or instant). Search finds a vehicle by name, and right marks it as a favorite.
- **Street Races:** record a route by driving it, then race the clock: checkpoints, circuits with laps, best times per vehicle
  and your **ghost**: your fastest run drives along as a see-through vehicle you can't bump into
  and **rivals**: up to five other drivers who learn the road from that run, in three skills, and steer round the traffic (that needs ViceHook 0.14.0 or newer; the download has 0.18.0).
  Missed a checkpoint? Go back to the last one, or restart, from the menu or on a button
  (`Octane\races.txt` and `Octane\ghosts`; the races of Octane 1.x are taken over from `Kerosene\races.txt`)
- **Teleport:** to your waypoint, and back; save your own spots and name them; 1,400 named places by area or by search (shops, landmarks, beaches)
- **World:** the clock (an hour at a time, or morning, noon, sunset, midnight), freeze time, game speed, 23 weathers that stay put, keep the weather, wind, and how much traffic and how many people
- **Speedometer:** a round dial that lights up with your speed, in mph or km/h, in three sizes and places, out of the way in mod shops and cutscenes
- **Performance Test** (under Vehicle): 0-60 mph, 0-100 km/h, 0-100 mph and the quarter mile with its speed, from a standstill on the game's clock; your last run and your best in that vehicle
- **Jason & Lucia** (under Player): lock Jason's and Lucia's criminal profile and their relationship
- **Training** (under Player): Jason's and Lucia's strength, cardio and focus levels, Max Out, Back To Before, and a lock that keeps them as they are
- **Shortcuts** (in Settings): teleport to the waypoint and back, repair, flip upright, heal, clear wanted, refill ammo, god mode, restart race and last checkpoint on a key, or on R1 / RB + a button you pick, with the menu closed
- **Settings:** the menu key and place, and Reset to Default (your garage, outfits, saved places, races, favorites and training stay)
- **Unlocks** (under Player): vehicle parts, weapons and clothes the shops keep for a challenge, a race or the story. No challenge is
  completed by it, and the items of paid editions are left alone.

**Install:** copy what is in the `mods` folder of the download (`Octane.dll` and the `Octane` folder) into the `mods` folder of your layer;
on jaxe that is Tools > Open Mods Folder. ViceHook is included. Updating jaxe leaves Octane alone, and so does jaxe's Kerosene switch:
leave that one Off, as Octane and Kerosene would change the same things. The same goes for Octane 1.x, which used Kerosene's place.

**On [VISE](https://github.com/letilav0/VISE) (from Octane 2.2.0 on; not tried in the game yet):** use the `VISE` download instead, and copy what is in its `plugins` folder
(`Octane.asi` and the `Octane` folder) into VISE's `plugins` folder, beside the program that runs the game. Don't add a `ViceHook.dll`: VISE has its
own, and two in one game clash. For the same reason, take Octane out of the `mods` folder if you had it there, but copy your own files from
`mods\Octane` first (`settings.ini`, `outfits.txt`, `garage.txt`, `races.txt`, `saved_places.txt`, `training_before.txt`, `wearing.txt`). `enable_overlay` has to be `true`
in `vise.ini`. VISE's own menu can open on RB + D-pad Left too: change it there, or install VISE without its menu. If Octane doesn't show up, `vise.log` says why.

Your settings are in `Octane\settings.ini`. If Octane doesn't show up, `Octane\start.log` and `Octane\ViceHook.log` say why. Use a
ViceHook of your own? Octane joins the one in the `mods` folder, or put `Octane.asi` and the `Octane` folder beside it and leave out `Octane.dll`.

`starter/` is `Octane.dll`, `src/main.cpp` joins the parts, `src/features.h` lists the features, `src/menu.h` is the menu. `tests/test.cpp` runs the whole trainer
without the game. Build: `cmake -S . -B build -A x64`, then `cmake --build build --config Release`; or `tools/build.sh` with Zig.

Who made what: [CREDITS.md](CREDITS.md). Licence: MIT.
