# Diablo versions

What is known about each released version of Diablo, Spawn (the shareware version) and Hellfire: the
executables, how they were built, and how they differ. Everything here comes from the binaries themselves
(PE and Rich headers, code, data), the PlayStation symbols, the 1996-12-21 debug build and Blizzard's
patch notes. How the source reproduces each version is in [MATCHING.md](MATCHING.md).

## Executables

| Version | md5 of the exe | Linked (PE header) | Linker |
|---|---|---|---|
| Debug 1996-12-21 | `eb73513be5a3ae62e7bfef63b51fa7fe` | 1996-12-21 | 4.20 |
| 1.00 | `6f0c02aaf2b29b1c17947ae15f4b82ee` | 1996-12-27 | 4.20 |
| Spawn 1.00 | `decfee78d88ad4b00193a646d15e81db` | 1996-12-27 | 4.20 |
| 1.02 | `040c81eb1666d66bd900351cb01de10e` | 1997-02-25 | 4.20 |
| 1.03 | `378ff4fe861032702520bce313c1650c` | 1997-04-02 | 4.20 |
| 1.04 | `907201801202d7a21d47e8bdab31ac26` | 1997-06-02 | 4.20 |
| Hellfire 1.00 | `1448558ef7570387a477c7c7c3691c29` | 1997-11-14 | 5.00 |
| Hellfire 1.01 | `2c013cbaaf6c7f65171aa5124bec4c50` | 1998-01-19 | 5.10 |
| 1.05 | `a353e8ebced6054b4d25d6dd821bd00f` | 1998-06-06 | 5.10 |
| 1.07 | `6d86757a5ef2ab91d32c7e01478d4c8f` | 1998-09-17 | 5.10 |
| 1.08 | `8c5859e70e16849512c84af3d76e26ee` | 2000-05-24 | 5.10 |
| Spawn 1.08 | `fb0ed4bf843cc73dcc841d4e8ed3c6aa` | 2000-05-24 | 5.10 |
| 1.09 | `0d1a2b10f8b7fc1a388109bd8abf05d1` | 2001-05-12 | 5.10 |
| Spawn 1.09 | `922e23864c4659856bb146a8fb6ae50d` | 2001-05-12 | 5.10 |
| 1.09b | `da62d5cd8bd71a0b66e6d4ef7a111233` | 2001-05-18 | 5.10 |
| Spawn 1.09b | `93f09fb1f796d8370fde4d9665e70b74` | 2001-05-18 | 5.10 |

### The 1996-12-21 debug build

`DIABDAT.MPQ` holds `D1221A.MPQ`, which holds `diablo.exe` and `storm.dll` in Blizzard's patch container
format. `diablo.exe` is stored whole: strip the 0x24-byte header to get the exe. `storm.dll` is a diff
against an unknown Storm.

- It is a `WinRel` build with asserts, built with the same compiler and flags as 1.00 (VC4.2 `/O1`), not
  an unoptimised build. Its value is the asserts (file, line, expression), the `_DEBUG` code and the FPO
  table.
- The FPO table covers 1733 functions (not all of them); a function start inside an FPO record is wrong.
- The link order differs from retail 1.00.

### Mac

PowerPC PEF applications, no symbols.

| Version | md5 (data fork) | PEF time | Compiler |
|---|---|---|---|
| 1.04 | `44addba2f56c6b28d7e83fa071588ffb` | 1998-04-02 02:58:30 | CodeWarrior Pro 2 |
| Spawn 1.04 | `8736d6f295088c26916674065e65968e` | 1998-04-02 03:04:43 | CodeWarrior Pro 2 |
| 1.08 | `34c16081a773ef2aac97fe15cc91dbbc` | 2000-06-13 16:03:20 | CodeWarrior Pro 4 |
| Spawn 1.08 | `1bdb674cfc4d860ba88021dd34f7521f` | 2000-06-13 16:03:11 | CodeWarrior Pro 4 |
| 1.09 | `05a051716a0d01010223e5a36c7ba068` | 2001-05-12 15:29:33 | CodeWarrior Pro 6 |

See [Mac builds](#mac-builds) below.

## Toolchains

From the PE and Rich headers, and confirmed by rebuilding.

| Version | Compiler | Linker and libraries |
|---|---|---|
| 1.00-1.04, Spawn 1.00, debug build | Visual C++ 4.2 (CL 10.20), `/O1` | LINK 4.20, VC4.2 LIBCMT; no Rich header |
| Hellfire 1.00 | Visual C++ 5.0 RTM (11.00.7022) | LINK 5.00 (writes no Rich header), separate `.idata` section |
| Hellfire 1.01 | Visual C++ 5.0 SP3 (11.00.7303) | LINK 5.10.7303 |
| 1.05 | Visual C++ 5.0 SP3, **`/O2 /Ob2`** | LINK 5.10.7303 |
| 1.07 | Visual C++ 5.0 SP3, without `/GX` and without a precompiled header | LINK 5.10.7303, VC5 LIBCMT and import libraries |
| 1.08, Spawn 1.08 | VC5 SP3 front end (C1XX 11.00.7303) with the VC6 SP3 back end (C2 12.00.8447) | LINK 5.10.7303, VC5 LIBCMT and import libraries |
| 1.09, 1.09b, Spawn 1.09/1.09b | VC5 SP3 front end with the VC6 Processor Pack back end (C2 13.00.9044) | LINK 5.10.7303, VC5 LIBCMT, import libraries from the Platform SDK November 2000 (LIB 5.12.9049) |

- Only the VC6 back end writes a Rich ID: 72 objects in 1.08 (b8447) and 1.09b (b9044). The IDs are VC6's C
  IDs, not its C++ ones, which means a VC5 front end drove the VC6 back end (`cl /Bx`). VC5 writes none, so
  a missing Rich ID doesn't date a build.
- The 72 are the 75 `Source/*.cpp` minus the renderer (`_asm.cpp`, `_render.cpp`, `render.cpp`), which is an
  assembled object (TASM) in every version with a Rich header.
- **1.05** is the first Diablo patch built with VC5, and the only version built with `/O2 /Ob2` (all others
  are `/O1`), hence its 135 KB larger `.text`.
- **Hellfire 1.01**'s back end appears to be SP3's; Hellfire 1.00 matches RTM.
- **1.07** is plain VC5 SP3: rebuilt byte for byte. Each file was compiled on its own, so the number of names declared
  before the game's headers differs per file (`PAD107_*` in `MakefileVC`). Its Storm and DiabloUI import libraries
  have no Rich ID, as Hellfire 1.01's.
- **The VC6 SP3 back end** (`C2.DLL` 12.00.8447) is on the Visual Studio 6.0 SP3 disc as
  `os/system/msvcep.dll`; the SP3 installer renames it to `VC98\BIN\C2.DLL`.
- **1.00 and 1.04** are plain VC4.2 with its own LIBCMT and import libraries: rebuilt byte for byte. 1.00 imports Storm by name,
  not by ordinal. The 4.2b patch doesn't change the compiler, the linker or LIBCMT. Which import libraries 1.02 and 1.03
  linked hasn't been checked.
- What the byte-identical builds need beyond the compilers: [MATCHING.md](MATCHING.md#byte-identical-builds).
- **1.09 vs 1.09b**: same compilers (identical PE and Rich headers up to the link time) and the same code. 1.09
  was compiled against the DirectX 8.0 SDK's `dsound.h` (`DSBUFFERDESC` is 0x24 bytes) and a DirectX 7 `ddraw.h`,
  1.09b against VC5's headers (0x14). The two
  exes differ in 26 bytes: link time, version resource and the two `DSBUFFERDESC` stack frames in `sound.cpp`.
  Spawn 1.09 vs Spawn 1.09b shows the same 26-byte pattern.

### Hellfire relationships

- **Hellfire** forked from 1.04's code, but it was compiled with VC5, so part of every
  difference between 1.04 and Hellfire is the compiler.

## How the compilers lay things out

These decide what a matching source has to look like; [MATCHING.md](MATCHING.md) has the practical side.

- **Function order (VC5 front end)**: non-static functions are emitted in source order; a static function
  right after the first function that references it (recursively, in reference order), and not at all if
  nothing does. So the PC layout follows from the source order plus which functions are static.
- **Identical code folding**: retail links fold identical functions into one copy. Which copy survives
  depends on every function the linker sees, including the ones it then drops.
- **Data layout (VC5 front end)**: `.bss` order follows a hash of the variable names, so a global's name
  decides where it lands. Initialised data is 8-aligned in this era's output; literal order follows first
  use.
- **`/O1` vs `/O2`**: `/O1` reorders independent stores, `/O2` keeps the source order, so 1.05 shows the
  original statement order.
- **The Mac compiler** keeps the source order and doesn't fold identical functions, so the Mac order plus
  the right `static`s reproduces the PC layout, including empty stubs the PC folds away.

## Mac builds

The Mac builds were made with Metrowerks CodeWarrior. Best fit per build, all at optimization level 3:

| Version | Compiler | Evidence |
|---|---|---|
| 1.04 | CodeWarrior Pro 2 MWCPPC (1997-10-22) | Pro 2 moves registers with `mr`; later versions use `addi` |
| 1.08 | CodeWarrior Pro 4 MWCPPC 2.2 (1998-09-09) | beats Pro 5 and 6 on `path.cpp` |
| 1.09 | CodeWarrior Pro 6 MWCPPC 2.4 build 0131 (2000-09-06) | many functions exact |

- The compilers emit a `nop` after each `bl`; the 1.08 and 1.09 linker removed them. Strip them before
  comparing.
- 1.09 keeps file `static` scalars in the TOC itself and other globals behind a TOC slot, so it shows which
  variables were `static`. It was built with `#pragma readonly_strings on`.
- The link order is alphabetical by file, with lighting.cpp last; within a file, source order.
- Struct layouts: where the PC keeps a pointer into a CEL file, the Mac keeps the pair (file, offset), so
  several structs differ in size. The level arrays are pointers to allocated rows. The source has these
  layouts under `MAC`.
- Mac-only code: DiabloUI, the platform layer, CEL byte swapping and some extra buffers. `dx`, `sound`,
  `movie`, `fault`, `capture` and town drawing were rewritten; there is no `msgcmd`.

