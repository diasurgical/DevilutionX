-- Soulstone Mod
--
-- Implements Diablo's Soulstone quest item entirely in Lua:
--   - Defines the soulstone item using the custom items API (no TSV, no custom sprite).
--   - When Diablo is killed, skips his victory sequence and drops the soulstone instead.
--     Diablo's body is left behind as the wounded townsman sprite.
--   - Using the soulstone (right-click in the inventory or from the belt) consumes it and
--     triggers the game-ending sequence on all clients (multiplayer included).

local events   = require("devilutionx.events")
local items    = require("devilutionx.items")
local monsters = require("devilutionx.monsters")
local player   = require("devilutionx.player")
local game     = require("devilutionx.game")

-- ─── Item definition ─────────────────────────────────────────────────────────

local SOULSTONE_MAPPING_ID = 10001
-- Reuses the Blood Stone inventory graphic (ICURS_BLOOD_STONE).
local SOULSTONE_CURSOR = 25

-- Sprite shown in place of Diablo once his death animation has finished.
local BODY_SPRITE = "towners\\butch\\deadguy"
local BODY_SPRITE_WIDTH = 96
-- Only show the first frame, so the body lies still instead of playing the
-- townsman's animation.
local BODY_SPRITE_FRAMES = 1

local soulstoneItemIdx = nil

events.ItemDataLoaded.add(function()
  items.addItemData({
    {
      name          = "Soulstone",
      description   = "Essence of Prime Evil",
      itemType      = items.ItemType.Misc,
      class         = items.ItemClass.Quest,
      equipType     = items.ItemEquipType.Unequipable,
      cursorGraphic = SOULSTONE_CURSOR,
      usable        = true,
      value         = 0,
      dropRate      = 0,
    },
  }, SOULSTONE_MAPPING_ID)
  soulstoneItemIdx = items.getItemIndex(SOULSTONE_MAPPING_ID)
end)

local function isDiablo(monster)
  return monster.typeId == monsters.MonsterID.Diablo
end

-- ─── Diablo death ────────────────────────────────────────────────────────────

-- Fires once when Diablo is killed. Returning true skips the built-in victory
-- sequence; Diablo then dies like a regular monster.
events.OnMonsterDeath.add(function(monster, sendmsg)
  if not isDiablo(monster) or soulstoneItemIdx == nil then
    return false
  end

  local pos = monster.position
  game.addMissile(game.MissileID.ResurrectBeam, pos)
  -- Only the client that owns the kill spawns the item; it is synced to the others.
  if sendmsg then
    items.spawnQuestItem(soulstoneItemIdx, pos, true)
  end

  local self = player.self()
  if self ~= nil then
    self:say(player.HeroSpeech.VengeanceIsMine)
  end
  return true
end)

-- Fires when Diablo's death animation has finished. Returning true keeps him on
-- the map, shown as a body instead of a corpse.
events.OnMonsterDeathFinished.add(function(monster)
  if not isDiablo(monster) or soulstoneItemIdx == nil then
    return false
  end
  monster:setSprite(BODY_SPRITE, BODY_SPRITE_WIDTH, BODY_SPRITE_FRAMES)
  return true
end)

-- ─── Soulstone use ───────────────────────────────────────────────────────────

events.OnItemUse.add(function(p, item)
  if soulstoneItemIdx == nil or item.IDidx ~= soulstoneItemIdx then
    return false
  end

  -- Trigger the win-screen sequence. In multiplayer the player leaves with
  -- LEAVE_ENDING, which sets gbSomebodyWonGameKludge on other clients so
  -- they see the ending when they next enter level 16.
  game.endGame()
  -- Not cancelling the default use consumes the soulstone: it has no built-in
  -- effect, so the engine only plays its sound and removes it from the
  -- inventory or belt.
  return false
end)
