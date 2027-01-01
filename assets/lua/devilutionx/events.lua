local function CreateEvent()
  local functions = {}
  return {
    ---Adds an event handler.
    ---
    ---The handler called every time an event is triggered.
    ---@param func function
    add = function(func)
      table.insert(functions, func)
    end,

    ---Removes the event handler.
    ---@param func function
    remove = function(func)
      for i, f in ipairs(functions) do
        if f == func then
          table.remove(functions, i)
          break
        end
      end
    end,

    ---Triggers an event.
    ---
    ---The arguments are forwarded to handlers.
    ---@param ... any
    ---@return any
    trigger = function(...)
      local result
      for _, func in ipairs(functions) do
        result = func(...)
      end
      return result
    end,
    __sig_trigger = "(...)",
  }
end

---Creates an event whose handlers can cancel the engine's default behaviour.
---
---Every handler is called. The trigger returns true if any handler returned true.
local function CreateCancellableEvent()
  local functions = {}
  return {
    ---Adds an event handler.
    ---
    ---The handler is called every time the event is triggered. Return true from it to cancel the default behaviour.
    ---@param func function
    add = function(func)
      table.insert(functions, func)
    end,

    ---Removes the event handler.
    ---@param func function
    remove = function(func)
      for i, f in ipairs(functions) do
        if f == func then
          table.remove(functions, i)
          break
        end
      end
    end,

    ---Triggers the event.
    ---
    ---The arguments are forwarded to handlers.
    ---@param ... any
    ---@return boolean cancelled true if any handler returned true
    trigger = function(...)
      local cancelled = false
      for _, func in ipairs(functions) do
        if func(...) == true then
          cancelled = true
        end
      end
      return cancelled
    end,
    __sig_trigger = "(...) -> boolean",
  }
end

local events = {
  ---Called after all mods have been loaded.
  LoadModsComplete = CreateEvent(),
  __doc_LoadModsComplete = "Called after all mods have been loaded.",

  ---Called after the item data TSV file has been loaded.
  ItemDataLoaded = CreateEvent(),
  __doc_ItemDataLoaded = "Called after the item data TSV file has been loaded.",

  ---Called after the unique item data TSV file has been loaded.
  UniqueItemDataLoaded = CreateEvent(),
  __doc_UniqueItemDataLoaded = "Called after the unique item data TSV file has been loaded.",

  ---Called after the class data TSV file has been loaded, before each class's own data folder is read. Use player.addClassDataFromTsv() in this handler to add classes.
  PlayerDataLoaded = CreateEvent(),
  __doc_PlayerDataLoaded = "Called after the class data TSV file has been loaded, before each class's own data folder is read. Use player.addClassDataFromTsv() in this handler to add classes.",

  ---Called after the monster data TSV file has been loaded.
  MonsterDataLoaded = CreateEvent(),
  __doc_MonsterDataLoaded = "Called after the monster data TSV file has been loaded.",

  ---Called after the unique monster data TSV file has been loaded.
  UniqueMonsterDataLoaded = CreateEvent(),
  __doc_UniqueMonsterDataLoaded = "Called after the unique monster data TSV file has been loaded.",

  ---Called every time a new game is started.
  GameStart = CreateEvent(),
  __doc_GameStart = "Called every time a new game is started.",

  ---Called every frame at the end.
  GameDrawComplete = CreateEvent(),
  __doc_GameDrawComplete = "Called every frame at the end.",

  ---Called when opening a towner store. Passes the towner name as argument (e.g., "griswold", "adria", "pepin", "wirt", "cain").
  StoreOpened = CreateEvent(),
  __doc_StoreOpened = "Called when opening a towner store. Passes the towner name as argument.",

  ---Called when a Monster takes damage.
  OnMonsterTakeDamage = CreateEvent(),
  __doc_OnMonsterTakeDamage = "Called when a Monster takes damage.",

  ---Called when Player takes damage.
  OnPlayerTakeDamage = CreateEvent(),
  __doc_OnPlayerTakeDamage = "Called when Player takes damage.",

  ---Called when Player gains experience.
  OnPlayerGainExperience = CreateEvent(),
  __doc_OnPlayerGainExperience = "Called when Player gains experience.",

  ---Called once when a monster is killed, after experience and loot. Arguments: monster, sendmsg (boolean).
  ---sendmsg is true only on the client that owns the kill; use it to gate spawns that are synced to other players.
  ---Return true to skip the monster's scripted death sequence (currently only Diablo's: quest completion and the victory ending).
  OnMonsterDeath = CreateCancellableEvent(),
  __doc_OnMonsterDeath = "Called once when a monster is killed. Arguments: monster, sendmsg. Return true to skip the monster's scripted death sequence (e.g. Diablo's victory ending).",

  ---Called while a dying monster is on the last frame of its death animation, just before it becomes a corpse. Arguments: monster.
  ---Return true to keep the monster on the map instead. The event then fires again on every game tick in which the
  ---monster's current animation is on its last frame (every tick for a single-frame animation), so handlers must be idempotent.
  OnMonsterDeathFinished = CreateCancellableEvent(),
  __doc_OnMonsterDeathFinished = "Called when a monster's death animation finishes, before it becomes a corpse. Arguments: monster. Return true to keep the monster on the map (fires again whenever its animation is on its last frame).",

  ---Called when the local player uses (right-clicks) a usable item from the inventory or belt. Arguments: player, item.
  ---Return true to cancel the default use behaviour (the item is then not consumed).
  OnItemUse = CreateCancellableEvent(),
  __doc_OnItemUse = "Called when the local player uses an item. Arguments: player, item. Return true to cancel the default use behaviour (the item is then not consumed).",
}

---Registers a custom event type with the given name.
---@param name string
function events.registerCustom(name)
  events[name] = CreateEvent()
end

events.__sig_registerCustom = "(name: string)"
events.__doc_registerCustom = "Register a custom event type."

return events
