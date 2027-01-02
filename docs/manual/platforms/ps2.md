# DevilutionX (Diablo 1) for PlayStation 2

## Installation

1. Download and unzip `devilutionx-ps2.zip`.
2. Copy `devilutionx.elf` and the `assets` and `mods` folders to a directory on your USB drive (e.g. `mass:/APPS/devilutionx/`), internal HDD, MX4SIO, or SMB share.
3. Copy `DIABDAT.MPQ` from your CD (or GoG install folder) to the same folder as `devilutionx.elf`.
   For Hellfire, also copy `hellfire.mpq`, `hfmonk.mpq`, `hfmusic.mpq`, and `hfvoice.mpq`.

The settings file (`diablo.ini`) and save games are stored in the same folder.

## Usage

Launch `devilutionx.elf` using wLaunchELF/uLaunchELF, Open PS2 Loader (OPL Apps), or PCSX2.

## Resolution

The Resolution setting offers two logical resolutions, both scaled by the GS to fit the PS2's 640×448 output:

- 640×480 (4:3)
- 832×480 (Widescreen): shows more of the game world for widescreen displays

## Known issues

- Multiplayer is not supported.
- The PlayStation 2 has 32 MiB of main RAM; keep extra mods minimal.

# Building from Source

Install the [PS2DEV](https://ps2dev.github.io/) toolchain (or use the `ps2dev/ps2dev:latest` Docker image), then run:

```bash
cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=${PS2DEV}/share/ps2dev.cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_POLICY_VERSION_MINIMUM=3.5
cmake --build build -j $(getconf _NPROCESSORS_ONLN)
```

`devilutionx.elf` and the `assets` and `mods` folders will be generated in the build folder.
