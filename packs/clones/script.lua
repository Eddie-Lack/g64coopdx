-- Clones: dark copies of your glove follow your path, one after another. A clone that touches you kills you.
-- Take every purple garib: the clones go away, and the level's exit opens.
--
-- Each player has their own clones. They follow that player's path and touch only that player.
-- Your clones start once you have moved AWAY from where you came into play (the level's start or a checkpoint), and
-- follow CLONE_DELAYS frames behind you. A death removes your clones. They start again, one after another, once you
-- are back and have moved away again.
-- Each player has LIVES lives in a level. Every death takes one. With none left, you start the level again with
-- LIVES lives: back to its first checkpoint. The purple garibs that anyone took stay taken.
-- The purple garibs are the same for every player: some of the level's own garibs, chosen with the script's random
-- numbers, which are the same on every machine. Anyone can take them. When all are taken, every clone goes away.

-- The levels with clones: the worlds' three levels, by number.
local LEVELS = {
  [10] = true, [11] = true, [12] = true,  -- Atlantis
  [15] = true, [16] = true, [17] = true,  -- Carnival
  [20] = true, [21] = true, [22] = true,  -- Pirates
  [25] = true, [26] = true, [27] = true,  -- Prehistoric
  [30] = true, [31] = true, [32] = true,  -- Fear
  [35] = true, [36] = true, [37] = true,  -- Space
}
local CLONE_DELAYS = {80, 140, 200}  -- frames behind the player, 20 a second
local TOUCH = 22                      -- how near a clone kills
local AWAY = 60                       -- how far a glove moves from where it came into play before its clones start
local LIVES = 3
local PURPLE = 6                      -- purple garibs, at most a quarter of the level's garibs
local PURPLE_COLOR = 0xB040FF

local on = LEVELS[game.level()] ~= nil
local purple            -- the purple garibs' numbers, once chosen
local taken = {}        -- by garib number
local takenCount = 0
local done = false
local lives = {}        -- by player
local back = {}         -- true while a player's clones are set; false after a death until the glove is back
local restart = {}      -- true when a player has no lives left and starts the level again once back
local from = {}         -- where a player's glove came into play, until it has moved AWAY

local function first_clone(p)
  return p * #CLONE_DELAYS
end

local function remove_clones(p)
  for j = 0, #CLONE_DELAYS - 1 do
    game.clone(first_clone(p) + j)
  end
end

local function set_clones(p)
  for j = 1, #CLONE_DELAYS do
    game.clone(first_clone(p) + j - 1, p, CLONE_DELAYS[j])
  end
end

local function choose_purple()
  local n = game.garib_count()
  local here = {}
  for k = 0, n - 1 do
    local x, y, z, can = game.garib(k)
    if can then
      here[#here + 1] = k
    end
  end
  local want = math.min(PURPLE, #here // 4)
  purple = {}
  for i = 1, want do
    local j = game.random(i, #here)
    here[i], here[j] = here[j], here[i]
    purple[i] = here[i]
    game.tint_garib(here[i], PURPLE_COLOR)
  end
  if #purple > 0 then
    game.lock_exit(true)
  else
    done = true
  end
end

local function status(p)
  if done then
    game.show(p, "Purple garibs " .. takenCount .. "/" .. #purple, 60)
  else
    game.show(p, "Purple garibs " .. takenCount .. "/" .. #purple .. "   Lives " .. lives[p], 40)
  end
end

function on_join(p)
  if not on then
    return
  end
  lives[p] = LIVES
  back[p] = false
  restart[p] = false
  from[p] = nil
end

function on_leave(p)
  if not on then
    return
  end
  remove_clones(p)
  lives[p] = nil
  from[p] = nil
end

function on_death(p)
  if not on or done or lives[p] == nil then
    return
  end
  remove_clones(p)
  back[p] = false
  from[p] = nil
  lives[p] = lives[p] - 1
  if lives[p] <= 0 then
    restart[p] = true
  end
end

local function finish()
  done = true
  game.lock_exit(false)
  for p = 0, 15 do
    if lives[p] then
      remove_clones(p)
    end
  end
end

function on_frame()
  if not on then
    return
  end
  if not purple then
    if game.garib_count() == 0 then
      return
    end
    choose_purple()
  end
  if not done then
    for i = 1, #purple do
      local k = purple[i]
      if not taken[k] then
        local x, y, z, can = game.garib(k)
        if not can then
          taken[k] = true
          takenCount = takenCount + 1
        end
      end
    end
    if takenCount == #purple then
      finish()
    end
  end
  for p = 0, 15 do
    if lives[p] and game.has_player(p) then
      if not done then
        if not back[p] and not game.dying(p) then
          if restart[p] then
            -- No lives left: the level starts again for this player.
            if game.to_start(p) then
              restart[p] = false
              lives[p] = LIVES
            end
          else
            local x, y, z = game.pos(p)
            if not from[p] then
              from[p] = {x, y, z}
            end
            local dx, dy, dz = x - from[p][1], y - from[p][2], z - from[p][3]
            if dx * dx + dy * dy + dz * dz > AWAY * AWAY then
              back[p] = true
              from[p] = nil
              set_clones(p)
            end
          end
        elseif back[p] and not game.dying(p) then
          local x, y, z = game.pos(p)
          for j = 0, #CLONE_DELAYS - 1 do
            local cx, cy, cz = game.clone_pos(first_clone(p) + j)
            if cx then
              local dx, dy, dz = cx - x, cy - y, cz - z
              if dx * dx + dy * dy + dz * dz < TOUCH * TOUCH then
                game.kill(p)
                break
              end
            end
          end
        end
      end
      if game.frame() % 20 == 0 then
        status(p)
      end
    end
  end
end
