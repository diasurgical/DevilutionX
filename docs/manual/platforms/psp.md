# DevilutionX (Diablo 1) for PlayStation Portable

## Installation

1. Download and unzip [devilutionx-psp.zip](https://github.com/diasurgical/devilutionX/releases/latest/download/devilutionx-psp.zip).
2. Copy `EBOOT.PBP` and the `assets` and `mods` folders to `PSP/GAME/DevilutionX/` on the Memory Stick.
3. Copy `DIABDAT.MPQ` from your CD (or GoG install folder) to `PSP/GAME/DevilutionX/`.
   For Hellfire, also copy `hellfire.mpq`, `hfmonk.mpq`, `hfmusic.mpq`, and `hfvoice.mpq`.

The settings file (`diablo.ini`) and save games are stored in the same folder.

### ARK-5

On ARK-5, set **Extra RAM** (high memory) to **Force Max** in the ARK-5 settings before playing.
With extra RAM off, the game runs out of memory and crashes on the loading screen after you pick a character.
Force 16 may also be enough. Leave it off for retail games that use cheat plugins.

## Usage

Launch DevilutionX from the Game menu of the PSP.

Sleep mode is supported: flick the power switch to put the PSP to sleep, and flick it again to continue where you left off.
If you do this while the game is saving, the PSP goes to sleep once the save has finished.

## Resolution

The Resolution setting offers two logical resolutions, both scaled to fit the PSP's 480×272 screen:

- 640×480 (4:3)
- 848×480 (Widescreen): shows more of the game world instead of stretching the 4:3 image

## Known issues

- Only the PSP-3000 has been tested on real hardware.
- The shareware `spawn.mpq` from the [DevilutionX assets release](https://github.com/diasurgical/devilutionx-assets/releases/latest) uses MP3 audio, which currently powers off the PSP.
  Use the original WAV-audio `spawn.mpq` from Blizzard's [shareware installer](http://ftp.blizzard.com/pub/demos/diablosw.exe) instead.
- Multiplayer is not supported.

# Building from Source

Install the [PSPDEV](https://pspdev.github.io/) toolchain, then run:

```bash
cmake -S. -Bbuild -DCMAKE_TOOLCHAIN_FILE=${PSPDEV}/psp/share/pspdev.cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build -j $(getconf _NPROCESSORS_ONLN)
```

`EBOOT.PBP` and the `assets` and `mods` folders will be generated in the build folder.
