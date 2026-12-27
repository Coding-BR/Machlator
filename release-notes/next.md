# Machlator next: HITMAN World of Assassination and Gear.Club Stradale are supported

Draft: what changed after 0.6.19. For the release this file gets the version's number as its name and in the line above.

### Supported now
- **HITMAN World of Assassination** and **Gear.Club Stradale**.

### Games
- **HITMAN World of Assassination**: its textures were garbage, because they are kept in ASTC blocks that are not square. All of Metal's ASTC sizes are read now, in any game, and such textures take about five times less memory than before.
- **Gear.Club Stradale** starts. It names its main object in its interface file only, and we did not look there; this is repaired for every Mac program that does so. In a race the game holds its own limit of 30 FPS, with the graphics chip of a nubia with an Adreno 840 at half its clock.
- **Movies without pictures** ([#123](https://github.com/K1rAQu/Machlator/issues/123)): a fix, not confirmed by a player yet.
- **Death Stranding** stood still for more than a second about every nine seconds in the first minutes of a game: a check of our own, left over from an old search, read a picture back every 300 frames in every version since 0.4.42. It is gone.
- **Death Stranding** is faster: the graphics chip gets the game's culling earlier. In a run on an Adreno 825 the game gave 36 to 38 FPS with it, against about 30 to 32 in earlier runs at a similar place. On by itself; `MACHLATOR_QUEUE_AHEAD` in Debug > Runtime switches turns it off. It does nothing with frame generation or low latency on.
- **Death Stranding**: the graphics chip gets that work in smaller portions, about 2 ms at a time, and more of it in one go to the driver. On a model on the PC a frame came out 5 ms shorter than with the portions of the first version; not measured on a phone yet.
- **Death Stranding**: a setting for anisotropic filtering in the game's profile (off, 2x, as the game asks), which the game itself does not have. It works before the start and from the panel in the game. What it gains has not been measured.
- **Death Stranding**: a glass wall turned white for single frames. The game's shaders keep some whole numbers in tiny floats, and a thread of the game that rounds tiny floats to zero made us write 0 for 1: the wall was lit by the sun as if by a lamp. Shaders of every game are translated and compiled with the ordinary rules for numbers now, whatever thread asks for them. Not confirmed on a phone yet. After the update each game prepares its shaders once more.
- **Cronos: The New Dawn**: `MACHLATOR_DRAW_MERGE` in Debug > Runtime switches merges the fog's draws again; since 0.6.19 it had merged none ([#208](https://github.com/K1rAQu/Machlator/pull/208), by Terobyte, who saw 70 to 510 draws less in a frame).
- **Assassin's Creed Shadows** (experimental): a setting for how far the detailed ground reaches.
- Games packed with nxnative have tiles of their own in the library, with nxnative's settings on the game's page. The fog of Elden Ring without coloured spots, and more frames per second there.
- **Programs built with .NET's NativeAOT** (Hytale's client among them) find the system functions they ask for, can hand functions of their own to other libraries, and get the access faults in their code that .NET turns into exceptions. Hytale's client ended after four seconds without that; whether it goes on now has not been tried. It cannot make the certificate it wants for its connection yet, and its single player needs a second program (a Java server), which we cannot run beside the first.

### Launcher and saves
- **Simplified Chinese** ([#198](https://github.com/K1rAQu/Machlator/pull/198), by EasonZys26).
- **Steam Cloud for games that keep their saves in Steam's Remote Storage** ([#196](https://github.com/K1rAQu/Machlator/pull/196), by timyang2005, who tried it with Slay the Spire 2): they are synced as other games' saves are. Only files the game itself has in its cloud go up, not logs or screenshots beside them. On a new phone it begins with the second start of the game. When the cloud had newer saves, the Steam client is started anew before the game. Our changes to it have been tried on the PC only.
- **A crash while a game ends**, with sound still playing: the sound is stopped first (also #196).

### Picture
- **Generated frames**: a post or a character's edge is torn less with LSFG and FSR 3.1. "Generated frames" chooses between fewer artifacts and less work for the graphics chip.

### Programs
- Mac programs written in Swift can start, when Apple's Swift libraries are inside the program or beside our launcher. SwiftUI is not there yet, and the launcher says so instead of closing.
- Programs that read an error's text by its key get it.

### Graphics chips and drivers
- **Qualcomm's driver**: when it refuses to join parts of pipelines again and again, they are built whole. This is meant for a crash of HITMAN and has not been confirmed.
- **Draw trail** (`MACHLATOR_DRAW_TRAIL`) works with Qualcomm's driver too: when the graphics chip hangs, the log names the draw it stopped in, also when the driver goes on after it.
- **Limit on loops** (`MACHLATOR_LOOP_GUARD`): a pixel shader's loop that would never end is ended after 1024 turns, and the log names the shader. On by itself for Assassin's Creed Shadows with Qualcomm's driver. Together with the draw trail a shader the graphics chip stopped in is left out at once, so that the game goes on, and the part of it that is to blame is searched for while the game runs.

- **A stopped graphics chip**: when it stands in the command buffer that only shows a frame, the log says what showed it (FSR 1, SGSR 1 or a copy) and, with RADV, whether the chip was in it or it waited for the screen.

- **Adreno 830 with a new Turnip**: large draws are no longer cut into pieces when the driver has Mesa's own fix for the hang they caused (builds of Mesa from 11 December 2026 on that we know, and every release from 27.0). In Cronos that gave 2.5 to 3.3 FPS more on an AYN Odin 3 ([#209](https://github.com/K1rAQu/Machlator/pull/209), by Terobyte). Other Turnip builds keep the pieces, and the Debug switch still decides when it is set.
- **Mali with the phone's own driver**: mistakes of that driver known from other projects are worked around, each only in the versions that have it: drawing state lost after a change of pipeline, several vertex buffers set at once, triangles' culling applied to lines and points, bit operations on vectors and limits against zero in shaders, a wait that comes back with a wrong error. `MACHLATOR_ARM_FIXES` in Debug > Runtime switches turns them off. Tested on the PC only; whether they cure a crash someone has reported is not known.
- **Mali and other chips without BC textures**: light maps, normal maps and pictures of the sky (BC4, BC5, BC6H) are kept in small formats too instead of being unpacked. In Resident Evil Village that is about 110 MiB less. `MACHLATOR_BC_SMALL` turns it off. Tested on the PC only.

### For those who send changes
- A pull request is checked by four quick tests on GitHub, and `CONTRIBUTING.md` says how to run them ([#201](https://github.com/K1rAQu/Machlator/pull/201), by a3080499571-cell).

### Known problems
- **Resident Evil Village** on an Xclipse 540 with RADV: with FSR 1 on, the graphics chip stood still for ten seconds while a frame was shown, in one run. The cause is not known yet.
- **Assassin's Creed Shadows** with Qualcomm's driver 891.17: the graphics chip hung a few frames after the world appeared, in the stars of the night sky or in a character's eyes. The cause is not known yet; the search above is there to find it.
