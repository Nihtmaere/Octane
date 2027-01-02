# Credits

Octane is by isolyrc. It is built on tools made for building on, and on facts other people found and published:

- **ViceHook** by Ethan Aldrich (MIT, https://github.com/0x000NULL/vicehook): the script hook Octane runs on. `sdk/inc` is its SDK,
  from commit 39a09cc; its licence is `sdk/LICENSE`. How its menu calls some natives was used as a
  reference, and the vehicles in `src/models.h` come from its list (`menu/spawnlist.h`), as do the weapons in
  `src/arms.h` (`menu/weaponlist.h`), and the colors, tints, neon and rims in `src/looks.h`. It also runs the
  game's cash cheat, and its notes say which item the money is. The download contains its 0.18.0 (`vicehook/`, with the licences).
- **GTA VI NativeDB** from ScriptHook VI (CC BY 4.0, https://github.com/modpapi/scripthook-vi): the names in `sdk/inc/natives.h`, which
  ViceHook turned into C++. Licence: `sdk/LICENSE-nativedb`.
- **worldsmith by worldsmithh** (https://github.com/worldsmithh/WorldSmithTrainerVI) and **gta6master** by oakboat
  (https://github.com/oakboat/gta6master): what the natives behind the profile and relationship locks mean. None of their code is used.
- **Kerosene's published notes**: that the game takes its pad through GameInput on every emulator, and which causes the ragdoll blocking
  flags name (found by lemonteaau), and the native that clears the immobilizer (found by Gamen0ut),
  and how many weapons of a kind a character can carry and what takes one away (with letilav0/VISE and KillianG/gta6-cheat-menu),
  and where the game lists the parts that fit a vehicle (found by menyoo-dx12, MIT, and Gamen0ut), the names of the part slots and the trackers.
  and the style of a marker on the map (`blip_style_waypoint`),
  and where the game keeps the functions that pay into the BuckMe account (found by realKarasu, KillianG and letilav0/VISE),
  and what SET_WEATHER_TYPE's arguments do, how the weather goes back to the game's own, the names of the weather types, and that
  a negative wind speed hands the wind back to the weather (its weather notes, from game build 1.0.2.1).
  `data/Octane/parts.txt` (the names of parts, and which ones each model comes with) is made from its data files (MIT).
- **Kerosene** by ACDevkit and contributors (MIT, https://github.com/ACDevkit/Kerosene): the clothes in `data/Octane/clothes.txt` are from its
  wardrobe catalog, and most of the gloves from its list of what passers-by wear. How a piece is put on and taken off was found by **nvianin** (its issue 1) and **arcalone** (its issue 13), and written up in its
  research notes.
- **GTA 6 save editor** by Ethan Aldrich (MIT, https://github.com/0x000NULL/gta6-save-editor): which parts go in which slot, for the colors,
  finishes and lights in `src/colors.h`. Their names are from Kerosene's data files (MIT).
- **VISE** by letilav0 (MIT): the native that tells the color of a paint, and the one that takes all dirt off a vehicle.
- **Gamen0ut**, pull request 58 to Kerosene: how the game gives the sixth star, for Stars and Lock Wanted Level.
- **Syarx**, pull request 85 to Kerosene (after worldsmith by worldsmithh): which calls make the police forget you, for Clear Wanted
  Level. None of the code is used.
- **SixEyedVixen**, pull request 68 to Kerosene, and **Kerosene**'s notes from trying it in game: that armor is the second of a person's
  vitals and needs a vest, for Player > Armor. **worldsmithh**: the call that sets the game's armor profile. None of the code is used.
- **D-E-N-U**, pull request 262 to Kerosene (asked for by **jonaaa20**, its issue 240): which parts are the game's vehicle armor, how much each
  one stops, and that the fuel tank needs a switch of its own, for the Mod Shop's Armor page. None of the code is used.
- **VISE** by letilav0 (MIT) and **OpenRage** by reditec: the native that makes a single tire bulletproof, and its name.
- **Daniel210191**, pull request 134 to Kerosene: where Jason's and Lucia's training levels are kept, how they are found, their
  fields, the body type, the level statistic and the muscle attribute. **codeApe-7**, pull request 160 to Kerosene: the +10 maximum
  health or stamina a strength or cardio level brings. Both as written up in Kerosene's research/training/NOTES.md. None of their
  code is used.
- **oakboat/gta6master** (MIT) and **VISE**: how a vehicle is unlocked and its immobilizer cleared (lock state 1 and two flags), for No Key Needed.
- **VISE** by letilav0 (MIT): the native that keeps a vehicle's tank above a level, the natives that fill its nitrous and tell whether it has any, and where the game keeps a vehicle's powertrain.
- **VISE** by letilav0 (MIT): the game's routines that read, write and show the text of a license plate, and where a vehicle keeps its copy.
- **VISE** by letilav0 (MIT): where the game keeps whether a mission is running, and that turning a vehicle stops it, for Rewind.
- **ViceGarage** (MIT): the routine in which the game makes its room for registered cars, and the name of the number it uses, for Octane's starter.
- **Kerosene** (MIT), its catalog of weapon parts, found with **ReSerendipity** (issue 223) and **Maxello1** (issue 122): which parts each gun
  takes and which of them need another, in `src/attach_data.h`. **VISE** by letilav0 (MIT): the natives that put parts on the weapon in
  hand, take them off and tell whether the gun is silenced.
- **VISE** by letilav0 (MIT): how the game's driving task is called and that a driver at the wheel always needs one, for the rivals of
  Street Races. **Kerosene** (MIT), its list of people: the names of the models that drive them.
- **Gamen0ut** and **woxa99**, in their pull requests to Kerosene: that Focus is the special ability in place 0, and which native charges it.
- **GTA VI Landmarks Data** by gtadb.org and its contributors (CC BY 4.0, https://map.gtadb.org): the names and positions in
  `data/Octane/places.txt`, for Teleport > Places. Changed: only places with a position, without closed and unbuilt ones, the area split in two.
- **Wine's** `gameinput.idl`: the order of the functions in Microsoft's GameInput interface.

Octane 1.x was based on Kerosene by ACDevkit. This version contains none of its code.
