### Comments
- `BUGFIX` known bugs in original (vanilla) code
- `CODEFIX` redundant or clumsy code in the original without a behavioural effect
- `/* */` block comments are things to be fixed/checked
- `FIX_ME` bad data

Code issues (incorrect code that still works)
- Critical sections should be constructors using `CCritSect`
- Some functions/structures have incorrect signing (signed/unsigned BYTE)

Matching leftovers (see [MATCHING.md](MATCHING.md))
- 1.02 and 1.03: `CelDraw`/`CelDrawLight`
- 1.02: `multi_event_handler`, `NetInit`, `crypt_plr`
- Hellfire 1.00: `SpawnWitch`'s seeds, `SHA1ProcessMessageBlock`, `CalcPlrItemVals`, `SyncMonsterAnim`
