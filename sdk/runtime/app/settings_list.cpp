// every setting the settings file holds, described once: the host's here, the game's in GameInfo::options. No
// platform code, so the list can be checked anywhere.
#include <algorithm>
#include <string>

#include "app/app.h"
#include "core/input.h"

namespace app {

namespace {
std::vector<const char*> ScreenChoices() {
    std::vector<const char*> c;
    for (const std::string& n : ScreenNames()) c.push_back(n.c_str());
    return c;
}
}  // namespace

// the host's settings, then the game's; the defaults are the values here before Load
std::vector<cfg::Desc> SettingsList() {
    using cfg::Type;
    Settings& s = Get();
    static_assert(sizeof(DisplayMode) == sizeof(uint32_t));
    uint32_t* mode = reinterpret_cast<uint32_t*>(&s.display_mode);
    // labels and help as ROTK Fix words them, so the launcher reads the same for every game
    std::vector<cfg::Desc> l = {
        {"display", "mode", Type::Choice, "Display mode",
         "Borderless: fills the screen and switches instantly with Alt-Tab (recommended).\n"
         "Fullscreen: the screen switches to the chosen resolution and refresh rate.\n"
         "Windowed: a normal window you can move around.",
         nullptr, mode, nullptr, 0, 0, {"fullscreen", "borderless", "windowed"}, "display_mode", nullptr,
         {"Fullscreen", "Borderless", "Windowed"}},
        {"display", "screen", Type::Choice, "Monitor", "Which screen the game runs on.", nullptr, nullptr, &s.screen, 0,
         0, ScreenChoices()},
        {"display", "refresh", Type::Int, "Refresh rate",
         "Only used in fullscreen. Borderless and windowed use the desktop's refresh rate. 0 is the highest the screen "
         "offers.",
         nullptr, &s.refresh, nullptr, 0, 500},
        {"display", "width", Type::Int, "Width",
         "The size of the picture on screen, with height. 0 uses the screen's own size.", nullptr, &s.width, nullptr, 0,
         16384, {}, "width"},
        {"display", "height", Type::Int, "Height",
         "The size of the picture on screen, with width. 0 uses the screen's own size.", nullptr, &s.height, nullptr, 0,
         16384, {}, "height"},
        {"display", "vsync", Type::Bool, "V-Sync",
         "Prevents tearing. The frame rate can't go above the screen's refresh rate.", &s.vsync, nullptr, nullptr, 0, 0,
         {}, "vsync"},
        {"display", "show_fps", Type::Bool, "Frame rate counter",
         "Shows the frames per second in the top right corner of the screen.", &s.show_fps},
        {"display", "render_percent", Type::Choice, "Render resolution",
         "The game is drawn at this share of the screen's size, then fitted to it. Above 100% gives a cleaner, sharper "
         "picture (supersampling) and costs speed; below 100% is faster but softer. 100% is the screen's own size.",
         nullptr, &s.render_percent, nullptr, 0, 0, {"50", "75", "100", "125", "150", "200", "250", "300"},
         "render_percent", nullptr,
         {"50%", "75%", "100% (screen's own)", "125%", "150%", "200% (supersampling)", "250% (supersampling)",
          "300% (supersampling)"}},
        {"graphics", "anti_aliasing", Type::Choice, "Anti-aliasing",
         "Smooths jagged edges (MSAA). Higher costs speed, most of all with a high render resolution.", nullptr,
         &s.msaa, nullptr, 0, 0, {"0", "2", "4", "8"}, nullptr, nullptr, {"Off", "2x", "4x", "8x"}},
        {"graphics", "smaa", Type::Bool, "SMAA (recommended)",
         "Smooths jagged edges after the picture is drawn, including the outlines of leaves and grass that "
         "anti-aliasing misses. Works with anti-aliasing on or off; costs very little.",
         &s.smaa},
        {"graphics", "upscaler", Type::Choice, "Upscaler",
         "Draws the game smaller and rebuilds a sharp, smooth picture from several frames: faster, and it smooths jagged "
         "edges as well. FSR and XeSS work on any graphics card (FSR 4 on the newest AMD ones, XeSS best on Intel's); "
         "DLSS needs an NVIDIA RTX card. Replaces Render resolution and Anti-aliasing while on. DLSS takes effect at the "
         "next start.",
         nullptr, &s.upscaler, nullptr, 0, 0, {"0", "1", "2", "3"}, nullptr, nullptr,
         {"Off", "AMD FSR (experimental)", "NVIDIA DLSS (experimental)", "Intel XeSS (experimental)"}},
        {"graphics", "upscaler_quality", Type::Choice, "Upscaler quality",
         "How much smaller the game is drawn for the upscaler. Native draws it at full size and only smooths it (DLAA "
         "with DLSS); Quality is the best balance; Performance and Ultra performance are fastest but softer.",
         nullptr, &s.upscaler_quality, nullptr, 0, 0, {"0", "1", "2", "3", "4"}, nullptr, nullptr,
         {"Native", "Quality", "Balanced", "Performance", "Ultra performance"}},
        {"graphics", "frame_generation", Type::Choice, "Frame generation (experimental)",
         "Shows made-up frames between the ones the game draws, so 3D scenes move more smoothly. Uses the upscaler's "
         "own: FSR's (any card), XeSS's (any card) or DLSS's (NVIDIA RTX 40 and 50). Adds a little delay to the "
         "controls. Takes effect at the next start.",
         nullptr, &s.frame_generation, nullptr, 0, 0, {"off", "on"}, nullptr, nullptr, {"Off", "On (experimental)"}},
        {"graphics", "frame_generation_frames", Type::Choice, "Frame generation amount",
         "How many frames are shown for each one drawn. 2x works everywhere; 3x and 4x need DLSS on an RTX 50 card or "
         "XeSS on an Intel Arc card (others make 2x). Takes effect at the next start.",
         nullptr, &s.frame_generation_frames, nullptr, 0, 0, {"2", "3", "4"}, nullptr, nullptr, {"2x", "3x", "4x"}},
        {"graphics", "anisotropic_filtering", Type::Choice, "Texture filtering",
         "Anisotropic filtering: keeps ground and walls sharp at a distance.", nullptr, &s.aniso, nullptr, 0, 0,
         {"0", "2", "4", "8", "16"}, "anisotropic_filtering", nullptr, {"Off", "2x", "4x", "8x", "16x"}},
        {"graphics", "lod_bias", Type::Float, "Texture sharpness",
         "Shows textures at higher detail sooner. Too high can shimmer. 0.00 is the game's own.", nullptr, nullptr,
         nullptr, -100, 0, {}, nullptr, &s.lod_bias},
        {"graphics", "console_textures", Type::Bool, "Original texture softness",
         "At high resolutions the game's textures show their full, raw detail (lava, rock and water look grainier "
         "than on a TV). This draws them at the detail the Xbox used at its own resolution: softer, as you remember "
         "them. Menus and the HUD are not changed.",
         &s.console_textures},
        {"graphics", "sharpening", Type::Int, "Sharpening",
         "Crisper picture. 0 turns it off. While playing, [ switches it on and off to compare.", nullptr, &s.sharpening,
         nullptr, 0, 100},
        {"graphics", "smooth_2d", Type::Bool, "Smooth menus and HUD",
         "Menu pictures, icons and text that the game draws unfiltered are upscaled smoothly instead of turning into "
         "blocks at higher render resolutions. Off: as the game draws them.",
         &s.smooth_2d},
        {"graphics", "colour_look", Type::Choice, "Colour look",
         "Original: the game's own colours.\nFilm: richer contrast, cool shadows and warm highlights.\nVivid: stronger "
         "colour.\nDark fantasy: cooler and moodier, with less colour.\nWhile playing, ] switches between them.",
         nullptr, &s.colour_look, nullptr, 0, 0, {"original", "film", "vivid", "dark"}, nullptr, nullptr,
         {"Original", "Film", "Vivid", "Dark fantasy"}},
        {"graphics", "look_strength", Type::Int, "Look strength", "How strongly the colour look is applied.", nullptr,
         &s.look_strength, nullptr, 0, 100},
        {"graphics", "brightness", Type::Float, "Brightness",
         "1.00 is the game's own picture. Higher lifts dark scenes and caves without washing out white.", nullptr,
         nullptr, nullptr, 50, 200, {}, nullptr, &s.brightness},
        {"graphics", "hdr", Type::Bool, "HDR",
         "For HDR screens with Windows HDR on: fire, sky and lights shine brighter. The game was made for normal "
         "screens, so this brightens what it drew rather than adding detail. On other screens the picture stays as it is.",
         &s.hdr},
        {"graphics", "renderer", Type::Choice, "Renderer",
         "Direct3D 12 is recommended: it has the upscalers and frame generation, and it's the one tested most. Vulkan "
         "is there for set-ups where Direct3D 12 doesn't work (some Wine and Mac set-ups); it isn't recommended "
         "otherwise. If Vulkan can't start, Direct3D 12 is used; if Direct3D 12 can't start, Vulkan is used and a "
         "note says so. Takes effect at the next start.",
         nullptr, &s.renderer, nullptr, 0, 0, {"0", "1"}, nullptr, nullptr,
         {"Direct3D 12 (recommended)", kGame.vulkan_label ? kGame.vulkan_label : "Vulkan (not recommended)"}},
        {"graphics", "widescreen", Type::Bool, "Widescreen correction",
         "Shows more at the sides. Off keeps the original 4:3 picture, with bars at the sides.", &s.widescreen, nullptr,
         nullptr, 0, 0, {}, "widescreen"},
        {"graphics", "movie_display", Type::Choice, "Movie display",
         "Fit: the movies fill a wide screen with correct proportions (the black bars above and below the film are "
         "cut off).\nStretch: the whole movie frame is stretched to the screen.\n4:3: the movie as on the console, with "
         "bars at the sides.\nZoom: as Fit, and the movies made for a 4:3 screen fill a wide screen too, their top and "
         "bottom cut off.",
         nullptr, &s.movie_display, nullptr, 0, 0, {"fit", "stretch", "4:3", "zoom"}, nullptr, nullptr,
         {"Fit", "Stretch", "4:3", "Zoom"}},
        {"graphics", "movie_subtitles", Type::Bool, "Movie subtitles",
         "Subtitles for the film clips, from subtitle files (.srt) in the subtitles folder beside the game, named as "
         "the movie (the log names each movie as it starts). The games have none of their own.",
         &s.movie_subtitles},
        {"graphics", "movie_sharpening", Type::Int, "Sharper cutscenes",
         "The movies are only 640 x 480. This sharpens them at their own pixel size before they are stretched to your "
         "screen, so faces and edges look crisper. 0 shows them as the game always did.",
         nullptr, &s.movie_sharpening, nullptr, 0, 100},
        {"graphics", "cutscene_audio_delay", Type::Int, "Cutscene sound delay",
         "Bluetooth speakers and headphones play sound late. This holds the movie picture back to match (150-300 ms is "
         "typical). 0 = off.",
         nullptr, &s.movie_delay, nullptr, 0, 500},
        {"audio", "speakers", Type::Choice, "Speakers",
         "Auto: 5.1 surround when Windows' sound output is set up for 5.1 (or more), stereo otherwise.\nStereo: two "
         "speakers or headphones.\n5.1: centre, sub and rear speakers get their own sound, as on the Xbox with a 5.1 "
         "system. Takes effect when the game starts.",
         nullptr, &s.speakers, nullptr, 0, 0, {"auto", "stereo", "5.1"}, nullptr, nullptr,
         {"Auto (recommended)", "Stereo", "5.1 surround"}},
        {"textures", "replace", Type::Bool, "Use texture packs",
         "Shows sharper or remade pictures from texture packs. A pack goes in its own folder inside textures\\replace; "
         "remove the folder to go back to the original pictures.",
         &s.texture_replace},
        {"textures", "dump", Type::Bool, "Save game textures",
         "For making texture packs: every picture the game uses is saved as a PNG in textures\\dump as you play. Levels "
         "load a little slower the first time. Turn it off when you have what you need.",
         &s.texture_dump, nullptr, nullptr, 0, 0, {}, "texture_dump"},
        {"input", "vibration", Type::Int, "Vibration",
         "Controller rumble from the original Xbox version. 0 turns it off.", nullptr, &s.vibration, nullptr, 0, 100},
        {"input", "stick_deadzone", Type::Int, "Stick deadzone",
         "How far a stick must move before it counts, in % of its travel. 0 leaves it to the game, as on the Xbox; "
         "raise it if your character drifts.",
         nullptr, &s.stick_deadzone, nullptr, 0, 50},
        {"input", "trigger_threshold", Type::Int, "Trigger sensitivity",
         "How far the triggers must be pulled to count as pressed, in % of their travel. 0 leaves it to the game, as "
         "on the Xbox.",
         nullptr, &s.trigger_threshold, nullptr, 0, 90},
        {"network", "join_ip", Type::String, "Co-op host address",
         "Also looks for a co-op host at this address, past the local network. Empty searches the local network only.",
         nullptr, nullptr, &s.join_ip, 0, 0, {}, "join_ip"},
    };
    if (kGame.camera_invert) {
        l.push_back({"input", "invert_camera_y", Type::Bool, "Invert camera up/down",
                     "Reverses up and down on the right stick (and the mouse camera) for the camera, for players used to "
                     "inverted camera controls.", &s.invert_camera_y});
        l.push_back({"input", "invert_camera_x", Type::Bool, "Invert camera left/right",
                     "Reverses left and right on the right stick (and the mouse camera) for the camera.",
                     &s.invert_camera_x});
    }
    if (kGame.online_coop) {
        l.push_back({"network", "online_coop", Type::Choice, "Online co-op",
                     "Play co-op with a friend over the internet. Host: you are player 1 and your friend joins you; your "
                     "save and settings are used for both. Join: you are player 2 in your friend's game. Off: as usual.",
                     nullptr, nullptr, &s.online_coop, 0, 0, {"off", "host", "join"}, nullptr, nullptr,
                     {"Off", "Host (player 1)", "Join (player 2)"}});
        l.push_back({"network", "online_address", Type::String, "Friend's address",
                     "Joining: the address player 1's game showed when it started (their internet address). Not needed "
                     "to host.",
                     nullptr, nullptr, &s.online_address});
        l.push_back({"network", "online_port", Type::Int, "Online co-op port",
                     "The UDP port both games use. The host's router is asked to open it; if it can't, forward it by "
                     "hand. Both players must use the same one.",
                     nullptr, &s.online_port, nullptr, 1024, 65535});
    }
    // [controls]: which controller button presses each Xbox button, named by what the game does with it
    static const char* const kKeys[8] = {"a", "b", "x", "y", "black", "white", "left_trigger", "right_trigger"};
    static const char* const kXbox[8] = {"Xbox A", "Xbox B", "Xbox X", "Xbox Y", "Xbox Black", "Xbox White",
                                         "Xbox left trigger", "Xbox right trigger"};
    std::vector<const char*> sources(std::begin(input::kSources), std::end(input::kSources));
    std::vector<const char*> names(std::begin(input::kSourceNames), std::end(input::kSourceNames));
    for (int i = 0; i < (kGame.remap_controls ? 8 : 0); i++) {
        const char* action = size_t(i) < kGame.button_actions.size() ? kGame.button_actions[size_t(i)] : nullptr;
        cfg::Desc d{"controls", kKeys[i], Type::Choice, action ? action : kXbox[i],
                    "The button on your controller that does this. As on the Xbox by default (the Xbox's Black and "
                    "White buttons are the bumpers).",
                    nullptr, &s.buttons[i], nullptr, 0, 0, sources, nullptr, nullptr, names};
        l.push_back(d);
    }
    l.push_back({"window", "pause_unfocused", Type::Bool, "Pause in the background",
                 "The game stops, picture and sound, while another window is in front (Alt-Tab), and carries on "
                 "where it was when you come back.",
                 &s.pause_unfocused});
    l.push_back({"window", "mute_unfocused", Type::Bool, "Mute in the background",
                 "No sound while another window is in front; the game keeps running.", &s.mute_unfocused});
    l.push_back({"window", "background_input", Type::Bool, "Controller in the background",
                 "Controllers still play the game while another window is in front. Off: only the window in front "
                 "gets them, so pressing buttons in another program does nothing here.",
                 &s.background_input});
    l.push_back({"system", "one_core", Type::Bool, "One processor core",
                 "The game's own threads take turns on one processor core, as they did on the Xbox, instead of "
                 "running side by side. A little slower. Try it if the game crashes at random on a Windows on ARM "
                 "PC; read at start.",
                 &s.one_core});
    l.push_back({"system", "fast_forward_speed", Type::Int, "Fast forward speed",
                 "How many times faster the game runs while you hold F9 (in the game window). The sound is off while "
                 "it's held. Nothing changes unless you press it.",
                 nullptr, &s.fast_forward_speed, nullptr, 2, 8});
    l.push_back({"system", "fast_forward_toggle", Type::Bool, "Fast forward on/off with F9",
                 "F9 turns fast forward on with one press and off with the next, instead of being held. On a "
                 "controller, Back + right stick click always turns it on and off.",
                 &s.fast_forward_toggle});
    l.push_back({"log", "level", Type::Choice, "Logging",
                 "How much the game writes to its log, for problem reports.\nNormal: settings, your PC and problems "
                 "only.\nDetailed: also every controller, keyboard and mouse button press, the game files opened and the one-time "
                 "notes about fixes at work. Use it to show a bug that depends on what you pressed.\nFull diagnostic: "
                 "everything, with frame times each second. Logs get large and the game may run a little slower; "
                 "turn it back to Normal afterwards.",
                 nullptr, &s.log_level, nullptr, 0, 0, {"normal", "detailed", "full"}, nullptr, nullptr,
                 {"Normal", "Detailed", "Full diagnostic"}});
    if (!kGame.achievements.empty())
        l.push_back({"achievements", "notify", Type::Bool, "Achievement notes",
                     "A note in the corner of the screen when you earn an achievement. The list is on the in-game "
                     "menu (F10) and in the launcher.",
                     &s.achievement_notes});
    if (kGame.discord_app_id) {
        l.push_back({"discord", "enabled", Type::Bool, "Discord status",
                     "Shows on your Discord profile that you're playing, and which level, while Discord is running "
                     "on this PC. Nothing is sent anywhere else.",
                     &s.discord});
        l.push_back({"discord", "app_id", Type::String, "Discord application",
                     "Another Discord application id to show instead of the game's own; empty uses the game's.",
                     nullptr, nullptr, &s.discord_app_id});
    }
    // [keyboard]: on by default, it changes nothing for a controller
    l.push_back({"keyboard", "enabled", Type::Bool, "Keyboard and mouse",
                 "Play with the keyboard and mouse as well as a controller. The keys work like the controller's "
                 "buttons; the game's hints still show the controller's.",
                 &s.keyboard});
    l.push_back({"keyboard", "player", Type::Choice, "Keyboard player",
                 "Which player the keyboard and mouse play as. Player 2 lets one person use the keyboard in co-op "
                 "while the other uses a controller.",
                 nullptr, &s.keyboard_player, nullptr, 0, 0, {"1", "2"}, nullptr, nullptr, {"Player 1", "Player 2"}});  // stores 1 or 2
    l.push_back({"keyboard", "mouse_aim", Type::Bool, "Mouse aiming",
                 "While the ranged attack is held, moving the mouse aims, as the left stick does on a controller.",
                 &s.mouse_aim});
    l.push_back({"keyboard", "mouse_sensitivity", Type::Int, "Mouse sensitivity",
                 "How far a mouse movement turns the aim (and the camera), in % (100 is the default).", nullptr, &s.mouse_sensitivity,
                 nullptr, 10, 1000});
    if (kGame.mouse_camera)
        l.push_back({"keyboard", "mouse_camera", Type::Bool, "Mouse camera",
                     "Moving the mouse turns the camera, as the right stick does on a controller (except while aiming).",
                     &s.mouse_camera});
    l.push_back({"keyboard", "mouse_invert_y", Type::Bool, "Invert mouse up/down",
                 "Reverses up and down for the mouse: moving it forward aims (or looks) down.", &s.mouse_invert_y});
    l.push_back({"keyboard", "mouse_menus", Type::Bool, "Mouse in the menus",
                 "In the game's menus the mouse wheel moves up and down, a left click chooses and a right click goes "
                 "back.",
                 &s.mouse_menus});
    for (uint32_t i = 0; i < keys::kCount; i++) {
        const char* label = keys::kLabels[i];
        if (i >= keys::kA && i <= keys::kRightTrigger && size_t(i - keys::kA) < kGame.button_actions.size() &&
            kGame.button_actions[i - keys::kA])
            label = kGame.button_actions[i - keys::kA];
        l.push_back({"keyboard", keys::kSettingKeys[i], Type::String, label,
                     "The keys that do this, comma separated (\"Mouse1, Enter\"); empty for none.", nullptr, nullptr,
                     &s.keys[i]});
    }
    // the game's own settings go with the graphics ones, before textures
    auto at = std::find_if(l.begin(), l.end(), [](const cfg::Desc& d) { return std::string(d.section) == "textures"; });
    l.insert(at, kGame.options.begin(), kGame.options.end());
    return l;
}

std::vector<cfg::Preset> StandardPresets(bool smooth_2d) {
    std::vector<cfg::Preset> p = {
        {"Original", {{"graphics.fps", "\"30\""}, {"graphics.sharpening", "0"}, {"display.render_percent", "\"100\""},
                      {"graphics.widescreen", "false"}, {"graphics.anisotropic_filtering", "\"0\""},
                      {"graphics.lod_bias", "0.00"}, {"graphics.anti_aliasing", "\"0\""},
                      {"graphics.console_textures", "true"}}},
        {"Balanced", {{"graphics.sharpening", "30"}, {"display.render_percent", "\"100\""}, {"graphics.widescreen", "true"},
                      {"graphics.anisotropic_filtering", "\"8\""}, {"graphics.lod_bias", "0.00"},
                      {"graphics.anti_aliasing", "\"2\""}, {"graphics.console_textures", "false"}}},
        {"High", {{"graphics.sharpening", "60"}, {"display.render_percent", "\"100\""}, {"graphics.widescreen", "true"},
                  {"graphics.anisotropic_filtering", "\"16\""}, {"graphics.lod_bias", "-0.50"},
                  {"graphics.anti_aliasing", "\"4\""}, {"graphics.console_textures", "false"}}},
        {"Ultra", {{"graphics.sharpening", "60"}, {"display.render_percent", "\"150\""}, {"graphics.widescreen", "true"},
                   {"graphics.anisotropic_filtering", "\"16\""}, {"graphics.lod_bias", "-0.50"},
                   {"graphics.anti_aliasing", "\"8\""}, {"graphics.console_textures", "false"}}},
    };
    if (smooth_2d)
        for (cfg::Preset& pr : p) pr.values.push_back({"graphics.smooth_2d", std::string(pr.name) == "Original" ? "false" : "true"});
    return p;
}

}  // namespace app
