/* The scripts' sandbox, without the game: each script here runs for some frames, and the test prints what the
   script logged, whether it still runs, and the counts of its memory. The Linux and the Windows program must print
   the same, byte for byte (make test-windows). */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

int G64LuaLoad(const char *source, unsigned int size);
void G64LuaFrame(void);
int G64LuaActive(void);
void G64LuaCounts(unsigned int out[4]);
void G64LuaReset(void);
void G64LuaEvent(int kind, int player);
const char *G64LuaShown(int player);
void G64LuaSetSession(int key, unsigned value);
void G64SetScriptSession(const unsigned *values);
int G64LuaRequests(int out[][2], int max);

/* The game's side of the scripts' calls: one player at a place that the script can move. */
static int frames;
static float place[3];

int G64PlayerPosition(int p, float *x, float *y, float *z) {
    if (p != 0) {
        return 0;
    }
    *x = place[0];
    *y = place[1];
    *z = place[2];
    return 1;
}

void G64PlacePlayer(int p, float x, float y, float z) {
    if (p == 0) {
        place[0] = x;
        place[1] = y;
        place[2] = z;
    }
}

/* Player 0 is always there. Player 1 is in the level from frame 5 to frame 7. */
int G64PlayerInLevel(int p) {
    return p == 0 || (p == 1 && frames >= 5 && frames < 8);
}

int G64BallPosition(int p, float *x, float *y, float *z) {
    if (p != 0) {
        return 0;
    }
    *x = place[0] + 1;
    *y = place[1] + 2;
    *z = place[2] + 3;
    return 1;
}

int G64PlayerBallType(int p) {
    return p == 0 ? 2 : -1;
}

int G64PlayerGaribs(int p) {
    return p == 0 ? frames / 10 : -1;
}

int G64LevelGaribs(void) {
    return 11;
}

/* The level's puzzle variables, as the stand-in game keeps them. */
static int puzzleVars[100];

int G64PuzzleVar(int n) {
    return n >= 0 && n < 100 ? puzzleVars[n] : -1;
}

void G64SetPuzzleVar(int n, int value) {
    if (n >= 0 && n < 100) {
        puzzleVars[n] = value;
    }
}

/* A hurt takes a point of the stand-in player's health; the health call sets it. */
static int health = 3;

void G64HurtPlayer(int p) {
    if (p == 0 && health > 0) {
        health--;
    }
}

void G64SetPlayerHealth(int p, int n) {
    if (p == 0) {
        health = n;
    }
}
/* The game's lives and pick-ups: the stand-in counts the calls. */
static int livesGiven, pickupsMade;
void G64GivePlayerLife(int p) {
    if (p == 0) {
        livesGiven++;
    }
}
int G64SpawnPickup(int kind, float x, float y, float z, int duration) {
    (void)x, (void)y, (void)z, (void)duration;
    if (kind == 7 || kind == 9) {
        return 0;
    }
    pickupsMade++;
    return 1;
}

/* The game modes' calls (weemitt's g64mods.c): the stand-in keeps what they set. Player 0's glove dies when it's
   killed and stays dying; its checkpoint is at (5, 6, 7). The level has four garibs, and the third is taken. */
static int dying, killed, toStart, exitLock, surfaceKind = -1, cloneAt[64][2];
static float surfaceY;
static unsigned garibTint[4] = {0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF};
int G64KillPlayer(int p) {
    if (p != 0 || dying) {
        return 0;
    }
    dying = 1;
    killed++;
    return 1;
}
int G64PlayerDying(int p) {
    return p == 0 && dying;
}
int G64RespawnPlace(int p, float *x, float *y, float *z) {
    if (p != 0) {
        return 0;
    }
    *x = 5;
    *y = 6;
    *z = 7;
    return 1;
}
int G64PlayerToStart(int p) {
    if (p != 0 || dying) {
        return 0;
    }
    toStart++;
    return 1;
}
int G64FindExit(int type, float *x, float *y, float *z) {
    if (type != 1) {
        return 0;
    }
    *x = 100;
    *y = 200;
    *z = 300;
    return 1;
}
void G64SetExitLock(int on) {
    exitLock = on;
}
void G64SetSurface(int kind, float y) {
    surfaceKind = kind;
    surfaceY = y;
}
void G64SetClone(int k, int p, int delay) {
    cloneAt[k][0] = p + 1;
    cloneAt[k][1] = delay;
}
void G64RemoveClone(int k) {
    cloneAt[k][0] = 0;
}
int G64ClonePosition(int k, float *x, float *y, float *z) {
    if (k < 0 || k >= 64 || cloneAt[k][0] == 0) {
        return 0;
    }
    *x = (float)cloneAt[k][1];
    *y = 0;
    *z = (float)k;
    return 1;
}
int G64GaribTotal(void) {
    return 4;
}
int G64GaribState(int k, float *x, float *y, float *z) {
    if (k < 0 || k >= 4) {
        return -1;
    }
    *x = (float)k * 10;
    *y = 1;
    *z = 2;
    return k != 2;
}
int G64TintGarib(int k, unsigned rgb) {
    if (k < 0 || k >= 4) {
        return 0;
    }
    garibTint[k] = rgb;
    return 1;
}

int G64PlayerHealth(int p) {
    return p == 0 ? health : -100;
}

int G64PlayerLives(int p) {
    return p == 0 ? 5 : -100;
}

/* The game's sine and cosine take their constants from the ROM. These stand in for them here; the test with the
   real game compares the real ones between Linux and Windows (tests/rom/instances.c). */
float port_sinf(float x) {
    return x * 0.5f;
}

float port_cosf(float x) {
    return 1.0f - x * 0.25f;
}

int G64FramesRun(void) {
    return frames;
}

int G64Level(void) {
    return 7;
}

void port_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    printf("    ");
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
}

void port_dma(void *dst, unsigned int devAddr, unsigned int size) {
    (void)devAddr;
    memset(dst, 0, size);
}

static int failed;

/* Runs a script for a number of frames. want: 1 when the script must still run at the end, 0 when it must have
   been stopped. */
static void run(const char *name, const char *script, int count, int want) {
    unsigned int c[4];
    int loaded, active;
    printf("%s\n", name);
    frames = 0;
    place[0] = place[1] = place[2] = 0;
    loaded = G64LuaLoad(script, (unsigned int)strlen(script)) == 0;
    for (frames = 0; frames < count; frames++) {
        G64LuaFrame();
    }
    active = G64LuaActive();
    G64LuaCounts(c);
    printf("    loaded %d, runs %d, x %.3f, high mark %u, in use %u, allocations %u, frees %u\n", loaded, active,
           place[0], c[0], c[1], c[2], c[3]);
    if (active != want) {
        printf("FAIL %s: runs %d, expected %d\n", name, active, want);
        failed++;
    }
    G64LuaReset();
}

int main(void) {
    run("a script moves the glove",
        "function on_frame()\n"
        "  local x, y, z = game.pos(0)\n"
        "  if game.frame() % 10 == 0 then game.place(0, x + 1.5, y, z) end\n"
        "end\n",
        100, 1);

    run("numbers as text",
        "game.log(1 / 3 .. ' ' .. 0.1 + 0.2 .. ' ' .. 2 ^ 0.5 .. ' ' .. 1e300 * 10 .. ' ' .. -(0 / 0) .. ' ' .. 2 ^ 63)\n"
        "game.log(string.format('%.3f %g %5.1f %d %x %e %s %s', 2 / 3, 1e-7, 12.25, 42, 255, 12345.678, 7, 'text'))\n"
        "game.log(tonumber('0.1e-3') .. ' ' .. tonumber('0x10') .. ' ' .. math.sqrt(2) .. ' ' .. 7 // 2 .. ' ' .. 7.5 % 2)\n"
        "game.log((0x1.000000000000080000000001p0 == 1 and 'hex equal ' or 'hex above ') ..\n"
        "         (tonumber('0x1.000000000000080000000001p0') == 1 and 'equal ' or 'above ') .. 0x.8p1 .. ' ' .. 0xA)\n"
        "game.log(0x1p99999999999 .. ' ' .. 0x1p-99999999999 .. ' ' .. 0x1p8000000000 .. ' ' .. 1e99999999999)\n"
        "game.log(math.pi .. ' ' .. math.huge .. ' ' .. math.maxinteger .. ' ' .. 3 ^ 40 .. ' ' .. 2 ^ -3)\n",
        1, 1);

    run("the order of a table's keys",
        "local t, keys = {}, {}\n"
        "for i = 1, 40 do local k = {i}; keys[i] = k; t[k] = i end\n"
        "t[game.log] = 100; t[game.pos] = 200; t.name = 300; t[1.5] = 400; t[true] = 500\n"
        "local s = ''\n"
        "for k, v in pairs(t) do s = s .. v .. ' ' end\n"
        "game.log(s)\n"
        "local a = {}\n"
        "for i = 1, 200 do a[i] = (i * 7919) % 211 end\n"
        "local calls = 0\n"
        "table.sort(a, function(x, y) calls = calls + 1; return x < y end)\n"
        "game.log(a[1] .. ' ' .. a[100] .. ' ' .. a[200] .. ' ' .. calls)\n",
        1, 1);

    run("what the sandbox leaves out",
        "local function no(what, f, ...)\n"
        "  local ok, err = pcall(f, ...)\n"
        "  game.log(what .. ': ' .. (ok and 'ALLOWED' or 'refused'))\n"
        "end\n"
        "local gone = ''\n"
        "for _, n in ipairs({'print', 'tostring', 'load', 'loadfile', 'dofile', 'collectgarbage', 'warn', 'require',\n"
        "                    'io', 'os', 'debug', 'coroutine', 'utf8', 'package'}) do\n"
        "  if _G[n] ~= nil then gone = gone .. n .. ' ' end\n"
        "end\n"
        "for _, n in ipairs({'dump', 'pack', 'unpack', 'packsize', 'match', 'gmatch', 'gsub'}) do\n"
        "  if string[n] ~= nil then gone = gone .. 'string.' .. n .. ' ' end\n"
        "end\n"
        "for _, n in ipairs({'random', 'randomseed', 'tan', 'asin', 'acos', 'atan', 'exp', 'log'}) do\n"
        "  if math[n] ~= nil then gone = gone .. 'math.' .. n .. ' ' end\n"
        "end\n"
        "if table.move ~= nil then gone = gone .. 'table.move ' end\n"
        "game.log('still there: [' .. gone .. ']')\n"
        "no('%p', string.format, '%p', {})\n"
        "no('%a', string.format, '%a', 1.5)\n"
        "no('%q', string.format, '%q', 1.5)\n"
        "no('%s of a table', string.format, '%s', {})\n"
        "no('%5s of a function', string.format, 'a %% %5s', game.log)\n"
        "no('__gc', setmetatable, {}, {__gc = function() end})\n"
        "local third = 0.3\n"
        "no('a power with a fraction', function() return 2 ^ third end)\n"
        "no('insert with a metatable', table.insert, setmetatable({}, {__len = function() return 1e15 end}), 1, 1)\n"
        "local big = {__len = function() return 2 ^ 30 end, __index = rawlen, __newindex = rawlen}\n"
        "no('sort with a metatable', table.sort, setmetatable({}, big))\n"
        "no('concat with a metatable', table.concat, setmetatable({}, big))\n"
        "no('unpack with a metatable', table.unpack, setmetatable({}, big))\n"
        "no('remove with a metatable', table.remove, setmetatable({}, {__len = function() return 1e15 end}), 1)\n"
        "game.log('#' .. string.rep('', 1e15) .. '# ' .. string.rep('ab', 3, '-') .. ' ' .. ('x'):rep(3))\n"
        "game.log('find: ' .. string.find('a.b', '.') .. ' ' .. (string.find('abc', '%a') or 'none'))\n"
        "local t = {}; table.insert(t, 'x'); table.insert(t, 1, 'y'); game.log(table.concat(t, ',') .. table.remove(t))\n",
        1, 1);

    run("what a script reads",
        "local x, y, z = game.ball_pos(0)\n"
        "game.log(x .. ' ' .. y .. ' ' .. z .. ' ' .. game.ball_type(0) .. ' ' .. game.garibs(0) .. ' ' ..\n"
        "         game.health(0) .. ' ' .. game.lives(0) .. ' ' .. game.level())\n"
        "game.log((game.ball_pos(3) == nil and game.ball_type(3) == nil and game.garibs(3) == nil and\n"
        "          game.health(3) == nil and game.lives(3) == nil) and 'an absent player gives nothing' or 'WRONG')\n"
        "game.log(math.sin(1.5) .. ' ' .. math.cos(2) .. ' ' .. (pcall(math.sin, 1e7) and 'ALLOWED' or 'refused') ..\n"
        "         ' ' .. (pcall(math.cos, 0 / 0) and 'ALLOWED' or 'refused'))\n",
        1, 1);

    run("hurting and healing",
        "game.hurt(0); game.hurt(0); local a = game.health(0)\n"
        "game.set_health(0, 3); local b = game.health(0)\n"
        "game.hurt(7); game.set_health(7, 2)\n"
        "game.log(a .. ' ' .. b .. ' ' .. ((pcall(game.set_health, 0, 0) or pcall(game.set_health, 0, 4) or\n"
        "         pcall(game.set_health, 0, 1.5) or pcall(game.hurt, 16)) and 'ALLOWED' or 'refused'))\n",
        1, 1);

    livesGiven = pickupsMade = 0;
    run("lives and pick-ups",
        "game.add_life(0); game.add_life(7)\n"
        "local a = game.spawn_pickup(5, 10, 0, -20); local b = game.spawn_pickup(7, 0, 0, 0)\n"
        "local c = game.spawn_pickup(3, 1, 2, 3, 0)\n"
        "local function yes(v) return v and 'made' or 'not made' end\n"
        "game.log(yes(a) .. ', ' .. yes(b) .. ', ' .. yes(c) .. ', ' ..\n"
        "         ((pcall(game.spawn_pickup, 15, 0, 0, 0) or pcall(game.spawn_pickup, -1, 0, 0, 0) or\n"
        "           pcall(game.spawn_pickup, 5, 0, 0, 0, 30001) or pcall(game.spawn_pickup, 5, 0, 0) or\n"
        "           pcall(game.add_life, 16)) and 'ALLOWED' or 'refused'))\n",
        1, 1);
    if (livesGiven != 1 || pickupsMade != 2) {
        printf("FAIL lives and pick-ups: %d lives and %d pick-ups, expected 1 and 2\n", livesGiven, pickupsMade);
        failed++;
    }

    run("the level's puzzle variables",
        "local a = game.var(7)\n"
        "game.set_var(7, 12); game.set_var(99, -1000000); game.set_var(0, 1000000)\n"
        "game.log(a .. ' ' .. game.var(7) .. ' ' .. game.var(99) .. ' ' .. game.var(0) .. ' ' ..\n"
        "         ((pcall(game.var, 100) or pcall(game.var, -1) or pcall(game.set_var, 100, 1) or\n"
        "           pcall(game.set_var, 1, 1000001) or pcall(game.set_var, 1, 0.5)) and 'ALLOWED' or 'refused'))\n",
        1, 1);

    run("random numbers",
        "local s = ''\n"
        "for i = 1, 8 do s = s .. game.random(6) .. ' ' end\n"
        "for i = 1, 4 do s = s .. game.random(-3, 3) .. ' ' end\n"
        "game.log(s .. game.random() .. ' ' .. game.random(2147483647) .. ' ' .. game.random(5, 5))\n"
        "local low, high, sum = 1, 0, 0\n"
        "for i = 1, 1000 do local r = game.random(); sum = sum + r\n"
        "  if r < low then low = r end; if r > high then high = r end end\n"
        "game.log((low >= 0 and high < 1 and sum > 450 and sum < 550) and 'spread from 0 to 1' or 'WRONG')\n"
        "game.log((pcall(game.random, 0) or pcall(game.random, 3, 2) or pcall(game.random, 1.5) or\n"
        "          pcall(game.random, -2147483648, 0) or pcall(game.random, 1, 2147483648)) and 'ALLOWED' or 'refused')\n",
        1, 1);

    run("players who join and leave",
        "local s = ''\n"
        "function on_join(p) s = s .. 'join ' .. p .. ' at ' .. game.frame() .. ', ' end\n"
        "function on_leave(p) s = s .. 'leave ' .. p .. ' at ' .. game.frame() .. ', ' end\n"
        "function on_frame() if game.frame() == 11 then game.log(s) end end\n",
        12, 1);

    run("an error in on_join ends the script", "function on_join(p) error('no ' .. p) end\n", 3, 0);

    run("the events of a frame share its work",
        "function on_join(p) for i = 1, 1500000 do end end\n"
        "function on_frame() for i = 1, 1500000 do end end\n",
        3, 0);

    run("on_frame behind a metatable is not called",
        "setmetatable(_G, {__index = function(t, k)\n"
        "  if k == 'on_frame' then return function() game.place(0, 99, 0, 0) end end\n"
        "end})\n",
        5, 1);

    run("a script without end is stopped", "function on_frame() while true do end end\n", 3, 0);

    run("a script that catches the stop is stopped",
        "function on_frame()\n"
        "  while true do pcall(function() while true do end end) end\n"
        "end\n",
        3, 0);

    run("a handler that does not end is stopped",
        "function on_frame()\n"
        "  while true do xpcall(function() while true do end end, function() while true do end end) end\n"
        "end\n",
        3, 0);

    run("a script that runs too long at its start does not start", "while true do end\n", 3, 0);

    run("text without end is stopped",
        "function on_frame()\n"
        "  local s = 'x'\n"
        "  while true do pcall(function() s = s .. s end) end\n"
        "end\n",
        3, 0);

    run("a search without end is stopped",
        "local s = string.rep('a', 500000)\n"
        "function on_frame()\n"
        "  for i = 1, 1000 do pcall(string.find, s, 'b') end\n"
        "end\n",
        3, 0);

    run("a script that keeps everything runs out of memory",
        "local all = {}\n"
        "function on_frame()\n"
        "  for i = 1, 2000 do all[#all + 1] = {i, i + 1, i + 2} end\n"
        "end\n",
        200, 0);

    run("blocks that grow reuse the memory",
        "local keep\n"
        "function on_frame()\n"
        "  local t = {}\n"
        "  for i = 1, 100 + game.frame() * 20 do t[i] = i end\n"
        "  keep = t\n"
        "end\n",
        400, 1);

    run("an error ends the script", "function on_frame() error('line one\\nline two \\200 ' .. game.frame()) end\n", 3, 0);

    run("a power in the text that has no exact answer", "local x = 2 ^ 0.3\n", 1, 0);

    run("an error in the text", "function on_frame( end\n", 3, 0);

    run("compiled code is not taken", "\033Lua", 1, 0);

    /* Events from the game's step: the script hears of them at the next frame, in their order. Events of an
       unknown kind or player are dropped, and so are those past the 64th of one step. */
    {
        static const char script[] =
            "local s, n = '', 0\n"
            "function on_garib(p) n = n + 1; if n <= 3 then s = s .. 'garib ' .. p .. ' at ' .. game.frame() .. ', ' end end\n"
            "function on_death(p) s = s .. 'death ' .. p .. ' at ' .. game.frame() .. ', ' end\n"
            "function on_frame() if game.frame() == 3 then game.log(s .. n .. ' garibs') end end\n";
        int i;
        printf("events from the game's step\n");
        frames = 0;
        G64LuaEvent(1, 0);
        G64LuaLoad(script, (unsigned int)strlen(script));
        G64LuaFrame();
        G64LuaEvent(1, 3);
        G64LuaEvent(2, 15);
        G64LuaEvent(0, 0);
        G64LuaEvent(4, 0);
        G64LuaEvent(1, 16);
        G64LuaEvent(1, -1);
        frames = 1;
        G64LuaFrame();
        for (i = 0; i < 100; i++) {
            G64LuaEvent(1, 2);
        }
        frames = 2;
        G64LuaFrame();
        frames = 3;
        G64LuaFrame();
        if (!G64LuaActive()) {
            printf("FAIL events from the game's step: the script stopped\n");
            failed++;
        }
        G64LuaReset();
    }

    /* Text on a player's screen: it shows for its frames and then goes; a new text takes the old one's place. */
    {
        static const char script[] =
            "game.show(0, 'for three frames', 3)\n"
            "game.show(2, 'a line that is much too long for the screen, so the game cuts it to sixty characters')\n"
            "game.show(3, 'tab\\there')\n"
            "function on_frame()\n"
            "  if game.frame() == 5 then game.show(0, 'second') end\n"
            "  if game.frame() == 6 then game.show(0, '') end\n"
            "  if game.frame() == 7 then\n"
            "    game.log((pcall(game.show, 16, 'x') or pcall(game.show, 0, 'x', 0) or pcall(game.show, 0, 'x', 1201)\n"
            "              or pcall(game.show, 0)) and 'ALLOWED' or 'refused')\n"
            "  end\n"
            "end\n";
        printf("text on a player's screen\n");
        frames = 0;
        G64LuaLoad(script, (unsigned int)strlen(script));
        printf("    [%s] [%s] [%s] [%s]\n", G64LuaShown(0), G64LuaShown(1), G64LuaShown(2), G64LuaShown(3));
        for (frames = 0; frames < 8; frames++) {
            G64LuaFrame();
            printf("    frame %d: [%s]\n", frames, G64LuaShown(0));
        }
        printf("    [%s] [%s]\n", G64LuaShown(-1), G64LuaShown(16));
        if (!G64LuaActive()) {
            printf("FAIL text on a player's screen: the script stopped\n");
            failed++;
        }
        G64LuaReset();
        printf("    after the script: [%s]\n", G64LuaShown(2));
    }

    /* The session's values: a script reads the values the game started with, asks for amounts to be added (8 in a
       frame), and hears of a value that comes in. The host's part, which adds, isn't here. */
    {
        static const char script[] =
            "local s = game.session(2) .. ' ' .. game.session(15)\n"
            "s = s .. (game.add_session(0, 1) and ', ASKED AT THE START' or ', no request at the start')\n"
            "function on_session(k) s = s .. ', heard ' .. k .. ' = ' .. game.session(k) end\n"
            "function on_frame()\n"
            "  if game.frame() == 0 then\n"
            "    local ok = 0\n"
            "    for i = 1, 10 do if game.add_session(i, i * 100) then ok = ok + 1 end end\n"
            "    s = s .. ', ' .. ok .. ' asked'\n"
            "  end\n"
            "  if game.frame() == 1 then game.add_session(0, -7) end\n"
            "  if game.frame() == 3 then\n"
            "    game.log(s .. ', ' .. ((pcall(game.session, 16) or pcall(game.session, -1) or\n"
            "             pcall(game.add_session, 16, 1) or pcall(game.add_session, 0, 2 ^ 40) or\n"
            "             pcall(game.add_session, 0, 1.5)) and 'ALLOWED' or 'refused'))\n"
            "  end\n"
            "end\n";
        unsigned values[16] = {0};
        int req[8][2], n, i;
        printf("the session's values\n");
        values[2] = 42;
        values[15] = 0xFFFFFFFFu;
        G64SetScriptSession(values);
        frames = 0;
        G64LuaLoad(script, (unsigned int)strlen(script));
        for (frames = 0; frames < 4; frames++) {
            G64LuaFrame();
            n = G64LuaRequests(req, 8);
            printf("    frame %d: %d requests:", frames, n);
            for (i = 0; i < n; i++) {
                printf(" %d+%d", req[i][0], req[i][1]);
            }
            printf("\n");
            if (frames == 1) {
                G64LuaSetSession(2, 50);
                G64LuaSetSession(16, 1);
                G64LuaSetSession(-1, 1);
            }
        }
        if (!G64LuaActive()) {
            printf("FAIL the session's values: the script stopped\n");
            failed++;
        }
        G64LuaReset();
        memset(values, 0, sizeof values);
        G64SetScriptSession(values);
        printf("    without a script: %d requests\n", G64LuaRequests(req, 8));
    }

    /* The game modes' calls: a kill, a glove that dies, its checkpoint, a new start, the exit and its lock, the
       surface, clones and garibs. The stand-in game keeps what the script set. */
    {
        static const char script[] =
            "local s = ''\n"
            "local function add(v) s = s .. tostring2(v) .. ' ' end\n"
            "function tostring2(v) if v == nil then return 'nil' elseif v == true then return 'yes'\n"
            "  elseif v == false then return 'no' else return '' .. v end end\n"
            "add(game.dying(0)); add(game.kill(0)); add(game.kill(0)); add(game.dying(0)); add(game.dying(3))\n"
            "add(game.kill(3)); add(game.to_start(0)); add(game.to_start(3))\n"
            "local x, y, z = game.checkpoint(0); add(x); add(y); add(z); add(game.checkpoint(3))\n"
            "x, y, z = game.exit_pos(); add(x); add(y); add(z)\n"
            "game.lock_exit(true)\n"
            "game.set_surface('lava', -250.5)\n"
            "game.clone(4, 0, 30); game.clone(63, 2, 599); game.clone(63)\n"
            "add(game.clone_pos(4)); add(game.clone_pos(63)); add(game.clone_pos(0))\n"
            "add(game.garib_count())\n"
            "for k = 0, 4 do local gx, gy, gz, here = game.garib(k); add(gx); add(here) end\n"
            "add(game.tint_garib(1, 0xC040FF)); add(game.tint_garib(9, 0))\n"
            "game.log(s)\n"
            "game.log((pcall(game.kill, 16) or pcall(game.set_surface, 'mud', 0) or pcall(game.set_surface, 'water') or\n"
            "          pcall(game.set_surface, 'water', 1e6) or pcall(game.clone, 64, 0, 10) or\n"
            "          pcall(game.clone, 0, 0, 0) or pcall(game.clone, 0, 0, 600) or pcall(game.clone, 0, 16, 10) or\n"
            "          pcall(game.clone_pos, -1) or pcall(game.garib, -1) or pcall(game.garib, 10000) or\n"
            "          pcall(game.tint_garib, 0, 0x1000000) or pcall(game.tint_garib, 0, -1) or\n"
            "          pcall(game.lock_exit)) and 'ALLOWED' or 'refused')\n";
        printf("calls for game modes\n");
        frames = 0;
        G64LuaLoad(script, (unsigned int)strlen(script));
        printf("    killed %d, to start %d, exit lock %d, surface %d at %.1f, clone 4: player %d after %d, "
               "clone 63: %d, garib 1's color %06X\n",
               killed, toStart, exitLock, surfaceKind, surfaceY, cloneAt[4][0] - 1, cloneAt[4][1], cloneAt[63][0],
               garibTint[1]);
        if (!G64LuaActive() || killed != 1 || toStart != 0 || exitLock != 1 || surfaceKind != 2 ||
            surfaceY != -250.5f || cloneAt[4][0] != 1 || cloneAt[4][1] != 30 || cloneAt[63][0] != 0 ||
            garibTint[1] != 0xC040FF) {
            printf("FAIL calls for game modes\n");
            failed++;
        }
        G64LuaReset();
    }

    printf("%s: %d failures\n", failed ? "FAIL" : "ok", failed);
    return failed != 0;
}
