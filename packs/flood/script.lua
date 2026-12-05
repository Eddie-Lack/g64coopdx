-- Flood: water or lava rises through the level from below. A glove under it dies. Race to the exit.
--
-- The flood starts DEPTH below the level's start and waits GRACE frames. Then it rises to the height of the
-- level's exit in the level's number of frames (LEVELS), and stops just below the exit.
-- A glove that dies goes back to its checkpoint, and the flood falls to DRAIN below that checkpoint. A player who dies
-- again at the same checkpoint drains it DRAIN deeper each time. So a level never locks a player out.
-- A player who comes into the level later also lowers it to DEPTH below where they start.
-- All the players of a level share its flood.

-- The levels with a flood, by number, and the frames (20 a second) the flood takes from its start to the exit's
-- height. These levels climb from the start to the exit. The others play as usual.
local LEVELS = {
  [10] = {kind = "water", frames = 2400},  -- Atlantis 1
  [11] = {kind = "water", frames = 2800},  -- Atlantis 2
  [15] = {kind = "water", frames = 2200},  -- Carnival 1
  [21] = {kind = "water", frames = 2600},  -- Pirates 2
  [27] = {kind = "lava", frames = 2800},   -- Prehistoric 3
  [31] = {kind = "lava", frames = 2800},   -- Fear 2
  [32] = {kind = "lava", frames = 3400},   -- Fear 3
  [37] = {kind = "lava", frames = 3400},   -- Space 3
}
local GRACE = 200   -- frames before the flood rises
local DEPTH = 150   -- how far below the start it starts
local DRAIN = 150   -- how far below a checkpoint a death takes it
local BELOW_EXIT = 30

local level = LEVELS[game.level()]
local flood, top, rise, started
local lastCheckpoint, streak = {}, {}

local function begin(p)
  local x, y, z = game.pos(p)
  if not y then
    return
  end
  flood = y - DEPTH
  local ex, ey = game.exit_pos()
  top = (ey or y + 300) - BELOW_EXIT
  if top < flood then
    top = flood
  end
  rise = (top - flood) / level.frames
  started = game.frame()
end

function on_join(p)
  if not level then
    return
  end
  if not flood then
    begin(p)
  else
    -- A player who comes later starts above the flood too.
    local x, y, z = game.pos(p)
    if y and flood > y - DEPTH then
      flood = y - DEPTH
    end
  end
  game.show(p, "Flood", 60)
end

function on_death(p)
  if not flood then
    return
  end
  local x, y, z = game.checkpoint(p)
  if not y then
    return
  end
  if lastCheckpoint[p] == y then
    streak[p] = streak[p] + 1
  else
    lastCheckpoint[p] = y
    streak[p] = 1
  end
  local low = y - DRAIN * streak[p]
  if flood > low then
    flood = low
  end
end

function on_frame()
  if not flood then
    return
  end
  if game.frame() - started > GRACE and flood < top then
    flood = flood + rise
    if flood > top then
      flood = top
    end
  end
  game.set_surface(level.kind, flood)
  for p = 0, 15 do
    if game.has_player(p) and not game.dying(p) then
      local x, y, z = game.pos(p)
      if y and y < flood then
        game.kill(p)
      end
    end
  end
end
