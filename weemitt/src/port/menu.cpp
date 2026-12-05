/* The in-game menu: a menu bar with category windows, drawn with Dear ImGui over the game's frame. */
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "imgui.h"
#include "backends/imgui_impl_opengl3.h"
#include "backends/imgui_impl_sdl2.h"
extern "C" {
#include "frame.h"
#include "../gfx/gfx.h"
}
#include "log.h"
#include "menu.h"
#include "record.h"
#include "settings.h"
#ifdef PORT_STUDIO
#include "studio.h"
#ifdef PORT_STUDIO
extern "C" {
#include "../../../src/client/netplay.h"
}
#include "g64launcher.h"
#include "../game/g64models.h"
#include "../game/g64title.h"
#endif
#endif

namespace {

bool menuOpen;
bool settingsDirty;
SDL_Window *gameWindow;
Settings *cfg;
char cfgPath[512];

struct Windows {
    bool graphics, audio, controls, enhancements, cheats, developer, log, studioLevel;
    /* g64coopdx: the online game's player list and chat, and the player's own choices. */
    bool players, chat, player, onlineCheats;
} win;

/* Rebinding: which input and key slot wait for a key press (-1: none). */
int rebindInput = -1;
int rebindSlot;
bool rebindPad;  /* the wait is for a controller button, not a key */

/* Developer, frame step keys: which of them waits for a key press (0: none, 1: pause, 2: step). */
int rebindDev;

/* Hidden test option: WEEMITT_MENU_TEST=N opens the menu with every window after N frames, saves the next frame to
   weemitt-menu.ppm (or the file named by WEEMITT_MENU_SHOT) and quits. */
long testFrames = -1;
long frameCount;

void save_settings() {
    if (settingsDirty) {
        settingsDirty = false;
        if (settings_save(cfg, cfgPath) != 0) {
            fprintf(stderr, "weemitt: cannot write %s\n", cfgPath);
        }
    }
}

/* g64coopdx: the chat key's line (quickChat), whether it has had the keyboard yet, and a typed letter of the chat
   key that must not go into it. */
bool quickChat, quickFocused, skipText;
/* g64coopdx: Leave was clicked once in the Online game menu: it asks once more. */
bool leaveAsked;
/* g64coopdx: the menu offers Leave while solo runs, and the player chose it (menu_take_leave). */
bool soloOffer, soloLeave;
/* g64coopdx: the Chat window was on show in the last frame of the open menu. */
bool chatWasOpen;

/* The keys that were down when a line of text let go of the keyboard, up to HELD_KEYS of them: the Enter that sent
   a chat line, the Escape that closed it. Each gives the game nothing until it is let go (menu_takes_keys): Enter is
   Start by default, and would open the pause menu. */
#define HELD_KEYS 16
static int heldKeys[HELD_KEYS];
static int heldCount;

static void hold_back_keys() {
    int n = 0;
    const Uint8 *k = SDL_GetKeyboardState(&n);
    heldCount = 0;
    for (int sc = 0; sc < n && heldCount < HELD_KEYS; sc++) {
        if (k[sc]) {
            heldKeys[heldCount++] = sc;
        }
    }
}

/* True while one of those keys is still down. A key that was let go is forgotten. */
static bool keys_held_back() {
    int n = 0, kept = 0;
    const Uint8 *k = SDL_GetKeyboardState(&n);
    for (int i = 0; i < heldCount; i++) {
        if (heldKeys[i] < n && k[heldKeys[i]]) {
            heldKeys[kept++] = heldKeys[i];
        }
    }
    heldCount = kept;
    return kept > 0;
}

void set_open(bool open) {
    /* A test: G64_TEST_MENU_LOG=1 says in the log when the menu opens and closes (tests/rom/startscreen.py). */
    if (open != menuOpen && getenv("G64_TEST_MENU_LOG")) {
        plog_printf("menu test: the menu is %s", open ? "open" : "closed");
    }
    if (!open && menuOpen) {
        /* A menu that closes while a text line has the keyboard: the keys that are down stay away from the game. */
        if (menu_takes_keys()) {
            hold_back_keys();
        }
        /* The closed menu gets no key events: the keys that are down now would stay down for it, and a line that
           opens later would take the Enter that is long let go as held. Every key counts as let go. */
        if (ImGui::GetCurrentContext() != NULL) {
            ImGui::GetIO().ClearEventsQueue();
            ImGui::GetIO().ClearInputKeys();
        }
    }
    menuOpen = open;
    if (!open) {
        quickChat = false;
        chatWasOpen = false;
        leaveAsked = false;
    }
    rebindDev = 0;
    rebindInput = -1;
    rebindPad = false;
    if (!open) {
        save_settings();
    }
}

void bind_key(int input, int slot, int scancode) {
    int i, s;

    /* A key does one thing: take it away from any other input. */
    for (i = 0; i < IN_COUNT; i++) {
        for (s = 0; s < KEY_SLOTS; s++) {
            if (cfg->keys[i][s] == scancode) {
                cfg->keys[i][s] = 0;
            }
        }
    }
    cfg->keys[input][slot] = scancode;
    settingsDirty = true;
}

void placeholder(const char *label, const char *note = "Coming later") {
    ImGui::BeginDisabled();
    bool off = false;
    ImGui::Checkbox(label, &off);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("%s", note);
    }
}

void placeholder_slider(const char *label, int value, int lo, int hi) {
    ImGui::BeginDisabled();
    ImGui::SliderInt(label, &value, lo, hi);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("Coming later");
    }
}

/* The Graphics window's picture options. The renderer takes them from the settings each frame (platform.c). */
void image_options() {
    static const char *const filters[] = {"N64 (three-point)", "Bilinear", "Nearest"};
    static const char *const wides[] = {"Off (4:3 with bars)", "Stretch", "Extend view (Hor+)"};
    const int maxSamples = gfx_max_samples();
    int scale = cfg->renderScale;
    char text[40];

    if (ImGui::SliderInt("Resolution scale", &scale, RENDER_SCALE_MIN, RENDER_SCALE_MAX, "%d%%",
                         ImGuiSliderFlags_AlwaysClamp)) {
        cfg->renderScale = scale;
        settingsDirty = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("The 3D picture is drawn at this share of the window's size, then scaled to the window.\n"
                          "Above 100%% it is smoother when scaled down. Below 100%% it is faster. Very large values\n"
                          "need much video memory: the renderer lowers the anti-aliasing when the GPU refuses.");
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Reset##scale")) {
        cfg->renderScale = RENDER_SCALE_DEFAULT;
        settingsDirty = true;
    }

    snprintf(text, sizeof(text), cfg->msaa ? "%dx" : "Off", cfg->msaa);
    ImGui::SetNextItemWidth(120.0f);
    if (ImGui::BeginCombo("Anti-aliasing (MSAA)", text)) {
        static const int levels[] = {0, 2, 4, 8};

        for (int i = 0; i < 4; i++) {
            bool usable = levels[i] == 0 || levels[i] <= maxSamples;

            snprintf(text, sizeof(text), levels[i] ? "%dx" : "Off", levels[i]);
            if (!usable) {
                ImGui::BeginDisabled();
            }
            if (ImGui::Selectable(text, cfg->msaa == levels[i])) {
                cfg->msaa = levels[i];
                settingsDirty = true;
            }
            if (!usable) {
                ImGui::EndDisabled();
            }
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Smooths the edges of polygons. Up to %dx on this GPU.\n"
                          "Cut-out textures (leaves, fences) keep their N64 edges: only polygon edges are smoothed.",
                          maxSamples);
    }

    ImGui::SetNextItemWidth(200.0f);
    if (ImGui::Combo("Texture filtering", &cfg->texFilter, filters, 3)) {
        settingsDirty = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("N64: the console's three-point filter, which is the original look.\n"
                          "Bilinear: the usual four-point filter. Nearest: no filtering, sharp texels.");
    }

    ImGui::SetNextItemWidth(200.0f);
    if (ImGui::Combo("Widescreen", &cfg->widescreen, wides, 3)) {
        settingsDirty = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Off: the picture keeps its 4:3 shape with bars at the sides.\n"
                          "Stretch: the 4:3 picture is stretched over the window.\n"
                          "Extend view: the 3D view widens to the window's shape. The HUD, menus and\n"
                          "texture rectangles stay 4:3 in the middle. The game still skips objects that lie\n"
                          "outside its own 4:3 view, so some pop in and out at the sides.");
    }
}

void graphics_window() {
    if (!ImGui::Begin("Graphics", &win.graphics, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::End();
        return;
    }
    ImGui::SeparatorText("Frame rate");
    {
        static const char *const modes[] = {"Smooth (frame-rate independent)", "Original (interpolated)"};
        int mode = cfg->physicsMode == PHYSICS_ORIGINAL ? 1 : 0;

        ImGui::SetNextItemWidth(260.0f);
        if (ImGui::Combo("Physics", &mode, modes, 2)) {
            cfg->physicsMode = mode ? PHYSICS_ORIGINAL : PHYSICS_SMOOTH;
            settingsDirty = true;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Smooth: the game logic runs in short steps, once per drawn frame.\n"
                              "Original: the logic runs as on the N64, 20 steps a second in a level and 30 in a menu\n"
                              "(glitches that need whole steps, such as wall clips, work). The picture is drawn at the\n"
                              "frame rate below and blends the two latest steps. This adds up to one step of delay.");
        }
    }
    bool full = port_fullscreen() != 0;
    if (ImGui::Checkbox("Full screen", &full)) {
        port_set_fullscreen(full);
    }
    bool vsync = cfg->vsync != 0;
    if (ImGui::Checkbox("VSync", &vsync)) {
        cfg->vsync = vsync;
        SDL_GL_SetSwapInterval(vsync ? 1 : 0);
        settingsDirty = true;
    }
    /* The slider runs from the lowest limit to one step past the highest, which stands for no limit. */
    int fps = cfg->maxFps > 0 ? cfg->maxFps : FPS_LIMIT_MAX + 1;
    ImGui::SetNextItemWidth(200.0f);
    if (ImGui::SliderInt("Frame rate limit", &fps, FPS_LIMIT_MIN, FPS_LIMIT_MAX + 1,
                         fps > FPS_LIMIT_MAX ? "Unlimited" : "%d FPS", ImGuiSliderFlags_AlwaysClamp)) {
        cfg->maxFps = fps > FPS_LIMIT_MAX ? 0 : fps;
        settingsDirty = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("The picture is drawn at this rate with either Physics choice.\n"
                          "Smooth: the logic follows any rate from 20 to 240 FPS. Levels originally ran at 20 frames a\n"
                          "second, menus at 30. Unlimited stops at 10 times that rate (200 in a level, 300 in a menu).\n"
                          "Original: Unlimited stops at 1000 FPS.");
    }
    ImGui::SeparatorText("Image");
    image_options();
    ImGui::End();
}

void audio_window() {
    if (!ImGui::Begin("Audio", &win.audio, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::End();
        return;
    }
    int volume = cfg->volume;
    if (ImGui::SliderInt("Master volume", &volume, 0, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp)) {
        cfg->volume = volume;
        settingsDirty = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("100%% is the game's own level.");
    }
    int music = cfg->musicVolume;
    if (ImGui::SliderInt("Music volume", &music, 0, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp)) {
        cfg->musicVolume = music;
        settingsDirty = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("The songs, as a share of Master volume. 100%% is the game's own balance.");
    }
    int effects = cfg->effectsVolume;
    if (ImGui::SliderInt("Effects volume", &effects, 0, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp)) {
        cfg->effectsVolume = effects;
        settingsDirty = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("The sound effects, as a share of Master volume. 100%% is the game's own balance.");
    }
#ifdef PORT_STUDIO
    /* g64coopdx: the start screen's music (soundout.h): the original (1) or none (2). */
    {
        static const char *const choices[2] = {"Original", "Off"};
        int now = port_menu_music() == 2 ? 1 : 0;
        ImGui::SetNextItemWidth(160.0f);
        if (ImGui::BeginCombo("Menu music", choices[now])) {
            for (int i = 0; i < 2; i++) {
                if (ImGui::Selectable(choices[i], i == now)) {
                    port_set_menu_music(i + 1);
                }
            }
            ImGui::EndCombo();
        }
    }
#endif
    bool mute = cfg->muteUnfocused != 0;
    if (ImGui::Checkbox("Mute when the window loses focus", &mute)) {
        cfg->muteUnfocused = mute;
        settingsDirty = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("The game keeps running. Only the sound is silent while another window is active.");
    }
    ImGui::End();
}

void key_button(int input, int slot) {
    char label[64];
    int key = cfg->keys[input][slot];
    bool waiting = rebindInput == input && rebindSlot == slot;

    snprintf(label, sizeof(label), "%s##%d_%d", waiting ? "Press a key..." : key > 0 ? SDL_GetScancodeName((SDL_Scancode)key) : "(none)",
             input, slot);
    if (ImGui::Button(label, ImVec2(130.0f, 0.0f))) {
        rebindInput = input;
        rebindSlot = slot;
        rebindPad = false;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Click, then press a key. Escape cancels. Right-click clears the key.");
    }
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
        cfg->keys[input][slot] = 0;
        settingsDirty = true;
        rebindInput = -1;
    }
}

void bind_joy(int input, int slot, int code) {
    /* A joystick control does one thing: take it away from any other input. */
    for (int i = 0; i < IN_COUNT; i++) {
        for (int s = 0; s < KEY_SLOTS; s++) {
            if (cfg->joys[i][s] == code) {
                cfg->joys[i][s] = 0;
            }
        }
    }
    cfg->joys[input][slot] = code;
    settingsDirty = true;
}

void bind_pad(int input, int slot, int code) {
    /* A controller button does one thing: take it away from any other input. */
    for (int i = 0; i < IN_COUNT; i++) {
        for (int s = 0; s < KEY_SLOTS; s++) {
            if (cfg->pads[i][s] == code) {
                cfg->pads[i][s] = 0;
            }
        }
    }
    cfg->pads[input][slot] = code;
    settingsDirty = true;
}

void pad_button(int input, int slot, bool joy) {
    char label[64];
    int (*binds)[KEY_SLOTS] = joy ? cfg->joys : cfg->pads;
    int code = binds[input][slot];
    bool waiting = rebindPad && rebindInput == input && rebindSlot == slot;

    snprintf(label, sizeof(label), "%s##p%d_%d", waiting ? "Press a button..." : joy ? settings_joy_name(code) : settings_pad_name(code), input, slot);
    if (ImGui::Button(label, ImVec2(150.0f, 0.0f))) {
        rebindInput = input;
        rebindSlot = slot;
        rebindPad = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip(joy ? "Click, then press a button, move a stick or axis, or press the hat.\n"
                                "Escape cancels. Right-click clears the binding."
                              : "Click, then press a controller button or move a trigger or stick.\n"
                                "Escape cancels. Right-click clears the binding.");
    }
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
        binds[input][slot] = 0;
        settingsDirty = true;
        rebindInput = -1;
    }
}

void input_groups(bool pad, bool joy = false) {
    static const struct { const char *title; int first, last; } groups[] = {
        {"Buttons", IN_A, IN_R},
        {"C buttons", IN_CUP, IN_CRIGHT},
        {"D-pad", IN_DUP, IN_DRIGHT},
        {"Control stick", IN_STICK_UP, IN_STICK_RIGHT},
    };
    for (const auto &g : groups) {
        ImGui::SeparatorText(pad && g.first == IN_STICK_UP ? (joy ? "Control stick (extra, axes 0 and 1 are analog)" : "Control stick (extra, the left stick is analog)") : g.title);
        if (ImGui::BeginTable(g.title, 3, ImGuiTableFlags_SizingFixedFit)) {
            ImGui::TableSetupColumn("input", ImGuiTableColumnFlags_WidthFixed, 90.0f);
            for (int i = g.first; i <= g.last; i++) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(settings_input_name(i));
                for (int s = 0; s < KEY_SLOTS; s++) {
                    ImGui::TableNextColumn();
                    if (pad) {
                        pad_button(i, s, joy);
                    } else {
                        key_button(i, s);
                    }
                }
            }
            ImGui::EndTable();
        }
    }
}

void controls_window() {
    if (!ImGui::Begin("Controls", &win.controls, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::End();
        return;
    }
    if (ImGui::BeginTabBar("controls_tabs")) {
        if (ImGui::BeginTabItem("Keyboard")) {
            ImGui::TextUnformatted("Each input has two keys.");
            if (ImGui::Button("Reset to defaults")) {
                settings_default_keys(cfg);
                rebindInput = -1;
                settingsDirty = true;
            }
            input_groups(false);
            ImGui::EndTabItem();
        }
        /* WEEMITT_MENU_TAB=controller (test option) opens the window on this tab. */
        const char *tab = getenv("WEEMITT_MENU_TAB");
        bool pick = testFrames >= 0 && frameCount == testFrames && tab && !strcmp(tab, "controller");

        if (ImGui::BeginTabItem("Controller", NULL, pick ? ImGuiTabItemFlags_SetSelected : 0)) {
            char devName[128];
            int kind = port_input_device(devName, sizeof(devName));
            bool joy = kind == PORT_DEVICE_JOYSTICK;

            if (kind == PORT_DEVICE_NONE) {
                ImGui::TextUnformatted("Device: none connected");
            } else {
                ImGui::Text("Device: %s", devName);
                ImGui::Text("Type: %s", joy ? "Joystick (no SDL mapping)" : "Game controller");
            }
            ImGui::TextUnformatted(joy ? "Each input has two bindings. Axes 0 and 1 move the glove."
                                       : "Each input has two bindings. The left stick moves the glove.");
            if (ImGui::Button("Reset to defaults")) {
                settings_default_pads(cfg);
                settings_default_joys(cfg);
                cfg->stickDead = STICK_DEAD_DEFAULT;
                cfg->stickRange = STICK_RANGE_DEFAULT;
                rebindInput = -1;
                settingsDirty = true;
            }
            ImGui::SeparatorText(joy ? "Stick (axes 0 and 1)" : "Left stick");
            ImGui::SetNextItemWidth(200.0f);
            if (ImGui::SliderInt("Dead zone", &cfg->stickDead, 0, 50, "%d%%", ImGuiSliderFlags_AlwaysClamp)) {
                settingsDirty = true;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("How far the stick must move before the glove moves.");
            }
            ImGui::SetNextItemWidth(200.0f);
            if (ImGui::SliderInt("Full tilt at", &cfg->stickRange, 50, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp)) {
                settingsDirty = true;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("How far the stick must move to reach the N64 stick's full range.\n"
                                  "Lower it if your stick does not reach the rim.");
            }
            input_groups(true, joy);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}

void enhancements_window() {
    if (!ImGui::Begin("Enhancements", &win.enhancements, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::End();
        return;
    }
    ImGui::TextUnformatted("The game draws at any frame rate. Graphics, Physics chooses how its logic runs.");
    ImGui::Separator();
    bool easy = cfg->easyBall != 0;
    if (ImGui::Checkbox("Easy ball controls", &easy)) {
        cfg->easyBall = easy;
        port_set_easy_ball(easy);
        settingsDirty = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("The N64 game reverses the stick while the glove stands on the ball, except on Easy.\n"
                          "With this on, every difficulty steers the ball the way Easy does.");
    }
    bool ballworld = cfg->ballworld != 0;
    if (ImGui::Checkbox("Ballworld", &ballworld)) {
        cfg->ballworld = ballworld;
        port_set_ballworld(ballworld);
        settingsDirty = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Play every level as the ball alone.");
    }
    if (port_save_locked) {
        ImGui::TextDisabled("Playing with the other save file's mode: progress is not saved until you restart.");
    } else if (ballworld != (port_save_ballworld != 0)) {
        ImGui::TextDisabled("Takes effect at the next level. Saves follow it at the next start.");
    }
    float follow = cfg->cameraFollow;
    if (ImGui::SliderFloat("Camera follow speed", &follow, 1.0f, 3.0f, "%.1fx", ImGuiSliderFlags_AlwaysClamp)) {
        cfg->cameraFollow = follow;
        port_set_camera_follow(follow);
        settingsDirty = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("How fast the camera catches up with the glove and turns behind it.\n"
                          "1.0x is the original game.");
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset##camfollow")) {
        cfg->cameraFollow = 1.0f;
        port_set_camera_follow(1.0f);
        settingsDirty = true;
    }
    bool skip = cfg->skipIntro != 0;
    if (ImGui::Checkbox("Skip intro videos", &skip)) {
        cfg->skipIntro = skip;
        port_set_skip_intro(skip);
        settingsDirty = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("At start-up, skips the logo scene and the fly-through and goes to the title menu,\n"
                          "as a press of Start would. It acts on the next start. The Space demo has neither scene.");
    }
    ImGui::End();
}

/* One cheat option: the box shows the game's cheat bits as they are now, so a change in the pause menu shows here.
   A click turns the cheats on or off at once and keeps them on in later levels. locked holds the box on. */
void cheat_box(const char *label, int firstBit, int bits, int *setting, const char *tip, bool locked = false) {
    unsigned long now = (unsigned long)port_get_cheat_bits();
    unsigned long mask = (unsigned long)bits << firstBit;
    bool on = locked || (now & mask) == mask;

    if (locked) {
        ImGui::BeginDisabled();
    }
    if (ImGui::Checkbox(label, &on)) {
        for (int i = 0; i < 32; i++) {
            if ((mask >> i) & 1) {
                port_set_cheat_bit(i, on);
            }
        }
        *setting = on;
        settingsDirty = true;
    }
    if (locked) {
        ImGui::EndDisabled();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("%s", tip);
    }
}

/* The names of the levels that "Go to level" starts: the game's level numbers 0 to 41. */
const char *const levelNames[] = {
    "Hub 1", "Hub 2", "Hub 3", "Hub 4", "Hub 5", "Hub 6", "Hub 7", "Hub 8", "Cave", "Assault course",
    "Atlantis 1", "Atlantis 2", "Atlantis 3", "Atlantis boss", "Atlantis bonus",
    "Carnival 1", "Carnival 2", "Carnival 3", "Carnival boss", "Carnival bonus",
    "Pirates 1", "Pirates 2", "Pirates 3", "Pirates boss", "Pirates bonus",
    "Prehistoric 1", "Prehistoric 2", "Prehistoric 3", "Prehistoric boss", "Prehistoric bonus",
    "Fear 1", "Fear 2", "Fear 3", "Fear boss", "Fear bonus",
    "Space 1", "Space 2", "Space 3", "Space boss 1", "Space boss 2 (cut scene)", "Space boss 3", "Space bonus",
};

#ifdef PORT_STUDIO
/* The studio bar: the timeline and its controls, at the bottom of the window. */
void studio_bar() {
    StudioInfo in;
    ImVec2 ds = ImGui::GetIO().DisplaySize;
    char text[160];
    int frame;
    int length;

    studio_info(&in);
    frame = (int)in.frame;
    length = (int)(in.length > 0 ? in.length : 1);
    ImGui::SetNextWindowPos(ImVec2(8.0f, ds.y - 104.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(ds.x - 16.0f, 96.0f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.8f);
    ImGui::Begin("Studio", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::SliderInt("##timeline", &frame, 0, length, "frame %d")) {
        studio_request_seek(frame);
    }
    if (ImGui::Button("|<")) {
        studio_request_seek(0);
    }
    ImGui::SameLine();
    if (ImGui::Button("<<")) {
        studio_request_seek(in.frame - 20);
    }
    ImGui::SameLine();
    if (ImGui::Button("<")) {
        studio_request_seek(in.frame - 1);
    }
    ImGui::SameLine();
    if (ImGui::Button(in.paused ? "Play on from here" : "Pause")) {
        studio_set_paused(!in.paused);
    }
    ImGui::SameLine();
    if (ImGui::Button(">")) {
        studio_step_forward();
    }
    ImGui::SameLine();
    if (ImGui::Button(">>")) {
        studio_request_seek(in.frame + 20);
    }
    ImGui::SameLine();
    if (ImGui::Button(">|")) {
        studio_request_seek(in.length);
    }
    ImGui::SameLine();
    if (in.frame >= in.length) {
        ImGui::BeginDisabled();
    }
    if (ImGui::Button("Play the recording")) {
        studio_play_recording();
    }
    if (in.frame >= in.length) {
        ImGui::EndDisabled();
    }
    ImGui::SameLine();
    snprintf(text, sizeof(text), "Frame %ld of %ld (%.2f s). %ld saved states, %.0f MB.", in.frame, in.length,
             in.frame * port_game_retraces() / 60.0, in.states, in.megabytes);
    ImGui::TextUnformatted(text);
    ImGui::TextDisabled("%s", in.paused ? studio_controls_help() : "All C buttons together: pause.");
    ImGui::End();
}

/* The points and the search: a window at the top right while the studio bar shows. */
void studio_search_window() {
    static float radius = 40.0f;
    static int workers = 0;
    static int limits = 2;
    static const char *const limitNames[] = {"none", "loose", "strict"};
    const StudioPoint *points;
    int npoints = studio_points(&points);
    long start = studio_start_frame();
    StudioSearchInfo si;
    StudioInfo in;
    ImVec2 ds = ImGui::GetIO().DisplaySize;
    int i;

    studio_info(&in);
    studio_search_info(&si);
    ImGui::SetNextWindowPos(ImVec2(ds.x - 360.0f, menuOpen ? 30.0f : 8.0f), ImGuiCond_FirstUseEver);
    ImGui::Begin("Points and search", NULL, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize);
    if (ImGui::Button("Start here")) {
        studio_mark_start();
    }
    ImGui::SameLine();
    if (start >= 0) {
        ImGui::Text("Start: frame %ld", start);
    } else {
        ImGui::TextDisabled("No start point");
    }
    ImGui::SetNextItemWidth(120.0f);
    ImGui::SliderFloat("radius", &radius, 5.0f, 300.0f, "%.0f");
    if (ImGui::Button("Point: glove here")) {
        studio_add_place(0, radius);
    }
    ImGui::SameLine();
    if (ImGui::Button("Point: ball here")) {
        studio_add_place(1, radius);
    }
    if (ImGui::Button("Point: the level is done")) {
        studio_add_level_end();
    }
    for (i = 0; i < npoints; i++) {
        ImGui::PushID(i);
        if (ImGui::SmallButton("x")) {
            studio_remove_point(i);
        }
        ImGui::SameLine();
        if (points[i].place) {
            ImGui::Text("%s %d: %s at %.0f %.0f %.0f, radius %.0f (frame %ld)", i + 1 == npoints ? "End" : "Point", i + 1,
                        points[i].ofBall ? "ball" : "glove", points[i].at[0], points[i].at[1], points[i].at[2],
                        points[i].radius, points[i].frame);
        } else {
            ImGui::Text("%s %d: the level is done (frame %ld)", i + 1 == npoints ? "End" : "Point", i + 1,
                        points[i].frame);
        }
        ImGui::PopID();
    }
    ImGui::Separator();
    ImGui::SetNextItemWidth(120.0f);
    ImGui::SliderInt("workers (0: all)", &workers, 0, 32);
    ImGui::SetNextItemWidth(120.0f);
    ImGui::Combo("input limits", &limits, limitNames, 3);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("What a runner can play.\nnone: any input on any frame.\nloose: presses and gaps of at least 2 "
                          "frames, the stick changes by at most 96 a frame.\nstrict: at least 3 frames, at most 48 a "
                          "frame.");
    }
    if (!si.running) {
        if (ImGui::Button("Search")) {
            studio_start_search(workers, 0.0, limitNames[limits]);
        }
    } else if (ImGui::Button("Stop the search")) {
        studio_stop_search();
    }
    if (si.message[0]) {
        ImGui::TextWrapped("%s", si.message);
    }
    if (si.haveBest) {
        if (si.bestFrame >= 0) {
            long bestCost = si.bestFrame + (long)si.bestLoads * STUDIO_LOAD_FRAMES;

            ImGui::Text("Best: the end at frame %ld", si.bestFrame);
            if (si.bestLoads > 0) {
                ImGui::SameLine();
                ImGui::Text("after %d load%s (%ld with the loads)", si.bestLoads, si.bestLoads == 1 ? "" : "s",
                            bestCost);
            }
            if (si.firstFrame >= 0) {
                long firstCost = si.firstFrame + (long)si.firstLoads * STUDIO_LOAD_FRAMES;

                ImGui::Text("First result: %ld, %+ld frames with the loads", firstCost, bestCost - firstCost);
            }
        } else {
            ImGui::Text("Not reached yet (progress %.1f)", si.progress);
        }
        if (ImGui::Button("Take the result")) {
            studio_take_result();
        }
        ImGui::SameLine();
    } else if (si.running) {
        ImGui::TextDisabled("Searching...");
    }
    if (studio_can_undo_take() && ImGui::Button("Undo the take")) {
        studio_undo_take();
    }
    if (si.folder[0]) {
        ImGui::TextDisabled("%s", si.folder);
    }
    (void)in;
    ImGui::End();
}

void studio_level_window() {
    static int levelPick = 0;
    bool canGo = port_goto_possible() != 0;

    if (!ImGui::Begin("Start a level", &win.studioLevel, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::End();
        return;
    }
    ImGui::TextWrapped("The level starts at once, as the level select does (medium difficulty, save slot 6). "
                       "The timeline starts again from there.");
    ImGui::SetNextItemWidth(200.0f);
    ImGui::Combo("Level", &levelPick, levelNames, (int)(sizeof(levelNames) / sizeof(levelNames[0])), 12);
    ImGui::SameLine();
    if (!canGo) {
        ImGui::BeginDisabled();
    }
    if (ImGui::Button("Start")) {
        studio_goto_level(levelPick);
    }
    if (!canGo) {
        ImGui::EndDisabled();
    }
    if (!canGo) {
        ImGui::TextDisabled("This works in a level and in the title menu.");
    }
    ImGui::End();
}
#endif


void cheats_window() {
    if (!ImGui::Begin("Cheats", &win.cheats, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::End();
        return;
    }
    bool demo = port_space_demo() != 0;

    ImGui::TextUnformatted("These use the game's own cheats.");
    bool pauseList = cfg->pauseCheats != 0;
    if (ImGui::Checkbox("Cheat list in the pause menu (R or Z)", &pauseList)) {
        cfg->pauseCheats = pauseList;
        port_set_pause_cheats(pauseList);
        settingsDirty = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("In the game's pause menu, R or Z opens a list of all the cheats to switch with A.\n"
                          "Off: R and Z do nothing there, as in the original game.");
    }
    ImGui::Separator();
    cheat_box("Infinite lives", 3, 1, &cfg->infiniteLives,
              demo ? "The Space demo keeps this on." : "The game's INFINITE LIVES cheat: losing a life costs nothing.", demo);
    cheat_box("Infinite health", 6, 1, &cfg->infiniteHealth,
              "The game's INFINITE ENERGY cheat: hits do not take hearts. Falls, drowning and crushing still kill.");
    cheat_box("Unlock all levels", 24, 3, &cfg->unlockAll,
              "The game's OPEN PORTALS and OPEN LEVELS cheats: every portal and bonus level in the hub is open.\n"
              "The save is not changed.");
    cheat_box("Level select", 23, 1, &cfg->levelSelect,
              "The game's LEVEL SELECT cheat: the title menu shows the level select.");
    ImGui::SeparatorText("Go to level");
    static int levelPick = 0;
    ImGui::SetNextItemWidth(200.0f);
    ImGui::Combo("Level", &levelPick, levelNames, (int)(sizeof(levelNames) / sizeof(levelNames[0])), 12);
    ImGui::SameLine();
    bool canGo = port_goto_possible() != 0;
    if (!canGo) {
        ImGui::BeginDisabled();
    }
    if (ImGui::Button("Go")) {
        port_goto_level(levelPick);
    }
    if (!canGo) {
        ImGui::EndDisabled();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("Starts the level at once, as the level select does (medium difficulty, save slot 6).\n"
                          "The current level is left without saving. Your save slots are not used.\n"
                          "It works in a level and in the title menu, not in the Space demo.");
    }
    ImGui::End();
}

bool showFps;

/* The name of a key for the Developer window ("(none)" for 0). */
const char *key_name(int scancode) {
    const char *name = scancode > 0 ? SDL_GetScancodeName((SDL_Scancode)scancode) : NULL;

    return name != NULL && name[0] != 0 ? name : "(none)";
}

void dev_key_button(const char *label, int which, int *key) {
    char text[64];

    snprintf(text, sizeof(text), "%s##devkey%d", rebindDev == which ? "Press a key..." : key_name(*key), which);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(90.0f);
    if (ImGui::Button(text, ImVec2(130.0f, 0.0f))) {
        rebindDev = which;
        rebindInput = -1;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Click, then press a key. Escape cancels. Right-click clears the key.");
    }
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
        *key = 0;
        settingsDirty = true;
        rebindDev = 0;
    }
}

/* One debug action: a button that puts the debug control's input into pad[4] for the next game frames. The game's
   own code then does the work. */
void debug_action_button(const char *label, int action, const char *tip, bool inLevel) {
    bool ok = inLevel && !port_debug_busy();

    ImGui::BeginDisabled(!ok);
    if (ImGui::Button(label)) {
        port_debug_action(action);
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("%s%s", tip, inLevel ? "" : "\nOnly in a level.");
    }
}

/* The debug keys of one or two inputs as "5" or "9 / 0". */
void debug_keys(char *out, int size, int a, int b = -1) {
    if (b < 0) {
        snprintf(out, size, "%s", settings_scancode_name(settings_debug_key(a)));
    } else {
        snprintf(out, size, "%s / %s", settings_scancode_name(settings_debug_key(a)), settings_scancode_name(settings_debug_key(b)));
    }
}

/* Developer, Game debug: the debug code that the retail game still holds (docs/menu.md). */
void game_debug_section() {
    static const char *const padChoices[] = {"Off", "Second controller", "Keyboard (debug keys)"};
    static const char *const playbackNames[] = {"Off", "Record", "Play back"};
    char devName[128];
    long autoPlay = port_debug_autoplayback();
    long timerMode = port_debug_timer_mode();
    bool inLevel = port_debug_in_level() != 0;
    bool onTitle = port_debug_on_title() != 0;
    bool openWarning = false;

    /* The section is closed until opened; a menu test (WEEMITT_MENU_TEST) opens it. */
    if (testFrames >= 0) {
        ImGui::SetNextItemOpen(true, ImGuiCond_Once);
    }
    if (!ImGui::CollapsingHeader("Game debug")) {
        return;
    }
    ImGui::TextWrapped("The game still holds the team's debug code. It reads a fifth controller, pad[4], that the "
                       "retail game never fills. Nothing here changes the game while the debug controller is Off "
                       "and no button below is used.");
    ImGui::SetNextItemWidth(220.0f);
    ImGui::Combo("Debug controller", &cfg->debugPad, padChoices, 3);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("What fills pad[4], once per game frame, in the same read as controller 1.\n"
                          "Second controller: the second game controller or joystick, with the bindings of the first.\n"
                          "Keyboard: the debug keys in the table below (the menu must be closed).\n"
                          "Not saved: the controller is Off at every start.");
    }
    if (cfg->debugPad == DEBUGPAD_SECOND) {
        int kind = port_debug_device(devName, sizeof(devName));

        if (kind == PORT_DEVICE_NONE) {
            ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "No second controller found. Plug one in.");
        } else {
            ImGui::TextDisabled("Using %s", devName);
        }
    } else if (cfg->debugPad == DEBUGPAD_KEYBOARD) {
        ImGui::TextDisabled("Close the menu (Escape) to use the debug keys.");
    }
    ImGui::TextDisabled("The debug pad is not part of an input recording (.rec).");

    if (testFrames >= 0) {
        ImGui::SetNextItemOpen(true, ImGuiCond_Once);
    }
    if (ImGui::TreeNode("Debug controls")) {
        if (ImGui::BeginTable("debugcontrols", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
            struct Row {
                const char *input;
                int a, b;
                const char *effect;
            };
            const Row rows[] = {
                {"C-left, C-right", IN_CLEFT, IN_CRIGHT, "Move Glover (and the ball, if he holds it) to the previous or next platform."},
                {"L", IN_L, -1, "Mark every level and every garib as done in the current save slot. The game may save this."},
                {"Z", IN_Z, -1, "Cycle the timing bars: off, mode 1, mode 2 (1 and 2 both show them)."},
                {"Stick, B, A", IN_B, IN_A, "Move the helper box on x and z, up and down. (The stick keys are Home, End, Delete and Page Down.)"},
                {"Z held with stick, B, A", IN_Z, -1, "Change the size of the helper box."},
                {"D-pad left, right", IN_DLEFT, IN_DRIGHT, "Play the previous or next of the 61 songs."},
                {"D-pad right held, down held", IN_DRIGHT, IN_DDOWN, "Turn the background ambient light."},
                {"D-pad up held", IN_DUP, -1, "Make a ring of puffs at Glover."},
                {"R", IN_R, -1, "Toggle inertia: the hand's acceleration is divided by 3, or multiplied back."},
                {"A held, then B", IN_A, IN_B, "Quit to the menu. In record mode it first writes the recording."},
                {"C-up held, C-down held", IN_CUP, IN_CDOWN, "Push Glover (or the ball, when he holds it) up or down."},
                {"Start", IN_START, -1, "Hurt the ball."},
                {"Z, on the title menu", IN_Z, -1, "Cycle the recording mode: off, record, play back."},
            };

            ImGui::TableSetupColumn("Input");
            ImGui::TableSetupColumn("Debug key");
            ImGui::TableSetupColumn("Effect", ImGuiTableColumnFlags_WidthFixed, 340.0f);
            ImGui::TableHeadersRow();
            for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
                char keys[64];

                debug_keys(keys, sizeof(keys), rows[i].a, rows[i].b);
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(rows[i].input);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(keys);
                ImGui::TableNextColumn();
                ImGui::TextWrapped("%s", rows[i].effect);
            }
            ImGui::EndTable();
        }
        ImGui::TextDisabled("The stick and the B and A keys move the helper box all the time, as on the debug ROM.");
        ImGui::TreePop();
    }

    ImGui::TextUnformatted("Actions (no second controller needed):");
    debug_action_button("Previous platform", PORT_DBG_PREV_PLATFORM, "C-left on pad[4] for one game frame.", inLevel);
    ImGui::SameLine();
    debug_action_button("Next platform", PORT_DBG_NEXT_PLATFORM, "C-right on pad[4] for one game frame.", inLevel);
    ImGui::SameLine();
    debug_action_button("Hurt ball", PORT_DBG_HURT, "Start on pad[4] for one game frame: the game calls HurtBall.", inLevel);
    debug_action_button("Previous song", PORT_DBG_PREV_SONG, "D-pad left on pad[4] for one game frame.", inLevel);
    ImGui::SameLine();
    debug_action_button("Next song", PORT_DBG_NEXT_SONG,
                        "D-pad right on pad[4] for one game frame. The same press also turns the ambient light a\n"
                        "little, as on the debug ROM.", inLevel);
    ImGui::SameLine();
    debug_action_button("Toggle inertia", PORT_DBG_INERTIA, "R on pad[4] for one game frame.", inLevel);
    ImGui::SameLine();
    ImGui::TextDisabled("%s", port_debug_inertia() ? "(inertia on)" : "(inertia off)");
    debug_action_button("Quit to menu", PORT_DBG_QUIT,
                        "A held for one game frame, then A and B: the game leaves the level. In record mode it\n"
                        "writes the recording first.", inLevel);
    ImGui::SameLine();
    ImGui::BeginDisabled(!inLevel || port_debug_busy());
    if (ImGui::Button("Mark all levels done")) {
        openWarning = true;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("L on pad[4] for one game frame. Asks first.%s", inLevel ? "" : "\nOnly in a level.");
    }
    if (openWarning) {
        ImGui::OpenPopup("Mark all levels done?");
    }
    if (ImGui::BeginPopupModal("Mark all levels done?", NULL, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("This marks every level and every garib as done in the current save slot.");
        ImGui::TextUnformatted("The game may write it to the save file. It cannot be undone here.");
        if (ImGui::Button("Mark them")) {
            port_debug_action(PORT_DBG_MARK_LEVELS);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    ImGui::SeparatorText("Timing bars");
    debug_action_button("Timing bars", PORT_DBG_TIMING, "Z on pad[4] for one game frame: timerMode goes 0, 1, 2, 0.", inLevel);
    ImGui::SameLine();
    ImGui::TextDisabled("mode %ld (%s)", timerMode, timerMode ? "shown" : "off");
    ImGui::SetNextItemWidth(200.0f);
    ImGui::SliderInt("Bar scale", &cfg->timerScale, 1, 64, "%dx", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("The bars show the game's own time, from the system clock, at 20000 clock ticks to the pixel\n"
                          "(0.43 ms). The PC does a frame's work in a few milliseconds, so the bars are\n"
                          "multiplied by this number. At 16x, one pixel is 0.027 ms.");
    }
    ImGui::TextWrapped("One bar row for each timer, from the top: Main (0), GRAPHICS (1), CONTROL (2), NEAR (3). "
                       "The sound and RSP timers (7 to 9) stay empty. The long lines mark one and two retraces "
                       "(16.7 and 33.3 ms) at the chosen scale. The bars show the latest game frame.");

    ImGui::SeparatorText("Recordings");
    ImGui::Text("Recording mode: %s", autoPlay >= 0 && autoPlay <= 2 ? playbackNames[autoPlay] : "?");
    ImGui::SameLine();
    ImGui::BeginDisabled(!onTitle || port_debug_busy());
    if (ImGui::Button("Cycle")) {
        port_debug_action(PORT_DBG_AUTOPLAY);
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("Z on pad[4] for one game frame. The title menu reads it: off, record, play back.%s",
                          onTitle ? "" : "\nOnly while the title menu shows.");
    }
    {
        char folder[512];

        port_record_folder(folder, sizeof(folder));
        ImGui::TextWrapped("Record: press Cycle once on the title menu, then start a level. To save the "
                           "recording, hold A and press B on the debug pad (the Quit to menu button). The file "
                           "is LEVELNAME.moo in %s", folder[0] ? folder : "(no save folder)");
    }
    ImGui::TextWrapped("Play back: the game plays the demo that the ROM holds for the level you start. A level "
                       "without one stops with \"LEVEL UNPLAYABLE - NO MOO FILE\".");
    ImGui::TextWrapped("The game's debug messages (PRINTF) go to the log. Turn on Write a log file, or open the "
                       "Log window.");
}

void developer_window() {
    /* The window grows with its content, up to the height of the display. Then it scrolls. */
    ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, 0.0f), ImVec2(FLT_MAX, ImGui::GetIO().DisplaySize.y - 50.0f));
    if (!ImGui::Begin("Developer", &win.developer, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::End();
        return;
    }
    ImGui::Checkbox("Show FPS", &showFps);
    ImGui::Text("%.1f FPS, %.2f ms a frame", ImGui::GetIO().Framerate,
                ImGui::GetIO().Framerate > 0.0f ? 1000.0f / ImGui::GetIO().Framerate : 0.0f);
    if (cfg->fpsCap > 0) {
        ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "Unlimited is capped at %d FPS%s", cfg->fpsCap,
                           cfg->physicsMode == PHYSICS_ORIGINAL ? "" : " (10 times the game's rate)");
    }
    ImGui::SeparatorText("Log");
    bool logging = plog_file_active() != 0;
    if (ImGui::Checkbox("Write a log file", &logging)) {
        char path[512];

        plog_path(path, sizeof(path));
        cfg->logFile = logging && plog_set_file(path) == 0;
        if (!logging) {
            plog_set_file(NULL);
        }
        settingsDirty = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Writes the game's messages, the program's errors and a crash report to the log file.\n"
                          "A Windows build has no console, so this file is where they can be read.");
    }
    char logPathText[512];
    plog_path(logPathText, sizeof(logPathText));
    ImGui::TextWrapped("%s", logPathText[0] ? logPathText : "(no save folder)");
    if (ImGui::Button("Open folder")) {
        plog_open_folder();
    }
    ImGui::SameLine();
    ImGui::Checkbox("Log window", &win.log);
    bool verbose = cfg->logVerbose != 0;
    if (ImGui::Checkbox("Verbose", &verbose)) {
        cfg->logVerbose = verbose;
        plog_set_verbose(verbose);
        settingsDirty = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Also logs the frame rate, the game mode and the level once a second.");
    }
    ImGui::SeparatorText("Record input");
    bool recording = cfg->recordInput != 0;
    if (ImGui::Checkbox("Record input (from the next start)", &recording)) {
        cfg->recordInput = recording;
        settingsDirty = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Writes the length of every update and every controller value the game reads to a\n"
                          "weemitt-DATE-TIME.rec file, from the start of the program. A developer can replay the file\n"
                          "to see the same run. The file holds your save and no data from the ROM.");
    }
    if (rec_active()) {
        ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "Recording to:");
        ImGui::TextWrapped("%s", rec_path());
    } else {
        char folder[512];

        rec_folder(folder, sizeof(folder));
        ImGui::TextWrapped("Folder: %s", folder[0] ? folder : "(no save folder)");
        if (recording) {
            ImGui::TextUnformatted("Recording starts the next time the program starts.");
        }
    }
    if (ImGui::Button("Open folder##rec")) {
        plog_open_folder();
    }
    ImGui::SeparatorText("Frame step");
    bool paused = cfg->pauseLogic != 0;
    if (ImGui::Checkbox("Pause game logic", &paused)) {
        cfg->pauseLogic = paused;
        cfg->stepRequests = 0;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Stops the game's logic. The picture keeps drawing and the menu keeps working.\n"
                          "In the Smooth physics mode the pause starts when the original frame in progress ends.");
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!paused);
    if (ImGui::Button("Step") && cfg->stepRequests < 4) {
        cfg->stepRequests++;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("Runs exactly one original frame of the game's logic (one update of the length 1).\n"
                          "The frame reads the controller as it is now. Works with both physics modes.");
    }
    dev_key_button("Pause key", 1, &cfg->pauseKey);
    dev_key_button("Step key", 2, &cfg->stepKey);
    ImGui::TextDisabled("%s pauses and resumes. %s runs one frame (it pauses first).", key_name(cfg->pauseKey),
                        key_name(cfg->stepKey));
    ImGui::SeparatorText("Overlays");
    bool collision = cfg->showCollision != 0;
    if (ImGui::Checkbox("Show collision", &collision)) {
        cfg->showCollision = collision;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Draws the faces that the game collides with, near the glove, as lines over the 3D view,\n"
                          "and the collision spheres of the glove, the ball and the enemies near them.");
    }
    ImGui::Indent();
    bool depth = cfg->collisionDepth != 0;
    if (ImGui::Checkbox("Hide lines behind surfaces", &depth)) {
        cfg->collisionDepth = depth;
    }
    {
        /* One box per kind of line, in its own colour. */
        static const struct {
            const char *name;
            unsigned int bit;
            ImVec4 color;
        } kinds[] = {
            {"floor", PORT_COLL_FLOOR, ImVec4(0.24f, 0.9f, 0.31f, 1.0f)},
            {"wall", PORT_COLL_WALL, ImVec4(1.0f, 0.59f, 0.12f, 1.0f)},
            {"ceiling", PORT_COLL_CEILING, ImVec4(0.86f, 0.31f, 0.94f, 1.0f)},
            {"platform", PORT_COLL_PLATFORM, ImVec4(0.27f, 0.55f, 1.0f, 1.0f)},
            {"water", PORT_COLL_WATER, ImVec4(0.16f, 0.9f, 0.94f, 1.0f)},
            {"hurts", PORT_COLL_HURT, ImVec4(1.0f, 0.2f, 0.2f, 1.0f)},
            {"glove", PORT_COLL_HAND, ImVec4(1.0f, 0.92f, 0.24f, 1.0f)},
            {"ball", PORT_COLL_BALL, ImVec4(1.0f, 1.0f, 1.0f, 1.0f)},
            {"enemy", PORT_COLL_ENEMY, ImVec4(1.0f, 0.43f, 0.43f, 1.0f)},
        };
        unsigned int types = (unsigned int)cfg->collisionTypes;
        float x0 = ImGui::GetCursorPosX();

        for (size_t k = 0; k < sizeof(kinds) / sizeof(kinds[0]); k++) {
            if (k % 3 != 0) {
                ImGui::SameLine(x0 + 90.0f * (float)(k % 3));
            }
            ImGui::PushStyleColor(ImGuiCol_Text, kinds[k].color);
            ImGui::PushStyleColor(ImGuiCol_CheckMark, kinds[k].color);
            if (ImGui::CheckboxFlags(kinds[k].name, &types, kinds[k].bit)) {
                cfg->collisionTypes = (int)types;
                settingsDirty = true;
            }
            ImGui::PopStyleColor(2);
        }
        if (ImGui::SmallButton("All##colltypes")) {
            cfg->collisionTypes = PORT_COLL_ALL;
            settingsDirty = true;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("None##colltypes")) {
            cfg->collisionTypes = 0;
            settingsDirty = true;
        }
    }
    ImGui::Unindent();
    bool names = cfg->showNames != 0;
    if (ImGui::Checkbox("Show object names", &names)) {
        cfg->showNames = names;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Writes a name at each actor near the glove: the enemy type, or the model's name from the\n"
                          "level file for platforms, pick-ups and the rest.");
    }
    ImGui::SetNextItemWidth(200.0f);
    if (ImGui::SliderInt("Overlay range", &cfg->debugRange, DEBUG_RANGE_MIN, DEBUG_RANGE_MAX, "%d units",
                         ImGuiSliderFlags_AlwaysClamp)) {
        settingsDirty = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("How far from the glove the collision lines and the names reach, in game units.");
    }
    game_debug_section();
    ImGui::End();
}

bool logAutoScroll = true;

void log_window() {
    ImGui::SetNextWindowSize(ImVec2(520, 260), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Log", &win.log)) {
        ImGui::End();
        return;
    }
    if (ImGui::Button("Clear")) {
        plog_ring_clear();
    }
    ImGui::SameLine();
    ImGui::Checkbox("Auto-scroll", &logAutoScroll);
    ImGui::SameLine();
    ImGui::TextDisabled("%s", plog_file_active() ? "also written to the log file" : "log file off");
    ImGui::Separator();
    ImGui::BeginChild("lines", ImVec2(0, 0), false, ImGuiWindowFlags_HorizontalScrollbar);
    unsigned total = plog_ring_total();
    unsigned first = total > LOG_RING_LINES ? total - LOG_RING_LINES : 0;
    char line[LOG_LINE_SIZE];
    for (unsigned n = first; n < total; n++) {
        if (plog_ring_get(n, line, sizeof(line))) {
            ImGui::TextUnformatted(line);
        }
    }
    if (logAutoScroll) {
        ImGui::SetScrollHereY(1.0f);
    }
    ImGui::EndChild();
    ImGui::End();
}

#ifdef PORT_STUDIO
/* g64coopdx: the online game's players. The host can remove one, after a second click. */
static int kickAsked = -1;

static void players_window() {
    if (!ImGui::Begin("Players", &win.players, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::End();
        return;
    }
    int n = netplay_players(), me = netplay_me();
    if (netplay_failed()) {
        /* The game has ended for this player: the window says why, in place of a list that is no longer true. */
        ImGui::TextUnformatted(netplay_failure());
        ImGui::End();
        return;
    }
    if (netplay_room_code()[0]) {
        /* Every player can hand the code out: players join a running game while it has places. */
        ImGui::Text("Room code: %s", netplay_room_code());
        ImGui::SameLine();
        if (ImGui::SmallButton("Copy")) {
            SDL_SetClipboardText(netplay_room_code());
        }
        ImGui::Separator();
    }
    for (int p = 0; p < n; p++) {
        const char *name = netplay_display_name(p);
        /* A place that nobody has taken, or whose player left, is not listed. */
        if (!netplay_player_present(p)) {
            continue;
        }
        ImGui::PushID(p);
        ImGui::Text("%2d  %s%s%s", p + 1, name, p == 0 ? "  (host)" : "", p == me ? "  (you)" : "");
        /* The level the player is in, by the names that g64pack levels prints. */
        if (netplay_player_level(p) >= 0) {
            ImGui::SameLine();
            ImGui::TextDisabled("  %s", netplay_level_name(netplay_player_level(p)));
        }
        if (netplay_player_gone(p)) {
            ImGui::SameLine();
            ImGui::TextDisabled("gone");
        } else if (me == 0 && p != 0) {
            ImGui::SameLine();
            if (kickAsked == p) {
                if (ImGui::SmallButton("Really remove?")) {
                    netplay_kick(p);
                    kickAsked = -1;
                }
                ImGui::SameLine();
                if (ImGui::SmallButton("No")) {
                    kickAsked = -1;
                }
            } else if (ImGui::SmallButton("Remove")) {
                kickAsked = p;
            }
        }
        ImGui::PopID();
    }
    ImGui::End();
}

/* g64coopdx: the online game's cheats (src/client/netplay.h, docs/playing-online.md, "Cheats"). Labels only. Each
   click asks the host, who puts the change into the games on a confirmed frame. The boxes show the game's state: a
   change shows once it has happened. A player who may not use cheats sees the window with everything disabled. */
static int cheatTarget = -1, cheatLevel;

/* A test: G64_TEST_CHEATS=FRAME opens the Cheats window at that drawn frame of an online game, and the log says
   where each of its controls is, when it has moved (tests/rom/cheats_window.py). */
static int cheatMarks = -1;
static void cheat_mark(const char *what) {
    static struct {
        char name[40];
        int x, y;
    } seen[128];
    static int count;
    int i;
    if (cheatMarks <= 0) {
        return;
    }
    int x = (int)((ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f);
    /* A box's label can be wide: the mark is on the box at its left. */
    x = (int)ImGui::GetItemRectMin().x + 9 < x ? (int)ImGui::GetItemRectMin().x + 9 : x;
    int y = (int)((ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f);
    for (i = 0; i < count && strcmp(seen[i].name, what) != 0; i++) {
    }
    if (i == count) {
        if (count == 128) {
            return;
        }
        snprintf(seen[count++].name, sizeof seen[0].name, "%s", what);
        seen[i].x = seen[i].y = -100;
    }
    if (abs(seen[i].x - x) > 1 || abs(seen[i].y - y) > 1) {
        seen[i].x = x;
        seen[i].y = y;
        plog_printf("g64coopdx: cheats: [%s] at %d %d", what, x, y);
    }
}

static void online_cheats_window() {
    const netplay_cheat_view *v = netplay_cheats();
    char text[48];
    if (!ImGui::Begin("Cheats##online", &win.onlineCheats, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::End();
        return;
    }
    if (cheatTarget >= netplay_players() || (cheatTarget >= 0 && !netplay_player_present(cheatTarget))) {
        cheatTarget = -1;
    }
    /* The host's switch. The others see it as it is. */
    ImGui::BeginDisabled(!v->host);
    bool open = v->open != 0;
    if (ImGui::Checkbox("Cheats for everyone", &open)) {
        netplay_cheat_open(open);
    }
    cheat_mark("everyone");
    ImGui::EndDisabled();
    ImGui::BeginDisabled(!v->allowed);
    /* The session's cheats, by the names of weemitt's own Cheats window. */
    bool health = (v->held & (1u << 6)) != 0;
    if (ImGui::Checkbox("Infinite health", &health)) {
        netplay_cheat_set(6, health, -1);
    }
    cheat_mark("health");
    bool unlock = (v->held & (3u << 24)) == (3u << 24);
    if (ImGui::Checkbox("Unlock all levels", &unlock)) {
        netplay_cheat_set(24, unlock, -1);
        netplay_cheat_set(25, unlock, -1);
    }
    cheat_mark("unlock");

    ImGui::SeparatorText("Player");
    ImGui::SetNextItemWidth(220.0f);
    if (ImGui::BeginCombo("##player", cheatTarget < 0 ? "Everyone" : netplay_display_name(cheatTarget))) {
        if (ImGui::Selectable("Everyone", cheatTarget < 0)) {
            cheatTarget = -1;
        }
        cheat_mark("player everyone");
        for (int p = 0; p < netplay_players(); p++) {
            if (!netplay_player_present(p)) {
                continue;
            }
            ImGui::PushID(p);
            if (ImGui::Selectable(netplay_display_name(p), cheatTarget == p)) {
                cheatTarget = p;
            }
            snprintf(text, sizeof text, "player %d", p + 1);
            cheat_mark(text);
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    cheat_mark("player");
    if (ImGui::Button("Refill health")) {
        netplay_cheat_health(cheatTarget);
    }
    cheat_mark("refill");
    ImGui::SameLine();
    if (ImGui::Button("Back to checkpoint")) {
        netplay_cheat_checkpoint(cheatTarget);
    }
    cheat_mark("checkpoint");

    ImGui::SeparatorText("Level");
    ImGui::SetNextItemWidth(220.0f);
    if (ImGui::BeginCombo("##level", netplay_level_name(cheatLevel), ImGuiComboFlags_HeightLarge)) {
        for (int i = 0; i < NETPLAY_HOST_LEVELS; i++) {
            if (ImGui::Selectable(netplay_level_name(i), cheatLevel == i)) {
                cheatLevel = i;
            }
            snprintf(text, sizeof text, "level %d", i);
            cheat_mark(text);
        }
        ImGui::EndCombo();
    }
    cheat_mark("level");
    ImGui::SameLine();
    if (ImGui::Button("Go")) {
        netplay_cheat_send(cheatTarget, cheatLevel);
    }
    cheat_mark("go");
    if (ImGui::Button("To my level")) {
        int mine = netplay_player_level(netplay_me());
        if (mine >= 0 && mine < NETPLAY_HOST_LEVELS) {
            netplay_cheat_send(cheatTarget, mine);
        }
    }
    cheat_mark("mine");
    ImGui::SameLine();
    if (ImGui::Button("To the hub")) {
        netplay_cheat_send(cheatTarget, -1);
    }
    cheat_mark("hub");

    /* The game's own list, with its names. A box is a cheat that stays on. A spell is each player's own: it has a
       button for on and one for off. The others act once. */
    ImGui::SeparatorText("Game");
    if (ImGui::BeginTable("list", 2, ImGuiTableFlags_SizingFixedFit)) {
        for (int i = 0; i < NETPLAY_CHEATS; i++) {
            const char *name = netplay_cheat_name(i);
            /* Three cheats do nothing online, and aren't listed: INFINITE LIVES (a death takes no life), SECRET
               CHEAT (read only when the Carnival bonus level loads, and a level starts without it) and LEVEL SELECT
               (the title menu's). */
            if (!name[0] || i == 3 || i == 21 || i == 23) {
                continue;
            }
            /* INFINITE ENERGY, OPEN PORTALS and OPEN LEVELS have their boxes at the top of the window. */
            if (i == 6 || i == 24 || i == 25) {
                continue;
            }
            ImGui::TableNextColumn();
            ImGui::PushID(i);
            snprintf(text, sizeof text, "cheat %d", i);
            /* The player whose own cheats the row shows: the chosen one, or this player for everyone. A player in
               another level has a game that this machine doesn't run. */
            int whose = (cheatTarget < 0 ? netplay_me() : cheatTarget) & 15;
            bool there = ((v->here >> whose) & 1) != 0;
            if (i == 22) {
                /* ALL CHEATS OFF! is for this player's own level. */
                if (ImGui::Button(name)) {
                    netplay_cheat_set(i, 1, -1);
                }
                cheat_mark(text);
            } else if (i == 11 || i == 12) {
                /* A camera turn is for the chosen players. */
                ImGui::BeginDisabled(!there || !((v->player_usable[whose] >> i) & 1));
                if (ImGui::Button(name)) {
                    netplay_cheat_set(i, 1, cheatTarget);
                }
                cheat_mark(text);
                ImGui::EndDisabled();
            } else if (i >= 14 && i <= 20) {
                /* A spell is the chosen player's own. A box that is off is disabled while the game refuses the
                   spell for them. */
                bool on = (v->player_on[whose] & (1u << i)) != 0;
                ImGui::BeginDisabled(!there || (!on && !((v->player_usable[whose] >> i) & 1)));
                if (ImGui::Checkbox(name, &on)) {
                    netplay_cheat_set(i, on, cheatTarget);
                }
                cheat_mark(text);
                ImGui::EndDisabled();
            } else {
                /* A cheat of the whole level. A box that is off is disabled while the game refuses the cheat for
                   a player in the level. */
                bool on = ((v->on | v->held) & (1u << i)) != 0;
                ImGui::BeginDisabled(!on && !((v->player_usable[netplay_me() & 15] >> i) & 1));
                if (ImGui::Checkbox(name, &on)) {
                    netplay_cheat_set(i, on, -1);
                }
                cheat_mark(text);
                ImGui::EndDisabled();
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::EndDisabled();
    ImGui::End();
}

/* g64coopdx: the chat. The lines come from other players: they're shown as text, never as a format. */
static char chatInput[81];

/* A test: G64_TEST_CHAT_FOCUS=FRAME opens the Chat window at that drawn frame of an online game and gives its line
   the keyboard. The test then types into it as a player would (tests/rom/startscreen.py). */
static bool chatFocus;

static void chat_window() {
    ImGui::SetNextWindowSize(ImVec2(440, 260), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Chat", &win.chat)) {
        ImGui::End();
        return;
    }
    ImGui::BeginChild("lines", ImVec2(0, -ImGui::GetFrameHeightWithSpacing()), true);
    for (int i = 0; i < netplay_chat_count(); i++) {
        ImGui::TextUnformatted(netplay_chat_line(i));
    }
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 20.0f) {
        ImGui::SetScrollHereY(1.0f);
    }
    ImGui::EndChild();
    ImGui::SetNextItemWidth(-60.0f);
    if (chatFocus) {
        ImGui::SetKeyboardFocusHere();
        chatFocus = false;
        if (getenv("G64_TEST_CHAT_FOCUS")) {
            plog_printf("menu test: the chat's line has the keyboard");
        }
    }
    bool entered = ImGui::InputText("##say", chatInput, sizeof(chatInput), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    bool send = ImGui::Button("Send") || entered;
    if (send && chatInput[0]) {
        netplay_chat_send(chatInput);
        chatInput[0] = 0;
    }
    if (send) {
        /* Enter ends the typing in the line. The line gets the keyboard again in the next frame, for the next
           line of chat. Until then no text line is active: the Enter that is still down must not reach the game,
           where it is Start. */
        chatFocus = true;
        hold_back_keys();
    }
    ImGui::End();
}

/* g64coopdx: the chat key's line. Y opens it over the picture with the keyboard; Enter sends the line and closes it,
   and Escape closes it. The Chat window has the lines. */
static void quick_chat_window() {
    ImVec2 size = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(20.0f, size.y - 120.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(size.x * 0.6f < 300.0f ? 300.0f : size.x * 0.6f, 0.0f), ImGuiCond_Always);
    if (!ImGui::Begin("Chat##quick", NULL, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                                           ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::End();
        return;
    }
    ImGui::SetNextItemWidth(-1.0f);
    if (!quickFocused) {
        ImGui::SetKeyboardFocusHere();
        quickFocused = true;
    }
    if (ImGui::InputText("##quicksay", chatInput, sizeof(chatInput), ImGuiInputTextFlags_EnterReturnsTrue)) {
        if (chatInput[0]) {
            netplay_chat_send(chatInput);
            chatInput[0] = 0;
        }
        set_open(false);
    }
    ImGui::End();
}

/* g64coopdx: each other player's name over their glove, where the last drawn picture has it. It changes nothing in
   the game. */
static void draw_name_tags() {
    GfxSceneView view;
    ImVec2 size = ImGui::GetIO().DisplaySize;
    ImDrawList *list = ImGui::GetBackgroundDrawList();

    if (!gfx_scene_view(&view)) {
        return;
    }
    for (int p = 0; p < netplay_players(); p++) {
        float x, y, z, sx, sy, depth;
        char text[24];
        if (!netplay_tag(p, &x, &y, &z) || !netplay_player_present(p)) {
            continue;
        }
        /* Just above the glove: its place is about its middle. */
        if (!gfx_scene_project(&view, x, y + 22.0f, z, &sx, &sy, &depth)) {
            continue;
        }
        if (sx < view.frameX || sx > view.frameX + view.frameW || sy < view.frameY || sy > view.frameY + view.frameH) {
            continue;
        }
        snprintf(text, sizeof(text), "%s", netplay_display_name(p));
        ImVec2 textSize = ImGui::CalcTextSize(text);
        ImVec2 at = ImVec2(sx * size.x - textSize.x * 0.5f, sy * size.y - textSize.y);
        list->AddRectFilled(ImVec2(at.x - 3.0f, at.y - 1.0f), ImVec2(at.x + textSize.x + 3.0f, at.y + textSize.y + 1.0f),
                            IM_COL32(0, 0, 0, 140), 3.0f);
        list->AddText(at, IM_COL32(255, 255, 255, 255), text);
    }
}
#endif

#ifdef PORT_STUDIO
/* g64coopdx: the Forge's panel and its marks over the picture (src/client/netplay.h). Labels and icons only. The pad
   doesn't move a focus in it: every row has its own pad button (docs/playing-online.md, "Forge"). */
static bool forgeTyping;   /* a number field of the panel has the keyboard */
static bool forgeShown;    /* the panel was drawn in the last frame */
static bool forgeUnfocus;  /* a press outside the panel: its number field lets go of the keyboard */
static ImVec2 forgePanelMin, forgePanelMax; /* the panel's rectangle in the last frame */

/* 1 while a field of the Forge's panel has the keyboard: no key is the game's or the menu's then. */
static bool forge_typing() {
    return !menuOpen && forgeTyping && netplay_active() && netplay_forge_active();
}

/* A place's spot in the window, in pixels, and an object's radius there: the point at its radius to the edit
   camera's right. The same seen from any side. Returns false behind the camera. */
static bool forge_spot(const GfxSceneView *view, const float right[3], const float at[3], float radius, ImVec2 *spot,
                       float *r) {
    ImVec2 size = ImGui::GetIO().DisplaySize;
    float sx, sy, tx, ty, depth;

    if (!gfx_scene_project(view, at[0], at[1], at[2], &sx, &sy, &depth)) {
        return false;
    }
    *spot = ImVec2(sx * size.x, sy * size.y);
    *r = 0.0f;
    if (gfx_scene_project(view, at[0] + right[0] * radius, at[1] + right[1] * radius, at[2] + right[2] * radius, &tx,
                          &ty, &depth)) {
        float dx = (tx - sx) * size.x, dy = (ty - sy) * size.y;
        *r = sqrtf(dx * dx + dy * dy);
    }
    return true;
}

/* A ring round a place of the world, as large as the object looks there. Returns its middle and radius. */
static bool forge_ring(const GfxSceneView *view, const float right[3], const float at[3], float radius, ImU32 color,
                       float thick, float least, ImVec2 *mid, float *rr) {
    ImVec2 size = ImGui::GetIO().DisplaySize, c;
    float r;

    if (!forge_spot(view, right, at, radius, &c, &r)) {
        return false;
    }
    r = r < least ? least : r > size.y * 0.45f ? size.y * 0.45f : r;
    ImGui::GetBackgroundDrawList()->AddCircle(c, r, color, 48, thick);
    if (mid != NULL) {
        *mid = c;
        *rr = r;
    }
    return true;
}

static ImU32 forge_kind_color(int kind, int alpha) {
    switch (kind) {
        case 0: return IM_COL32(210, 160, 90, alpha);
        case 1: return IM_COL32(235, 80, 80, alpha);
        case 2: return IM_COL32(245, 210, 50, alpha);
        default: return IM_COL32(90, 190, 240, alpha);
    }
}

/* A small picture for each kind of object: a slab, a spiked ball, a coin, a heart-like gem. */
static void forge_icon(int kind, bool locked) {
    ImDrawList *list = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float s = ImGui::GetTextLineHeight();
    ImVec2 c = ImVec2(p.x + s * 0.5f, p.y + s * 0.5f);

    switch (kind) {
        case 0:
            list->AddRectFilled(ImVec2(p.x, c.y - s * 0.2f), ImVec2(p.x + s, c.y + s * 0.2f), forge_kind_color(0, 255), 2.0f);
            break;
        case 1:
            list->AddTriangleFilled(ImVec2(c.x, p.y), ImVec2(p.x + s, p.y + s), ImVec2(p.x, p.y + s), forge_kind_color(1, 255));
            break;
        case 2:
            list->AddCircleFilled(c, s * 0.45f, forge_kind_color(2, 255), 16);
            break;
        default:
            list->AddQuadFilled(ImVec2(c.x, p.y), ImVec2(p.x + s, c.y), ImVec2(c.x, p.y + s), ImVec2(p.x, c.y),
                                forge_kind_color(3, 255));
            break;
    }
    ImGui::Dummy(ImVec2(s, s));
    if (locked) {
        /* A padlock. */
        ImGui::SameLine();
        p = ImGui::GetCursorScreenPos();
        list->AddCircle(ImVec2(p.x + s * 0.5f, p.y + s * 0.38f), s * 0.26f, IM_COL32(230, 230, 230, 255), 12, 2.0f);
        list->AddRectFilled(ImVec2(p.x + s * 0.12f, p.y + s * 0.42f), ImVec2(p.x + s * 0.88f, p.y + s),
                            IM_COL32(230, 230, 230, 255), 2.0f);
        ImGui::Dummy(ImVec2(s, s));
    }
}

/* A kind's picture alone, in a square of side s at p. */
static void forge_kind_shape(ImDrawList *list, ImVec2 p, float s, int kind, int alpha) {
    ImVec2 c = ImVec2(p.x + s * 0.5f, p.y + s * 0.5f);

    switch (kind) {
        case 0:
            list->AddRectFilled(ImVec2(p.x, c.y - s * 0.2f), ImVec2(p.x + s, c.y + s * 0.2f), forge_kind_color(0, alpha), 2.0f);
            break;
        case 1:
            list->AddTriangleFilled(ImVec2(c.x, p.y), ImVec2(p.x + s, p.y + s), ImVec2(p.x, p.y + s), forge_kind_color(1, alpha));
            break;
        case 2:
            list->AddCircleFilled(c, s * 0.45f, forge_kind_color(2, alpha), 16);
            break;
        default:
            list->AddQuadFilled(ImVec2(c.x, p.y), ImVec2(p.x + s, c.y), ImVec2(c.x, p.y + s), ImVec2(p.x, c.y),
                                forge_kind_color(3, alpha));
            break;
    }
}

/* A padlock in a square of side s at p. */
static void forge_padlock(ImDrawList *list, ImVec2 p, float s, ImU32 color) {
    list->AddCircle(ImVec2(p.x + s * 0.5f, p.y + s * 0.38f), s * 0.26f, color, 12, 2.0f);
    list->AddRectFilled(ImVec2(p.x + s * 0.12f, p.y + s * 0.42f), ImVec2(p.x + s * 0.88f, p.y + s), color, 2.0f);
}

/* A red cross on the line: something was refused. A green check mark: something was done. */
static void forge_cross() {
    ImGui::SameLine();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float s = ImGui::GetFrameHeight();
    ImDrawList *list = ImGui::GetWindowDrawList();
    list->AddLine(ImVec2(p.x + 4.0f, p.y + 4.0f), ImVec2(p.x + s - 4.0f, p.y + s - 4.0f), IM_COL32(240, 60, 60, 255), 3.0f);
    list->AddLine(ImVec2(p.x + s - 4.0f, p.y + 4.0f), ImVec2(p.x + 4.0f, p.y + s - 4.0f), IM_COL32(240, 60, 60, 255), 3.0f);
    ImGui::Dummy(ImVec2(s, s));
}

/* A pack that is there already and that the save writes over: an orange sheet with an arrow down onto it. */
static void forge_over() {
    ImGui::SameLine();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float s = ImGui::GetFrameHeight();
    ImDrawList *list = ImGui::GetWindowDrawList();
    ImU32 c = IM_COL32(255, 160, 30, 255);
    list->AddRect(ImVec2(p.x + s * 0.2f, p.y + s * 0.55f), ImVec2(p.x + s * 0.8f, p.y + s * 0.9f), c, 2.0f, 0, 2.0f);
    list->AddLine(ImVec2(p.x + s * 0.5f, p.y + s * 0.08f), ImVec2(p.x + s * 0.5f, p.y + s * 0.42f), c, 2.0f);
    list->AddTriangleFilled(ImVec2(p.x + s * 0.3f, p.y + s * 0.3f), ImVec2(p.x + s * 0.7f, p.y + s * 0.3f),
                            ImVec2(p.x + s * 0.5f, p.y + s * 0.52f), c);
    ImGui::Dummy(ImVec2(s, s));
}

/* How far a held button has come: a ring that fills. */
static void forge_hold(float part) {
    ImGui::SameLine();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float s = ImGui::GetFrameHeight();
    ImDrawList *list = ImGui::GetWindowDrawList();
    ImVec2 c = ImVec2(p.x + s * 0.5f, p.y + s * 0.5f);
    list->AddCircle(c, s * 0.36f, IM_COL32(110, 110, 110, 255), 24, 2.0f);
    if (part > 0.0f) {
        list->PathArcTo(c, s * 0.36f, -1.5708f, -1.5708f + 6.2832f * (part > 1.0f ? 1.0f : part), 24);
        list->PathStroke(IM_COL32(255, 255, 255, 255), 0, 3.0f);
    }
    ImGui::Dummy(ImVec2(s, s));
}

static void forge_check() {
    ImGui::SameLine();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float s = ImGui::GetFrameHeight();
    ImDrawList *list = ImGui::GetWindowDrawList();
    list->AddLine(ImVec2(p.x + s * 0.15f, p.y + s * 0.55f), ImVec2(p.x + s * 0.4f, p.y + s * 0.8f), IM_COL32(70, 220, 90, 255), 3.0f);
    list->AddLine(ImVec2(p.x + s * 0.4f, p.y + s * 0.8f), ImVec2(p.x + s * 0.85f, p.y + s * 0.2f), IM_COL32(70, 220, 90, 255), 3.0f);
    ImGui::Dummy(ImVec2(s, s));
}

/* An hourglass: edit mode waits for the game. */
static void forge_hourglass(ImDrawList *list, ImVec2 c, float s, ImU32 color) {
    list->AddTriangleFilled(ImVec2(c.x - s, c.y - s), ImVec2(c.x + s, c.y - s), c, color);
    list->AddTriangleFilled(ImVec2(c.x - s, c.y + s), ImVec2(c.x + s, c.y + s), c, color);
    list->AddLine(ImVec2(c.x - s * 1.2f, c.y - s), ImVec2(c.x + s * 1.2f, c.y - s), color, 2.0f);
    list->AddLine(ImVec2(c.x - s * 1.2f, c.y + s), ImVec2(c.x + s * 1.2f, c.y + s), color, 2.0f);
}

/* A pad button's mark beside a row, for a player who uses the pad: a letter in a dark round box. */
static void forge_glyph(const char *label) {
    ImDrawList *list = ImGui::GetWindowDrawList();
    ImGui::SameLine();
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImVec2 t = ImGui::CalcTextSize(label);
    float h = ImGui::GetFrameHeight(), w = t.x + h * 0.6f;
    if (w < h) {
        w = h;
    }
    list->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(20, 20, 20, 230), h * 0.5f);
    list->AddRect(p, ImVec2(p.x + w, p.y + h), IM_COL32(200, 200, 200, 255), h * 0.5f, 0, 1.5f);
    list->AddText(ImVec2(p.x + (w - t.x) * 0.5f, p.y + (h - t.y) * 0.5f), IM_COL32(255, 255, 255, 255), label);
    ImGui::Dummy(ImVec2(w, h));
}

/* The pad's D-pad beside a row: a cross with one arm lit (0 up, 1 down). */
static void forge_dpad(int arm) {
    ImDrawList *list = ImGui::GetWindowDrawList();
    ImGui::SameLine();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = ImGui::GetFrameHeight(), a = h / 3.0f;
    ImU32 dim = IM_COL32(110, 110, 110, 255), lit = IM_COL32(255, 255, 255, 255);
    list->AddRectFilled(ImVec2(p.x + a, p.y), ImVec2(p.x + 2 * a, p.y + h), dim);
    list->AddRectFilled(ImVec2(p.x, p.y + a), ImVec2(p.x + h, p.y + 2 * a), dim);
    if (arm == 0) {
        list->AddRectFilled(ImVec2(p.x + a, p.y), ImVec2(p.x + 2 * a, p.y + a), lit);
    } else {
        list->AddRectFilled(ImVec2(p.x + a, p.y + 2 * a), ImVec2(p.x + 2 * a, p.y + h), lit);
    }
    ImGui::Dummy(ImVec2(h, h));
}

/* The pad's D-pad with two arms lit: left and right (0), or up and down (1). */
static void forge_dpad_pair(int vertical) {
    ImDrawList *list = ImGui::GetWindowDrawList();
    ImGui::SameLine();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = ImGui::GetFrameHeight(), a = h / 3.0f;
    ImU32 dim = IM_COL32(110, 110, 110, 255), lit = IM_COL32(255, 255, 255, 255);
    list->AddRectFilled(ImVec2(p.x + a, p.y), ImVec2(p.x + 2 * a, p.y + h), vertical ? lit : dim);
    list->AddRectFilled(ImVec2(p.x, p.y + a), ImVec2(p.x + h, p.y + 2 * a), vertical ? dim : lit);
    list->AddRectFilled(ImVec2(p.x + a, p.y + a), ImVec2(p.x + 2 * a, p.y + 2 * a), dim);
    ImGui::Dummy(ImVec2(h, h));
}

/* The save's name takes printable ASCII, as a pack's name must be. */
static int forge_name_filter(ImGuiInputTextCallbackData *data) {
    return data->EventChar >= 0x20 && data->EventChar <= 0x7E ? 0 : 1;
}

/* A label in a column of its own, then the field on the same line. */
static void forge_label(const char *label, float width) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(width);
}

static void forge_panel() {
    const netplay_forge_view *v = netplay_forge_panel();
    ImVec2 size = ImGui::GetIO().DisplaySize;
    GfxSceneView view;
    bool haveView = gfx_scene_view(&view) && view.valid && view.frameW > 0 && view.frameH > 0;
    bool waiting = netplay_forge_waiting() != 0;
    static float place[3], yaw;
    static bool editing[4];
    static ImVec2 lastSize = ImVec2(180.0f, 120.0f);
    bool typing = false;
    /* Everything grows with the window: the game's own text does too. */
    float scale = size.y / 720.0f < 1.0f ? 1.0f : size.y / 720.0f > 2.5f ? 2.5f : size.y / 720.0f;
    float px0 = 0.0f, py0 = 0.0f, px1 = size.x, py1 = size.y;
    ImDrawList *bg = ImGui::GetBackgroundDrawList();

    forgeShown = true;
    if (forgeUnfocus) {
        ImGui::SetWindowFocus(NULL);
        forgeUnfocus = false;
    }
    if (haveView) {
        px0 = view.frameX * size.x, py0 = view.frameY * size.y;
        px1 = (view.frameX + view.frameW) * size.x, py1 = (view.frameY + view.frameH) * size.y;
        /* The picture's frame: orange in edit mode, gray while edit mode waits. */
        bg->AddRect(ImVec2(px0 + 1.5f * scale, py0 + 1.5f * scale), ImVec2(px1 - 1.5f * scale, py1 - 1.5f * scale),
                    waiting ? IM_COL32(170, 170, 170, 160) : IM_COL32(255, 160, 30, 220), 0.0f, 0, 3.0f * scale);
    }
    if (haveView && !waiting) {
        ImVec2 c;
        float r;
        /* Nothing is drawn outside the picture: a place behind its edge has a spot in the black bars. */
        bg->PushClipRect(ImVec2(px0, py0), ImVec2(px1, py1), true);
        /* A small mark on each object that can be picked: its kind's color; gray and square when it is fixed. */
        for (int i = 0; i < v->marks; i++) {
            const netplay_forge_mark *m = &v->mark[i];
            if (!forge_spot(&view, v->right, m->at, m->radius, &c, &r)) {
                continue;
            }
            /* The panel covers this one. */
            float pm = 8.0f * scale;
            if (c.x > forgePanelMin.x - pm && c.x < forgePanelMax.x + pm && c.y > forgePanelMin.y - pm
                && c.y < forgePanelMax.y + pm) {
                continue;
            }
            float d = 5.0f * scale;
            if (m->padlock) {
                /* A player locked it: a small padlock in its kind's color. */
                float ps = 13.0f * scale;
                bg->AddRectFilled(ImVec2(c.x - ps * 0.6f, c.y - ps * 0.6f), ImVec2(c.x + ps * 0.6f, c.y + ps * 0.6f),
                                  IM_COL32(0, 0, 0, 170), 3.0f);
                forge_padlock(bg, ImVec2(c.x - ps * 0.5f, c.y - ps * 0.5f), ps, forge_kind_color(m->kind, 255));
            } else if (m->locked) {
                d = 3.5f * scale;
                bg->AddRectFilled(ImVec2(c.x - d - 1.5f, c.y - d - 1.5f), ImVec2(c.x + d + 1.5f, c.y + d + 1.5f),
                                  IM_COL32(0, 0, 0, 170));
                bg->AddRectFilled(ImVec2(c.x - d, c.y - d), ImVec2(c.x + d, c.y + d), IM_COL32(160, 160, 160, 230));
            } else {
                bg->AddCircleFilled(c, d + 2.0f * scale, IM_COL32(255, 255, 255, 230), 16);
                bg->AddCircleFilled(c, d, forge_kind_color(m->kind, 255), 16);
            }
        }
        if (v->haveAim) {
            forge_ring(&view, v->right, v->aim, v->aimRadius, IM_COL32(255, 255, 255, 220), 2.0f * scale, 12.0f * scale,
                       NULL, NULL);
        }
        if (v->havePicked) {
            ImVec2 mid;
            float rr;
            ImU32 color = v->locked ? IM_COL32(230, 90, 90, 255) : IM_COL32(255, 210, 60, 255);
            if (forge_ring(&view, v->right, v->pickedAt, v->pickedRadius, color, 3.0f * scale, 14.0f * scale, &mid, &rr)) {
                /* The way the object faces: a tick from the ring's middle toward its front. */
                if (v->haveFront && forge_spot(&view, v->right, v->pickedFront, 0.0f, &c, &r)) {
                    float dx = c.x - mid.x, dy = c.y - mid.y, len = sqrtf(dx * dx + dy * dy);
                    if (len > 1.0f) {
                        bg->AddLine(ImVec2(mid.x + dx / len * rr * 0.6f, mid.y + dy / len * rr * 0.6f),
                                    ImVec2(mid.x + dx / len * rr * 1.25f, mid.y + dy / len * rr * 1.25f), color, 3.0f * scale);
                    }
                }
            }
        }
        if (v->haveRefused) {
            /* The object whose undo was refused: a red ring that beats. */
            float beat = 0.5f + 0.5f * sinf((float)ImGui::GetTime() * 12.0f);
            forge_ring(&view, v->right, v->refusedAt, v->refusedRadius, IM_COL32(240, 50, 50, (int)(140 + 115 * beat)),
                       (3.0f + 2.0f * beat) * scale, 18.0f * scale, NULL, NULL);
        }
        if (v->missedPick) {
            /* A pick that found nothing: a small red cross where it aimed. */
            ImVec2 m = v->missX >= 0.0f ? ImVec2(v->missX * size.x, v->missY * size.y)
                                         : ImVec2((px0 + px1) * 0.5f, (py0 + py1) * 0.5f);
            float d = 7.0f * scale;
            bg->AddLine(ImVec2(m.x - d, m.y - d), ImVec2(m.x + d, m.y + d), IM_COL32(240, 60, 60, 255), 2.5f * scale);
            bg->AddLine(ImVec2(m.x + d, m.y - d), ImVec2(m.x - d, m.y + d), IM_COL32(240, 60, 60, 255), 2.5f * scale);
        }
        if (!v->aimMouse) {
            /* The pad aims at the picture's middle: a cross with a dark edge. */
            c = ImVec2((px0 + px1) * 0.5f, (py0 + py1) * 0.5f);
            float d = 9.0f * scale;
            bg->AddLine(ImVec2(c.x - d, c.y), ImVec2(c.x + d, c.y), IM_COL32(0, 0, 0, 200), 4.5f * scale);
            bg->AddLine(ImVec2(c.x, c.y - d), ImVec2(c.x, c.y + d), IM_COL32(0, 0, 0, 200), 4.5f * scale);
            bg->AddLine(ImVec2(c.x - d, c.y), ImVec2(c.x + d, c.y), IM_COL32(255, 255, 255, 240), 2.0f * scale);
            bg->AddLine(ImVec2(c.x, c.y - d), ImVec2(c.x, c.y + d), IM_COL32(255, 255, 255, 240), 2.0f * scale);
        }
        bg->PopClipRect();
    }
    /* The panel stands in the black bar right of the picture when it fits there; otherwise in the picture's top right
       corner, inside the frame. */
    {
        float margin = 12.0f * scale, x, y;
        if (size.x - px1 >= lastSize.x + 2.0f * margin) {
            x = size.x - margin;
            y = (menuOpen ? 34.0f : 0.0f) + margin;
        } else {
            x = px1 - margin;
            y = (menuOpen ? 34.0f : 0.0f) + py0 + margin;
        }
        ImGui::SetNextWindowPos(ImVec2(x, y), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    }
    ImGui::SetNextWindowBgAlpha(0.85f);
    if (!ImGui::Begin("Forge", NULL,
                      ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove
                          | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize
                          | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::End();
        forgeTyping = false;
        forgePanelMin = forgePanelMax = ImVec2(0.0f, 0.0f);
        return;
    }
    forgePanelMin = ImGui::GetWindowPos();
    forgePanelMax = ImVec2(forgePanelMin.x + ImGui::GetWindowSize().x, forgePanelMin.y + ImGui::GetWindowSize().y);
    ImGui::SetWindowFontScale(scale);
    if (waiting) {
        float s = ImGui::GetTextLineHeight();
        ImVec2 p = ImGui::GetCursorScreenPos();
        forge_hourglass(ImGui::GetWindowDrawList(), ImVec2(p.x + s, p.y + s), s * 0.6f, IM_COL32(230, 230, 230, 255));
        ImGui::Dummy(ImVec2(s * 2.0f, s * 2.0f));
        lastSize = ImGui::GetWindowSize();
        ImGui::End();
        forgeTyping = false;
        return;
    }
    float labelW = ImGui::CalcTextSize("Snap").x + 10.0f * scale;
    bool pad = !v->aimMouse;
    ImGui::PushItemWidth(90.0f * scale);
    if (v->picked) {
        static const char *const axis[3] = {"X", "Y", "Z"};

        forge_icon(v->kind, v->locked != 0 && !v->padlock);
        if (v->padlock) {
            /* A player's lock: a yellow padlock. A gray one is an object that the Forge can't change. */
            ImGui::SameLine();
            ImVec2 lp = ImGui::GetCursorScreenPos();
            float ls = ImGui::GetTextLineHeight();
            forge_padlock(ImGui::GetWindowDrawList(), lp, ls, IM_COL32(255, 210, 60, 255));
            ImGui::Dummy(ImVec2(ls, ls));
        }
        ImGui::SameLine();
        ImGui::TextUnformatted(v->name);
        for (int k = 0; k < 3; k++) {
            char id[8];
            if (!editing[k]) {
                place[k] = v->pos[k];
            }
            forge_label(axis[k], labelW);
            if (v->locked) {
                ImGui::Text("%.1f", v->pos[k]);
                continue;
            }
            snprintf(id, sizeof id, "##%s", axis[k]);
            /* Enter, or leaving the field, moves the object. */
            ImGui::InputFloat(id, &place[k], 0.0f, 0.0f, "%.1f");
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                netplay_forge_set_place(place[0], place[1], place[2]);
            }
            editing[k] = ImGui::IsItemActive();
            typing |= editing[k];
        }
        if (v->turnable) {
            static const char *const snaps[4] = {"Off", "15", "45", "90"};
            static const int degrees[4] = {0, 15, 45, 90};
            int snap = v->snap == 15 ? 1 : v->snap == 45 ? 2 : v->snap == 90 ? 3 : 0;

            if (!editing[3]) {
                yaw = v->yaw;
            }
            forge_label("Yaw", labelW);
            ImGui::InputFloat("##Yaw", &yaw, 0.0f, 0.0f, "%.1f");
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                netplay_forge_set_yaw(yaw);
            }
            editing[3] = ImGui::IsItemActive();
            typing |= editing[3];
            if (pad && !v->palette) {
                forge_glyph("LB");
                forge_glyph("RB");
            }
            forge_label("Snap", labelW);
            if (ImGui::Combo("##Snap", &snap, snaps, 4)) {
                netplay_forge_set_snap(degrees[snap]);
            }
            if (pad && !v->palette) {
                forge_glyph("X");
            }
            if (ImGui::Button("Reset")) {
                netplay_forge_press(NETPLAY_FORGE_RESET);
            }
            if (pad && !v->palette) {
                forge_glyph("Y");
            }
        }
        /* Copy, delete and lock the picked object. With the pad, Y and X do the first two while the palette is
           open, and a click of the left stick locks. */
        ImGui::BeginDisabled(!v->copyable);
        if (ImGui::Button("Copy")) {
            netplay_forge_press(NETPLAY_FORGE_COPY);
        }
        ImGui::EndDisabled();
        if (pad && v->palette) {
            forge_glyph("Y");
        }
        if (v->editRefused == NETPLAY_FORGE_AT_COPY) {
            forge_cross();
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(!v->deletable);
        if (ImGui::Button("Delete")) {
            netplay_forge_press(NETPLAY_FORGE_DELETE);
        }
        ImGui::EndDisabled();
        if (pad && v->palette) {
            forge_glyph("X");
        }
        if (v->editRefused == NETPLAY_FORGE_AT_DELETE) {
            forge_cross();
        }
        if (v->padlock) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.58f, 0.10f, 1.0f));
        }
        bool lockPressed = ImGui::Button("Lock");
        if (v->padlock) {
            ImGui::PopStyleColor();
        }
        if (lockPressed) {
            netplay_forge_press(NETPLAY_FORGE_LOCK);
        }
        if (pad && !v->palette) {
            forge_glyph("LS");
        }
        if (v->editRefused == NETPLAY_FORGE_AT_LOCK) {
            forge_cross();
        }
        ImGui::Separator();
    }
    /* The palette: a button opens it. Its tabs are the four kinds, and its rows what the level's banks hold of the
       kind. A click on a row adds that thing; with the pad, A adds the lit row. A row that doesn't fit now is dim,
       with a red dot. */
    {
        static int shownRow = -1, shownKind = -1;
        if (v->palette) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        }
        bool toggle = ImGui::Button("Add");
        if (v->palette) {
            ImGui::PopStyleColor();
        }
        if (toggle) {
            netplay_forge_press(NETPLAY_FORGE_PALETTE);
        }
        if (pad) {
            forge_glyph(v->palette ? "B" : "RS");
        }
        if (v->editRefused == NETPLAY_FORGE_AT_ADD) {
            forge_cross();
        }
        if (v->palette) {
            float s = ImGui::GetFrameHeight();
            ImDrawList *list = ImGui::GetWindowDrawList();
            for (int k = 0; k < 4; k++) {
                char id[12];
                snprintf(id, sizeof id, "##kind%d", k);
                if (k > 0) {
                    ImGui::SameLine();
                }
                ImVec2 p = ImGui::GetCursorScreenPos();
                if (ImGui::InvisibleButton(id, ImVec2(s * 1.5f, s))) {
                    netplay_forge_palette_choose(k, -1);
                }
                if (k == v->paletteKind) {
                    list->AddRectFilled(p, ImVec2(p.x + s * 1.5f, p.y + s), IM_COL32(255, 160, 30, 90), 3.0f);
                    list->AddRect(p, ImVec2(p.x + s * 1.5f, p.y + s), IM_COL32(255, 160, 30, 255), 3.0f, 0, 2.0f);
                } else if (ImGui::IsItemHovered()) {
                    list->AddRect(p, ImVec2(p.x + s * 1.5f, p.y + s), IM_COL32(200, 200, 200, 200), 3.0f);
                }
                forge_kind_shape(list, ImVec2(p.x + s * 0.4f, p.y + s * 0.15f), s * 0.7f, k, 255);
            }
            if (pad) {
                forge_dpad_pair(0);
            }
            /* The list is as tall as the window leaves room for, up to 16 rows. */
            float rowH = ImGui::GetTextLineHeightWithSpacing();
            float room = (size.y - ImGui::GetCursorScreenPos().y - 150.0f * scale) / rowH;
            /* A short list is as tall as its rows. */
            room = room < 6.5f ? 6.5f : room > 16.5f ? 16.5f : room;
            if ((float)v->paletteCount + 1.0f < room) {
                room = (float)v->paletteCount + 1.0f;
            }
            ImGui::BeginChild("##choices", ImVec2(190.0f * scale, rowH * room), true);
            for (int i = 0; i < v->paletteCount; i++) {
                const netplay_forge_choice *c = &v->choices[i];
                char row[40];
                /* A line between the models of the level's own platforms and the banks' other models. */
                if (i > 0 && v->choices[i - 1].level && !c->level) {
                    ImGui::Separator();
                }
                snprintf(row, sizeof row, "%s##c%d", c->name, i);
                if (!c->fits) {
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.55f, 0.55f, 1.0f));
                }
                if (ImGui::Selectable(row, i == v->paletteChoice)) {
                    netplay_forge_palette_choose(v->paletteKind, i);
                    netplay_forge_press(NETPLAY_FORGE_ADD);
                }
                if (!c->fits) {
                    ImGui::PopStyleColor();
                    ImVec2 a = ImGui::GetItemRectMax();
                    float r = ImGui::GetTextLineHeight() * 0.22f;
                    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(a.x - r * 2.5f, a.y - ImGui::GetTextLineHeight() * 0.5f), r,
                                                                IM_COL32(230, 60, 60, 255), 12);
                }
                if (v->paletteKind == 0) {
                    /* The model's size: one to four small blocks, at the row's right. */
                    ImVec2 a = ImGui::GetItemRectMax();
                    float b = ImGui::GetTextLineHeight() * 0.28f, y = a.y - ImGui::GetTextLineHeight() * 0.5f;
                    float x = a.x - b * 5.0f - (c->fits ? 0.0f : b * 3.0f);
                    for (int k = 0; k < 4; k++) {
                        ImGui::GetWindowDrawList()->AddRectFilled(
                            ImVec2(x - (float)k * b * 1.4f - b, y - b * 0.5f - (float)(3 - k) * 0.0f), ImVec2(x - (float)k * b * 1.4f, y + b * 0.5f),
                            3 - k <= c->size ? IM_COL32(200, 200, 200, c->fits ? 255 : 120) : IM_COL32(80, 80, 80, 160));
                    }
                }
                /* The row that the pad or the keys moved to comes into sight. */
                if (i == v->paletteChoice && (shownRow != i || shownKind != v->paletteKind)) {
                    ImGui::SetScrollHereY(0.5f);
                }
            }
            shownRow = v->paletteChoice;
            shownKind = v->paletteKind;
            ImGui::EndChild();
            if (pad) {
                forge_dpad_pair(1);
                forge_glyph("A");
            }
        } else {
            shownRow = -1;
        }
        ImGui::Separator();
    }
    ImGui::BeginDisabled(v->undo == 0);
    if (ImGui::Button("Undo")) {
        netplay_forge_press(NETPLAY_FORGE_UNDO);
    }
    ImGui::EndDisabled();
    if (pad) {
        forge_dpad(1);
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(v->redo == 0);
    if (ImGui::Button("Redo")) {
        netplay_forge_press(NETPLAY_FORGE_REDO);
    }
    ImGui::EndDisabled();
    if (pad) {
        forge_dpad(0);
    }
    if (v->refused) {
        /* A red cross: the host refused the undo or redo. */
        forge_cross();
    }
    /* The back sides of faces that the game shows from one side only: see-through, in this picture only. */
    {
        bool back = netplay_forge_back_sides() != 0;
        if (ImGui::Checkbox("Back sides", &back)) {
            netplay_forge_set_back_sides(back);
            plog_printf("g64coopdx: forge: back sides %s", back ? "on" : "off");
        }
        /* For tests: G64_TEST_FORGE_PANEL makes the log say where the box is, when it has moved. */
        static int logOn = -1, lastX, lastY;
        ImVec2 box = ImVec2(ImGui::GetItemRectMin().x + ImGui::GetFrameHeight() * 0.5f,
                            (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f);
        if (logOn < 0) {
            logOn = getenv("G64_TEST_FORGE_PANEL") != NULL;
        }
        if (logOn && (abs((int)box.x - lastX) > 1 || abs((int)box.y - lastY) > 1)) {
            lastX = (int)box.x;
            lastY = (int)box.y;
            plog_printf("g64coopdx: forge: back sides box at %d %d", lastX, lastY);
        }
    }
    /* The save: the pack's name, and the button. A check mark for two seconds when the pack was written, a red
       cross when it wasn't. */
    {
        static char name[33];
        static bool naming;
        if (!naming) {
            snprintf(name, sizeof name, "%s", v->saveName);
        }
        forge_label("Name", labelW);
        ImGui::PushItemWidth(150.0f * scale);
        ImGui::InputText("##Name", name, sizeof name, ImGuiInputTextFlags_CallbackCharFilter, forge_name_filter);
        ImGui::PopItemWidth();
        {
            /* For tests: G64_TEST_FORGE_PANEL makes the log say where the name's field is, when it has moved. */
            static int logOn = -1, lastX, lastY;
            ImVec2 mid = ImVec2((ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f,
                                (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f);
            if (logOn < 0) {
                logOn = getenv("G64_TEST_FORGE_PANEL") != NULL;
            }
            if (logOn && (abs((int)mid.x - lastX) > 1 || abs((int)mid.y - lastY) > 1)) {
                lastX = (int)mid.x;
                lastY = (int)mid.y;
                plog_printf("g64coopdx: forge: name field at %d %d", lastX, lastY);
            }
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            netplay_forge_set_save_name(name);
        }
        naming = ImGui::IsItemActive();
        typing |= naming;
        if (ImGui::Button("Save")) {
            netplay_forge_set_save_name(name);
            netplay_forge_press(NETPLAY_FORGE_SAVE);
        }
        if (pad && v->palette) {
            /* The pad saves with both bumpers held for a second. */
            forge_glyph("LB");
            forge_glyph("RB");
            forge_hold(v->saveHold);
        }
        if (v->saveExists) {
            forge_over();
        }
        if (v->saved > 0) {
            forge_check();
        } else if (v->saved < 0) {
            forge_cross();
        }
    }
    if (!v->picked) {
        ImGui::Text("Speed  %gx", (double)v->speed);
    }
    ImGui::PopItemWidth();
    lastSize = ImGui::GetWindowSize();
    ImGui::End();
    forgeTyping = typing;
}
#endif

#ifdef PORT_STUDIO
static bool menu_online();

/* g64coopdx: a name takes only what both of the game's fonts draw, as on the start screen. */
static int name_filter(ImGuiInputTextCallbackData *data) {
    return data->EventChar < 128 && G64TitleDrawable((char)data->EventChar) ? 0 : 1;
}

/* g64coopdx: the player's own choices, also during a game: the start screen's OPTIONS (g64launcher.h) and the free
   camera. Each change is saved at once. Online, a new color or model goes to every machine through the host
   (session.h, profile), and a new name with the list of players. The free camera is online only. */
static void player_window() {
    static char name[17]; /* G64_NAME_MAX (session.h) and its end */
    static bool nameShown;
    if (!ImGui::Begin("Player", &win.player, ImGuiWindowFlags_AlwaysAutoResize)) {
        nameShown = false;
        ImGui::End();
        return;
    }
    if (menu_online()) {
        bool on = port_free_camera() != 0, invert = port_invert_y() != 0;
        if (ImGui::Checkbox("Free camera", &on)) {
            port_set_free_camera(on);
        }
        if (ImGui::Checkbox("Invert Y", &invert)) {
            port_set_invert_y(invert);
        }
    }
    int sens = port_mouse_sensitivity();
    ImGui::SetNextItemWidth(160.0f);
    if (ImGui::SliderInt("Mouse sensitivity", &sens, 1, 40)) {
        port_set_mouse_sensitivity(sens);
    }
    if (menu_online()) {
        ImGui::Separator();
        static const char *const kindLabel[2] = {"Glove model", "Ball model"};
        for (int kind = G64_MODEL_GLOVE; kind <= G64_MODEL_BALL; kind++) {
            int now = g64_model(kind);
            ImGui::SetNextItemWidth(160.0f);
            if (ImGui::BeginCombo(kindLabel[kind], G64ModelLabel(kind, now))) {
                for (int i = 0; i < G64ModelCount(kind); i++) {
                    if (ImGui::Selectable(G64ModelLabel(kind, i), i == now)) {
                        g64_set_model(kind, i);
                    }
                }
                ImGui::EndCombo();
            }
        }
        int pal = g64_palette();
        ImGui::SetNextItemWidth(160.0f);
        if (ImGui::BeginCombo("Colors", g64_palette_name(pal))) {
            for (int i = 0; i <= g64_palette_count(); i++) {
                if (ImGui::Selectable(g64_palette_name(i), i == pal)) {
                    g64_set_palette(i);
                }
            }
            ImGui::EndCombo();
        }
        if (g64_palette() == g64_palette_count()) {
            static const char *const colorLabel[2] = {"Glove color", "Ball color"};
            /* The colors of the start screen's list, by their names. */
            for (int kind = G64_MODEL_GLOVE; kind <= G64_MODEL_BALL; kind++) {
                int now = g64_shade_of(g64_custom_color(kind));
                ImGui::SetNextItemWidth(160.0f);
                if (ImGui::BeginCombo(colorLabel[kind], g64_shade_name(now))) {
                    for (int i = 0; i < g64_shade_count(); i++) {
                        if (ImGui::Selectable(g64_shade_name(i), i == now)) {
                            g64_set_custom_color(kind, g64_shade_rgb(i));
                        }
                    }
                    ImGui::EndCombo();
                }
            }
        }
        ImGui::Separator();
        bool tags = netplay_name_tags() != 0;
        if (ImGui::Checkbox("Name tags", &tags)) {
            g64_set_name_tags(tags);
        }
        /* The name is taken when its field lets go of the keyboard. */
        if (!nameShown) {
            snprintf(name, sizeof(name), "%s", netplay_name());
            nameShown = true;
        }
        ImGui::SetNextItemWidth(160.0f);
        ImGui::InputText("Name", name, sizeof(name), ImGuiInputTextFlags_CallbackCharFilter, name_filter);
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            g64_set_player_name(name);
        }
    }
    ImGui::End();
}
#endif

/* g64coopdx: 1 in an online game. The menu then offers only what is the player's own: the picture, the sound and
   the controls, the log, and the choices of the online pause menu. The studio, the enhancements, the cheats and
   the developer tools would change one machine's game only. */
static bool menu_online() {
#ifdef PORT_STUDIO
    return netplay_active() != 0;
#else
    return false;
#endif
}

void menu_bar() {
    if (!ImGui::BeginMainMenuBar()) {
        return;
    }
    if (ImGui::BeginMenu("Settings")) {
        ImGui::MenuItem("Graphics", NULL, &win.graphics);
        ImGui::MenuItem("Audio", NULL, &win.audio);
        ImGui::MenuItem("Controls", NULL, &win.controls);
#ifdef PORT_STUDIO
        ImGui::MenuItem("Player", NULL, &win.player);
#endif
        ImGui::EndMenu();
    }
#ifdef PORT_STUDIO
    if (menu_online()) {
        /* Singleplayer's tools play alone: no players to list and no chat. LEVEL SELECT has no cheats. */
        bool single = netplay_single() != 0;
        if (ImGui::BeginMenu(single ? "Game" : "Online game")) {
            /* The same choices as the controller's pause menu (netplay.c), for the mouse. Item 0 is Resume. After
               the game has ended for this player, only leaving is left. */
            bool over = netplay_failed() != 0;
            if (!over) {
                if (!single) {
                    ImGui::MenuItem("Players", NULL, &win.players);
                    ImGui::MenuItem("Chat", NULL, &win.chat);
                }
                if (netplay_cheats_offered())
                    ImGui::MenuItem("Cheats", NULL, &win.onlineCheats);
                /* The Forge's edit mode, as Tab and the pad's Back switch it. Only the level editor has it. */
                if (netplay_editor() &&
                    ImGui::MenuItem("Forge", "Tab", netplay_forge_active() || netplay_forge_waiting())) {
                    netplay_forge_toggle();
                    set_open(false);
                }
                ImGui::Separator();
            }
            for (int i = over ? netplay_pause_items() - 1 : 1; i < netplay_pause_items(); i++) {
                /* Leave asks once more, as Remove does. After the game has ended there's nothing to ask. */
                if (i == netplay_pause_items() - 1 && !over) {
                    if (!leaveAsked) {
                        if (ImGui::Selectable(netplay_pause_item(i), false, ImGuiSelectableFlags_DontClosePopups)) {
                            leaveAsked = true;
                        }
                    } else {
                        ImGui::TextDisabled("%s", netplay_leave_question());
                        if (ImGui::MenuItem("Yes")) {
                            netplay_pause_pick(i);
                            set_open(false);
                        }
                        if (ImGui::Selectable("No", false, ImGuiSelectableFlags_DontClosePopups)) {
                            leaveAsked = false;
                        }
                    }
                    continue;
                }
                if (ImGui::MenuItem(netplay_pause_item(i))) {
                    netplay_pause_pick(i);
                    set_open(false);
                }
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Log")) {
            ImGui::MenuItem("Log window", NULL, &win.log);
            ImGui::EndMenu();
        }
        if (netplay_failed()) {
            ImGui::TextDisabled("   %s", netplay_failure());
        }
        ImGui::EndMainMenuBar();
        return;
    }
#endif
    if (menu_tools_hidden()) {
        /* Playing alone: the settings, leaving the game and the log only. Leave asks once more, as in the online
           game. */
        if (soloOffer && ImGui::BeginMenu("Game")) {
            if (!leaveAsked) {
                if (ImGui::Selectable("Leave", false, ImGuiSelectableFlags_DontClosePopups)) {
                    leaveAsked = true;
                }
            } else {
                ImGui::TextDisabled("%s", "Leave?");
                if (ImGui::MenuItem("Yes")) {
                    soloLeave = true;
                    set_open(false);
                }
                if (ImGui::Selectable("No", false, ImGuiSelectableFlags_DontClosePopups)) {
                    leaveAsked = false;
                }
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Log")) {
            ImGui::MenuItem("Log window", NULL, &win.log);
            ImGui::EndMenu();
        }
        ImGui::TextDisabled("   Esc: close the menu");
        ImGui::EndMainMenuBar();
        return;
    }
#ifdef PORT_STUDIO
    /* The Enhancements and Cheats change the game's logic, which the timeline's recorded input would not replay. */
    if (ImGui::BeginMenu("Studio")) {
        if (ImGui::MenuItem("Pause", "all C buttons", studio_paused() != 0)) {
            studio_set_paused(!studio_paused());
        }
        ImGui::MenuItem("Start a level", NULL, &win.studioLevel);
        ImGui::EndMenu();
    }
#else
    if (ImGui::BeginMenu("Enhancements")) {
        ImGui::MenuItem("Enhancements", NULL, &win.enhancements);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Cheats")) {
        ImGui::MenuItem("Cheats", NULL, &win.cheats);
        ImGui::EndMenu();
    }
#endif
    if (ImGui::BeginMenu("Developer")) {
        ImGui::MenuItem("Developer tools", NULL, &win.developer);
        ImGui::MenuItem("Log window", NULL, &win.log);
        ImGui::EndMenu();
    }
    ImGui::TextDisabled("   Esc: close the menu");
    ImGui::EndMainMenuBar();
}

/* The colour of an actor's name by kind. */
ImU32 label_color(int kind) {
    switch (kind) {
        case PORT_DEBUG_HAND: return IM_COL32(255, 235, 60, 255);
        case PORT_DEBUG_BALL: return IM_COL32(255, 255, 255, 255);
        case PORT_DEBUG_ENEMY: return IM_COL32(255, 120, 120, 255);
        case PORT_DEBUG_PLATFORM: return IM_COL32(120, 170, 255, 255);
        case PORT_DEBUG_COLLECTABLE: return IM_COL32(120, 255, 140, 255);
    }
    return IM_COL32(220, 220, 220, 255);
}

/* Developer, Show object names: a label at each actor near the glove that is on the screen. The position is
   projected with the camera of the latest drawn frame, so the labels follow the picture. */
void draw_object_names() {
    enum { MAX_LABELS = 160, MAX_SHOWN = 100 };
    static PortDebugLabel labels[MAX_LABELS];
    GfxSceneView view;
    ImVec2 size = ImGui::GetIO().DisplaySize;
    ImDrawList *list = ImGui::GetBackgroundDrawList();
    ImVec2 placed[MAX_SHOWN];
    int shown = 0;
    long n;

    if (!gfx_scene_view(&view)) {
        return;
    }
    n = port_debug_labels(labels, MAX_LABELS, (float)cfg->debugRange);
    for (long i = 0; i < n && shown < MAX_SHOWN; i++) {
        float sx, sy, depth;
        ImVec2 box;
        ImVec2 at;
        const char *text = labels[i].name;
        ImVec2 textSize = ImGui::CalcTextSize(text);

        if (!gfx_scene_project(&view, labels[i].pos[0], labels[i].pos[1], labels[i].pos[2], &sx, &sy, &depth)) {
            continue;
        }
        /* Only the picture's own area counts as the screen. */
        if (sx < view.frameX || sx > view.frameX + view.frameW || sy < view.frameY || sy > view.frameY + view.frameH) {
            continue;
        }
        at = ImVec2(sx * size.x, sy * size.y);
        box = ImVec2(at.x - textSize.x * 0.5f, at.y - textSize.y - 6.0f);
        /* A label that would lie on one already drawn moves down, to the next free row. */
        for (int tries = 0; tries < 6; tries++) {
            bool clash = false;

            for (int k = 0; k < shown; k++) {
                if (fabsf(placed[k].x - box.x) < textSize.x + 8.0f && fabsf(placed[k].y - box.y) < textSize.y + 2.0f) {
                    clash = true;
                    break;
                }
            }
            if (!clash) {
                break;
            }
            box.y += textSize.y + 3.0f;
        }
        placed[shown++] = box;
        list->AddCircleFilled(at, 2.5f, label_color(labels[i].kind));
        list->AddRectFilled(ImVec2(box.x - 3.0f, box.y - 1.0f), ImVec2(box.x + textSize.x + 3.0f, box.y + textSize.y + 1.0f),
                            IM_COL32(0, 0, 0, 160), 2.0f);
        list->AddText(box, label_color(labels[i].kind), text);
    }
}

void save_test_shot(int w, int h) {
#ifdef _WIN32
#define GL_CALL __attribute__((stdcall))
#else
#define GL_CALL
#endif
    typedef void (GL_CALL *ReadPixels)(int, int, int, int, unsigned, unsigned, void *);
    ReadPixels rp = (ReadPixels)SDL_GL_GetProcAddress("glReadPixels");
    const char *path = getenv("WEEMITT_MENU_SHOT");
    unsigned char *px = (unsigned char *)malloc((size_t)w * h * 3);
    FILE *f = fopen(path ? path : "weemitt-menu.ppm", "wb");

    if (rp && px && f) {
        rp(0, 0, w, h, 0x1907 /* GL_RGB */, 0x1401 /* GL_UNSIGNED_BYTE */, px);
        fprintf(f, "P6\n%d %d\n255\n", w, h);
        for (int y = h - 1; y >= 0; y--) {
            fwrite(px + (size_t)y * w * 3, 3, (size_t)w, f);
        }
    }
    if (f) fclose(f);
    free(px);
}

}  // namespace

/* g64coopdx: the one switch for the developer tools and the studio tools (menu.h). The studio build, which is the
   online program, has them off: the menu doesn't show them, and their keys and variables do nothing. */
extern "C" int menu_tools_hidden(void) {
#ifdef PORT_STUDIO
    return 1;
#else
    return 0;
#endif
}

extern "C" {

void menu_init(SDL_Window *window, SDL_GLContext gl, Settings *st) {
    gameWindow = window;
    cfg = st;
    settings_path(cfgPath, sizeof(cfgPath));
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = NULL;
    /* No keyboard navigation: the arrow keys and the others go to the game while the menu is open. */
    ImGui::StyleColorsDark();
    ImGui::GetStyle().WindowRounding = 4.0f;
    ImGui_ImplSDL2_InitForOpenGL(window, gl);
    ImGui_ImplOpenGL3_Init("#version 330 core");
    plog_ring_enable();
    const char *t = getenv("WEEMITT_MENU_TEST");
    if (t) {
        testFrames = atol(t);
    }
}

void menu_shutdown(void) {
    save_settings();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
}

int menu_handle_event(const SDL_Event *e) {
    if (rebindInput >= 0 && rebindPad) {
        char devName[8];
        bool joy = port_input_device(devName, sizeof(devName)) == PORT_DEVICE_JOYSTICK;
        int code = 0;

        if (joy) {
            if (e->type == SDL_JOYBUTTONDOWN) {
                code = settings_joy_code_from_button(e->jbutton.button);
            } else if (e->type == SDL_JOYAXISMOTION) {
                code = settings_joy_code_from_axis(e->jaxis.axis, e->jaxis.value);
            } else if (e->type == SDL_JOYHATMOTION) {
                code = settings_joy_code_from_hat(e->jhat.hat, e->jhat.value);
            }
        } else if (e->type == SDL_CONTROLLERBUTTONDOWN) {
            code = e->cbutton.button + 1;
        } else if (e->type == SDL_CONTROLLERAXISMOTION) {
            code = settings_pad_code_from_axis(e->caxis.axis, e->caxis.value);
        }
        if (code > 0) {
            if (joy) {
                bind_joy(rebindInput, rebindSlot, code);
            } else {
                bind_pad(rebindInput, rebindSlot, code);
            }
            rebindInput = -1;
            rebindPad = false;
            return 1;
        }
    }
    if (rebindDev != 0 && e->type == SDL_KEYDOWN && !e->key.repeat) {
        if (e->key.keysym.scancode != SDL_SCANCODE_ESCAPE) {
            int *mine = rebindDev == 1 ? &cfg->pauseKey : &cfg->stepKey;
            int *other = rebindDev == 1 ? &cfg->stepKey : &cfg->pauseKey;

            /* A key does one thing: the other frame step key gives it up. */
            if (*other == (int)e->key.keysym.scancode) {
                *other = 0;
            }
            *mine = e->key.keysym.scancode;
            settingsDirty = true;
        }
        rebindDev = 0;
        return 1;
    }
#ifdef PORT_STUDIO
    /* g64coopdx: the letter of the chat key arrives as text right after the key: it isn't typed into the line. */
    if (skipText && e->type == SDL_TEXTINPUT) {
        skipText = false;
        return 1;
    }
    if (e->type == SDL_KEYDOWN) {
        skipText = false;
    }
    /* g64coopdx: Y opens the chat's line in an online game, unless the player gave Y to an input. */
    if (e->type == SDL_KEYDOWN && !e->key.repeat && e->key.keysym.scancode == SDL_SCANCODE_Y && !menuOpen &&
        menu_online() && !netplay_failed() && rebindInput < 0 && !forge_typing()) {
        bool bound = false;
        for (int i = 0; i < IN_COUNT; i++) {
            for (int s = 0; s < KEY_SLOTS; s++) {
                bound |= cfg->keys[i][s] == SDL_SCANCODE_Y;
            }
        }
        if (!bound) {
            set_open(true);
            quickChat = true;
            quickFocused = false;
            skipText = SDL_IsTextInputActive() == SDL_TRUE;
            return 1;
        }
    }
#endif
    if (e->type == SDL_KEYDOWN && !e->key.repeat) {
        SDL_Scancode sc = e->key.keysym.scancode;

        if (rebindInput >= 0) {
            if (sc != SDL_SCANCODE_ESCAPE && !rebindPad) {
                bind_key(rebindInput, rebindSlot, sc);
            }
            rebindInput = -1;
            rebindPad = false;
            return 1;
        }
#ifdef PORT_STUDIO
        /* g64coopdx: in the Forge, Esc first ends the typing in a field, then closes the palette. Only then it
           opens the menu. */
        if (sc == SDL_SCANCODE_ESCAPE && !menuOpen && forge_typing()) {
            forgeUnfocus = true;
            return 1;
        }
        if (sc == SDL_SCANCODE_ESCAPE && !menuOpen && netplay_active() && netplay_forge_active() &&
            netplay_forge_panel()->palette) {
            netplay_forge_press(NETPLAY_FORGE_CLOSE);
            return 1;
        }
#endif
        if (sc == SDL_SCANCODE_ESCAPE) {
            set_open(!menuOpen);
            return 1;
        }
    }
#ifdef PORT_STUDIO
    if (!menuOpen && netplay_active() && netplay_forge_active() && forgeShown) {
        /* g64coopdx: the Forge's panel shows with the menu closed: the mouse works on it, and its number fields take
           the keyboard while one of them is typed in. */
        bool mouse = e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_MOUSEBUTTONUP || e->type == SDL_MOUSEMOTION
                     || e->type == SDL_MOUSEWHEEL;
        bool keys = e->type == SDL_KEYDOWN || e->type == SDL_KEYUP || e->type == SDL_TEXTINPUT;
        if (mouse || keys) {
            ImGui_ImplSDL2_ProcessEvent(e);
        }
        /* A press outside the panel ends the typing there, and applies the number. It picks and drops nothing. */
        if (e->type == SDL_MOUSEBUTTONDOWN && !ImGui::GetIO().WantCaptureMouse && forgeTyping) {
            forgeUnfocus = true;
            return 1;
        }
        return (mouse && e->type != SDL_MOUSEMOTION && ImGui::GetIO().WantCaptureMouse) || (keys && forgeTyping);
    }
    if (!menuOpen && studio_paused() && !menu_tools_hidden()) {
        /* The studio bar shows while paused: the mouse works on it. */
        ImGui_ImplSDL2_ProcessEvent(e);
        return (e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_MOUSEBUTTONUP || e->type == SDL_MOUSEMOTION
                || e->type == SDL_MOUSEWHEEL) && ImGui::GetIO().WantCaptureMouse;
    }
#endif
    if (menuOpen) {
        ImGui_ImplSDL2_ProcessEvent(e);
        /* Keys that act on the window (F11, Alt+Enter) still reach the platform layer. */
        return e->type != SDL_JOYDEVICEADDED && e->type != SDL_JOYDEVICEREMOVED && e->type != SDL_CONTROLLERDEVICEADDED
               && e->type != SDL_CONTROLLERDEVICEREMOVED && e->type != SDL_KEYDOWN && e->type != SDL_KEYUP && e->type != SDL_QUIT && e->type != SDL_WINDOWEVENT;
    }
    return 0;
}

int menu_is_open(void) {
    return menuOpen;
}

int menu_takes_keys(void) {
#ifdef PORT_STUDIO
    if (forge_typing()) {
        return 1;
    }
#endif
    if (keys_held_back()) {
        return 1;
    }
    if (!menuOpen) {
        return 0;
    }
    if (rebindInput >= 0 || rebindDev != 0) {
        return 1;
    }
#ifdef PORT_STUDIO
    if (quickChat) {
        return 1;
    }
#endif
    return ImGui::GetCurrentContext() != NULL && ImGui::GetIO().WantTextInput;
}

void menu_open(void) {
    set_open(true);
}

void menu_set_open(int open) {
    set_open(open != 0);
}

void menu_close_windows(void) {
    memset(&win, 0, sizeof win);
}

void menu_open_window(int which) {
    set_open(true);
    win.graphics = which == MENU_WINDOW_GRAPHICS;
    win.audio = which == MENU_WINDOW_AUDIO;
    win.controls = which == MENU_WINDOW_CONTROLS;
    win.player = which == MENU_WINDOW_PLAYER;
}

void menu_offer_leave(int on) {
    soloOffer = on != 0;
    soloLeave = false;
}

int menu_take_leave(void) {
    int r = soloLeave ? 1 : 0;
    soloLeave = false;
    return r;
}

void menu_draw(SDL_Window *window) {
    frameCount++;
#ifdef PORT_STUDIO
    {
        static long chatAt = -2;
        static long onlineFrames;
        if (chatAt == -2) {
            chatAt = getenv("G64_TEST_CHAT_FOCUS") ? atol(getenv("G64_TEST_CHAT_FOCUS")) : -1;
        }
        if (menu_online() && onlineFrames + 1 == chatAt) {
            set_open(true);
            win.chat = true;
            chatFocus = true;
        }
        if (cheatMarks < 0) {
            cheatMarks = getenv("G64_TEST_CHEATS") ? atoi(getenv("G64_TEST_CHEATS")) : 0;
        }
        if (menu_online() && ++onlineFrames == cheatMarks) {
            set_open(true);
            win.onlineCheats = true;
        }
        /* Singleplayer's CHEATS opens the Cheats window when its game starts. */
        static bool wasOnline;
        bool online = menu_online();
        if (online && !wasOnline && netplay_single() == NETPLAY_SINGLE_CHEATS) {
            set_open(true);
            win.onlineCheats = true;
        }
        wasOnline = online;
    }
#endif
    if (menu_tools_hidden()) {
        cfg->showCollision = cfg->collisionDepth = cfg->showNames = cfg->pauseLogic = 0;
        cfg->debugPad = DEBUGPAD_OFF;
    }
    if (testFrames >= 0 && frameCount == testFrames) {
        /* WEEMITT_MENU_WINDOWS=none keeps the menu closed and =developer opens only the Developer window. */
        const char *which = getenv("WEEMITT_MENU_WINDOWS");
        /* WEEMITT_OVERLAYS=collision,depth,names,pause turns the Developer window's tools on. */
        const char *tools = getenv("WEEMITT_OVERLAYS");

        if (menu_tools_hidden()) {
            tools = NULL;
        }
        if (which == NULL || strcmp(which, "none") != 0) {
            set_open(true);
            if (which != NULL && !strcmp(which, "developer") && !menu_tools_hidden()) {
                win.developer = true;
            } else {
                win.graphics = win.audio = win.controls = win.enhancements = win.cheats = win.developer = win.log = true;
                win.players = win.chat = win.player = true;
                showFps = true;
            }
        }
        if (tools != NULL) {
            cfg->showCollision = strstr(tools, "collision") != NULL;
            cfg->collisionDepth = strstr(tools, "depth") != NULL;
            cfg->showNames = strstr(tools, "names") != NULL;
            cfg->pauseLogic = strstr(tools, "pause") != NULL;
        }
        plog_printf("menu test: the log window shows the latest lines");
    }
#ifdef PORT_STUDIO
    bool tags = menu_online() && netplay_name_tags() && !netplay_failed();
    bool forge = menu_online() && (netplay_forge_active() || netplay_forge_waiting()) && !netplay_failed();
    if (!forge) {
        forgeShown = forgeTyping = false;
    }
    if (!menuOpen && !showFps && !rec_active() && !cfg->showNames && !cfg->pauseLogic && testFrames < 0
        && !studio_paused() && !tags && !forge) {
        return;
    }
#else
    if (!menuOpen && !showFps && !rec_active() && !cfg->showNames && !cfg->pauseLogic && testFrames < 0) {
        return;
    }
#endif
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL2_NewFrame();
    ImGui::NewFrame();
    /* A text field (the chat's line, a number typed in a window) needs SDL's text input, which the backend no longer
       turns on. The start screen turns it off when it ends (g64launcher.cpp). It stays on after this. */
    if (ImGui::GetIO().WantTextInput && !SDL_IsTextInputActive()) {
        SDL_StartTextInput();
    }
#ifdef PORT_STUDIO
    if (tags) {
        draw_name_tags();
    }
    if (forge) {
        forge_panel();
    }
    if (menuOpen && quickChat) {
        quick_chat_window();
    } else
#endif
    if (menuOpen) {
        menu_bar();
        /* Fresh windows start in a tidy cascade below the bar. */
        ImGui::SetNextWindowPos(ImVec2(20, 40), ImGuiCond_FirstUseEver);
        if (win.graphics) graphics_window();
        ImGui::SetNextWindowPos(ImVec2(20, 262), ImGuiCond_FirstUseEver);
        if (win.audio) audio_window();
        ImGui::SetNextWindowPos(ImVec2(480, 40), ImGuiCond_FirstUseEver);
        if (win.controls) controls_window();
#ifdef PORT_STUDIO
        ImGui::SetNextWindowPos(ImVec2(480, 300), ImGuiCond_FirstUseEver);
        if (win.player) player_window();
#endif
        /* g64coopdx: not in an online game (menu_online), and not where the tools are hidden. */
        if (!menu_online() && !menu_tools_hidden()) {
            ImGui::SetNextWindowPos(ImVec2(20, 410), ImGuiCond_FirstUseEver);
            if (win.enhancements) enhancements_window();
            ImGui::SetNextWindowPos(ImVec2(20, 560), ImGuiCond_FirstUseEver);
            if (win.cheats) cheats_window();
            ImGui::SetNextWindowPos(ImVec2(250, 40), ImGuiCond_FirstUseEver);
            if (win.developer) developer_window();
        }
        if (win.log) log_window();
#ifdef PORT_STUDIO
        if (win.studioLevel && !menu_online() && !menu_tools_hidden()) studio_level_window();
        if (menu_online()) {
            ImGui::SetNextWindowPos(ImVec2(250, 300), ImGuiCond_FirstUseEver);
            if (win.players) players_window();
            /* The chat's line stays inside a small window: the window starts 280 points above its bottom. */
            float chatY = ImGui::GetIO().DisplaySize.y - 280.0f;
            ImGui::SetNextWindowPos(ImVec2(20, chatY < 40.0f ? 40.0f : chatY > 420.0f ? 420.0f : chatY),
                                    ImGuiCond_FirstUseEver);
            /* A Chat window that opens gives its line the keyboard. */
            if (win.chat && !chatWasOpen) {
                chatFocus = true;
            }
            chatWasOpen = win.chat;
            if (win.chat) chat_window();
            /* At the window's right edge: the middle of the picture, where a tip shows, stays free. */
            ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x - 10.0f, 30.0f), ImGuiCond_FirstUseEver,
                                    ImVec2(1.0f, 0.0f));
            if (win.onlineCheats && netplay_cheats_offered()) online_cheats_window();
        }
#endif
    }
#ifdef PORT_STUDIO
    if ((menuOpen || studio_paused()) && !menu_online() && !menu_tools_hidden()) {
        studio_bar();
        studio_search_window();
    }
#endif
    if (showFps) {
        char text[48];

        snprintf(text, sizeof(text), cfg->fpsCap > 0 ? "%.0f FPS (cap %d)" : "%.0f FPS", ImGui::GetIO().Framerate, cfg->fpsCap);
        ImGui::GetForegroundDrawList()->AddText(ImVec2(8, menuOpen ? 28.0f : 6.0f), IM_COL32(255, 255, 0, 255), text);
    }
    if (cfg->showNames) {
        draw_object_names();
    }
    if (cfg->pauseLogic) {
        char text[96];
        ImVec2 size = ImGui::GetIO().DisplaySize;
        float top = menuOpen ? 26.0f : 4.0f;
        ImVec2 textSize;

        snprintf(text, sizeof(text), "PAUSED   %s: step   %s: resume", key_name(cfg->stepKey), key_name(cfg->pauseKey));
        textSize = ImGui::CalcTextSize(text);
        ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2((size.x - textSize.x) * 0.5f - 6.0f, top),
                                                      ImVec2((size.x + textSize.x) * 0.5f + 6.0f, top + textSize.y + 4.0f),
                                                      IM_COL32(0, 0, 0, 170), 3.0f);
        ImGui::GetForegroundDrawList()->AddText(ImVec2((size.x - textSize.x) * 0.5f, top + 2.0f), IM_COL32(255, 200, 60, 255), text);
    }
    if (rec_active()) {
        /* The marker sits at the right edge, so it never covers the FPS text. */
        float x = ImGui::GetIO().DisplaySize.x - 44.0f;

        ImGui::GetForegroundDrawList()->AddCircleFilled(ImVec2(x, menuOpen ? 36.0f : 14.0f), 5.0f, IM_COL32(230, 30, 30, 255));
        ImGui::GetForegroundDrawList()->AddText(ImVec2(x + 10.0f, menuOpen ? 28.0f : 6.0f), IM_COL32(255, 255, 255, 255), "REC");
    }
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    if (testFrames >= 0 && frameCount == testFrames + 3) {
        int w, h;
        SDL_GL_GetDrawableSize(window, &w, &h);
        save_test_shot(w, h);
        SDL_Event q;
        q.type = SDL_QUIT;
        SDL_PushEvent(&q);
    }
}

}  // extern "C"
