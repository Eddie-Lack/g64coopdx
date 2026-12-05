# Halo: Reach's Forge, and a Forge for Glover in Glovebox

How to read this report:
- Facts about Halo and other games come from public pages. Each one is cited by URL.
- An independent check reviewed the research, and its corrections are applied here. Any claim it could not confirm is marked **(unconfirmed)**.
- Facts about Glovebox, weemitt and g64coopdx come from those repositories. Each one names its file and section.
- **INFERRED** marks a judgment drawn from those files. **UNMEASURED** marks a number that no document gives.
- Some terms used throughout:
  - "Forge" is Halo's in-game map editor.
  - The "Monitor" is the flying editor body a player switches to in Forge.
  - A "pack" is a g64coopdx level pack.
  - "The mod" is Glovebox's Expansion Pak game mod.

---

## Summary

Halo 3 (2007) brought Forge to consoles:
- Up to eight players could move, add and delete objects on a fixed multiplayer map.
- One button (D-pad up) switched each player between playing and flying as the Monitor.
- Placement was rough. Objects obeyed physics and fell, and there were no rotation steps and no number entry.
- The community invented glitches to float and merge objects.

Halo: Reach (2010) rebuilt the editor around what players had been doing:
- Most objects could be **Normal**, **Fixed** (stays where released, even in the air) or **Phased** (can pass into other objects and the ground).
- It added rotation snap, a slow fine-edit mode and typed coordinates down to 0.1 world units.
- The camera now orbited the held object.
- Limits were shared by category, and every weapon was allowed on every map.
- Gametype labels let one map hold several modes.
- It shipped Forge World, a huge empty canvas.

Players remember Reach's Forge as easy to learn and very capable. They still missed some things:
- undo;
- grouping;
- duplication;
- snapping to other objects;
- lights;
- scripting.

Later Forges added each of these.

For Glovebox, the lesson is to keep Reach's core loop:
- one button between playing as the glove and editing;
- an orbit camera around the held object;
- rough placement first, then exact numbers;
- clear limits shown live.

Glovebox already has much of the exact-editing side. It lacks a live link to a running game, a camera inside the game, gamepad controls and a live budget meter.

**Recommendation.** Build it in both places, in stages:
1. Glovebox's window stays the main editor and the source of truth.
2. First, a fast "test in weemitt" loop that hot-reloads the level.
3. Then an in-game Forge mode in g64coopdx's copy of weemitt, solo first, then with friends.

---

## Halo 3 Forge in brief

All facts here are about the original Xbox 360 game unless the text says otherwise.

- **What it was.** Forge appeared in Halo 3 in 2007. Halopedia calls it the first user-generated content toolkit of its kind on a console. Its name comes from Marathon: Infinity's Forge editor. (https://www.halopedia.org/Forge)
- **What it changed.** It made "map variants". The map's geometry and lighting stayed fixed. Only objects could be placed, moved and deleted. (https://www.halopedia.org/Forge, https://www.halopedia.org/H3:Forge, https://shacknews.com/article/49126/forging-your-own-games-in)
- **Players and modes.** Up to eight players could share a map. Each switched between Player Mode and Edit Mode (the Monitor) with D-pad up. In Edit Mode they flew freely. (https://www.halopedia.org/H3:Forge, https://www.halopedia.org/H3:Control_schemes)
- **Starting Forge.** Forge was its own entry on the main menu, next to Campaign, Matchmaking, Custom Games and Theater. The Forge lobby made the map, and the Custom Games lobby set the rules. (https://www.cheathappens.com/features/halo3/halo3_basics.asp, https://www.cheathappens.com/features/halo3/halo3_forge_theater.asp)
- **Host options.** The party leader set editors' health, shields, camouflage and invulnerability. One setting let only the party leader enter Edit Mode. (https://www.halopedia.org/H3:Forge)
- **A place to play.** Players fought and played "honor rules" games while others edited. Shacknews said others could play in your map while you edited it, live, over Xbox Live. (https://www.halopedia.org/H3:Forge, https://shacknews.com/article/49126/forging-your-own-games-in)
- **Controls (default layout):**
  - A picks up or drops an item.
  - X opens the item options.
  - Y deletes an item.
  - Right Trigger manipulates the held item, and Left Trigger is thrust.
  - The bumpers fly up and down.
  - Clicking the right stick zooms the view.
  - Holding the trigger with the stick pushes the item away, pulls it closer or rotates it.
  - There were no snap angles and no number entry.
  - (https://www.halopedia.org/H3:Control_schemes, https://www.halopedia.org/Reach:Forge)
- **Physics.** Objects fell and were pushed by explosions. Nothing could freeze them or phase them into the ground. (https://www.halopedia.org/Forge)
- **Glitches as tools.** The community built three kinds of trick (https://www.halopedia.org/Forge/Tricks, https://www.halopedia.org/Ghost_Forging):
  - Floating: stack supports under an object and then delete them, or save and quit.
  - Interlocking: respawn timing, or pushing objects with doors.
  - Geomerging: surround an object with teleporter nodes and a door, then delete the teleporters and the door.

  "Automerging" and "ghost forging" were two further recipes built on respawn and run-time settings.
- **Per-object settings.** Each object had a Respawn Rate and Place at Start. Each object type had a Run-Time Minimum and Maximum. Setting the minimum equal to the maximum made an object respawn at once. Players used this to overload the object list. When the list overloaded, the game deleted the oldest objects. (https://www.halopedia.org/H3:Forge, https://www.halopedia.org/Overload_glitch_(Halo_3))
- **Limits.** There were three kinds (https://www.halopedia.org/H3:Forge, https://www.halopedia.org/H3:Sandbox):
  - A money budget: each object cost money, and deleting it gave the money back.
  - A cap of 640 items per map. Deleting a map's default items did not free slots under this cap.
  - A maximum for each type, for example 2 Scorpions.

  Budget figures differ by source. Halopedia gives Sandtrap 10,000 credits, the highest, and Sandbox $3000. A 2007 preview gave "hundreds of dollars" and called its prices examples. (https://shacknews.com/article/49126/forging-your-own-games-in)
- **Palettes per map.** Each map allowed only its own objects. For example, The Pit had no Hornets or Scorpions. (https://www.halopedia.org/H3:Forge)
- **Gametype objects.** To place one gametype's objects, the editor switched the gametype in the pause menu. Halo 3 had no labels. (https://www.halopedia.org/Forge_objects_in_Halo_3/Goals)
- **Canvas maps:**
  - Foundry (Heroic Map Pack, December 2007) was an empty warehouse.
  - Sandbox came in the **Mythic** Map Pack (2009), not the Legendary pack. It had a blue grid shown only in Forge, an underground Crypt and a "Sky Bubble" with an invisible floor and a death barrier below it.
  - (https://www.halopedia.org/Foundry, https://www.halopedia.org/Mythic_Map_Pack, https://www.halopedia.org/H3:Sandbox)
- **Sharing.** Each gamertag's File Share held 6 items, or 24 with Bungie Pro. (https://www.halopedia.org/File_Share)
- **No undo.** No Halo Forge before Halo Infinite had undo. (https://halo.bungie.org/misc/ferrex_forgeworld_answers_20100722.html, https://www.halopedia.org/Forge)
- **Unconfirmed:**
  - a per-object "symmetric or asymmetric" setting;
  - the exact menu steps for saving a map variant.
- **The 2020 update.** In 2020, The Master Chief Collection ("MCC") gave Halo 3 fixed and phased physics, coordinate snap, an orbit camera and bigger budgets. These are **not** part of the original game. (https://www.thesixthaxis.com/2020/07/14/halo-3-pc-mcc-forge-1698-patch-notes/)

---

## Reach Forge

### Design goal

- Bungie's Tyson Green ("Ferrex") gave the goal: "Take the things that were hard and make them easy, and give authors more of what they need." (https://halo.bungie.org/bwu/index.html?item=287)
- In the Forge World video documentary ("ViDoc"), Chris Carney called Halo 3's Forge "kinda clunky". Chad Armstrong said builders would no longer spend "three hours getting one block to line up directly to three other blocks". (https://www.halopedia.org/Halo:_Reach_ViDoc:_Forge_World)
- Armstrong also said phasing removes "about 75% of the time Halo 3 forge authors spent working". (https://halo.bungie.org/bwu/index.html?item=287)

### Forge World

- Bungie called it "the single largest expanse of multiplayer real estate ever included in a Halo game". (https://halo.bungie.org/bwu/index.html?item=287)
- Halopedia names nine regions. The manual says "seven intertraversable sections". It began as five separate maps merged into one, and before that as a remake of Sandbox. (https://www.halopedia.org/Forge_World, https://images10.newegg.com/UploadFilesForNewegg/itemintelligence/Microsoft/HaloReach_Manual_EN1400121664494.pdf)
- The default variant starts empty. Shallow water can be walked in, and deep water kills. Terrain cannot be dug, so players fake caves by phasing rocks together. (https://halo.bungie.org/bwu/index.html?item=287)
- An automatic level-of-detail system, "impostering", makes distant objects cheap to draw. (https://www.halopedia.org/Halo:_Reach_ViDoc:_Forge_World)
- Bungie made Hemorrhage, Pinnacle, The Cage, Asylum and Paradiso in Forge World. All five shipped on the disc. The manual says Bungie used "the same tools and objects available to players". (https://images10.newegg.com/UploadFilesForNewegg/itemintelligence/Microsoft/HaloReach_Manual_EN1400121664494.pdf, https://www.halopedia.org/Halo:_Reach_ViDoc:_Forge_World)

### Physics modes

- An object can be Normal (falls, as in Halo 3), Fixed (stays where released, even in midair) or Phased (stays put and can pass into objects and terrain). (https://www.halopedia.org/Forge/Halo:_Reach)
- Not every object can be fixed. Vehicles are always physical, and a vehicle inside a fixed object pushes itself out. (https://halo.bungie.org/bwu/index.html?item=287)
- Overlapping surfaces can still flicker. This is called "z-fighting". Pieces are designed to sit snug against each other to avoid it. (https://halo.bungie.org/misc/ferrex_forgeworld_answers_20100722.html)

### Precision

- **Coordinates.** You can type an object's world coordinates and its pitch, yaw and roll, "down to one tenth of a world unit". (https://halo.bungie.org/bwu/index.html?item=287)
- **Fine edit.** Holding the left stick makes small movements. Clicking the stick slows the camera. (https://halo.bungie.org/bwu/index.html?item=287, https://www.halopedia.org/Halo:_Reach_ViDoc:_Forge_World)
- **Rotation snap.** Halopedia lists steps of 1, 5, 10, 15, 30, 45 and 90 degrees. Bungie's update lists 1, 5, 15, 30, 45 and 90. Whether snap can be set per object as well as globally is **(unconfirmed)**. (https://www.halopedia.org/Forge/Halo:_Reach)
- **Rotation order.** The community found that Forge applies roll, then pitch, then yaw. Players shared spreadsheets for tilted rings and mirrored pieces. This is community analysis. (https://archive.forgehub.com/goto/post?id=1281428)
- **Grid object.** A grid object can be placed anywhere, and objects then float on a plane parallel to it. It is "just a visual and physical aid": it does not snap. (https://halo.bungie.org/bwu/index.html?item=287, https://halo.bungie.org/misc/ferrex_forgeworld_answers_round2_20100723.html)

### Camera and controls

- **The camera orbits the held object.** You move around the object, not the object around you. The reticle stays where you grabbed. (https://halo.bungie.org/bwu/index.html?item=287)
- **Default controls** (https://halopedia.org/Reach:Control_schemes):
  - D-pad up switches between playing and editing.
  - A grabs and drops, X opens the object options, and Y deletes.
  - Right Trigger plus the stick pushes, pulls or rotates the held object.
  - The bumpers fly up and down, and Left Trigger is thrust.
  - Clicking the right stick zooms.

### Limits and palette

- **Shared category limits.** Green: "it's actually 50 wall pieces of any type". (https://halo.bungie.org/misc/ferrex_forgeworld_answers_20100722.html)
- **Costs.** Most items cost about 10 credits. Large buildings cost $150, with a cap of 12. Each block type still has a cap of 100. (https://www.halopedia.org/Forge_objects_in_Halo:_Reach/Structure)
- **Budget.** Forge World's budget is 10,000 credits. (https://www.halopedia.org/Forge_World)
- **An absolute limit.** Ferrex said an absolute object limit remains but is higher than Halo 3's. He also said objects originally on the map no longer count against it permanently. No source gives the number. (https://halo.bungie.org/misc/ferrex_forgeworld_answers_round2_20100723.html)
- **What the budget measures.** Ferrex said the budget is about memory and processor time: "Four tanks... are more expensive in terms of CPU time than 8+ Warthogs." (same source)
- **Scorpions.** Halopedia says 8 Scorpions are allowed. Green said 4 on Forge World. (https://www.halopedia.org/Forge/Halo:_Reach)
- **The palette.** It holds roughly 150 objects in these categories (https://halo.bungie.org/bwu/index.html?item=287, https://www.halopedia.org/Forge_objects_in_Halo:_Reach):
  - Weapons
  - Armor abilities
  - Vehicles
  - Gadgets
  - Spawning
  - Objectives
  - Scenery
  - Structure
- **Every weapon on every map.** (https://halo.bungie.org/misc/ferrex_forgeworld_answers_20100722.html)
- **Colors.** Some objects can take their team's color or a set color. (https://halo.bungie.org/bwu/index.html?item=287)

### Gametypes, zones and gadgets

- **Labels.** These are set under Advanced Options and give an object a role, for example KOTH_HILL, INF_HAVEN or RACE_FLAG with a spawn order. An object can spawn only in the gametypes its label names. (https://www.halopedia.org/Forge_Labels)
- **Gametype switch.** You still switch the gametype to set up that gametype's objectives, because "90%+ of maps are set up for one gametype at most". (https://halo.bungie.org/misc/ferrex_forgeworld_answers_20100722.html)
- **The Spawning category.** It holds initial spawns, respawn points, respawn zones, and safe and kill boundaries, all free. (https://www.halopedia.org/Forge_objects_in_Halo:_Reach/Spawning)
  - A hard safe zone kills a player who leaves it. A soft one warns them.
  - Zones have top and bottom heights.
  - Named shapes (None, Cylinder, Box) and a radius setting are **(unconfirmed)**.
  - (https://halo.bungie.org/misc/ferrex_forgeworld_answers_20100722.html, https://halo.bungie.org/bwu/index.html?item=287)
- **Gadgets** (https://www.halopedia.org/Forge_objects_in_Halo:_Reach/Gadgets):
  - teleporter nodes ($25, 12 shared);
  - man cannons and a gravity lift ($100);
  - shield doors;
  - lights ($250, 2 per map);
  - screen filters ($250, 4 per map).
- **Not available.** There was no weather and there were no interactive doors or switches. (https://halo.bungie.org/bwu/index.html?item=287)
- **No despawn.** Objects can respawn on a timer, but the engine "doesn't have any concept of despawn time". (https://halo.bungie.org/bwu/index.html?item=287)

### Playing with friends, sharing and saving

- **Players.** Up to 8 can forge over Xbox LIVE or system link, and 4 in split screen. The limit is lower than normal multiplayer because editing costs network traffic. Reach did not include Halo 3's "Host Editor Only" option. (https://images10.newegg.com/UploadFilesForNewegg/itemintelligence/Microsoft/HaloReach_Manual_EN1400121664494.pdf, https://halo.bungie.org/misc/ferrex_forgeworld_answers_round2_20100723.html)
- **Search.** You can search other players' File Shares in the game by file type, gametype, map, author or tag. "Bungie Favorites" brought Bungie's picks into the game. (Manual, as above)
- **Saving.** Two save glitches could lose a map or shuffle maps under other names. Players used "Save As New Map" as a workaround. (https://www.halopedia.org/Forge/Halo:_Reach)
- **Reach had none of these** (https://halo.bungie.org/bwu/index.html?item=287, https://www.halopedia.org/Forge/Halo_4):
  - undo;
  - welding objects into groups;
  - one-button duplicate;
  - magnets.
- **Bulk delete.** Reach could delete all objects of one type, and all objects on the map. (https://www.halopedia.org/Halo:_Reach_ViDoc:_Forge_World, https://www.halopedia.org/Forge)
- **Unconfirmed:** a "Reset Position" option.
- **Later changes:**
  - Reach's 2011 title update changed no Forge feature. (https://www.halopedia.org/Halo:_Reach_Title_Updates)
  - Forge worked on all of Reach's later multiplayer maps.
  - Six of the seven Anniversary maps could be forged. The seventh is a Firefight map.
  - Forge never worked on Firefight or Campaign maps.
  - (https://www.halopedia.org/Forge/Halo:_Reach, https://www.halopedia.org/Anniversary_Map_Pack)
  - In 2020, MCC raised Reach's budget to 30,000. (https://www.halopedia.org/Forge/Halo:_Reach)

---

## Reach compared with Halo 3

This compares Reach with the **original Xbox 360 Halo 3**. The MCC update of July 2020 later gave Halo 3 many of Reach's tools, including fixed and phased physics, coordinates and the orbit camera.

| Change | Halo 3 | Reach | Why it mattered |
| --- | --- | --- | --- |
| Physics | Every object fell and was pushed by explosions | Normal, Fixed or Phased for most objects; vehicles are always physical | Floating and merging became choices, not glitches. Armstrong put the saving at about 75% of forgers' time |
| Rotation | Free stick rotation only | Snap steps from 1 to 90 degrees | Clean angles without lining things up by eye |
| Position | By eye | Typed coordinates and angles, down to 0.1 units; fine-edit mode | Rough placement first, then exact numbers |
| Camera while holding | The object swung around the Monitor | The Monitor orbits the object | You can look at the object from all sides as you place it |
| Limits | Per-type caps (25 single plus 25 double walls); 640-item cap that deleting defaults did not refund | Shared categories (50 walls of any mix); defaults no longer count permanently | Easier to reason about, and seen as generous |
| Canvas | Existing maps, then Foundry and Sandbox | Forge World, the largest Halo map, empty by default | Players could build whole maps and their own terrain |
| Palette | Different on each map | Every weapon on every map | Fewer hidden rules |
| Gametypes | Switch gametype to place its objects; no labels | Labels give objects a role and limit them to certain gametypes | One map could hold several modes |
| Clearing a map | Dozens of default objects deleted by hand | Delete all, or all of one type | Fast start on a clean map |
| Color | None | Team or set color on some objects | Readable team areas |
| Zones | Spawn points and areas | Hard and soft safe and kill zones, respawn zones | Map edges and hazards without walls |
| Sharing | File Share browsed on Bungie.net | In-game search; Bungie Favorites | Players found maps without a computer |

Sources: https://www.halopedia.org/Forge/Halo:_Reach, https://www.halopedia.org/Reach:Forge, https://halo.bungie.org/bwu/index.html?item=287, https://halo.bungie.org/misc/ferrex_forgeworld_answers_20100722.html, https://www.halopedia.org/H3:Forge.

---

## What players loved and what they wanted

### What players loved

- **Easier to use.** Kotaku's review said Forge "has been retooled to be easier to use". (https://kotaku.com/halo-reach-review-a-beautiful-beginning-for-a-wonderf-5635510) Engadget called the controls "straightforward, despite the toolbox being a bit overwhelming". (https://www.engadget.com/2010-09-12-halo-reach-review.html)
- **Phasing changed everything.** Armstrong said fixed and phased objects "changed everything for Forge, like immediately". (https://www.halopedia.org/Halo:_Reach_ViDoc:_Forge_World)
- **Community maps in the official playlists:**
  - On October 19, 2010, Atom by JoeSki73, a fully community-made map, went into matchmaking. Cliffhanger, added the same day, was Bungie's own. (https://nikon.bungie.org/bwu/index.html?item=299)
  - A Community Slayer playlist used player votes to promote maps. (https://shacknews.com/article/67018/halo-reach-playlist-update-brings)
  - By May 2011, Bungie had "adopted a whopping sixty-two of your finest Forge creations into matchmaking". (https://www.halo.bungie.org/bwu/index.html?item=325)
- **What players built:**
  - **Race tracks** used borders, Race_Spawn labels and one-way shield doors. (https://archive.forgehub.com/goto/post?id=1332789) A Top Gear article reports 12,000 or more players still racing on Forge-built Reach tracks. (https://www.topgear.com/car-news/gaming/drifting-a-halo-atv-around-monaco-f1-track-welcome-halo-reach)
  - **Infection maps** with Safe Havens. (https://www.halopedia.org/Infection)
  - **Grifball** became an official gametype, played in Forge World's Coliseum. (https://halopedia.org/Grifball)
  - **Minigames** such as a Skee Ball map. (https://www.halo.bungie.org/bwu/index.html?item=313)
  - **Machinima sets.** (https://www.halopedia.org/Machinima)
  - Famous jump and parkour maps: no source names any **(unconfirmed)**.
- **How skilled builders worked:**
  - They planned on paper or in SketchUp. (https://archive.forgehub.com/goto/post?id=919000)
  - They placed pieces roughly, then fixed them with coordinates. They used 45-degree snap for most work and 1 degree for fine meshing. (https://thefieldtest.blogspot.com/2010/)
  - They checked the frame rate in split screen. (https://archive.forgehub.com/goto/post?id=1282055)

### What they wanted, and the limits they hit

- **Frame rate.** It was "the biggest downfall" of maps. The cost came from what was on screen: lights, objects in view, see-through pieces, effects and z-fighting. (https://archive.forgehub.com/goto/post?id=1282055)
- **Z-fighting.** Pieces at the same place flickered. The fix was a tiny nudge. (same source)
- **No snapping to other objects.** The grid did not snap, and there were no magnets. (https://halo.bungie.org/misc/ferrex_forgeworld_answers_round2_20100723.html)
- **Lights.** Before release, Ferrex said lights were "Still limited to 2, and of fixed radius". Only moving objects cast shadows. (same source)
- **No terrain editing and no weather.** Ferrex called Forge "a humble object editor, not quite capable of full on terrain editing". Weather was wanted but cut. Game logic came only from gametypes and labels. (https://halo.bungie.org/misc/ferrex_forgeworld_answers_20100722.html)
- **No undo, no groups, no duplicate.** (https://halo.bungie.org/bwu/index.html?item=287)
- **Save glitches.** (https://www.halopedia.org/Forge/Halo:_Reach)

---

## What later Forges added

- **Halo 4 (2012):**
  - It added magnets, duplication, a green highlight on the selected object and trait zones. (https://halopedia.org/Forge/Halo_4)
  - Object locking is **(unconfirmed)**: one check found it on no Halopedia page.
  - It lost Reach's fine edit and zoom because of a glitch.
  - Its hand-placed magnets slightly misaligned pieces.
  - Its canvases were seen as too restrictive, and the free Forge Island followed in March 2013. (https://halopedia.org/Forge_Island)
- **Halo 2: Anniversary (2014):**
  - The game placed magnets by computer.
  - It added snap and align to ground and simple scripting objects such as switches.
  - It restored precision zoom.
  - It replaced the budget with a hard object limit and a performance meter.
  - (https://www.halopedia.org/Forge/Halo_2:_Anniversary)
- **Halo 5 (2015):**
  - You could select up to 64 objects and group them with one button.
  - Magnets showed connection lines.
  - Objects moved on world or local axes.
  - It added scripts on objects, placeable lights and light baking you chose to run.
  - It allowed 1,024 objects at launch, later 1,600.
  - (https://mp1st.com/2015/10/06/343-list-off-huge-improvements-coming-to-halo-5-guardians-new-forge-mode/, https://www.halopedia.org/Forge/Halo_5:_Guardians)
  - Forge came free to Windows 10 in 2016, with mouse and keyboard. (https://news.xbox.com/en-us/2016/09/08/a-whole-new-world-halo-5-guardians-begins-now/)
- **Halo Infinite (Forge from November 2022):**
  - It added undo and redo, scaling, node-graph scripting, AI units (up to 32) and a 7,000-object budget. (https://www.halopedia.org/Forge/Halo_Infinite)
  - It has a folder tree of every object and snap values from 0.001 to 16 ft. Rotation steps run from 1/2 to 180 degrees.
  - Movement uses World or Object space. Rotation also has Camera space.
  - It has prefabs and a budget meter that warns at 80% and turns red at 100%.
  - (https://the-scripters-guild-1.gitbook.io/tsg-forge-wiki/forge/forge-basics-and-ui/forge-interface)
  - Maps have versions. (https://www.halowaypoint.com/news/halo-infinite-forge-beta-faq)
  - Undo works in solo sessions only. This is likely but not confirmed from a page that could be read.
  - In 2024 it added a per-mode switch between first and third person, but no third-person editing camera. (https://www.halowaypoint.com/news/forge-overview-winter-update-2024)

---

## Lessons from third-person editors

- **Fortnite Creative** is the strongest third-person model. You aim a "phone" tool from the normal follow camera. (https://dev.epicgames.com/documentation/en-us/fortnite/hotkey-and-keybinding-shortcuts-in-fortnite-creative)
  - V cycles grid snap: 32, 16, 8, 4, 2, 1 and Off.
  - R and E rotate. Tab picks pitch, yaw or roll, and holding Tab resets the rotation.
  - G turns "Drops" on and off. With Drops on, **a line shows where the object will land**.
  - F pushes the held object away and C pulls it closer.
  - A double tap of jump starts flying, at speeds from 0.1x to 10x.
  - You can select up to 100 objects.
  - The page lists no undo.
  - Islands are Private by default. On a Public island, visitors can edit, but only the owner can rename it. (https://dev.epicgames.com/documentation/en-us/fortnite/permissions-settings-in-fortnite-creative)
  - No official source gives gamepad bindings for editing.
- **Trackmania (the ManiaPlanet editor)** (https://doc.maniaplanet.com/map-editor/how-to-use-the-map-editor):
  - Enter starts a test **with the car at the cursor**.
  - Page Up and Page Down move the cursor up and down.
  - U undoes and R redoes.
  - A three-color flag shows whether the map is validated. The author must finish the track before it can be played online.
- **Super Mario Maker:**
  - You must clear a course before you can upload it. (https://en-americas-support.nintendo.com/app/answers/detail/a_id/21369/~/how-to-share-a-level-%28super-mario-maker-for-nintendo-3ds%29)
  - In Mario Maker 2, holding B undoes. The Reset Rocket is the only way to clear a whole course. (https://www.mariowiki.com/Course_Maker)
  - Holding Minus test-plays from the start. Whether a plain press tests from the current spot is likely, but needs an in-game check.
- **Dreams** (https://docs.indreams.me/en/create/resources/edit-mode-guide/play-test, https://docs.indreams.me/en/create/resources/edit-mode-guide/coat/guides):
  - In test mode you can take control of a character and still use the tweak menus.
  - Tweak changes survive a rewind. Sculpt changes do not.
  - The grid draws a plumb line under a moved object. It turns orange when you grab something that is off the grid.
- **LittleBigPlanet:** rewind acts as undo, and pause stops physics objects while you build. (https://en.wikipedia.org/wiki/LittleBigPlanet_(2008_video_game))
- **Roblox Studio:** each collaborator has a color on their cursor and selections. (https://create.roblox.com/docs/projects/collaboration)
- **Minecraft:** "pick block" copies the block you aim at into your hotbar. It has no default controller binding. (https://minecraft.wiki/w/Template:Ctrl)
- **Mario Builder 64** is the closest analog to a Glover editor. (https://www.timeextension.com/news/2024/05/mario-builder-64-is-super-mario-maker-for-mario-64, https://retrorgb.com/mario-maker-style-romhack-released-for-nintendo-64-mario-builder-64.html)
  - It is an in-game Super Mario 64 editor that runs on a real N64.
  - It saves to a virtual SD card.
  - It warns that big levels can crash or slow down on hardware.
  - No source describes its camera or controls.
- **libsm64-blender** drops a playable Mario at Blender's 3D cursor, inside the desktop editor. (https://github.com/libsm64/libsm64-blender)

What these mean for a Glover editor:
- Show where a held object will land, with a drop line and a shadow under it.
- Give height its own buttons.
- Test from the cursor.
- Say plainly what a test keeps.
- Ask for a clear before a level is shared.
- Make undo cheap.
- Add a "copy what I aim at" button.
- Write the full gamepad map early.

---

## What Glovebox and the game already give us

### Glovebox (Rust, egui)

- **Objects.** "+ Add" has six tabs: Collectables, all 52 enemy types, all 1,522 game models, Kit, Presets and Camera. (Glovebox's `docs/guide/Adding-things.md`)
- **Level parts it already edits:**
  - Garib groups.
  - Platforms with command cards and motion presets.
  - Enemy scripts.
  - Puzzles with trigger volumes.
  - Eight camera zone presets.
  - Exits.
  - A Path tool.
  - Copy and paste between levels.
  - (Glovebox's `docs/technical.md`, "Level tools" and "Selecting, rotating, scaling, adding")
- **Camera.** There is an orbit camera, and a fly camera (C, WASD, the wheel sets speed). (`docs/guide/Moving-around.md`, `crates/editor/src/camera.rs`)
- **Gizmo and snap:**
  - The gizmo moves, rotates and scales.
  - Move snaps in steps of 1, 10 or 50. Rotation snaps in 15-degree steps. Scale snaps in steps of 0.05.
  - Move is always World and scale is always Local. Rotate is Local only for one fully rotatable object. **There is no World/Local toggle.**
  - (`crates/editor/src/editor/select.rs`, lines 155 to 164)
- **Number fields** can be dragged, with Shift for finer steps and Ctrl for bigger ones. (technical.md, "Number fields")
- **Undo and drafts.** Undo keeps 200 whole-document steps. Autosave writes drafts. (`crates/editor/src/editor/edit.rs`)
- **Checks** run the game's parser rules after every edit. (`crates/editor/src/editor/checks.rs`)
- **Draw load** estimates the busiest view. It warns at 190 matrices and gives an error at 240. (technical.md, "Draw load")
- **Memory.** Imports are measured against each level's free heap. (technical.md, "Imports")
- **Building and sharing:**
  - Test level (T) makes a full quickboot ROM and opens an emulator.
  - Build ROM and Export patch (BPS).
  - Export level pack.
  - The hardware check runs on every built ROM.
  - (technical.md, "Test level", "Level packs for g64coopdx", "Real hardware")

### weemitt (the PC port)

- **The library** loads the ROM, steps the game, reads memory and goes to a level. (`weemitt/docs/library.md`)
- **The host world** adds and moves collision triangles and bodies. It places the glove and the ball (`glover_place`), and it has a draw or steer camera. It draws none of the host's triangles. (`weemitt/docs/host-world.md`)
- **Developer tools:**
  - Frame step.
  - Show collision.
  - Show object names: labels drawn at each object's place on screen.

  These tools only read the game. (`weemitt/docs/menu.md`, "The Developer tools")
- **Savestates.** The studio build has them. The normal build and the library do not. (`weemitt/docs/studio.md`; `weemitt/docs/port64.md`, "What is left")

### g64coopdx (online co-op)

- **Free camera.** It orbits the glove, and the stick turns to match it. It cannot leave the glove. (`src/client/freecam.h`)
- **Solo packs.** `--try-pack FOLDER` and SOLO play a pack alone. The level file is read from a buffer added after the ROM's bytes. (`docs/discovery/level-pack.md`)
- **Parser guards.** Only g64coopdx's copy of the parser has them. (`weemitt/src/game/parse.c`)
- **Lua scripts** can place players, show text and spawn pick-ups. (`docs/scripts.md`)
- **Rollback, events and instances:**
  - Rollback is confirmed by the host.
  - Session events are at most 16 bytes, one per confirmed frame.
  - There is one instance per occupied level.
  - (`src/rollback/rollback.h`, `docs/discovery/netcode.md`)

### What is missing

1. **A live link** between Glovebox and a running game.
2. **A way to load a `.lev` into a running weemitt.** About 30 lines, according to `docs/discovery/mods.md`.
3. **In-game editing:** an edit UI, an editing camera, picking and gamepad controls.
4. **Changing one thing in a live level.** Today every edit rebuilds the level.
5. **A live budget meter.** The real matrix count exists only inside the mod as `modPeakMatrices`.
6. **Co-op editing.**
7. **Rotation and scale in packs** on enemies, platforms, pick-ups and water.

---

## A Glover Forge design

This design keeps Reach's loop and adapts it to third person: you see the glove and the ball, and you never see through the glove's eyes.

### The core loop of play, edit and test

1. **Play.** You play as the glove, with the ball, in the level.
2. **Edit.** One button freezes the game where it stands. The camera lifts into editing. The glove and the ball stay where they were, shown as see-through markers.
3. **Back to play.** The same button returns you to playing.
   - If you only made live edits, such as moving a platform, play resumes from the frozen moment. The glove keeps its speed, like Halo 3 keeping a player's momentum.
   - If you made an edit that needs a rebuild, such as adding an enemy, the level rebuilds from the new document. The glove starts where the camera's cursor was, or where it stood. You choose which.
4. **What a test keeps.** The rule is the same every time: **nothing that moves during play is kept in the level**. Only edits are kept. This follows Dreams and Fortnite.
5. **Restart.** A "restart level" control reloads the saved layout and resets every object's state.

### The camera

- **Third-person follow (play).** This is the game's own camera, unchanged.
- **Orbit (edit, holding or selecting).** The camera orbits the held or selected object, as in Reach. The sticks turn and zoom around it. This is the same model as Glovebox's orbit camera and g64coopdx's free camera.
- **Free fly (edit, nothing held).** Fly with no collision, with speed steps like Fortnite's 0.1x to 10x. Glovebox's fly camera already works this way.
- **Switching:**
  - Grabbing an object moves from fly to orbit. Dropping it goes back to fly.
  - A "frame" button (Glovebox's F) jumps to orbit around the selection.
  - A "look from here" button shows the view from the game camera at the cursor. The view can also follow camera zones, using Glovebox's "Look from the zone's camera" preview.
- **Depth aids.** A held object always shows a drop line to the ground and a ground shadow. The 400-unit ground check that Glovebox uses for checkpoints shows the same distance.

### The controls

These are a **proposal**. The material does not say which gamepads weemitt and g64coopdx support. Whether to design for an N64-style pad or a two-stick pad is an open question.

| Action | Two-stick pad | N64 pad | Keyboard and mouse |
| --- | --- | --- | --- |
| Switch play and edit | D-pad up | D-pad up | Tab |
| Fly / orbit | Left stick moves, right stick looks | Stick moves; C buttons look | WASD, mouse drag |
| Up / down | Bumpers | L / R | Space / Shift (as Glovebox's fly camera) |
| Grab / drop | A | A | Left click |
| Delete | Y | Z + B | Delete |
| Object options | X | Z + A | Right click or the inspector |
| Push / pull held object | Right trigger + stick up and down | Z + stick up and down | Wheel while holding |
| Rotate held object | Right trigger + right stick | Z + C buttons | Q / E, with an axis picker |
| Fine edit | Click left stick | Hold L | Shift (as Glovebox's number fields) |
| Cycle snap | D-pad left / right | D-pad left / right | G |
| Undo / redo | D-pad down / hold D-pad down | D-pad down | Ctrl+Z / Ctrl+Y |
| Copy what I aim at | Click right stick | Z + R | Middle click |
| Palette | Start | Start | + key, as Glovebox's "+ Add" |

### Placing, rotating and snapping

- **Rough first, then exact.** You drag with the held object. Then you type exact numbers in a coordinate panel: X, Y and Z, and pitch, yaw and roll. Glovebox already has number fields, with Shift for fine steps.
- **Snap steps.**
  - Move: keep Glovebox's 1, 10 and 50, and add finer steps.
  - Rotation: add Reach's steps (1, 5, 10, 15, 30, 45, 90) to Glovebox's 15 degrees.
  - Show the current step on screen at all times.
- **World or Local axes.** Add a toggle, as MCC and Halo 5 did. Today Glovebox picks the space itself.
- **Rotation order.** Show the order the game applies, or offer helpers such as "align to surface". Reach's fixed roll-pitch-yaw order made tilted pieces hard.
- **Snapping to other objects.** Compute snap points from each mesh, as Halo 2: Anniversary did, not by hand as Halo 4 did. Warn about faces in the same plane that would z-fight.
- **Physics state for each object.** INFERRED from the Glover facts:
  - Platforms and scenery are already "Fixed" in Glover.
  - A "Phased" choice maps to Glovebox's Background placement, which has no collision.
  - A "Normal" choice fits only objects the game already moves, such as the ball and pick-ups.
- **Rotation and scale have limits.** Some objects need the mod to rotate or scale (Glovebox technical.md, the table in "Selecting, rotating, scaling, adding"). The Forge grays out what the current target cannot do and says why.

### The object palette mapped to Glover's objects

The palette uses Glovebox's existing groups, in Reach-style categories:

| Reach category | Glover palette |
| --- | --- |
| Structure | Models as Scenery (solid), and the Kit |
| Scenery | Models as Background (no collision) |
| Gadgets | Platform presets: lifts, spinners, conveyors, ice, rings, spikes, teleports, slam buttons |
| Weapons and powerups | Collectables: garib types, powerups, Mr. Tip |
| Vehicles / AI | Enemies (52 types), each with a ready-made script |
| Spawning | Checkpoints and the start point |
| Objectives | Exits, and puzzle triggers (Glover, ball or camera) |
| Zones | Camera zones, kill and water volumes |

- **What the palette can offer.** It offers every object the level's banks can load. An object that cannot load is shown grayed out, with the reason.
- **The bank limit.**
  - The game has 5 object bank slots and 5 texture bank slots, and a level uses about 3 of each. (technical.md, "Facts from the decomp": Banks)
  - A pack can name at most 4 retail banks of each kind. (level-pack.md)
  - In a running game, the palette is therefore fixed when the level starts (INFERRED). A new bank needs a rebuild.

### Budgets shown live

Show one meter for each real limit, with the reason for each. The limit sets are different for each target and are **not merged**.

| Limit | Value | Applies to |
| --- | --- | --- |
| Enemies | 30 per level | Every target (level file) |
| Enemy script instructions | 30 normal, 10 conditional, 30 attack | Every target |
| Path points per platform | 20 | Every target |
| Directional lights used | 7 | Every target |
| Object matrices per frame | 256; keep views under 232 with the mod's guard; Draw load warns at 190 | Console ROM |
| Object matrices per frame | 1024 (raised) | g64coopdx |
| Object matrices per frame | Not stated in weemitt's docs | Standalone weemitt (open) |
| Free heap per level | 36 KB to 435 KB; the mod adds 3,968 KB | Console ROM |
| Heap guard | 4 MiB free and fewer than 1,100 blocks per token | g64coopdx |
| Display list task | Under 20,000 bytes | Console ROM |
| Models in a pack | 4 MiB; 4 retail banks of each kind | g64coopdx pack |
| Pick-ups | 128 | g64coopdx |
| Host-world triangles | 65,536 static; 256 bodies | weemitt host world |

Sources: Glovebox's `docs/technical.md` ("Facts from the decomp", "Real hardware", "Draw load"); `docs/discovery/level-file-safety.md`; `docs/discovery/state-inventory.md`; `weemitt/docs/host-world.md`.

- **How the meters behave.** Use the same rule as Infinite's meter: yellow at 80% and red at 100%.
- **Which count to use.** In the game, use the real matrix count where the mod records it (`modPeakMatrices`). Elsewhere, use Glovebox's estimate.
- **Unguarded memory.** Memory that fills while a level runs is not guarded today, and the program stops (level-file-safety.md). Every live add must check the heap and the block count before it is made (INFERRED).

### Glover-specific needs

- **The ball.**
  - It is the second "player body". In edit mode it stays frozen where it was.
  - Testing from the cursor puts the ball beside the glove (`glover_place`, host-world.md).
  - Puzzle triggers that test the ball are drawn orange, as Glovebox already does.
- **Garibs.** Place them in groups along a path, using Glovebox's Path tool, with the drop to ground. Show a live count for each group and in total.
- **Checkpoints.**
  - Glover starts at the first `PlatCheckpoint`. Inserting a checkpoint before the level's own platforms froze the game (technical.md, "Facts from the decomp").
  - The Forge orders checkpoints for you and shows the numbers, like Reach's race checkpoints with a spawn order.
- **Puzzles.**
  - Show trigger volumes as Reach-style zones, colored by who they test.
  - Give each object a stable id in the document, never a pointer. Puzzles find platforms by tag.
  - Deleting a platform removes puzzles that are left with nothing to act on (`Editor::remove_lone_puzzles`).
- **Enemies and their paths.**
  - Draw home, destination and look-at points as handles that move with the enemy.
  - Show the count against the limit of 30.
  - Enemies stay frozen while you edit, and they run during a test.
- **Water.** Show water volumes as boxes you can edit. Rotating or scaling water needs the mod, and packs refuse it.
- **The camera.** Camera zones are Glover's version of Reach's zones. Glovebox's eight presets and its preview carry straight over.
- **A canvas level.** Make a large flat level with a visible grid and a death plane below it, like Sandbox and Forge World. Building it uses the extra level slots (35 to 38 and 41). These slots need the mod and the Expansion Pak.

### Forging with friends through g64coopdx

This model is INFERRED from `docs/discovery/netcode.md` and `src/rollback/rollback.h`:
- **One shared document.** The pack's level file is the document. Every machine builds from the same bytes.
- **Edits go through the host.** A player's edit goes to the host as a new sealed message, like the profile message. The host checks it as untrusted input: ids, counts, finite numbers and budgets. It needs a fuzz target.
- **Live edits are events.**
  - A live edit, such as moving a platform, becomes an `rb_event` of 16 bytes or less, at a confirmed frame.
  - Only one event fits in each frame. A drag is therefore sent when you release it, or a few times a second.
  - The edit's result must live in hashed game memory on the game's heap. A rollback then cannot desync without being noticed.
- **Rebuild edits start a new instance** from the new document version. Each machine receives the change and checks it again.
- **Editing one player at a time, as in Halo.** A player who enters edit mode leaves the game at a confirmed frame, and their glove vanishes. The player then flies a camera local to their own machine. When they leave edit mode, they come back like a joining player.
- **Owner switch and colors.** Fortnite's Private and Public islands are a model. Each editor gets a color for their cursor and selection, as in Roblox.
- **Who wins.** The host's order decides when two players edit the same object.
- **Undo.** Each player has their own undo history. Infinite allowed undo only when solo, so undo with friends is the hardest part.

### Saving and sharing

- **A pack.**
  - A pack's `level.lev` is already the game's format. The Forge writes it directly.
  - `g64pack make --lev` and Glovebox's `pack.rs` give the same bytes and the same id. (technical.md, "Level packs for g64coopdx")
- **Glovebox XML.**
  - `level::disassemble` already turns a `.lev` into Glovebox's document, and back to the same bytes on all 48 levels. (Glovebox's `crates/core/src/level.rs:559`)
  - The missing piece is an "Import .lev / Open pack" button that runs Import XML's checks on the result.
- **What is lost.** Glovebox keeps the title, the song and the bonus clock in `drafts/info.json`, outside the level. A Forge must keep them beside the `.lev`.
- **Safe saves.** Write saves atomically and keep versions, like Infinite's version history. Reach's save glitches are the warning.
- **A clear before sharing.** As in Super Mario Maker and Trackmania, a shared level shows a "cleared by the author" mark. The author earns it by reaching the exit with the ball, and the mark is dropped after any edit.
- **Console builds.** A level that runs on the PC may fail the console checks. A "build for console" step runs Glovebox's checks and the hardware check.

### Testing

The owner cannot run playtests. Every stage therefore needs an automated test:
- **Round trip.** Edits are written to a `.lev`, reloaded, and compared with Glovebox's assembler.
- **levcheck** passes on every document the Forge writes.
- **Fuzz runs** of random edits against the parser guards.
- **Equal hashes.** An edit at frame 0 must give the same hash as a level built from the edited document.
- **Co-op runs.** A host and 3 players on a lossy network edit at set frames. The hashes must match on Linux and under Wine.
- **Faithfulness.** With the Forge off, `weemitt/tools/regress.py check` must say "same as the baseline".
- **Click tests.** Glovebox click tests in `crates/app/tests/ui.rs` cover every new button.

---

## Where it lives

| Option | Strengths | Weaknesses |
| --- | --- | --- |
| Inside Glovebox's window only | Exists today. It has every exact tool, checks, undo, Draw load and building | Testing means a full ROM build and an emulator. It is not "in the game" and has no gamepad |
| Inside standalone weemitt | The real game drawn; a hot reload is cheap (about 30 lines, mods.md) | It has no parser guards and no savestates in the normal build. It must stay exact with the Forge off |
| Inside g64coopdx's copy of weemitt | It has parser guards, packs read from a buffer, savestates, a free camera and the path to co-op | It is C/C++ with ImGui, so no code is shared with Glovebox (Rust). Packs refuse rotation and scale on some objects |
| On the N64 console | Mario Builder 64 shows that it is possible | 256 matrices, 36 to 435 KB of free heap and a 20,000-byte display-list limit make it very tight. Nothing in the repositories plans one |

**Recommendation: both, in stages.**
- **Glovebox's window stays the main editor.** Its document is the truth for exact work, checks and console builds.
- **A hot-reload link to weemitt comes first** (stages 0 and 1). It gives a fast "play from here" loop at low cost.
- **The in-game, third-person Forge comes next.** It goes into g64coopdx's copy of weemitt, starting with SOLO and `--try-pack`. That copy already has the parser guards, packs and savestates. The same copy then grows into co-op forging.
- **No console Forge.** Console builds stay a Glovebox export, checked by the hardware check.

---

## A staged plan

All effort figures are INFERRED. Rebuild time is UNMEASURED.

| Stage | What | Where | Effort | Risks | Test |
| --- | --- | --- | --- | --- | --- |
| 0 | weemitt `--lev FILE`: the level from a buffer, reloaded when the file changes | weemitt `src/port/loaders.c`, `platform.c` | 1 to 2 days | A broken file can crash standalone weemitt, which has no guards | A `.lev` equal to the ROM's own gives the same trace; `regress.py check` is unchanged |
| 1 | Glovebox "Test in weemitt" (writes the `.lev`, starts or reloads weemitt) and "Import .lev / Open pack" | Glovebox app; `level::disassemble` | 2 to 4 days | Title, song and clock live outside the `.lev` | A click test; a `.lev` to XML round-trip test |
| 2 | Edit mode in the game: logic paused, orbit and fly camera, picking from the names labels, move, add and delete in the document, then rebuild; gamepad map; drop line | g64coopdx's weemitt copy (`menu.cpp`, `gfx_debug.c`, `devview.c`) | 2 to 4 weeks | Rebuild time is UNMEASURED; palette fixed by banks; no rotation or scale on some objects | Edits written, reloaded and compared with Glovebox's assembler; levcheck; fuzzed random edits |
| 3 | Live platform moves, instant switching (a savestate on entering edit mode), live budget meters | g64coopdx SOLO and `--try-pack` | 1 to 2 weeks | Memory filling while a level runs is unguarded; heap and block checks are needed before every add | An edit at frame 0 gives the same hash as a level built from the edited document |
| 4 | Forging with friends: edit message, host checks, events for live edits, document versions and new instances for rebuilds, players in edit mode absent from the game, editor colors | g64coopdx `session.h`, `instances.c`, `g64players.c` | 4 to 8 weeks | Silent desyncs from state outside hashed memory; malicious edits; slow joins after long sessions | A host and 3 players on a lossy network; equal hashes on Linux and Wine; a fuzz target for the edit parser |
| 5 | Live landscape moves, more bank slots, rotation and scale on every object (game change 6) | g64coopdx's weemitt copy | Weeks | Inner-edge collision cost grows with the square of the face count; many pointers to clear | `make swaps`, `make scenery`, `make regress` |

---

## Open questions for the owner

You said you cannot set up playtesting. That is fine: every stage above has automated tests. Here is where you can help.

**Decisions only you can make**
1. Where should the Forge live: standalone weemitt, g64coopdx only, or both?
2. In edit mode, does the game pause, as in a level editor? Or does it keep running, as in Halo, where enemies move while you build?
3. With friends, does each player switch to edit mode on their own, with their glove vanishing as in Halo? Or does the whole session switch together?
4. Who may edit: the host only, or everyone? May the host undo another player's edit?
5. Must Forge levels pass the console's limits (Glovebox's checks), or only the PC's?
6. Is it acceptable that a Forge palette is fixed to the level's banks plus up to 4 chosen retail banks?
7. Which controller should the in-game Forge design for: an N64-style pad, a modern two-stick pad, or both? And with keyboard and mouse?
8. Should a canvas level (flat ground, grid, death plane) use one of the extra level slots? Those need the Expansion Pak mod.

**What you could tell us from memory of Reach**
9. Could rotation snap be set for each object, or only globally?
10. Did safe and kill zones have named shapes (None, Cylinder, Box) and a radius?
11. Was there a "Reset Position" (reset rotation) option?
12. Which Reach jump or parkour maps, or art pieces, do you remember? What made them good?
13. Which parts of Reach's Forge felt best in your hands? The orbit camera, coordinates, phasing, or something else? These tell us what to build first.

---

## Sources

**Halo 3**
- https://www.halopedia.org/Forge
- https://www.halopedia.org/H3:Forge
- https://www.halopedia.org/H3:Control_schemes
- https://www.halopedia.org/Forge/Tricks
- https://www.halopedia.org/Ghost_Forging
- https://www.halopedia.org/Overload_glitch_(Halo_3)
- https://www.halopedia.org/Forge_objects_in_Halo_3/Goals
- https://www.halopedia.org/Foundry
- https://www.halopedia.org/Mythic_Map_Pack
- https://www.halopedia.org/H3:Sandbox
- https://www.halopedia.org/File_Share
- https://www.cheathappens.com/features/halo3/halo3_basics.asp
- https://www.cheathappens.com/features/halo3/halo3_forge_theater.asp
- https://shacknews.com/article/49126/forging-your-own-games-in
- https://www.thesixthaxis.com/2020/07/14/halo-3-pc-mcc-forge-1698-patch-notes/

**Reach**
- https://halo.bungie.org/bwu/index.html?item=287
- https://halo.bungie.org/misc/ferrex_forgeworld_answers_20100722.html
- https://halo.bungie.org/misc/ferrex_forgeworld_answers_round2_20100723.html
- https://www.halopedia.org/Halo:_Reach_ViDoc:_Forge_World
- https://www.halopedia.org/Forge/Halo:_Reach
- https://www.halopedia.org/Reach:Forge
- https://halopedia.org/Reach:Control_schemes
- https://www.halopedia.org/Forge_World
- https://www.halopedia.org/Forge_Labels
- https://www.halopedia.org/Forge_objects_in_Halo:_Reach
- https://www.halopedia.org/Forge_objects_in_Halo:_Reach/Structure
- https://www.halopedia.org/Forge_objects_in_Halo:_Reach/Spawning
- https://www.halopedia.org/Forge_objects_in_Halo:_Reach/Gadgets
- https://www.halopedia.org/Halo:_Reach_Title_Updates
- https://www.halopedia.org/Anniversary_Map_Pack
- https://images10.newegg.com/UploadFilesForNewegg/itemintelligence/Microsoft/HaloReach_Manual_EN1400121664494.pdf
- https://archive.forgehub.com/goto/post?id=1281428
- https://thefieldtest.blogspot.com/2010/

**Community and reception**
- https://kotaku.com/halo-reach-review-a-beautiful-beginning-for-a-wonderf-5635510
- https://www.engadget.com/2010-09-12-halo-reach-review.html
- https://nikon.bungie.org/bwu/index.html?item=299
- https://shacknews.com/article/67018/halo-reach-playlist-update-brings
- https://www.halo.bungie.org/bwu/index.html?item=325
- https://www.halo.bungie.org/bwu/index.html?item=313
- https://archive.forgehub.com/goto/post?id=1332789
- https://www.topgear.com/car-news/gaming/drifting-a-halo-atv-around-monaco-f1-track-welcome-halo-reach
- https://www.halopedia.org/Infection
- https://halopedia.org/Grifball
- https://www.halopedia.org/Machinima
- https://archive.forgehub.com/goto/post?id=919000
- https://archive.forgehub.com/goto/post?id=1282055

**Later Forges**
- https://halopedia.org/Forge/Halo_4
- https://halopedia.org/Forge_Island
- https://www.halopedia.org/Forge/Halo_2:_Anniversary
- https://mp1st.com/2015/10/06/343-list-off-huge-improvements-coming-to-halo-5-guardians-new-forge-mode/
- https://www.halopedia.org/Forge/Halo_5:_Guardians
- https://news.xbox.com/en-us/2016/09/08/a-whole-new-world-halo-5-guardians-begins-now/
- https://www.halopedia.org/Forge/Halo_Infinite
- https://the-scripters-guild-1.gitbook.io/tsg-forge-wiki/forge/forge-basics-and-ui/forge-interface
- https://www.halowaypoint.com/news/halo-infinite-forge-beta-faq
- https://www.halowaypoint.com/news/forge-overview-winter-update-2024

**Other editors**
- https://dev.epicgames.com/documentation/en-us/fortnite/hotkey-and-keybinding-shortcuts-in-fortnite-creative
- https://dev.epicgames.com/documentation/en-us/fortnite/permissions-settings-in-fortnite-creative
- https://doc.maniaplanet.com/map-editor/how-to-use-the-map-editor
- https://en-americas-support.nintendo.com/app/answers/detail/a_id/21369/~/how-to-share-a-level-%28super-mario-maker-for-nintendo-3ds%29
- https://www.mariowiki.com/Course_Maker
- https://docs.indreams.me/en/create/resources/edit-mode-guide/play-test
- https://docs.indreams.me/en/create/resources/edit-mode-guide/coat/guides
- https://en.wikipedia.org/wiki/LittleBigPlanet_(2008_video_game)
- https://create.roblox.com/docs/projects/collaboration
- https://minecraft.wiki/w/Template:Ctrl
- https://www.timeextension.com/news/2024/05/mario-builder-64-is-super-mario-maker-for-mario-64
- https://retrorgb.com/mario-maker-style-romhack-released-for-nintendo-64-mario-builder-64.html
- https://github.com/libsm64/libsm64-blender

**Glover projects (local repositories)**
- Glovebox's `docs/technical.md`, Glovebox's `docs/guide/`, Glovebox's `crates/editor/src/editor/select.rs`, `checks.rs`, `edit.rs`, Glovebox's `crates/core/src/level.rs`
- `weemitt/docs/library.md`, `host-world.md`, `menu.md`, `studio.md`, `port64.md`
- `docs/discovery/level-pack.md`, `level-file-safety.md`, `mods.md`, `netcode.md`, `state-inventory.md`, `docs/scripts.md`, `docs/playing-online.md`, `src/client/freecam.h`, `src/rollback/rollback.h`