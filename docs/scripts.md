# Scripts

A level pack may hold a script: a file `script.lua` of Lua source text
([discovery/level-pack.md](discovery/level-pack.md)). This page is for someone who writes one. The scripting is a
first version: a script can read the players, move, hurt and heal a glove, show text, draw random numbers, keep
values from level to level, and work with the level's puzzles. More comes later.

## How a script runs

- Every game of the session runs the script: one game for each level that has players in it (an instance, in
  [playing-online.md](playing-online.md#how-it-works)). Each game has its own
  copy of the script's variables. A script in one level doesn't see another level's. What must last from level to
  level goes into the session's values (below).
- That includes the hub and every other level, not only the pack's own. A script for one level checks the level
  first:

      function on_frame()
        if game.level() ~= 10 then
          return
        end
        -- ...
      end

- A pack may be a script alone, with no level of its own: its `pack.txt` names no level, and it has no `level.lev`
  ([discovery/level-pack.md](discovery/level-pack.md)). Its script plays in the game's own levels.
- The script's text runs once when a game starts, before its first frame.
- If the script has a function `on_frame`, the game calls it once a frame, before the game's own step. The game
  runs 20 frames a second.
- If the script has a function `on_join`, the game calls it with a player's number when that player has come into
  this level, before that frame's `on_frame`. The first player of a level comes in at its first frame. The others
  who start it come in a little later, when the level's opening is over. `on_leave` is the same for a player who
  is gone. The last player of a level gets no `on_leave`: the level ends with them.
- If the script has a function `on_garib`, the game calls it with a player's number when that player has taken a
  garib. `on_death` is the same for a player whose glove has died, `on_checkpoint` for a player who has reached a
  new checkpoint, and `on_pickup` for a player who has taken a pick-up. The script hears of them at the start of the
  next frame, after `on_join` and before `on_frame`, in the order they happened. Of more than 64 such events in one
  frame, the script hears of the first 64.
- Every machine runs the same script on the same game and must reach the same result. So a script has no clock, no
  random numbers of its own, no files, and no way to load other code.
- The machines compare their games every 10 frames. The comparison includes how much memory the script uses, how
  many times it asked for memory, and where its random numbers stand. A script that ran differently on one machine
  shows up as a desync.
- The online game sometimes goes back a few frames and runs them again with corrected inputs. The script's
  variables go back with the game. A script doesn't notice.

## What a script may call

The table `game`, and two functions of `math`:

| Call | What it gives or does |
| --- | --- |
| `game.frame()` | the number of frames this game has run |
| `game.level()` | the level's number, 0 to 47, as `g64pack levels` lists them |
| `game.has_player(p)` | `true` when player `p` is in this level. Players are numbered 0 to 15, the same on every machine; the host is 0. The window's title and the player list count from 1: player 0 here is player 1 there |
| `game.pos(p)` | the place of player `p`'s glove: three numbers `x, y, z` |
| `game.ball_pos(p)` | the place of player `p`'s ball: three numbers `x, y, z` |
| `game.ball_type(p)` | the kind of player `p`'s ball, as the game numbers it |
| `game.garibs(p)`, `game.health(p)`, `game.lives(p)` | player `p`'s garibs, health and lives |
| `game.level_garibs()` | the garibs that the level holds, as the game's own count shows them after the slash. A Forge edit that adds or deletes a garib changes it |
| `game.hurt(p)` | hurts player `p`'s glove by one point, by the game's own rules: a glove that was just hurt isn't hurt again, and a glove at its last point dies |
| `game.set_health(p, n)` | sets player `p`'s health to `n`, 1 to 3 |
| `game.add_life(p)` | gives player `p` one more life, as an extra life does, with its sound. A player keeps at most 99 lives |
| `game.spawn_pickup(kind, x, y, z)` | puts one of the game's pick-ups at a place, and gives `true` when it's there. `game.spawn_pickup(kind, x, y, z, frames)` sets how long its effect lasts, 0 to 30000 frames; the default is 600. The kinds are below. It gives `false` when the level's banks lack the kind's object, and when the level holds 128 pick-ups |
| `game.show(p, text)` | shows a line of text on player `p`'s screen for three seconds. `game.show(p, text, frames)` shows it for that many frames, 1 to 1200. A new text takes the old one's place, and an empty text takes the line away. The text is cut to 60 characters of plain ASCII |
| `game.var(n)` | the level's puzzle variable number `n`, 0 to 99 |
| `game.set_var(n, v)` | sets it to the whole number `v`, from -1000000 to 1000000 |
| `game.random()` | a random number from 0 up to, not including, 1 |
| `game.random(n)`, `game.random(a, b)` | a random whole number from 1 to `n`, or from `a` to `b`. The numbers stay within 31 bits |
| `math.sin(x)`, `math.cos(x)` | the game's own sine and cosine, in single precision. `x` is from -1000000 to 1000000 |
| `game.place(p, x, y, z)` | puts player `p`'s glove at a place. Each coordinate is from -100000 to 100000 |
| `game.log(text)` | writes a line to the program's log. It's for you to read: nothing in the game reads it |

A call that asks about a player gives nothing (`nil`) when that player isn't in this level. A call that acts on
such a player does nothing.

### Calls for game modes

These calls make game modes such as the packs Flood and Clones (`packs/flood`, `packs/clones`). What they set is part
of the game's state: every machine has the same, and a rollback takes it back.

| Call | What it gives or does |
| --- | --- |
| `game.kill(p)` | kills player `p`'s glove, as a fall does: the player goes back to their checkpoint. Gives `true` when the glove died now, and `false` when it can't die now: it is dying already, parked in edit mode, or held by a cameo or a tip |
| `game.dying(p)` | `true` from the death until the glove is back at its checkpoint |
| `game.checkpoint(p)` | the place where player `p` comes back after a death: three numbers `x, y, z` |
| `game.to_start(p)` | sends player `p` back to the level's start: the player's checkpoints are forgotten, and the glove goes to the first one. Gives `true` when it did |
| `game.exit_pos()` | the place of the level's exit: three numbers, or nothing in a level without one |
| `game.lock_exit(on)` | with `true`, the level's exits take no player. `false` opens them again |
| `game.set_surface(kind, y)` | draws a flat surface over the whole level at height `y`: `"water"` or `"lava"`. `game.set_surface("none")` takes it away. It is only a picture: what it does to a glove is the script's |
| `game.clone(k, p, frames)` | makes clone `k`, 0 to 63: a dark copy of player `p`'s glove that follows the glove's path, `frames` behind, 1 to 599. It follows the path from the frame it is made, and shows once the glove has gone on for that many frames |
| `game.clone(k)` | removes clone `k` |
| `game.clone_pos(k)` | the place of clone `k`: three numbers, or nothing while it doesn't show |
| `game.garib_count()` | the number of the level's ordinary garibs, those taken too. Extra lives aren't counted |
| `game.garib(k)` | garib `k`, from 0: its place, three numbers, then `true` when a glove can take it now. Gives `false` for one that is taken, or not out yet, and nothing when there is no garib `k` |
| `game.tint_garib(k, color)` | colors garib `k`. The color is `0xRRGGBB`. The game multiplies it into the garib's picture, which is red and yellow, and adds three quarters of the color's blue. `0xB040FF` makes a purple garib, and `0xFFFFFF` gives it its own colors back. Gives `true` when there is such a garib |

The garibs are numbered in the order of the level's own lists. The numbers stay the same while the level runs: a
garib taken keeps its number. A Forge edit that adds or deletes a garib changes them.

A script can't change garibs. It can give lives (`game.add_life`); the game carries them from level to level as it
does lives from an extra life.

The random numbers start from the script's text and the level's number. Every machine draws the same ones, and a
level gives the same ones each time it starts. They don't touch the game's own random numbers.

The pick-ups' kinds, as the game numbers them, by the name of their object:

| Kind | Object | Kind | Object |
| --- | --- | --- | --- |
| 0 | `rblades` | 6 | `blades` |
| 1 | `death` | 8 | `power` |
| 2 | `frogspell` | 10 | `beach` |
| 3 | `sticky` | 13 | `boomer` |
| 4 | `hercules` | 14 | `vanish` |
| 5 | `fast` | | |

Kinds 7 and 9 are balls: `game.spawn_pickup` gives `false` for them, and a level file can't place them either.
Kinds 11 and 12 have no object. The game reads a level's objects from banks, which are blocks of the ROM that the
level loads. A level has the pick-ups of its world's banks; Atlantis 1, for example, has kind 0.

## A script and the level's puzzles

A level has 100 puzzle variables, whole numbers that start at 0. The level's puzzles test them and set them: in
Glovebox these are the conditions `RegEq`, `RegNe`, `RegGt` and `RegLt`, and the actions `RegSet`, `RegAdd` and
`RegSub`. A script reads and sets the same variables.

- To have a script start something in the level, give a puzzle a condition on a variable, and set that variable
  from the script. The puzzle's actions can be any the game has: a group of garibs, an enemy, a platform's move, a
  camera. The puzzle sees the new value in the same frame.
- To have the level tell the script something, give a puzzle an action that sets a variable, and read it in
  `on_frame`.
- Some of the game's own levels use a few variables. In a level of your own, the ones your puzzles use are yours.
- The variables belong to one level. They start at 0 each time the level starts.

## Values that last from level to level

The session has 16 values, numbered 0 to 15. Each is a whole number of 32 bits, and all are 0 when the session
starts. Every level's script reads the same values, and a level that starts later starts with them.

| Call | What it gives or does |
| --- | --- |
| `game.session(k)` | the session's value number `k`, as this level has it now |
| `game.add_session(k, n)` | asks for `n` to be added to value `k`. `n` may be negative. A game's script may make 8 such requests a frame; the call gives `false` for one more. It also gives `false` in the script's first run, before the level's first frame: ask from `on_frame` or from an event |

- A script can't set a value. It can only ask for an amount to be added. Two levels may ask in the same moment,
  and both amounts count.
- The value doesn't change at once. The host adds the amount, and the new value comes to every level of the session
  a few frames later. Until then `game.session(k)` gives the old value.
- If the script has a function `on_session`, the game calls it with the value's number when a value has changed,
  before that frame's `on_frame`. It shares the list of 64 events a frame with `on_garib`, `on_death`,
  `on_checkpoint` and `on_pickup`: in a frame with more, the value still changes and the call is left out.
- The requests of the frame in which the script stops ([Limits](#limits)) don't count.
- A value that passes 2147483647 wraps to the negative numbers.

## What is left out, and why

From Lua's own libraries a script has `table`, `string` and `math`, and the basic functions (`pairs`, `ipairs`,
`type`, `tonumber`, `select`, `pcall`, `error`, `assert`, `setmetatable` and the like), without the parts below.

| Left out | Why |
| --- | --- |
| `math.random`, `math.randomseed` | each machine would get other numbers. Use `game.random` |
| `math.tan`, `asin`, `acos`, `atan`, `exp`, `log` | their last digit may differ between Windows and Linux. `math.sin` and `math.cos` are the game's own |
| `x ^ y` with an exponent that is neither a whole number from -1024 to 1024 nor 0.5 | the same reason. Such a power is an error. Written with two plain numbers (`2 ^ 0.3`), it stops the script from starting |
| `print`, `tostring` | `tostring` of a table gives its address, which differs between machines. Use `game.log`; a number joins a text with `..` |
| `string.format` with `%p`, `%a` or `%q`, or with `%s` for anything but a text or a number | an address, or a number in a form that Windows and Linux write differently |
| `string.match`, `gmatch`, `gsub`, and patterns in `string.find` | one search with a pattern can take longer than any limit. `string.find` looks for plain text only |
| `string.pack`, `unpack`, `packsize` | their sizes follow the machine |
| `table.move` | one call can walk a range of any size |
| `table.insert`, `remove`, `sort`, `concat`, `unpack` on a table that has a metatable | such a table can claim any length |
| `__gc` in a metatable | Lua would run it outside the limit on work |
| `load`, `loadfile`, `dofile`, `require`, `string.dump` | a script is one file of source text |
| `collectgarbage` | the game runs Lua's memory by itself |
| `warn`, `io`, `os`, `debug`, `coroutine`, `utf8` | not there |

## Limits

- **Work:** in one frame the script may do about two million units of work, over all the functions the game calls. A step of Lua is one unit, and a
  call of a function is 50. Each byte of memory the script asks for is one unit, and so is each byte a
  `string.find` searches. The script's first run,
  which also reads its text, may do 50 million.
- **Memory:** a game's script has 2 MB. A request that doesn't fit is an error ("not enough memory").
- **A stopped script** stays stopped for that game: the game goes on without it, the same on every machine. The log
  says why (`script: ...`), and the online program shows that line with the chat's notices. A script stops when an
  error reaches the game, or when a call uses up its work. `pcall`
  can catch an error, a memory error too. It can't keep a script going that has used up its work.
- A script with an error in its text doesn't start. `g64pack make` and `g64pack check` compile the script as the
  game does, and say where its text is wrong.
- Do not let the game's course depend on a number turned into text. Such text gave the same result on Linux and
  under Wine in a trial, but that isn't proven on a real Windows machine
  ([discovery/lua-trial.md](discovery/lua-trial.md)).

## A first script

    -- Every 50 frames, the host's glove takes a step along x.
    function on_frame()
      local f = game.frame()
      if f > 0 and f % 50 == 0 and game.has_player(0) then
        local x, y, z = game.pos(0)
        game.place(0, x + 5, y, z)
      end
    end
