# Matching the original builds

The source reproduces every PC version of Diablo, Spawn and Hellfire from one tree. Diablo 1.00 and 1.04 to 1.09b,
Spawn 1.08 to 1.09b and Hellfire 1.01 [build byte-identical](#byte-identical-builds). The other versions
build with their own compilers and are measured function by function against the retail executables. This document is what you need to carry on that work. Facts about the
versions themselves (hashes, toolchains, what changed) are in [VERSIONS.md](VERSIONS.md).

## The bar

What gets accepted is in [CONTRIBUTING.md](CONTRIBUTING.md#what-gets-accepted). For matching work in particular:

- 1.09b must stay byte-identical. In the other versions, judge a change by the functions it touches:
  flips elsewhere are [compiler entropy](#compiler-entropy), and a correction is still welcome when it
  loses a match that only held in one version while the code was wrong in the rest.
- Evidence comes from the binaries, the PlayStation symbols ([scalpel](https://github.com/diasurgical/scalpel))
  and the 1996-12-21 debug build. A name chosen because it reproduces VC5's `.bss` hash order counts as
  evidence unless something contradicts it (a PSX or Hellfire name for the same variable). A version branch
  goes in only where that version's binary shows it; a constant that matches by coincidence isn't a reason.
- A form that matches but reads worse is fine when it's the original's; say why in the commit message (and
  in a comment when a rewrite only exists for the code generator, e.g. `s++` for a constant).

## Building the variants

`MakefileVC` builds every version; the toolchain is picked from the variables:

| Variables | Builds | Compiler |
|---|---|---|
| (none) | Diablo 1.09b | VC5 SP3 front end + VC6 PP back end |
| `VERSION=109 SDK_INC_DIR=...` | Diablo 1.09 (needs [two DirectX headers](#byte-identical-builds)) | same |
| `VERSION=108` | Diablo 1.08 | VC5 SP3 front end + VC6 SP3 back end (`C2_DLL`, default `$(VS6_DIR)/VC98/Bin/C2_8447.DLL`) |
| `VERSION=107` | Diablo 1.07 | VC5 SP3, no precompiled header |
| `VERSION=105` | Diablo 1.05 | VC5 SP3, `/O2 /Ob2` |
| `VERSION=100`, `102`, `103`, `104` | Diablo 1.00-1.04 | VC4.2 (`VC42_DIR`) |
| `SPAWN=1` plus `VERSION=100`, `108`, `109` or none | Spawn | as retail |
| `HELLFIRE=101` (or `HELLFIRE=1`) | Hellfire 1.01 | VC5 SP3 |
| `HELLFIRE=100 VC50_DIR=...` | Hellfire 1.00 | VC5 RTM, LINK 5.00 |
| `MAKE_BUILD=pdb` | any of the above with a PDB, for the comparers | |

Toolchain locations: `VS6_DIR`, `VC5_DIR` (VC5 SP3's `VC`), `VC50_DIR` (VC5 RTM), `VC42_DIR`. The notes at
the top of `MakefileVC` list the DLLs a copied ("portable") installation needs. `MAP=1` also writes a link map.

In the source, `VERSION` is 100..109 (defs.h defaults to 109; 1.09 and 1.09b are the same code) and
`HELLFIRE` is undefined or the Hellfire release, 100 or 101; `GAME_VERSION` follows from them. Hellfire
forked from 1.04, so a Hellfire build has `VERSION` 104: it takes 1.04's side of every `VERSION` condition,
and `HELLFIRE` appears only where Hellfire differs from 1.04 (`#if !defined(HELLFIRE) && VERSION < 105`,
`#if HELLFIRE >= 101`; an undefined `HELLFIRE` is 0 there). The MinGW, `.dsp` and `.vcxproj` builds never set
`VERSION`, so they build 1.09b (`Hellfire.dsp` Hellfire 1.01).

Things the old compilers need, invisible to the others: storm.h includes `<limits>` only from VC5 on,
appfat.cpp maps `_FACDD` to VC4.2's `_FAC`, list.h has `typedef int bool` for VC4.2. LINK 4.20 and LINK 5.00
read neither VC6's import libraries nor its objects, so those builds make their own Storm stub (and PKWARE
library for VC4.2) in `vc42lib/` and `vc50lib/`. Hellfire links a `hellfrui.dll` stub
(`DiabloUI/hellfrui.cpp`/`.def`, the 22 exports Hellfire imports, with Hellfire's arguments).

## Byte-identical builds

A release build (no `MAKE_BUILD`) of 1.09b, 1.09, 1.08, 1.07, 1.05, 1.04, 1.00, Spawn 1.09b/1.09/1.08 or Hellfire 1.01 has retail's md5
([VERSIONS.md](VERSIONS.md#executables)) when it gets the original inputs:

```
make -f MakefileVC MSVCRT_DIR=... SDK_LIB_DIR=... PKWARE_LIB=.../IMPLODE.LIB PE_TIMESTAMP=1
```

| Option | Input | Without it |
|---|---|---|
| `MSVCRT_DIR` | directory with Visual C++ 5.0's `MSVCRT.DLL` (5.00.7022, `VC/REDIST` on its discs), for the linker to run against | under Wine, import tables and folded functions differ |
| `MSVCRT40_DIR` | 1.00-1.04 only: directory with Visual C++ 4.2's standalone `MSVCRT40.DLL` (default `$(VC42_DIR)/REDIST/ANSI`), for LINK 4.20 to run against | import tables differ |
| `SDK_LIB_DIR` | directory with the Win32 import libraries of the Platform SDK, November 2000 (1.00-1.08 and Hellfire use their compiler's own and ignore this) | import tables differ |
| `PKWARE_LIB` | PKWARE's Data Compression Library, `IMPLODE.LIB` | links the C version in `3rdParty/PKWare` |
| `PE_TIMESTAMP=1` | writes retail's link time into the header | the current time |
| `SDK_INC_DIR` | 1.09 and Spawn 1.09 only, required: directory with the DirectX 8.0 SDK's `dsound.h` and the DirectX 7 `ddraw.h` of the same Platform SDK | |
| `PYTHON` | python3 (the default), for `tools/render_asm.py`, which makes the renderer's assembler source | compiles `render.cpp`: runs the same, other bytes |

Riivaaja's bundle has the files for the VC5 and VC6 builds. Start from a clean tree (no `*.obj`, `Diablo.pch`,
`vc40.*`, `vc50.*` or `vc60.*` left over).

What breaks it: the linker folds identical functions into one copy, and which copy it keeps depends on every function
it sees, including unused ones it then drops. It sorts all candidates by size with the C runtime's `qsort`, which is
not stable (hence `MSVCRT_DIR`), and keeps the first of each identical set. The unused functions at the end of
`appfat.cpp` stand in for unknown unused code of the original; their count and sizes, different for Diablo, Spawn,
1.05, 1.07, both 1.08 builds and Hellfire, pick the copies retail kept. Adding or removing any function, or changing one's size, can change the
result: if the md5 stops matching after a change that shouldn't affect the code, suspect the folding first.

## Toolchains: riivaaja

[diasurgical/riivaaja](https://github.com/diasurgical/riivaaja) is the build environment; its README explains
how to build with it, with or without Docker, and how to make a new bundle.

- **The image** (`ghcr.io/diasurgical/riivaaja`): Wine 8.21, make and python3, nothing else.
  The Wine version is part of the toolchain: the compilers and linkers call into Wine's own DLLs, so
  another Wine can give another executable from the same source. Under Wine 4.0.3 VC5 rounds two `double`
  constants of Hellfire 1.01 (`0.8` and `0.95`) one unit in the last place off, and Alpine 3.22's Wine 10.7
  gives a release exe that differs all over; Wine 7.8 and 8.21 give the retail one. Before changing the
  image's Wine, check that every byte-exact release build still is.
- **The bundle**: the toolchains (VC4.2, VC5 RTM, VC5 SP3, the VC6 parts), cvdump, and the golden set: every
  retail exe as `golden/retail/{diablo,spawn,hellfire}-<version>.exe`, plus the byte-exact 1.09b libraries.
  `bundle.sha256` in riivaaja lists every file with its hash, so any bundle with those files is the same
  bundle.

## CI

`.github/workflows/vc6.yml`:

- `build`: every version, artifacts uploaded.
- `accuracy`: the PDB build of each version against the retail exe, both disassembled by
  [devilution-comparer](https://github.com/diasurgical/devilution-comparer) `generate-full --no-mem-disp`
  with that version's `comparer-config/*.toml`. LINK 4.20/5.x put code at file offset 0x400, so the job pads
  our exe to look like a VC6 link. `.github/scripts/status.py` counts the functions that match with
  addresses and jump/call targets masked; the score is in the job's summary. Once every function matches,
  the job also builds the release exe with the byte-exact libraries and compares it with the retail exe,
  and fails if it isn't identical.
- `notify`: a Discord message per master push with every score and the milestones reached.

`.github/workflows/release.yml` runs the same jobs when a version tag (`1.2.3`) is pushed, and attaches the
executables of all versions to a draft release. It stops if a byte-identical version no longer matches retail. The
attached files are the `build` job's, made without the original libraries and link time, so their md5s are not
retail's. A manual run on a branch does everything but attach.

## Comparing locally

- **devilution-comparer** for one function: `devilution-comparer RETAIL.exe Diablo.exe FUNC` (with the right
  config copied to `comparer-config.toml` next to it), or `generate-full` for all of them as CI does. Leave
  `--no-mem-disp` off when stack or struct offsets matter. Remember the header padding for non-VC6 links.
- **[reccmp](https://github.com/isledecomp/reccmp)** is stricter and worth setting up: it names globals,
  strings, imports and call targets through our PDB and compares jump tables, so it catches a wrong call
  target or case order that the masked listings can't. It needs the functions as a CSV (name and address,
  from the toml) and a map of the retail data, which can be built by pairing the instructions of matched
  functions. Expect noise from references past the end of an array and from folded functions.
- **A whole-build check** is the only reliable one: single-file compiles are a quick guide, but they don't
  reproduce everything the full build does.

## The comparer configs

`comparer-config/*.toml` give each function's address and size in a retail exe: `diablo.toml`,
`spawn.toml`, `hellfire.toml` (1.09b, Spawn 1.09b, Hellfire 1.01) are the old hand-made ones; the others
were generated. How:

1. Map functions from a configured exe: pair by identical bytes (addresses masked), then extend through
   the call graph (a mapped caller's n-th call goes to the callee's counterpart).
2. Better for the old versions, which don't map well from VC6 code: build that version with its own
   compiler, find each of our compiled functions in the retail exe by its bytes (relocations as wildcards,
   unique hits only), then run the call-graph pass with our own build (names from our PDB) as the
   reference, seeded by what was found, and locate again.
3. Read every new entry: each must end in a `ret` or tail `jmp`, and its calls and strings must agree with
   the neighbouring versions. Byte search can land on a look-alike sibling (our codegen can match the
   wrong one); strings, callees and neighbours decide.

Known traps:
- **Fused entries**: a size that runs to the next call target swallows a function only reached through a
  pointer or a tail jump (`msg_free_packets`/`msg_wait_for_turns`, `dthread_start`/`dthread_handler`,
  `WindowProc`, ...). Fixed in 1.00-1.05, 1.07, 1.08, Spawn 1.00, Spawn 1.08 and Hellfire 1.00.
- **Byte tables** in `.data` that look like code addresses can cut a function short. A config size that
  stops before a jump table hides the table from listing-based comparisons.
- **Folded functions**: retail keeps one copy of identical functions under every caller; the toml names
  the address once. `TorchLocOK`/`WallTrapLocOk` were swapped in several configs, and `S_ScrollSBuy`/
  `S_ScrollWBuy` in 1.04; trust a config entry only as far as its neighbours agree.
- A function the version doesn't have must not be in its config, and one it has must be: old versions keep
  functions later ones dropped (`alloc_plr`, `protect_plr`, `TriggerBreak`, ...), which a remap from 1.09b
  can't name.

## Compiler entropy

The biggest time sink. All of these compilers change register allocation, operand order and frame
layout in functions you didn't touch:

- **VC5** (1.05, 1.07, Hellfire) reacts to header declarations: adding, removing or moving a prototype or
  `extern` in a header flips register allocation in unrelated functions, even across the whole exe.
  Measured for the 1.09b/1.09 front end: what counts is the number of names declared before the globals a
  function uses (functions, parameters, variables, typedefs and enumerators each count one; macros don't),
  and the effect repeats every 64 names. Declarations after those globals change nothing. For example,
  `SpawnPremium`, `SpawnWitch` and `SpawnHealer` in `items.cpp` depend on how many names come before
  `premiumitem`, `witchitem` and `healitem` (`stores.h`). To probe a function, insert N dummy `extern`s
  at different points and compile the one file.
- **VC4.2** (1.00-1.04) is worse. It orders the operands of commutative operations and comparisons, and from that
  often the registers, by the number of names declared before each symbol, modulo 32: header globals, the file's own
  globals, parameters and locals all count. Swapping a comparison's operands in the source does nothing; reordering a
  function's leading declarations does. It also depends on running numbers the compiler does not reset: what the same process
  compiled before, and source position (pasting a header in instead of including it changes code). So a function that
  differs only in registers may be right already: try it with different numbers of unused names before it, in the
  headers and between the file's globals, before changing it. `PAD_NAMES` (defs.h) declares such names. They
  stand in for declarations that can't be recovered and add no code or data; they are filler, not evidence of what
  the headers held, and any change to the declarations before them can make them stale.
- Files affect each other through the PCH and the PDB (`vc40.pdb`, `vc50.pdb`), so a partial rebuild can differ from a
  clean one, and one file can change the code of those compiled after it. Compare clean builds.

So: judge a change by the functions it touches, expect churn elsewhere, and don't chase flips in untouched
functions. Where a header change would be the faithful form but costs more than it gains, leave the header
as it is. File-local globals that need a declaration-order fix get an extern block right after the includes
of their .cpp (header order would be the original's, but VC5 sees any change there).

For the register-only leftovers in VC4.2 builds, brute force works: try every order of a function's
leading locals with single-file compiles, then check the winners with a full build.

To tell entropy from a wrong spelling in VC4.2, compile the function in many states (different numbers of unused
names before it) and look at the whole range, not at one result:
- Exact in some state: the source is most likely right, and only the state is left.
- The same number of bytes off in every state: the spelling is wrong.
- Exact in 1.00 proves little for a function that uses `plr`: it is an array there, but a pointer in 1.02-1.04.

What a wrong VC4.2 spelling usually turns out to be:
- A local too many or too few: a value held in a local or computed in place, a counter reused as a coordinate, an
  unused local. Stack slots show which variables share a role, so compare those before the registers.
- A local declared at the top of the function instead of in its block, or the other way round: a block's locals are
  numbered where they stand in the text, not after the function's own.
- A parameter or local that is signed instead of unsigned, even where nothing compares it.
- Code that was optimised away. A deleted loop or a dead `if` still leaves temporaries behind that change the
  registers after it. A release `assert` in these versions is a bare `(exp)`; `((void)0)` gives other code.

Other things that are not source differences:
- Frame slot order: VC5 orders the frame by something usage-based, not declaration order, name or scope
  (Hellfire's `NetInit`, `diablo_reload_process`).
- The scores mask addresses, so a function can count as a match and still use the wrong global or string (1.00's
  `S_StartConfirm` had its cases in another order), the wrong struct field or other stack slots. Compare the
  release build too.
- The PDB build doesn't fold identical functions (LINK's `/DEBUG` turns ICF off), so callers of folded
  functions differ in call targets. Adding `/OPT:REF /OPT:ICF` to the PDB link may fix this; untested.
- The Wine version: a difference in constants or import tables that the source doesn't explain may come
  from Wine's runtime rather than the compiler (see [riivaaja](#toolchains-riivaaja)). Compare with the
  image's Wine before looking for a source cause.
- The PDB link places data differently from the release link; 1.09b's release build is byte-identical
  while its PDB build shows array-end references landing on other globals.
