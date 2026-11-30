# Shrines data

All the random shrines data is contained inside shrines.tsv

### shrines.tsv

 Attribute               | Description
-------------------------|--------------------------------------------------------------------------
 `id`                    | Shrine id (unused)
 `name`                  | Shrine name shown when mouse hover, string
 `effect1`               | First shrine effect type, string `TypeFn`, see below
 `effect1.value1`        | First parameter for effect 1, integer
 `effect1.value2`        | Second parameter for effect 1, integer
 `effect1.spell`         | Spell for effect 1, string `SpellID`
 `effect1.affectsPlayer` | Target player group for effect 1, string `ShrineAffectsPlayer`, see below
 `effect2`               | Second shrine effect type, string `TypeFn`, see below
 `effect2.value1`        | First parameter for effect 2, integer
 `effect2.value2`        | Second parameter for effect 2, integer
 `effect2.spell`         | Spell for effect 2, string `SpellID`
 `effect2.affectsPlayer` | Target player group for effect 2, string `ShrineAffectsPlayer`, see below
 `effect3`               | Third shrine effect type, string `TypeFn`, see below
 `effect3.value1`        | First parameter for effect 3, integer
 `effect3.value2`        | Second parameter for effect 3, integer
 `effect3.spell`         | Spell for effect 3, string `SpellID`
 `effect3.affectsPlayer` | Target player group for effect 3, string `ShrineAffectsPlayer`, see below
 `gameType`              | Single player, multiplayer, or both, string `ShrineGametype`, see below
 `minLevelType`          | Minimum dungeon type where the shrine is available, string `dungeon_type`, see below
 `maxLevelType`          | Maximum dungeon type where the shrine is available, string `dungeon_type`, see below
 `shrineOperateFlags`    | List of operate flags, string list comma separated `ShrineOperateFlag`, see below
 `message`               | Standard message shown when messageIndex is 1, string
 `message2`              | Alternate message shown when messageIndex is 2, string
 `message3`              | Alternate message shown when messageIndex is 3, string
 `message4`              | Alternate message shown when messageIndex is 4, string
 `message5`              | Alternate message shown when messageIndex is 5, string

### Available values

`ShrineGametype enum`

 gameType | Value
---------:|----------------------------
 `Any`    | Both single and multiplayer
 `Single` | Only single player
 `Multi`  | Only multiplayer

`dungeon_type enum`

 dungeon_type      | Value
------------------:|----------
 `DTYPE_NONE`      | None
 `DTYPE_TOWN`      | Town
 `DTYPE_CATHEDRAL` | Cathedral
 `DTYPE_CATACOMBS` | Catacombs
 `DTYPE_CAVES`     | Caves
 `DTYPE_HELL`      | Hell
 `DTYPE_NEST`      | Nest
 `DTYPE_CRYPT`     | Crypt

`ShrineOperateFlag enum`

 Value                           | Description
---------------------------------|----------------------------------------------------------------------------------------------------------------------------------------
 `Crippling`                     | Marks the shrine as crippling, it won't be usable by players that activate the Gameplay option "Disable Crippling Shrines"
 `UnavailableRandom`             | Excludes the shrine from random effect generators (goat shrines, cauldrons)
 `DifferentSeedPlayer`           | Discards random values based on player ID. If this flag is set, the random values will vary by player but still be consistent
 `DefaultMessageVariesAffected`  | Changes how the default message is checked so it shows the message with index 1 if any effect is executed in the client and 5 otherwise


`ShrineAffectsPlayer enum`

 Value       | Description
-------------|-------------------------------------------------------------------------
 `Activator` | Affects only the player who operates/activates the shrine
 `Others`    | Affects the other players in the level except the one that activated it
 `All`       | Affects all players in the level of the shrine

*Multiplayer synchronization notes:*

The previous enum determines which player client(s) run the shrine's effect function and normally the effects are synchronized or don't need to be synchronized. However, there is an exception. Most spell missiles created by shrines (like Fireball or Lightning) are generated locally on the client and are not broadcast as network packets except for **Town Portal** and **Golem** spells. So in order to make all players create the same missile from a spell, if the spell isn't one of the former two, the `ShrineAffectsPlayer` value must be set to `All`.

`TypeFn enum`

 `TypeFn`                                     | Description                                                                    | value1                                                                | value2                                                                     | spell                    | Message                                            | Creates missile?
----------------------------------------------|--------------------------------------------------------------------------------|-----------------------------------------------------------------------|----------------------------------------------------------------------------|--------------------------|----------------------------------------------------|------------------
 `RandomAttributeChange`                      | Modifies a random attribute and sets remaining attributes to a second value    | Change to a random attribute                                          | Change to the remaining 3 attributes                                       | Unused (`Null`)          | Default                                            | No
 `RandomItemMaxDurabilityChange`              | Modifies durability and max durability of equipped items                       | Durability change for a random equipped item                          | Durability change for all other equipped items                             | Unused (`Null`)          | Default                                            | No
 `ArmorClassChange`                           | Modifies armor class of shields and armor in player inventory/equipment        | Min change to armor class                                             | Max change to armor class                                                  | Unused (`Null`)          | Default                                            | No
 `MinDamageChange`                            | Modifies minimum damage of weapons in player inventory/equipment               | Min change to weapon min damage                                       | Max change to weapon min damage                                            | Unused (`Null`)          | Default                                            | No
 `MaxDamageChange`                            | Modifies maximum damage of weapons in player inventory/equipment               | Min change to weapon max damage                                       | Max change to weapon max damage                                            | Unused (`Null`)          | Default                                            | No
 `OperatePlayerCastSpellFromPlayer`           | Activator player casts a spell from their position                             | Spell level multiplier per level type                                 | Spell level addition per level type                                        | ID of spell cast         | Default                                            | Yes
 `OtherPlayersCastSpellFromPlayer`            | Other active players cast a spell from their position                          | Spell level multiplier per level type                                 | Spell level addition per level type                                        | ID of spell cast         | Default                                            | Yes
 `AllPlayersCastSpellFromPlayer`              | All active players cast a spell from their position                            | Spell level multiplier per level type                                 | Spell level addition per level type                                        | ID of spell cast         | Default                                            | Yes
 `StavesRestoreCharges`                       | Modifies remaining charges on staves in player inventory/equipment             | % multiplier (if > 0) or % divider (if < 0) of charges to add         | Unused                                                                     | Unused (`Null`)          | Default                                            | No
 `ItemsRestoreDurability`                     | Modifies durability of items in player inventory/equipment                     | % multiplier (if > 0) or % divider (if < 0) of durability to add      | Unused                                                                     | Unused (`Null`)          | Default                                            | No
 `RandomSpellLevelChange`                     | Modifies learned spell levels                                                  | Level change for a single random learned spell                        | Level change for all other learned spells                                  | Unused (`Null`)          | Default                                            | No
 `RefillsChests`                              | Closes and refills opened chests on the current level                          | Probability % (0–100) or 1-in-N chance (if <0) to refill chest        | Unused                                                                     | Unused (`Null`)          | Default                                            | No
 `ChangeSpellLevel`                           | Changes level of a specific learned spell                                      | Min change to spell level                                             | Max change to spell level                                                  | ID of spell to change    | 1 for increase, 2 for no change and 3 for decrease | No
 `ManaBaseReduction`                          | Permanently reduces base max mana                                              | % multiplier (if > 0) or % divider (if < 0) of base max mana lost     | Unused                                                                     | Unused (`Null`)          | Default                                            | No
 `RestoreLifeAndMana`                         | Restores hit points and/or mana                                                | % multiplier (if > 0) or % divider (if < 0) of max HP restored        | % multiplier (if > 0) or % divider (if < 0) of max Mana restored           | Unused (`Null`)          | Default                                            | No
 `TransformPotionsToRejuvenation`             | Transforms healing/mana potions in inventory into rejuvenation potions         | Probability % (0–100) to transform each potion                        | Unused                                                                     | Unused (`Null`)          | Default                                            | No
 `MagicAttributeChange`                       | Modifies player Magic attribute                                                | Min change to Magic attribute                                         | Max change to Magic attribute                                              | Unused (`Null`)          | 1 for increase, 2 for no change and 3 for decrease | No
 `CreateManaOrRejuvPotions`                   | Spawns mana or rejuvenation potions at shrine tile                             | Min dungeon level required to spawn rejuvenation potions              | Quantity of potions; positive for full potions, negative for normal        | Unused (`Null`)          | Default                                            | No
 `CreateLifeOrRejuvPotions`                   | Spawns life or rejuvenation potions at shrine tile                             | Min dungeon level required to spawn rejuvenation potions              | Quantity of potions; positive for full potions, negative for normal        | Unused (`Null`)          | Default                                            | No
 `OperatePlayerCastSpellFromPlayerTowardZero` | Activator player casts a spell from their position targeted toward tile {0, 0} | Spell level multiplier per level type                                 | Spell level addition per level type                                        | ID of spell cast         | Default                                            | Yes
 `OtherPlayersCastSpellFromPlayerTowardZero`  | Other players cast a spell from their position targeted toward tile {0, 0}     | Spell level multiplier per level type                                 | Spell level addition per level type                                        | ID of spell cast         | Default                                            | Yes
 `AllPlayersCastSpellFromPlayerTowardZero`    | All players cast a spell from their position targeted toward tile {0, 0}       | Spell level multiplier per level type                                 | Spell level addition per level type                                        | ID of spell cast         | Default                                            | Yes
 `FillEmptySlotsGold`                         | Fills empty inventory grid slots with gold stacks                              | Base gold multiplier per dungeon level                                | Random bonus gold multiplier per dungeon level                             | Unused (`Null`)          | 1 for increase, 2 for no change and 3 for decrease | No
 `DexterityAttributeChange`                   | Modifies player Dexterity attribute                                            | Min change to Dexterity attribute                                     | Max change to Dexterity attribute                                          | Unused (`Null`)          | 1 for increase, 2 for no change and 3 for decrease | No
 `StrengthAttributeChange`                    | Modifies player Strength attribute                                             | Min change to Strength attribute                                      | Max change to Strength attribute                                           | Unused (`Null`)          | 1 for increase, 2 for no change and 3 for decrease | No
 `VitalityAttributeChange`                    | Modifies player Vitality attribute                                             | Min change to Vitality attribute                                      | Max change to Vitality attribute                                           | Unused (`Null`)          | Default                                            | No
 `RevealMap`                                  | Reveals the automap for the current dungeon level                              | Unused                                                                | Unused                                                                     | Unused (`Null`)          | Default                                            | No
 `IdentifyItems`                              | Identifies all unidentified magic items in player inventory                    | Unused                                                                | Unused                                                                     | Unused (`Null`)          | Default                                            | No
 `PreferredAttributeChange`                   | Modifies the primary/preferred attribute(s) for the player's class             | Min change to preferred attribute(s)                                  | Max change to preferred attribute(s)                                       | Unused (`Null`)          | 1 for increase, 2 for no change and 3 for decrease | No
 `CastFirewallTrap`                           | Triggers a FireWall missile trap targeting players                             | Damage multiplier per dungeon level                                   | Damage addition per dungeon level                                          | Unused (`Null`)          | Default                                            | Yes
 `ExperienceToMagicAttribute`                 | Converts experience into Magic attribute points                                | Max Magic gained and % of exp consumed                                | Player experience needed per 1 Magic gained                                | Unused (`Null`)          | Default                                            | No
 `GoldToExperience`                           | Converts player gold into experience points                                    | % of gold consumed                                                    | Experience gained per gold unit consumed                                   | Unused (`Null`)          | Default                                            | No
 `ExperiencePerDungeonLevel`                  | Grants experience based on current dungeon level                               | Min exp multiplier per dungeon level                                  | Max exp multiplier per dungeon level                                       | Unused (`Null`)          | 1 for increase and 2 for no change                 | No
 `CastFlashBottomTrap`                        | Triggers a FlashBottom missile trap targeting players                          | Damage multiplier per dungeon level                                   | Damage addition per dungeon level                                          | Unused (`Null`)          | Default                                            | Yes
 `CastSpellTrap`                              | Triggers a spell trap originating from the shrine location                     | Damage multiplier per dungeon level                                   | Damage addition per dungeon level                                          | ID of spell cast as trap | Default                                            | Yes
 `OperatePlayerCastSpellFromShrine`           | Activator player casts a spell originating from shrine location                | Spell level multiplier per level type                                 | Spell level addition per level type                                        | ID of spell cast         | Default                                            | Yes
 `OtherPlayersCastSpellFromShrine`            | Other players cast a spell originating from shrine location                    | Spell level multiplier per level type                                 | Spell level addition per level type                                        | ID of spell cast         | Default                                            | Yes
 `AllPlayersCastSpellFromShrine`              | All players cast a spell originating from shrine location                      | Spell level multiplier per level type                                 | Spell level addition per level type                                        | ID of spell cast         | Default                                            | Yes
 `LocalHourAttributeChange`                   | Modifies an attribute based on local real-world hour                           | Min change to attribute                                               | Max change to attribute                                                    | Unused (`Null`)          | 1 - 4                                              | No
 `BreakItemOrTakeGold`                        | Reduces durability on an equipped item or takes gold if none is chosen         | % multiplier (if > 0) or % divider (if < 0) of durability to decrease | % multiplier (if > 0) or % divider (if < 0) of gold taken if no item broke | Unused (`Null`)          | Default                                            | No

*Message notes*

When a shrine effect is executed (depending on `effect<X>.affectsPlayer` and if the player is in the level and activating the shrine), it will return a value. If any of the values is different than the default, that message will be used.
If there is no change from the default, the message shown will be calculated differently if the `DefaultMessageVariesAffected` flag is set.

When not set, operating player will be shown the message with index 1 (`message` field) and the rest of the players will be shown the message with index 5 (`message5` field).

In case the flag is set, if any effect has been executed on the player's client, the message with index 1 (`message` field) is shown but if no effect has been executed for that client, the message with index 5 (`message5` field) would be the one shown.
