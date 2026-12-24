// Desktop host: an SDL3 window with VF2's picture letterboxed in it, keyboard and gamepads for
// both players, pacing at the Model 2's 57.52 Hz (by the sound queue when there is sound, else
// the clock), the in-game menu (as vf1-recomp's), and the board's NVRAM (backup RAM and EEPROM)
// and the menu's settings kept in a data folder.
//
//   vf2 [vf2.zip] [--arcade] [--fullscreen | --window] [--no-sound] [--music N] [--effects N]
//       [--volume N] [--scale N] [--aspect fit|4:3|16:10|16:9|21:9] [--show-boot] [--no-scene-sync]
//       [--interp] [--roms <folder>] [--game vf2|kids]
//       [--host [--port N] | --join ADDRESS[:PORT]]   (online by address: a LAN or a VPN, as Online > Play by address)
//
// --game kids plays Virtua Fighter Kids (the ST-V board, src/host/kids.h) for this run, --game vf2 Virtua Fighter 2;
// without it, the one Game > Version chose last (settings.ini's game). Not on Android.
//
// The game's i960 code is recompiled to native code from the player's ROM as it starts (src/rec,
// tens of milliseconds); --interp (or VF2_INTERP=1) runs it on MAME's interpreter instead, the
// reference it matches cycle for cycle.
//
// The game and the data folder (the saves, settings.ini, backgrounds/, Screenshots, log.txt):
// a zip named on the command line, with vf2_data beside it; else the player's own, roms/vf2.zip
// in their data folder (data_folder.h). On Windows and a Mac that's the program's own folder (a
// Mac app's: the folder the .app is in), unless it can't be (not writable, a system folder,
// macOS's hidden copy of a downloaded app): then the system's user data folder (%APPDATA%,
// ~/Library/Application Support: "Virtua Fighter 2 Recomp"), as before, said once. The first time
// the program's folder is used, an earlier version's settings and saves there are brought over
// (copied: the originals left; its vf2.zip read there, not copied). On Linux (the Steam Deck) as
// before: a "roms" folder beside the program keeps everything in its folder, else ~/.local/share's.
// A portable.txt beside the program or in the folder above keeps everything in the program's
// folder (nothing read or written anywhere else), a userdata.txt in the user data folder. The
// source tree's roms/vf2.zip (from the current folder: vf2_data beside it) before the program's
// folder or the user data folder. The player's own is asked for the first time (first_launch): a file
// picker for MAME's vf2.zip, checked, then copied into roms/. A ROM folder of the player's own
// (--roms <folder>, VF2_ROMS, or roms_folder = <folder> in settings.ini, in that order) is looked
// in first for vf2.zip, and never written to unless a set is picked while it has none. On a phone
// (Android) the player's own is the app's files folder, where the picker copies the zip; one put
// in the app's own folder on the shared storage instead (Android/data/<package>/files/roms, over
// USB or adb push) is played where it lies, no picker.
//
// The menu (Esc, or on a pad View tapped, L3 + R3 or the touchpad click) pauses the game and its sound: Display (render scale,
// antialiasing, the 3D's renderer: CPU, GPU or Auto, picture shape, background and screen filters, the frame rate, fullscreen,
// the on-screen controls), Sound
// (the overall, music and effects volumes), Game (PC or arcade play style, reset), Arcade
// settings (the game's own, from its test mode: a change restarts the game as the menu closes;
// and the service menu), Controls (each player's pad, keys and pad buttons) and Quit. Its choices
// are kept in settings.ini in the NVRAM folder ("key = value"), written when the menu closes;
// the command line wins over them.
//
// --music and --effects (0-100) set the volumes of the music and of the effects and voices. VF2
// plays its music through the SCSP's effect DSP (a stereo reverb) with many voices at once, and
// its hits and voices mostly dry. In the game's own mix (--music 100 --effects 100) the hits, the
// announcer and the crowd sit about level with the music's bed (MAME's SCSP, whose mirror of the
// DSP's MADRS wiped VF2's reverb, made the music a near-mono smear 8-11 dB louder: see
// src/machine/scsp.h). The default, music 50 and effects 100, puts them about 6 dB over it, as
// the earlier music 20 did over the louder smear, at the same overall loudness.
// The night stage's thunder goes with the music, as in the game (at the defaults about 2 dB under
// a typical hit, as before). With the volumes apart, a leveller evens out the effects
// (src/machine/scsp.h: a KO's last hit or a roar, 12 dB over the music's bed at the defaults
// without it, comes down to 8, a few dB over a jab).
// --volume (0-100, default 100) is the overall level. The board's output peaks well under full
// scale, more so with the music down, so the host raises it by LEVEL (at 100), with a limiter
// that keeps the loudest moments from clipping.
//
// The default is the PC way of playing: free play (the game's own coin setting #26, written into
// its settings in backup RAM) with its FREE PLAY notices blanked, so Start just starts, and no
// boot to sit through: the window opens on the attract's SEGA logo about half a second after
// launch, not 13 s later. The boot runs unseen and unheard at full speed, with its WARNING
// screen's 11 s countdown cut to one frame (model2a::shorten_warning: checked against the
// program); its frames still count (VF2_QUIT_AFTER). --arcade (or Game > Play style: Arcade)
// leaves the settings as they are (coins: 5 and 6) and shows the arcade's boot, as do
// --show-boot and VF2_SCRIPT (whose frame numbers are MAME's).
//
// --scale N (1-6) draws the 3D at N times the arcade's 496 x 384; 1 is the arcade's picture,
// exactly. The 2D (text, the HUD, the backdrops) is drawn at the arcade's resolution and enlarged
// with it, each pixel a square block: as sharp as the arcade's (Display > Background filter:
// Smooth softens and smoothly enlarges a fight's stage backdrop instead). Until one is chosen,
// the scale fits the window as it first opens (the scale whose picture is at least as tall as
// the window's, 4 at most); F5 steps through 1 to 6. The player's scale and antialiasing stay as
// set (the governor lowers them only in tests, VF2_GOVERN_CUTS; a 3D left to the CPU with the
// setting not CPU is drawn at 1x for the run, and says so).
//
// --aspect sets the picture's shape; F6 steps through them. The default, fit, follows the window's
// shape (between 4:3 and 80:9: five 16:9 screens side by side); the others keep theirs, with black bars. 4:3 is the arcade's
// screen. Wider, the fights (the attract's demos too) see more to the sides: the 3D's view opens
// out (the same vertical view, Hor+), the stage's backdrop panorama carries on and the scenery
// the game leaves out by its 4:3 view is drawn; the HUD and text stay in the middle 4:3. The other
// screens (title, select, versus, the ending) stay 4:3, between bars of their edge's colour when
// it's one colour (the SEGA logo's grey, a fade's), else black (model2a::set_aspect); the player
// select's sides are painted (assets/backgrounds/select.png; a select.png or .jpg in the NVRAM
// folder's backgrounds/ wins: the picture at any size, 384 lines high at 1x, the 4:3 in its
// middle, which is never drawn).
//
// Scene changes are shown clean (scene_sync.h): the 3D with the 2D backdrop it was set for (VF2
// sets the backdrop two frames after MAME draws the 3D: away from the fight itself the 3D is shown
// two frames late), and a new scene once it's whole. --no-scene-sync shows every frame as MAME
// draws it.
//
// Keys:  player 1: arrows, Z guard, X punch, C kick, 1 start
//        player 2: I J K L, B guard, N punch, M kick, 2 start (both remapped in Controls)
//        5 / 6 coins, F2 test, 9 service, Esc the menu, P pause, F3 reset, F4 free camera, F5 render scale,
//        F6 picture shape, F9 frame timings, F11 (or F, Alt+Enter) fullscreen, F12 a screenshot (Screenshots in
//        the NVRAM folder), Tab held: as fast as it goes
// Pads:  d-pad or left stick, X guard, A punch, B kick, Y guard+punch, RB punch+kick,
//        LB guard+kick, RT all three, Start (with --arcade: starts only with a credit, as the
//        cabinet's start button); Menu (View tapped by default), L3 + R3 or the touchpad click: the
//        menu (View held + Start too); a Coin key or button for each player (none by default; View
//        tapped is a coin only when it's set as Coin); View + LB: render scale;
//        View + RB: picture shape; View + R3: free camera. Pads come and go as they're plugged in; each player's pad and
//        buttons are chosen in Controls.
// Free camera (F4, View + R3, or Display > Free camera; never saved): the picture seen from a camera flown around the
//        fight, the game going on beneath it (P pauses it, the camera still flying), the players' own inputs kept
//        from the game meanwhile; the picture only (model2_video's freecam_*: never what the game reads). WASD and
//        the mouse (captured), E or Space up, Q or Ctrl down, Shift x4, Alt x0.25, the wheel the speed, the arrows
//        look too, R back to the game's camera; on a pad the left stick moves, the right looks, LT and RT down and
//        up, L3 held x4, LB and RB the speed, Y back to the game's camera. Offline and while watching a match, not
//        while playing one (it goes off as one starts). VF2 has no camera of its own to read: the game's camera's
//        move is worked out from the stage's pieces that sat still, and the free camera stays put in the world.
// Sticks: a joystick SDL doesn't know as a pad (a DirectInput arcade stick) is given a fighting stick's layout
//        (give_stick_layout); Controls > Player > Set up buttons makes one from its own presses (settings.ini's
//        pad_mapping); a gamecontrollerdb.txt in the data folder or beside the program is read too.
// Touch: on a touch screen (Android) the on-screen controls are drawn over the picture: a d-pad,
//        Guard, Punch and Kick, Start and a Menu button, into the same input bits as the keys and
//        pads (player 1). Display > On-screen controls: Off, Auto (while the player has no pad),
//        or On. Android's Back button opens the menu too (SDL_ANDROID_TRAP_BACK_BUTTON keeps it
//        from closing the game); the menu itself is tapped (SDL's own touch to mouse).
// Sound: on Android it's SDL's own AAudio stream of the SCSP's own 44100 Hz 16-bit stereo (SDL
//        resamples it to whatever the device runs at, usually 48000), marked as a game's (the
//        stream role hint: AAUDIO_USAGE_GAME). It pauses with the app going to the background, and
//        follows the phone's output as it changes (headphones plugged, Bluetooth).
//
// Testing without a display:
//   VF2_HIDDEN=1         no window on screen, no sound out (the board still runs)
//   VF2_INTERP=1         the i960 on MAME's interpreter (as --interp)
//   VF2_UPDATE_URL=u     the update check (update_check.h) asks u, not GitHub's API: http(s)://..., or file://... or a
//                        path (a JSON file, read as a 200 answer). Still once a day (settings.ini's update_checked); a
//                        test (VF2_HIDDEN, VF2_QUIT_AFTER) checks only with it set
//   VF2_QUIT_AFTER=N     quit after N game frames, writing build/host_last.png (the frame) and
//                        build/host_window.png (the window as drawn); such runs save nothing
//   VF2_SCRIPT=file      inputs from an input script (src/host/input_script.h), frame by frame
//                        from the boot; its shots go to build/host_<name>.png
//   VF2_WINDOW=WxH       the window's size in points (a hidden one as large as a player's screen)
//   VF2_DATA=dir         the data folder (for the player's own game, the one holding roms/vf2.zip)
//   VF2_SYSTEM_DATA=dir  the user data folder (in SDL_GetPrefPath's place: data_folder.h)
//   VF_DATA_OS=windows|mac  the data folder chosen by that system's rules (data_folder.h: the program's by default,
//                        the user data folder's brought over the first time)
//   VF2_PACE_LOG=1       the pacing every 60 frames (time, sound queued), the boot's time, and
//                        the time each frame takes to run and draw, and scene sync's state (every 2 s)
//   VF2_GOVERN=1         the render scale governor in a test run too (else only on screen)
//   VF2_TEST_LOAD=ms:s   each pass ms longer a frame (at 3x; by the scale's square) for the
//                        first s seconds on show (the governor's tests: a slow start); VF2_SCREEN_HZ=n: the governor's screen as n Hz
//   VF2_NO_VSYNC=1       vsync off, as a driver's settings can force it (smooth pictures then 120 a second)
//   VF2_NO_EMU_THREAD=1  every frame run on the main thread (else, with smooth motion, the next one
//                        runs on the game's own thread during the present's wait for vsync)
//   VF2_THREADS=N        threads drawing the 3D (default: the cores less 1, 12 at most)
//   VF2_KEYS=k@F,...     presses key k (an SDL key name: F5, F6, F11, Escape...) when game frame F
//                        is reached, e.g. VF2_KEYS=F5@300,F11@400; its window as drawn 3 frames
//                        later goes to build/host_window_F.png
//   VF2_MENU_KEYS=k,...  presses these keys (esc, up, down, left, right, enter, or SDL key names)
//                        6 passes of the loop apart from pass 30: for the menu, which stops the
//                        game's frames
//   VF2_HOST_ROOM=1      hosts a room code's match at pass 60 (the code in log.txt), as Online > Create room
//   VF2_JOIN_CODE=XXXXXX joins that room at pass 60 (VF_LOBBY: another lobby); VF2_RANDOM=1 Quick match
//   VF2_WATCH_CODE=XXXXXX watches that match at pass 60, as Online > a room > Watch
//   VF2_HOST_PUBLIC=1    VF2_HOST_ROOM's room listed in Rooms (its matches may be watched by its code either way)
//   VF2_TEST_FREECAM=... the free camera at game frames, e.g. on@600,yaw@620=180,pitch@640=-30,move@660=0,2,-5,
//                        pause@700,yaw@720=90,shot@730=name,off@800: on, off, reset; a turn (degrees: yaw to the right,
//                        pitch up) or a move (forward, right, up; in rings' widths) at once; pause, resume (P);
//                        shot: the picture on show then to build/host_fc_<name>.png. The steps' clock is the game's
//                        frames, and a pass of the loop for each pass while the game's stopped (paused)
//   VF2_TEST_FREECAM_PATH=f the free camera flown along the path in f (free_cam_path.h: keys, orbits round the
//                        fighters, pause and unpause, on the same clock as VF2_TEST_FREECAM's), for footage with
//                        VF2_RECORD (a recording goes on through a pause: a picture each pass, the sound silent
//                        meanwhile). VF2_TEST_FREECAM_PATH_LOG=1: every 30 ticks where the game's camera is round the
//                        fighters, as a path's "rel" key has it (for writing one)
//   VF2_RECORD=dir       a recording (a trailer's footage): from game frame VF2_RECORD_FROM (default 0; before it as
//                        fast as it goes, its pictures not drawn) to VF2_RECORD_TO, 60 pictures a second by the
//                        game's clock, not the real one (smooth motion's in-betweens), the window's whole picture to
//                        dir/video.mp4 (by ffmpeg) and the sound to dir/sound.wav, in step (through a pause too: a
//                        picture each pass, silence for its time). Use with VF2_HIDDEN and VF2_WINDOW; the game's
//                        thread is off meanwhile. VF2_RECORD_HZ=n: n pictures a second instead
//   VF2_FREECAM_LOG=1    the free camera's working out: the world's up as it comes on, each frame's camera move (the
//                        still pieces it's from), its place as it's flown
//   VF2_SHOT_AT=n,...    the window as drawn at these passes, to build/host_window_at_N.png
//   VF2_TEST_SAVES=1     a test run (VF2_QUIT_AFTER) saves the NVRAM and settings.ini all the same
//   VF2_KO=P@a[-b]       knocks player P out in every round from game frame a (to b), as vf2run's
//                        --ko: with the scripted game, KOs, replays, the winner and the next match
//   VF2_PICTURE_LOG=f    a line a pass: where each picture's time went (see picture_log)
//   VF2_3D=cpu|gpu|auto  the 3D's renderer (Display > 3D renderer: see gpu3d_state), VF2_GPU3D_FAST=1
//                        its fast quality; VF2_GPU3D_CHECK=n every n-th GPU picture checked against the
//                        CPU's: its 3D, and the picture as put together for the screen against the
//                        CPU's way's (read at once, or every other one copied by the renderer and read
//                        some passes later; half of them drawn without the CPU's 3D alongside), the
//                        differing ones to VF2_GPU3D_CHECK_DIR; VF2_GPU3D_SLOW=n the GPU's drawing
//                        done n times over (a slow GPU); VF2_TEST_GPU_LOAD=n the renderer's own GPU
//                        work made slow (n extra large draws a pass);
//                        VF2_AUTO_RECHECK=pass,... Auto's check again (VF2_AUTO_ANYTIME=1: at once)
//   VF2_STAGE=n          the fights' stage (0-11), as the scene tools force it
//   VF2_FLICKER=dir      each new picture shown read back against the two before it: pixels that
//                        change and change back, per picture in dir/flicker.txt (VF2_FLICKER_FROM=frame,
//                        VF2_FLICKER_MIN=pixels: the worst saved from then)
//   VF2_PAD_KEYS=...     virtual pads: "plug@N" attaches one at pass N, "unplug@N" takes the last
//                        away, "P:buttons@N[/H]" holds pad P's buttons (SDL names joined by '+',
//                        lefttrigger and righttrigger too) from pass N for H passes (default 4)
//   VF2_TEST_VJOY=...    a virtual stick SDL doesn't know (10 buttons, a hat, 2 axes), pressed at these passes of
//                        the loop: b3@200 its button 3, h1@260 its hat (1 up, 2 right, 4 down, 8 left), +0@300 or
//                        -1@300 an axis to one end (each 8 passes), q@900 quit (a run that saves), p@100 plugged
//                        in then (not at the start); "1": no presses. Player 1's controls logged as they change
//   VF2_TEST_RAM_LOG=f   the game's work RAM hashed every 30 game frames to f (a display setting changes no frame)
//   VF2_TEST_RAM_DUMP=d  the game's work RAM to d/ram_<frame>.bin every 10 game frames (tests: finding a place)
//   VF2_TEST_HITBOXES=1  Practice > Hitboxes on (with VF2_TEST_PRACTICE: the spheres drawn over the fight).
//                        VF2_TEST_HITBOXES_SHOT=n: the first n pictures with a fading attack and a struck sphere to
//                        build/host_hitboxes_k.png
//   VF2_TEST_PRACTICE_P1=n  with VF2_TEST_PRACTICE: player 1 steered to Practice's fighter n on the select
//   VF2_TEST_PRACTICE_SEEDS=a,b  with VF2_TEST_PRACTICE: Practice's Your fighter and Dummy's fighter (- Normal, * Random,
//                        a seed's name), the game restarted with them as Practice's Start does
//   VF2_TEST_CH_LOG=1    with VF2_TEST_PRACTICE: each fighter's +0x1a4 word, energy, height (+0x1c) and rise (+0x30) a
//                        frame, "chlog" lines (Counter hit's checks: a float's height)
//   VF2_TEST_POKE=a=v@f  the work RAM's byte a (hex, from 0x500000) set to v (hex) at game frame f (tests; more after commas)
//   VF2_TEST_CHIME_WAV=f the match found chime's sound (the game's coin, made at the start) to f, a .wav
//   VF2_TEST_ADD_KIDS=a.zip,b.zip  Game > Add Virtua Fighter Kids' file picker answering with these at pass 60
//                        (Kids' own test variables: src/host/kids.cpp)
//   VF2_TEST_PREVIEW=1   with VF2_TEST_CUSTOMIZE: the preview's first picture (or "no preview") said, then the game
//                        quits (tools/launchtest.sh: the preview starts however the player gave the ROM)
//   VF2_TEST_PREVIEW_MS=n  Customize's preview: each picture's time taken as n ms, whatever it took (a fast or a slow
//                        machine's: the scale its pictures are drawn at, preview_shape; said with VF2_TEST_LOG)
#include "log_thread.h"
#include "pad_seats.h"
#include "version.h"      // VF2_VERSION, VF2_DATE (made by the Makefile from git)
#include "update_check.h"
#include "../machine/model2a.h"
#include "../machine/parallel.h"
#include "romset.h"
#include "png.h"
#include "input_script.h"
#include "free_cam_path.h"
#include "scene_sync.h"
#include "backgrounds.h"
#include "gpu_picture.h"
#include "../gpu/gpu3d.h"
#include "menu.h"
#include "crt_colours.h"
#include "online.h"
#include "present_rate.h"
#include "looks.h"
#include "safe_file.h"
#include "customise.h"
#include "customise_preview.h"
#include "links.h"
#include "text.h"
#include "chime.h"
#include "coin_sound.h"
#include <future>
#include "flags.h"
#include "controls.h"
#include "touch_controls.h"
#include "sysinfo.h"
#include "data_folder.h"
#include <SDL3/SDL.h>
#ifdef __APPLE__
#include <pthread.h>
#endif
#if defined(_WIN32) || defined(__ANDROID__)
#include <SDL3/SDL_main.h>   // WinMain on Windows; the SDLActivity's entry point on Android
#endif
#ifdef _WIN32
// A laptop with two graphics chips (NVIDIA Optimus, AMD switchable graphics): the game on the faster one, not the one
// in the processor, whatever Windows would pick. The drivers look for these two in the program's exports.
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif
#include <algorithm>
#include <atomic>
#include <array>
#include <cerrno>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstring>
#include <deque>
#include <filesystem>
#include <map>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <vector>
#include "host_common.h"   // (what VF2's host and Virtua Fighter Kids' share: settings.ini, the saves, sticks SDL doesn't know)
#include "practice.h"      // (Main menu > Practice: the dummy, hit damage, the inputs' display)
#if !defined(__ANDROID__)
#include "kids.h"          // (Game > Version's other game: Virtua Fighter Kids, on the ST-V board; not on a phone)
#define VF2_KIDS 1
#endif
#ifdef _WIN32
#include <io.h>
#define isatty _isatty
#define fileno _fileno
#else
#include <unistd.h>
#endif

// The volumes an online match's own sound board plays at (the overall, the music, the effects: 0-100 each, 8 bits
// apiece): set by the Sound page, taken by the match sound's thread before each frame (the match's board is the
// other one, unheard)
static std::atomic<uint32_t> g_match_volumes{ 0 };
static uint32_t pack_volumes(int volume, int music, int effects) { return uint32_t(volume) | uint32_t(music) << 8 | uint32_t(effects) << 16; }

namespace {

constexpr double FRAME_HZ = 16000000.0 / (656.0 * 424.0);   // 57.52 Hz, MAME's Model 2 screen
constexpr float LEVEL = 5.6f;   // --volume 100: +15 dB over the board's output (2.8, +9 dB, measured 6-7 dB under VF1 and VF3: a tester found VF2 quiet), limited
#if defined(__ANDROID__)
// Android ships the menu, its font and the painted sides inside the APK, where only SDL's own
// reading reaches them (the game's, and RmlUi's, is plain fopen). Copy the tree once into the data
// folder and use that: <data>/assets.
// SDL names an APK asset the way the APK's own tree does, *inside* its assets folder: the menu is
// "ui/menu.rml" while the zip entry is "assets/ui/menu.rml". With the "assets/" prefix SDL would
// name a folder of the data folder instead — and SDL_EnumerateDirectory maps a relative path to
// <files>/ first, so it would list that (empty) folder and never look in the APK at all. So: no
// prefix, and never the name of the folder being copied into.
static const char *APK_ASSET_DIRS[] = { "ui", "fonts", "backgrounds" };

namespace {

// A step of the copy that failed, with the message the failing call left (SDL sets none on some).
// The copy's own message (below) tells only that the whole thing failed: which of the steps did is
// what these lines are for — a phone's logcat is of the other end (the app's own log.txt).
void asset_failed(const char *what, const std::string &path, const char *why)
{
	fprintf(stderr, "assets: %s %s: %s\n", what, path.c_str(), why ? why : "SDL set no error");
}

struct asset_copy { std::string from, to; bool ok = true; int entries = 0; };
bool copy_asset_dir(const std::string &from, const std::string &to);

// SDL guarantees an enumerated dirname ends with a separator ("ui/", SDL_filesystem.h:332): joining
// with a slash of our own makes "ui//menu.rml", which a filesystem forgives but the APK's
// AAssetManager takes literally — it isn't the zip's "ui/menu.rml", so the read failed and nothing
// was ever copied. Join to exactly one separator.
std::string asset_join(const char *dir, const char *name)
{
	std::string d = dir ? dir : "";
	if (!d.empty() && d.back() != '/') d += "/";
	return d + (name ? name : "");
}

SDL_EnumerationResult copy_asset_entry(void *ud, const char *dir, const char *name)
{
	auto *c = static_cast<asset_copy *>(ud);
	const std::string src = asset_join(dir, name), dst = asset_join(c->to.c_str(), name);
	c->entries++;
	SDL_PathInfo info;
	if (!SDL_GetPathInfo(src.c_str(), &info)) { asset_failed("stat", src, SDL_GetError()); c->ok = false; return SDL_ENUM_CONTINUE; }
	if (info.type == SDL_PATHTYPE_DIRECTORY) {
		if (!copy_asset_dir(src, dst)) c->ok = false;
		return SDL_ENUM_CONTINUE;
	}
	size_t n = 0;
	void *d = SDL_LoadFile(src.c_str(), &n);
	if (!d) { asset_failed("read", src, SDL_GetError()); c->ok = false; return SDL_ENUM_CONTINUE; }
	std::error_code ec;
	std::filesystem::create_directories(std::filesystem::path(dst).parent_path(), ec);
	if (FILE *f = fopen(dst.c_str(), "wb")) {
		const bool wrote = fwrite(d, 1, n, f) == n;
		const bool closed = fclose(f) == 0;
		if (!wrote || !closed) { asset_failed("write", dst, "the write came up short"); c->ok = false; }
	} else { asset_failed("write", dst, strerror(errno)); c->ok = false; }
	SDL_free(d);
	return SDL_ENUM_CONTINUE;
}

bool copy_asset_dir(const std::string &from, const std::string &to)
{
	std::error_code ec;
	std::filesystem::create_directories(to, ec);
	asset_copy c{ from, to };
	// (a folder the APK hasn't got is a failure, not an empty copy that reports success; and a
	// listing that came out empty is the data folder's own folder, not the APK's)
	if (!SDL_EnumerateDirectory(from.c_str(), copy_asset_entry, &c)) { asset_failed("listing", from, SDL_GetError()); c.ok = false; }
	else if (!c.entries) { asset_failed("listing", from, "empty: the data folder's own, not the APK's?"); c.ok = false; }
	return c.ok;
}

// The APK's assets into <data>/assets: the whole tree, and again when the game itself changed (a
// new APK's menu, fonts or painted sides). The stamp is the version the copy was made of. True when
// the copy is in place afterwards; it does the talking itself.
bool copy_apk_assets(const std::string &dir)
{
	std::error_code ec;
	const std::string want = std::string(VF2_VERSION) + " " + VF2_DATE, stamp = dir + "/.version";
	char have[128] = { 0 };
	if (FILE *f = fopen(stamp.c_str(), "rb")) {
		const size_t n = fread(have, 1, sizeof have - 1, f);
		fclose(f);
		if (n && want == have && std::filesystem::is_regular_file(dir + "/ui/menu.rml", ec))
			return true;   // (this version's copy is already there)
	}
	bool ok = true;
	for (const char *d : APK_ASSET_DIRS) ok = copy_asset_dir(d, dir + "/" + d) && ok;
	if (ok && !std::filesystem::is_regular_file(dir + "/ui/menu.rml", ec)) {   // (the menu's own file: what the copy is for)
		asset_failed("verify", dir + "/ui/menu.rml", "not there after the copy");
		ok = false;
	}
	if (ok)
		fprintf(stderr, "assets: the APK's ui/, fonts/ and painted sides copied into %s\n", dir.c_str());
	else
		fprintf(stderr, "assets: the APK's ui/, fonts/ or painted sides couldn't be copied into %s: the menu has no files and the sides stay unpainted (the steps that failed are above)\n", dir.c_str());
	if (ok)
		if (FILE *f = fopen(stamp.c_str(), "wb")) {   // (the stamp is a convenience: without it the copy is simply made again)
			if (fwrite(want.data(), 1, want.size(), f) != want.size())
				fprintf(stderr, "assets: the copy's stamp couldn't be written (%s)\n", stamp.c_str());
			fclose(f);
		}
	return ok;
}

} // namespace
#endif

// The menu's files and the shipped backgrounds: beside the program, two up from it (build/bin in
// the source tree), or the current folder's. Android: the APK's, copied beside the data (above).
std::string find_assets(const std::string &data)
{
#if defined(__ANDROID__)
	if (!data.empty()) {
		const std::string dir = data + "/assets";
		if (copy_apk_assets(dir)) return dir;
	}
#else
	(void)data;
#endif
	const char *base = SDL_GetBasePath();
	const std::string b = base ? base : "";
	for (const std::string &d : { b + "assets", b + "../../assets", std::string("assets") })
		if (FILE *f = fopen((d + "/ui/menu.rml").c_str(), "rb")) { fclose(f); return d; }
	return "assets";
}
// A folder as the player writes it: "~" (or "~/...") is their home folder; quotes around it are
// dropped; a relative one is taken from `base` (settings.ini's folder) or the current folder.
std::string player_folder(std::string f, const std::string &base = std::string())
{
	while (!f.empty() && (f.back() == ' ' || f.back() == '\t')) f.pop_back();
	if (f.size() >= 2 && (f[0] == '"' || f[0] == '\'') && f.back() == f[0]) f = f.substr(1, f.size() - 2);
	if (f.empty()) return f;
	if (f[0] == '~' && (f.size() == 1 || f[1] == '/' || f[1] == '\\')) {
		const char *h = getenv("HOME");
		if (!h || !*h) h = getenv("USERPROFILE");
		if (h && *h) f = std::string(h) + f.substr(1);
	}
	std::filesystem::path p(f);
	std::error_code ec;
	if (p.is_relative()) p = base.empty() ? std::filesystem::absolute(p, ec) : std::filesystem::path(base) / p;
	p = p.lexically_normal();
	if (!p.has_filename() && p.has_relative_path()) p = p.parent_path();   // (no separator at the end)
	return p.string();
}

// The data folder's note on screen (data_folder.h): the user data folder, as the program's couldn't be used; or what
// was brought from it
tr::line data_notice(const data_folder::Choice &c)
{
	switch (c.why) {
	case data_folder::Reason::hidden_copy: return tr::DATA_USER_HIDDEN_COPY;
	case data_folder::Reason::system_folder: return tr::DATA_USER_SYSTEM;
	case data_folder::Reason::not_writable: return tr::DATA_USER_LOCKED;
	case data_folder::Reason::no_room: return tr::DATA_USER_NO_ROOM;
	case data_folder::Reason::copy_failed: return tr::DATA_USER_COPY_FAILED;
	default: return c.copied.empty() ? tr::line() : tr::line(tr::DATA_COPIED);
	}
}
// The boot unseen: at most this many frames (a board that never reaches the attract, e.g. in its
// test mode, is shown as it is)
constexpr int BOOT_FRAMES = 1200;

// The board's input bits (active low on the board; set here when pressed)
enum : uint8_t {
	IN0_COIN1 = 0x01, IN0_COIN2 = 0x02, IN0_TEST = 0x04, IN0_SERVICE = 0x08,
	IN0_START1 = 0x10, IN0_START2 = 0x20,
	PL_PUNCH = 0x01, PL_KICK = 0x02, PL_GUARD = 0x04,
	PL_DOWN = 0x10, PL_UP = 0x20, PL_RIGHT = 0x40, PL_LEFT = 0x80,
};

// The cabinet's own buttons (the players' are in controls.h, set in the menu)
struct key_bind { SDL_Scancode key; int port; uint8_t bit; };
const key_bind SYS_KEYS[] = {
	{ SDL_SCANCODE_5, 0, IN0_COIN1 }, { SDL_SCANCODE_6, 0, IN0_COIN2 },
	{ SDL_SCANCODE_F2, 0, IN0_TEST }, { SDL_SCANCODE_9, 0, IN0_SERVICE },
};

// The PC way (the default; --arcade for the cabinet's): no boot, always free play with nothing
// said about it, and Start simply starts.
bool g_pc_mode = true;
bool g_match_board = false;   // (an online match's board: the host's settings and the match's program, none of this player's)
// Arcade settings > Stage select (issue #33): a versus's first fight after Start (a challenger in at the select, or
// both players in from Start) on the stage chosen, the game's own order on from it, as online's random stages: 1-9
// the versus order's stages after its first (0, the game's own), 10 Dural's. Its stage comes from the game's count of
// fights (vf2net::FIGHTS), which the select's first frame loads the stage's textures from (mode 7: online's -38 note),
// so the count and the stage (vf2net::STAGE) are set the frame before (mode 6), the game's first fight still to come:
// the count 0, no one has won (vf2net::STREAK), the 1P ladder's fight number (LADDER, from 1) 1. A 1P game's fights
// don't come from the count (the CPU's order, its stages theirs): there it's put back to 0 as the fight starts, the
// game as ever (a challenger later in it on the game's own stage). Offline only: never on an online match's board.
static void stage_select(model2a &m, int stage)
{
	constexpr uint32_t LADDER = 0x54;
	auto &ram = const_cast<std::vector<u8> &>(m.workram());
	static bool set = false;   // (the count set, for this fight: the game's own again in a 1P game)
	if (set && m.game_mode() == 9) {   // (the fight: a versus, or 1P)
		if (ram[vf2net::VERSUS] == 0 && ram[vf2net::FIGHTS] == u8(stage)) ram[vf2net::FIGHTS] = 0;
		set = false;
	}
	if (stage <= 0 || m.game_mode() != 6 || ram[vf2net::FIGHTS] != 0 || ram[vf2net::STREAK] != 0 || ram[LADDER] != 1) return;
	ram[vf2net::FIGHTS] = ram[vf2net::STAGE] = u8(stage);
	set = true;
	fprintf(stderr, "Arcade settings > Stage select: a versus from this select on stage %d%s\n", stage + 1, stage == vf2net::STAGES ? " (Dural's)" : "");
}

struct pad_state
{
	bool back_was = false, back_combo = false, start_was = false;
	bool menu_was = false, touch_was = false, sticks_was = false;   // the menu's other buttons (edges)
	bool start_quiet = false;   // Start held as the menu closed (it closed it): not the game's till let go
	int coin_frames = 0, start_delay = -1, start_frames = 0;
};

enum class hotkey { none, menu, scale, aspect };

// The game's test menu, from ours: the test button pressed for a moment once the game is past its
// boot, then, while the test menu is up, Down is the service button (move) and Start the test
// button (select). The test menu counts as up when the test button was pressed in the last 3 s
// and the game's mode has been 0x11 (its test mode) for half a second.
int g_test_frames = 0;
bool g_test_pending = false;     // the menu's Service menu: pressed once the game is past its boot (a restart first)
bool g_left_test_menu = false;   // set when it closes (the PC way then restarts past the boot)

// The pressed bits of IN0, IN1 and IN2 for the next frame, from the keyboard and the pads, and the
// hotkeys pressed on a pad
hotkey read_inputs(model2a &m, SDL_Gamepad *pads[2], pad_state ps[2], const player_controls ctl[2], uint8_t in[3],
				   touch_controls *overlay)
{
	static const uint8_t BITS[C_COUNT] = {
		PL_UP, PL_DOWN, PL_LEFT, PL_RIGHT, PL_GUARD, PL_PUNCH, PL_KICK,
		PL_GUARD | PL_PUNCH, PL_PUNCH | PL_KICK, PL_GUARD | PL_KICK, PL_GUARD | PL_PUNCH | PL_KICK, 0, 0 };
	in[0] = in[1] = in[2] = 0;
	const bool *ks = SDL_GetKeyboardState(nullptr);
	for (const auto &k : SYS_KEYS)
		if (ks[k.key]) in[k.port] |= k.bit;
	auto key = [&](SDL_Scancode k) { return k != SDL_SCANCODE_UNKNOWN && ks[k]; };
	auto keys = [&](const player_controls &c, int a) { return key(c.key[a]) || key(c.key2[a]); };   // (either of a control's keys)
	hotkey hk = hotkey::none;
	static bool key_start_was[2], key_coin_was[2], pad_coin_was[2], key_menu_was[2];
	for (int p = 0; p < 2; p++) {
		pad_state &st = ps[p];
		// Start is the cabinet's start button: in the arcade way it starts only with a credit (coins
		// come from the Coin binding or the 5 and 6 keys)
		auto press_start = [&] { st.start_delay = 0; };
		// the on-screen controls (a touch screen) are player 1's
		if (p == 0 && overlay) {
			static const struct { int at; uint8_t bit; } TOUCH_BITS[] = {
				{ touch_controls::UP, PL_UP }, { touch_controls::DOWN, PL_DOWN },
				{ touch_controls::LEFT, PL_LEFT }, { touch_controls::RIGHT, PL_RIGHT },
				{ touch_controls::GUARD, PL_GUARD }, { touch_controls::PUNCH, PL_PUNCH },
				{ touch_controls::KICK, PL_KICK } };
			for (const auto &t : TOUCH_BITS)
				if (overlay->held(t.at)) in[1] |= t.bit;
			if (overlay->take_start()) press_start();
			if (overlay->take_menu()) hk = hotkey::menu;
		}
		// a key set as Menu opens it too (Esc always does)
		const bool kmenu = keys(ctl[p], C_MENU);
		if (kmenu && !key_menu_was[p]) hk = hotkey::menu;
		key_menu_was[p] = kmenu;
		for (int a = 0; a < C_START; a++)
			if (keys(ctl[p], a)) in[1 + p] |= BITS[a];
		const bool kstart = keys(ctl[p], C_START);
		if (kstart && !key_start_was[p]) press_start();
		key_start_was[p] = kstart;
		// Start held reaches the game too, the arcade way, as the cabinet's button: a fighter chosen with
		// Start held is Dural (version 2.1's code). The PC way, a 6-frame press, as before v0.1.12: on a
		// pad Start confirms and closes the menu, and holding it turned a pick into Dural by accident
		bool start_held = kstart, start_now = kstart;
		// Coin (a cabinet's coin slot, bound in the menu): a coin for this player, the arcade way
		// (the PC way is free play: the game takes no coins)
		const bool kcoin = keys(ctl[p], C_COIN);
		if (kcoin && !key_coin_was[p] && !g_pc_mode) st.coin_frames = 6;
		key_coin_was[p] = kcoin;

		const uint8_t coin_bit = p ? IN0_COIN2 : IN0_COIN1, start_bit = p ? IN0_START2 : IN0_START1;
		if (SDL_Gamepad *g = pads[p]) {
			uint8_t &b = in[1 + p];
			auto btn = [&](SDL_GamepadButton x) { return SDL_GetGamepadButton(g, x); };
			const int lx = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX), ly = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY);
			const int dead = 12000;
			const bool back = btn(SDL_GAMEPAD_BUTTON_BACK);
			const bool start = ctl[p].pad_either(g, C_START);
			// Coin and Menu on View are its tap (below), so View + LB and the like stay hotkeys
			const int coin_code = ctl[p].pad[C_COIN], menu_code = ctl[p].pad[C_MENU];
			const bool pcoin = (coin_code != SDL_GAMEPAD_BUTTON_BACK && player_controls::pad_down(g, coin_code)) || player_controls::pad_down(g, ctl[p].pad2[C_COIN]);
			if (pcoin && !pad_coin_was[p] && !g_pc_mode) st.coin_frames = 6;
			pad_coin_was[p] = pcoin;
			const bool pmenu = (menu_code != SDL_GAMEPAD_BUTTON_BACK && player_controls::pad_down(g, menu_code)) || player_controls::pad_down(g, ctl[p].pad2[C_MENU]);
			if (pmenu && !st.menu_was && !back) hk = hotkey::menu;   // (View held: LB and RB are its hotkeys)
			st.menu_was = pmenu;
			// L3 + R3 and the touchpad click (a PlayStation pad's) always open the menu as well, so a
			// pad without a View button, or with Menu moved, can't be locked out of it
			const bool sticks = btn(SDL_GAMEPAD_BUTTON_LEFT_STICK) && btn(SDL_GAMEPAD_BUTTON_RIGHT_STICK);
			if (sticks && !st.sticks_was) hk = hotkey::menu;
			st.sticks_was = sticks;
			bool touch_bound = false;
			for (int a = C_GUARD; a < C_COUNT; a++) touch_bound |= ctl[p].pad[a] == SDL_GAMEPAD_BUTTON_TOUCHPAD || ctl[p].pad2[a] == SDL_GAMEPAD_BUTTON_TOUCHPAD;
			const bool touch = !touch_bound && btn(SDL_GAMEPAD_BUTTON_TOUCHPAD);
			if (touch && !st.touch_was) hk = hotkey::menu;
			st.touch_was = touch;
			if (btn(SDL_GAMEPAD_BUTTON_DPAD_UP) || ly < -dead) b |= PL_UP;
			if (btn(SDL_GAMEPAD_BUTTON_DPAD_DOWN) || ly > dead) b |= PL_DOWN;
			if (btn(SDL_GAMEPAD_BUTTON_DPAD_LEFT) || lx < -dead) b |= PL_LEFT;
			if (btn(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || lx > dead) b |= PL_RIGHT;
			if (back) {
				// View held: hotkeys on Start, LB and RB, not moves
				const bool pstart = btn(SDL_GAMEPAD_BUTTON_START);
				const bool lb = btn(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER), rb = btn(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
				if (pstart && !st.start_was) { hk = hotkey::menu; st.back_combo = true; }
				static bool lb_was[2], rb_was[2];
				if (lb && !lb_was[p]) { hk = hotkey::scale; st.back_combo = true; }
				if (btn(SDL_GAMEPAD_BUTTON_RIGHT_STICK)) st.back_combo = true;   // (View + R3: the free camera's, read each pass)
				if (rb && !rb_was[p]) { hk = hotkey::aspect; st.back_combo = true; }
				lb_was[p] = lb; rb_was[p] = rb;
			} else {
				for (int a = C_GUARD; a < C_START; a++)
					if (ctl[p].pad_either(g, a)) b |= BITS[a];   // (not Start nor Coin)
				if (start && !st.start_was) press_start();
				start_held |= start;
				start_now |= start;
			}
			// View tapped on its own: whichever of Menu and Coin it's set as
			if (!back && st.back_was && !st.back_combo) {
				if (menu_code == SDL_GAMEPAD_BUTTON_BACK) hk = hotkey::menu;
				else if (coin_code == SDL_GAMEPAD_BUTTON_BACK && !g_pc_mode) st.coin_frames = 6;
			}
			if (!back) st.back_combo = false;
			st.back_was = back;
			st.start_was = back ? btn(SDL_GAMEPAD_BUTTON_START) : start;
		}
		if (st.start_quiet) {   // (the Start that closed the menu: nothing, till it's let go)
			if (!start_now) st.start_quiet = false;
			start_held = false;
			st.start_delay = -1;
		}
		if (st.coin_frames > 0) { in[0] |= coin_bit; st.coin_frames--; }
		if (st.start_delay >= 0 && st.start_delay-- == 0) st.start_frames = 6;
		if (st.start_frames > 0) { in[0] |= start_bit; st.start_frames--; }
		if (start_held && !g_pc_mode) in[0] |= start_bit;
	}
	static bool down_was, start_was, in_test;
	static int service_frames, test_ago = 1 << 20, test_mode_frames;
	const bool test_mode = m.game_mode() == 0x11;
	test_mode_frames = test_mode ? test_mode_frames + 1 : 0;
	if (!in_test && test_ago < 180 && test_mode_frames >= 30) in_test = true;
	if (in_test && !test_mode) { in_test = false; g_left_test_menu = true; }
	if (in_test) {
		const bool down = (in[1] | in[2]) & PL_DOWN, start = in[0] & (IN0_START1 | IN0_START2);
		if (down && !down_was) service_frames = 6;
		if (start && !start_was) g_test_frames = 6;
		down_was = down; start_was = start;
	}
	if (service_frames > 0) { in[0] |= IN0_SERVICE; service_frames--; }
	if (g_test_pending && m.game_mode() >= 3) { g_test_pending = false; g_test_frames = 10; }   // (past the boot)
	if (g_test_frames > 0) { in[0] |= IN0_TEST; g_test_frames--; }
	test_ago = (in[0] & IN0_TEST) ? 0 : test_ago + 1;
	static const bool vjoy_log = getenv("VF2_TEST_VJOY") != nullptr;   // (tests: player 1's controls as they change)
	if (vjoy_log) {
		static std::string was;
		std::string now;
		static const uint8_t B[] = { PL_UP, PL_DOWN, PL_LEFT, PL_RIGHT, PL_GUARD, PL_PUNCH, PL_KICK };
		static const char *const N[] = { "up", "down", "left", "right", "guard", "punch", "kick" };
		for (int i = 0; i < 7; i++) if (in[1] & B[i]) now += std::string(now.empty() ? "" : " ") + N[i];
		if (in[0] & IN0_START1) now += std::string(now.empty() ? "" : " ") + "start";
		if (now != was) fprintf(stderr, "test: player 1: %s\n", now.empty() ? "-" : now.c_str());
		was = now;
	}
	return hk;
}

// The saves written off the game's thread: save_blob flushes each file to the disk (a crash mid-save
// keeps the old one), which on a hard disk waits tens of milliseconds a file, and the autosave ran
// every few seconds in play: a hitch each time (a reporter: "on an SSD barely noticeable, on a HDD
// heavy stutter even at 1x"). put() hands over a copy and returns at once; a writer thread saves
// it, the newest copy of a file winning if two wait. finish() writes what's left and stops.
struct bg_saver {
	std::mutex mx;
	std::condition_variable cv;
	std::map<std::string, std::vector<uint8_t>> jobs;
	bool stop = false;
	std::thread th{ [this] { run(); } };
	void put(const std::string &path, const void *src, size_t n) {
		{ std::lock_guard<std::mutex> l(mx); if (stop) return; jobs[path].assign(static_cast<const uint8_t *>(src), static_cast<const uint8_t *>(src) + n); }
		cv.notify_one();
	}
	void run() {
		std::unique_lock<std::mutex> l(mx);
		for (;;) {
			cv.wait(l, [&] { return stop || !jobs.empty(); });
			if (jobs.empty()) return;   // (stop, nothing left)
			auto todo = std::move(jobs);
			jobs.clear();
			l.unlock();
			for (auto &[path, bytes] : todo)
				if (!save_blob(path, bytes.data(), bytes.size())) fprintf(stderr, "couldn't save %s\n", path.c_str());
			l.lock();
		}
	}
	void finish() {
		{ std::lock_guard<std::mutex> l(mx); stop = true; }
		cv.notify_one();
		if (th.joinable()) th.join();
	}
	~bg_saver() { finish(); }
};

uint64_t fnv(const void *p, size_t n, uint64_t h = 1469598103934665603ull)
{
	for (size_t i = 0; i < n; i++) h = (h ^ static_cast<const uint8_t *>(p)[i]) * 1099511628211ull;
	return h;
}

// The player's own game, the first time (as vf1-recomp asks for vf.zip): no complete set in their
// data folder's roms/ yet, so ask for MAME's vf2.zip with a file picker, check it, and copy it in.
// Only roms/vf2.zip is ever read, so a roms folder shared with other games can't get in the way.
// False if they cancel (or there's no way to pick a file: then they're told where to put it).
// The player's ROM folder (--roms, VF2_ROMS or settings.ini's roms_folder: `folder`) is looked in
// first and only read; without vf2.zip there, the data folder's roms/ next; a set chosen with the
// picker then is copied into the ROM folder (where the next start looks), not the data folder.
bool first_launch(const std::string &data, const std::string &folder, romset::result &out, std::string &first_link,
                  const std::string &also = std::string())
{
	namespace fs = std::filesystem;
	const fs::path own = fs::path(data) / "roms";
	const fs::path roms = folder.empty() ? own : fs::path(folder), zip = roms / "vf2.zip";
	std::error_code ec;
	std::string problem;
	if (!folder.empty()) {
		if (fs::is_regular_file(zip, ec)) fprintf(stderr, "the game from the ROM folder %s\n", roms.string().c_str());
		else {
			fprintf(stderr, "ROM folder: no vf2.zip in %s%s: looking in %s next\n", roms.string().c_str(),
					fs::is_directory(roms, ec) ? "" : " (no such folder)", own.string().c_str());
			if (fs::is_regular_file(own / "vf2.zip", ec)) {
				romset::result r = romset::load((own / "vf2.zip").string());
				if (r.ok) { fprintf(stderr, "the game from %s\n", own.string().c_str()); out = std::move(r); return true; }
				problem = r.error + "\n\n";
			}
		}
	}
	// where a picked set goes: the ROM folder, but never over the player's own set there (one that
	// failed the check goes on failing; the picked one in the data folder's roms, looked in next time)
	fs::path dest = roms;
	if (fs::is_regular_file(zip, ec)) {
		romset::result r = romset::load(zip.string());
		if (r.ok) { out = std::move(r); return true; }
		problem = r.error + "\n\n";
		if (!folder.empty()) {
			dest = own;
			if (fs::is_regular_file(own / "vf2.zip", ec)) {
				romset::result r2 = romset::load((own / "vf2.zip").string());
				if (r2.ok) { fprintf(stderr, "the ROM folder's set: %s; the game from %s\n", r.error.c_str(), own.string().c_str()); out = std::move(r2); return true; }
			}
		}
	}
	// the program's folder the data folder by default (data_folder.h): an earlier version's vf2.zip in the user data
	// folder's roms (`also`), read there, never copied
	if (!also.empty() && fs::path(also) != roms && fs::path(also) != own && fs::is_regular_file(fs::path(also) / "vf2.zip", ec)) {
		romset::result r = romset::load((fs::path(also) / "vf2.zip").string());
		if (r.ok) { fprintf(stderr, "the game from %s (the user data folder's: read there, not copied)\n", also.c_str()); out = std::move(r); return true; }
		fprintf(stderr, "the game in %s: %s\n", also.c_str(), r.error.c_str());
	}
	if (getenv("VF2_HIDDEN")) {   // (a test run: no dialogs, no file picker)
		fprintf(stderr, "%sno vf2.zip in %s\n", problem.c_str(), roms.string().c_str());
		return false;
	}
	SDL_Init(SDL_INIT_VIDEO);
	const char *title = "Virtua Fighter 2";
	const std::string where = tr::fill(tr::ROMS_COPIED_INTO, { { "folder", dest.string() } });
	std::string note = problem + tr::fill(tr::ROMS_CHOOSE, { { "where", where } });   // (problem: the set's own words, English)
	for (;;) {
		if (!message_box(SDL_MESSAGEBOX_INFORMATION, title, note)) return false;
		// (SDL may answer on another thread: done is set last, released, so failed and files are seen)
		struct pick { std::atomic<bool> done{ false }; bool failed = false; std::vector<std::string> files; } chosen;
		static std::string filter_name;   // (kept: the dialog reads it later)
		filter_name = tr::G_ZIP_FILTER;
		static SDL_DialogFileFilter filters[] = { { "", "zip" } };
		filters[0].name = filter_name.c_str();
		SDL_ShowOpenFileDialog([](void *ud, const char *const *list, int) {
			auto *c = static_cast<pick *>(ud);
			if (!list) c->failed = true;                  // no picker here (e.g. Steam Deck Game Mode)
			else for (; *list; list++) c->files.push_back(*list);
			c->done.store(true, std::memory_order_release);
		}, &chosen, nullptr, filters, 1, nullptr, false);
		while (!chosen.done.load(std::memory_order_acquire)) {
			SDL_Event e;
			while (SDL_PollEvent(&e))   // (a link that started the app, a Mac's open-URL event, kept for once the game's up)
				if (e.type == SDL_EVENT_DROP_FILE && e.drop.data && links::is_link(e.drop.data)) first_link = std::string(e.drop.data).substr(0, 64);
			SDL_Delay(10);
		}
		if (chosen.failed) {
			fs::create_directories(dest, ec);
			message_box(SDL_MESSAGEBOX_INFORMATION, title, tr::fill(tr::ROMS_NO_PICKER, { { "folder", dest.string() } }));
			return false;
		}
		if (chosen.files.empty()) return false;
		std::string f = chosen.files[0];
		std::string picked;   // (Android: the picked set's copy, checked before it takes vf2.zip's place)
#if defined(__ANDROID__)
		// Android's picker hands back a content:// URI, which only SDL can read (not fopen): copy
		// the set through SDL into vf2.zip.part where it goes, read it back as a plain file, and only
		// once it passes the check is it named vf2.zip (a bad pick never over a good set)
		if (f.rfind("content://", 0) == 0) {
			fs::create_directories(dest, ec);
			size_t n = 0;
			void *d = SDL_LoadFile(f.c_str(), &n);
			if (!d) {
				note = tr::fill(tr::ROMS_NO_READ, { { "why", SDL_GetError() } });
				continue;
			}
			picked = (dest / "vf2.zip.part").string();
			const bool wrote = save_blob(picked, d, n);
			SDL_free(d);
			if (!wrote) {
				fs::remove(picked, ec);
				note = tr::fill(tr::ROMS_NO_COPY_HERE, { { "folder", dest.string() } });
				continue;
			}
			f = picked;
		}
#endif
		romset::result r = romset::load(f);
		if (!r.ok) {
			if (!picked.empty()) fs::remove(picked, ec);
			note = tr::fill(tr::ROMS_NOT_A_SET, { { "file", picked.empty() ? fs::path(f).filename().string() : std::string("vf2.zip") }, { "why", r.error }, { "where", where } });
			continue;
		}
		fs::create_directories(dest, ec);
		if (!picked.empty()) fs::rename(picked, dest / "vf2.zip", ec);   // (it passed: now the set)
		else if (!fs::equivalent(f, dest / "vf2.zip", ec)) fs::copy_file(f, dest / "vf2.zip", fs::copy_options::overwrite_existing, ec);
		if (ec) {
			note = tr::fill(tr::ROMS_NO_COPY, { { "folder", dest.string() }, { "why", ec.message() } });
			if (!picked.empty()) fs::remove(picked, ec);
			continue;
		}
		out = std::move(r);
		return true;
	}
}

} // namespace

// log.txt kept from the last three runs, as log.1.txt (the newest) to log.3.txt, so a report's log survives the game being
// opened again (VF4 Recomp's). A log another copy still has open stays as it is.
static void keep_logs(const std::string &folder)
{
	std::error_code ec;
	const std::filesystem::path d(folder);
	if (!std::filesystem::exists(d / "log.txt", ec)) return;
	for (int i = 3; i >= 1; i--) {
		const std::filesystem::path from = d / (i == 1 ? std::string("log.txt") : "log." + std::to_string(i - 1) + ".txt"), to = d / ("log." + std::to_string(i) + ".txt");
		if (!std::filesystem::exists(from, ec)) continue;
		std::filesystem::remove(to, ec);
		std::filesystem::rename(from, to, ec);
	}
}

// settings.ini's log line, read before the settings are (the log's opened first): false for log = 0
static bool log_wanted(const std::string &path)
{
	bool on = true;
	if (FILE *f = fopen(path.c_str(), "r")) {
		char line[256];
		while (fgets(line, sizeof line, f)) {
			int v = 1;
			if (sscanf(line, " log = %d", &v) == 1) on = v != 0;
		}
		fclose(f);
	}
	return on;
}
#ifdef _WIN32
static const char *const NULL_DEVICE = "NUL";
#else
static const char *const NULL_DEVICE = "/dev/null";
#endif

int main(int argc, char **argv)
{
#ifdef __APPLE__
	// the game, its drawing and its sound on the performance cores: without it an M-series Mac can put
	// them on the efficiency cores (VF3's d5b1992)
	pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
#endif
	// test runs (VF2_HIDDEN): a background process on macOS, so no Dock icon appears for each one
	if (getenv("VF2_HIDDEN")) SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
	const auto launch_t = std::chrono::steady_clock::now();
	auto seconds_since = [](std::chrono::steady_clock::time_point t) { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count(); };
	const bool pace_log = getenv("VF2_PACE_LOG") != nullptr;
	std::string zip;   // named on the command line
	// the command line wins over settings.ini (in the data folder)
	bool arg_arcade = false, sound = true, show_boot = false, no_scene_sync = false, arg_interp = false;
	int arg_music = -1, arg_effects = -1, arg_volume = -1, arg_scale = 0, arg_aspect = -1, arg_full = -1;
	std::string arg_roms;   // --roms <folder>: where the player's vf2.zip is (over VF2_ROMS and settings.ini's roms_folder)
	std::string arg_game;   // --game vf2|kids: this run's game, whatever Game > Version remembers (kids.h)
	// Playing by address from the command line (a LAN, a VPN): --host waits for a player, --join ADDRESS joins one;
	// --port N the host's UDP port (7700); as Online > Play by address, started as the game is up
	bool arg_host = false;
	std::string arg_join;
	std::string arg_link;   // (a link from the Online page on the web: vf2recomp://vf2/join/CODE, links.h)
	int arg_port = 0;
	for (int i = 1; i < argc; i++) {
		const std::string a = argv[i];
		if (a == "--arcade") arg_arcade = true;
		else if (a == "--roms" && i + 1 < argc) arg_roms = argv[++i];
		else if (a.rfind("--roms=", 0) == 0) arg_roms = a.substr(7);
		else if (a == "--interp") arg_interp = true;   // MAME's i960 interpreter instead of the recompiled code
		else if (a == "--game" || a.rfind("--game=", 0) == 0) {
			const std::string v = a == "--game" ? (i + 1 < argc ? argv[++i] : "") : a.substr(7);
			if (v == "vf2" || v == "kids" || v == "vfkids") arg_game = v == "vf2" ? "vf2" : "kids";
			else { fprintf(stderr, "--game %s: vf2 (Virtua Fighter 2) or kids (Virtua Fighter Kids)\n", v.c_str()); return 2; }
		}
		else if (a == "--fullscreen") arg_full = 1;
		else if (a == "--window") arg_full = 0;
		else if (a == "--no-sound") sound = false;
		else if ((a == "--music" || a == "--effects") && i + 1 < argc) (a == "--music" ? arg_music : arg_effects) = std::clamp(atoi(argv[++i]), 0, 100);
		else if (a == "--volume" && i + 1 < argc) arg_volume = std::clamp(atoi(argv[++i]), 0, 100);
		else if (a == "--scale" && i + 1 < argc) arg_scale = std::clamp(atoi(argv[++i]), 1, MAX_SCALE);
		else if (a == "--aspect" && i + 1 < argc) {
			const std::string v = argv[++i];
			for (int k = 0; k < N_ASPECTS; k++) if (v == ASPECT_NAMES[k] || (k == 0 && v == "auto")) arg_aspect = k;
			if (arg_aspect < 0) { fprintf(stderr, "--aspect: fit, 4:3, 16:10, 16:9 or 21:9\n"); return 2; }
		}
		else if (a == "--show-boot") show_boot = true;
		else if (a == "--no-scene-sync") no_scene_sync = true;
		else if (a == "--host") arg_host = true;
		else if (a == "--join" && i + 1 < argc) arg_join = argv[++i];
		else if (a.rfind("--join=", 0) == 0) arg_join = a.substr(7);
		else if (a == "--port" && i + 1 < argc) arg_port = std::clamp(atoi(argv[++i]), 1024, 65535);
		else if (a.rfind("--port=", 0) == 0) arg_port = std::clamp(atoi(a.c_str() + 7), 1024, 65535);
		else if (links::is_link(a)) { arg_link = a.substr(0, 64); break; }   // (nothing after a link read: on Windows that would be its own text, past a quote in it)
		else if (a.rfind("--", 0) == 0) { fprintf(stderr, "unknown option %s\n", a.c_str()); return 2; }
		else if (a.rfind("-psn_", 0) == 0) {}   // (an old macOS's Finder adds its process number)
		else {
			// a zip named on the command line: one that's there (a stray word, say a value after an
			// option that takes none, used to be tried as the zip and its error shown in a dialog)
			std::error_code ec;
			if (!std::filesystem::is_regular_file(a, ec)) { fprintf(stderr, "%s: no such file (options start with --)\n", a.c_str()); return 2; }
			zip = a;
		}
	}
	const bool hidden = getenv("VF2_HIDDEN") != nullptr;
	const int64_t quit_after = getenv("VF2_QUIT_AFTER") ? atoll(getenv("VF2_QUIT_AFTER")) : -1;
	const bool test_saves = getenv("VF2_TEST_SAVES") != nullptr;   // tests: a test run saves the NVRAM and settings as a player's would
	input_script script;
	if (const char *sp = getenv("VF2_SCRIPT")) {
		std::string err;
		if (!script.load(sp, err)) { fprintf(stderr, "%s\n", err.c_str()); return 2; }
	}

	auto fail = [](const tr::line &what) {   // (the log in English, the box in the menus' language)
		fprintf(stderr, "%s\n", what.en().c_str());
		if (!getenv("VF2_HIDDEN")) message_box(SDL_MESSAGEBOX_ERROR, "Virtua Fighter 2", what.str());   // (a test run: stderr and log.txt only)
		return 1;
	};

	// The game and the data folder (see the top; data_folder.h: which folder, and the user data folder's brought over
	// the first time the program's is used): it holds the saves, settings.ini, backgrounds/, Screenshots and log.txt;
	// the player's own also roms/vf2.zip
	std::error_code ec;
	std::string data;
	bool players = false;
	data_folder::Choice where;
	if (zip.empty()) {
		static const data_folder::Game GAME = {
			"Virtua Fighter 2 Recomp", "VF2_DATA", "VF2_SYSTEM_DATA", "roms/vf2.zip",
			{ "settings.ini", "backup1", "eeprom", "arcade_coins", "ranking_names.txt", "gamecontrollerdb.txt", "looks.ini", "kids/nvram.sav", "kids/arcade_coins" },
			{ "backgrounds" },
			{ "roms_folder" },
			false, "roms/vf2_data",
		};
		where = data_folder::choose(GAME, arg_roms.empty() && !getenv("VF2_ROMS"));
		data = where.folder;
		if (where.why == data_folder::Reason::dev_zip) zip = GAME.dev_zip;   // the source tree
		else players = true;
	} else if (const char *d = getenv("VF2_DATA")) data = d;
	if (data.empty()) data = (std::filesystem::path(zip).parent_path() / "vf2_data").string();
	if (data.empty()) data = "vf2_data";
	// a link with the game already running (Windows, Linux): handed to it, and this copy's done (before this one's
	// log.txt is opened: the running one's is left as it is)
	if (!arg_link.empty() && links::hand_over(data, arg_link)) { fprintf(stderr, "links: handed %s to the copy running\n", arg_link.c_str()); return 0; }
	// Without a console (started from the Finder, a launcher), the messages go to log.txt there,
	// for when something goes wrong.
	// settings.ini's log = 0 (Game > Log file): no log.txt written, the program's messages thrown away; read here,
	// before the log's opened (the settings themselves are read below)
	if (!log_wanted(data + "/settings.ini")) {
		if (!freopen(NULL_DEVICE, "w", stderr)) {}
	} else if (!isatty(fileno(stderr))) {
		std::filesystem::create_directories(data, ec);
		keep_logs(data);
		if (freopen((data + "/log.txt").c_str(), "w", stderr)) { setvbuf(stderr, nullptr, _IONBF, 0); log_thread::start(); }
	}
	sysinfo::tune();
	fprintf(stderr, "Virtua Fighter 2 Recomp %s%s%s%s (%s, online %s) on %s\n", VF2_VERSION, *BUILD_MARK ? " (" : "", BUILD_MARK, *BUILD_MARK ? ")" : "", VF2_DATE, vf2net::online_version(VF2_VERSION).c_str(), sysinfo::describe().c_str());
	for (const std::string &l : where.log) fprintf(stderr, "%s\n", l.c_str());   // (the data folder: which, and why)
	// this one's the copy links go to, and this user's system told it opens them (not in tests)
	links::running(data);
	if (!getenv("VF2_HIDDEN") && !getenv("VF2_QUIT_AFTER")) { const std::string said = links::register_scheme(); if (!said.empty()) fprintf(stderr, "%s\n", said.c_str()); }
	const std::string settings_path = data + "/settings.ini";
	settings cfg;
	bool cfg_dirty = false;      // saved (as the menu closes, and at exit) only when the player changed something
	// Steam sets SteamDeck=1 on the Deck: fullscreen, its 16:10, and 2x (1,190 x 768), whatever
	// screen it's docked to: with the i960 recompiled, a Deck's fight at 2x is about 16 ms of its
	// 17.4 ms a frame, pipelined (a player's log: 3x holds 60 pictures a second too, but not as a
	// stage begins). The menu goes higher (the governor lowers it again if need be). settings.ini,
	// then the command line, win.
	if (getenv("SteamDeck")) { cfg.fullscreen = true; cfg.aspect = 2; cfg.scale = 2; }
	cfg.load(settings_path);
	// Version X is out (update_check.h): GitHub asked on a thread of its own, at most once a day; the answer taken in
	// the loop below. Only asks: never downloads or installs anything. Not on Android (update_check::AVAILABLE)
	update_check::checker updates;
	const uint64_t started_ms = SDL_GetTicks();
	if (update_check::AVAILABLE) {
		const char *test_url = getenv("VF2_UPDATE_URL");
		const int64_t now = int64_t(time(nullptr));
		update_check::version mine;
		if (!cfg.update_check) fprintf(stderr, "updates: not checked (Game > Check for updates is Off)\n");
		else if ((getenv("VF2_HIDDEN") || getenv("VF2_QUIT_AFTER")) && !test_url) {}   // (tests ask nothing, unless pointed somewhere)
		else if (!update_check::due(cfg.update_checked, now))
			fprintf(stderr, "updates: checked less than a day ago%s\n", cfg.update_tag.empty() ? "" : (" (" + cfg.update_tag + " was out)").c_str());
		else if (!test_url && !update_check::parse(VF2_VERSION, mine))
			fprintf(stderr, "updates: not checked: this build (%s) isn't a release\n", VF2_VERSION);
		else {
			const std::string url = test_url ? test_url : update_check::api_url("vf2-recomp", VF2_VERSION);   // (a beta's build: the list, betas too)
			cfg.update_checked = now;
			cfg_dirty = true;
			updates.start(url, std::string("VF2Recomp/") + VF2_VERSION + " (update check)", VF2_VERSION, "vf2-recomp");
			fprintf(stderr, "updates: asking %s\n", test_url ? "the test's address" : "GitHub");
		}
	}
	// (the menus' language: Game > Language, Auto the system's; only what the menus and the game's own dialogs show
	// (choosing the ROM, a failed start), never the game, a match or a save)
	{
		tr::choice c;
		tr::choice_from(cfg.language, c);
		tr::set(tr::resolve(c));
		fprintf(stderr, "the menus' language: %s (Game > Language: %s)\n", tr::code(tr::current()), cfg.language.c_str());
	}
	if (cfg.upgraded) cfg.save(settings_path);   // (once: a 20 chosen later is the player's)
	cfg.override_for_run(arg_scale, arg_aspect, arg_full);   // (--scale, --aspect, --fullscreen / --window: this run's, never saved)
	if (arg_arcade) cfg.arcade = true;
	if (arg_music >= 0) cfg.music = arg_music;
	if (arg_effects >= 0) cfg.effects = arg_effects;
	if (arg_volume >= 0) cfg.volume = arg_volume;
	g_pc_mode = !cfg.arcade;
#ifdef VF2_GPU3D_METAL
	{   // the GPU's 3D started while the game boots, if it'll be wanted (its shaders compiled meanwhile)
		const char *e = getenv("VF2_3D");
		if (e ? strcmp(e, "cpu") != 0 : cfg.renderer3d != 0) gpu3d_metal_prewarm();
	}
#endif
	const bool arcade_start = cfg.arcade;   // (the play style as the game started: the menu's change restarts it in the other)
	int aspect_i = cfg.aspect;
	const bool fullscreen = cfg.fullscreen;

	romset::result roms;
#ifdef VF2_KIDS
	kids::start kids_start;   // (where Virtua Fighter Kids' files and data are: empty data, not offered, for a zip named on the command line)
#endif
	if (players) {
		// the player's ROM folder: the command line's, else VF2_ROMS, else settings.ini's
		std::string roms_folder, from;
		if (!arg_roms.empty()) roms_folder = player_folder(arg_roms), from = "--roms";
		else if (const char *e = getenv("VF2_ROMS"); e && *e) roms_folder = player_folder(e), from = "VF2_ROMS";
		else if (!cfg.roms_folder.empty()) roms_folder = player_folder(cfg.roms_folder, data), from = "settings.ini";
#ifdef __ANDROID__
		else if (const char *ext = SDL_GetAndroidExternalStoragePath()) {
			// the phone's own folder, Android/data/<package>/files: a vf2.zip dropped there with
			// adb push or a file manager is played where it lies, without the first start's picker
			namespace fs = std::filesystem;
			std::error_code ec2;
			if (fs::is_regular_file(fs::path(ext) / "roms" / "vf2.zip", ec2))
				roms_folder = (fs::path(ext) / "roms").string(), from = "the phone's folder";
		}
#endif
		if (!roms_folder.empty()) fprintf(stderr, "ROM folder (%s): %s\n", from.c_str(), roms_folder.c_str());
		else fprintf(stderr, "ROM folder: %s\n", (std::filesystem::path(data) / "roms").string().c_str());
#ifdef VF2_KIDS
		// Game > Version (or --game for this run): Virtua Fighter Kids, on a board and a host of its own (kids.h). Its
		// files gone: Virtua Fighter 2 this time. (Not for a link, --host or --join: online play is VF2's for now, and a
		// link that comes while Kids runs starts VF2 by itself: Kids isn't the copy links are handed to.)
		kids_start = { data, roms_folder, find_assets(data), argc, argv, arg_scale, arg_aspect, arg_full, show_boot, arg_arcade, arg_volume, arg_music, arg_effects, sound, arg_interp || getenv("VF2_INTERP") };
		kids_start.old_roms = where.old_roms;
		if ((arg_game.empty() ? cfg.game : arg_game) == "kids" && arg_link.empty() && !arg_host && arg_join.empty()) {
			links::stopped(data);
			const int r = kids::run(kids_start);
			if (r != kids::PLAY_VF2) return r;
			fprintf(stderr, "Virtua Fighter 2 this time\n");
			cfg.game.clear();   // (kids.cpp has put VF2's settings.ini back to VF2: this run's saves keep it so)
			{   // (Kids' own rows as Kids left them: VF2's saves from here on don't put back the ones read before it ran)
				settings k;
				k.load(settings_path);
				cfg.backdrop_turns = k.backdrop_turns; cfg.crisp_3d = k.crisp_3d; cfg.sharp_texels = k.sharp_texels;
				cfg.arcade_shadows = k.arcade_shadows; cfg.kids_window_scale = k.kids_window_scale; cfg.kids_scale = k.kids_scale; cfg.kids_region = k.kids_region;
			}
			links::running(data);
		}
#endif
		std::string first_link;   // (a link that came while the ROM was being chosen: a Mac's, the app started by it)
		if (!first_launch(data, roms_folder, roms, first_link, where.old_roms)) return hidden ? 1 : 0;   // (a test run without the game: an error)
		if (arg_link.empty() && !first_link.empty()) arg_link = first_link;
	} else {
		roms = romset::load(zip);
		if (!roms.ok) return fail(roms.error);
	}
	romset::result sound_roms = roms;   // (online play's sound board, made from them at the first match)
	// the match found chime: the game's coin sound, made by a sound board of its own on a thread of its own (about a
	// second of work, done long before any match)
	std::shared_future<std::vector<int16_t>> coin = std::async(std::launch::async, [&sound_roms] { return chime::coin_or_bell(coin_sound::make(sound_roms, LEVEL), coin_sound::RATE); }).share();
	if (const char *cw = getenv("VF2_TEST_CHIME_WAV")) {   // (tests: the match found chime's sound, the game's coin, to a .wav)
		const std::vector<int16_t> &pcm = coin.get();
		if (FILE *wf = fopen(cw, "wb")) {
			const uint32_t rate = coin_sound::RATE, br = rate * 4, db = uint32_t(pcm.size() * 2), sz = 36 + db, sixteen = 16;
			const uint16_t fmt = 1, ch = 2, al = 4, bits = 16;
			fwrite("RIFF", 1, 4, wf); fwrite(&sz, 4, 1, wf); fwrite("WAVEfmt ", 1, 8, wf); fwrite(&sixteen, 4, 1, wf); fwrite(&fmt, 2, 1, wf);
			fwrite(&ch, 2, 1, wf); fwrite(&rate, 4, 1, wf); fwrite(&br, 4, 1, wf); fwrite(&al, 2, 1, wf); fwrite(&bits, 2, 1, wf);
			fwrite("data", 1, 4, wf); fwrite(&db, 4, 1, wf); fwrite(pcm.data(), 2, pcm.size(), wf);
			fclose(wf);
		}
		fprintf(stderr, "(test) the match found chime: the game's coin sound, %.2f s\n", double(pcm.size() / 2) / coin_sound::RATE);
	}
	model2a m(std::move(roms));   // (recompiles the i960's program, unless VF2_INTERP)
	if (arg_interp) m.use_interpreter();
	if (m.recompiled()) {
		const i960rec::native_stats &st = m.native_stats();
		fprintf(stderr, "recompiled %zu functions (%zu instructions) to %zu KB of native code in %.0f ms\n", st.functions, st.instructions, st.code_bytes / 1024, st.ms);
	} else if (!arg_interp && !getenv("VF2_INTERP"))
		fprintf(stderr, "couldn't recompile the game (no executable memory?): running it on the slower interpreter instead\n");
	m.set_sound(sound);
	m.set_byte_link(true);   // the sound board's link a byte at a time (the same bytes, a lighter load)
	m.set_volumes(cfg.music / 100.0f, cfg.effects / 100.0f);
	m.set_level(LEVEL * cfg.volume / 100.0f);
	m.set_backdrop_filter(cfg.smooth_bg);
	m.set_hud_hidden(!cfg.hud);   // (Display > HUD: drawing only)
	m.set_smooth(true);   // the lists kept: smooth motion's pictures (cfg.smooth), and any picture drawn again (redraw)

	const std::string backup_path = data + "/backup1", eeprom_path = data + "/eeprom";
	// The arcade way's coin setting, which the PC way's free play replaces, kept in settings.ini
	// (arcade_coins: -1 none to give back, -2 none kept yet); earlier builds kept it in a file of
	// its own beside the backup, read once here
	if (cfg.arcade_coin == -2)
		if (FILE *f = fopen((data + "/arcade_coins").c_str(), "r")) {
			int v = -2;
			if (fscanf(f, "%d", &v) == 1 && v >= -1 && v < model2a::COIN_FREE_PLAY) { cfg.arcade_coin = v; cfg_dirty = true; }
			fclose(f);
		}
	// widescreen's painted sides: the shipped ones (assets/backgrounds), then the player's own, which win
	load_backgrounds(m, find_assets(data) + "/backgrounds");
	load_backgrounds(m, data + "/backgrounds");
	load_blob(backup_path, m.backup_ram().data(), m.backup_ram().size());
	load_blob(eeprom_path, m.eeprom_cells(), 64 * sizeof(u16));
	// the ranking's names for random fighters (model2a::ranking_frame), beside the backup (not in it: the backup is the
	// game's own, and an online match's start)
	const std::string rank_path = data + "/ranking_names.txt";
	if (FILE *f = fopen(rank_path.c_str(), "rb")) {
		std::string text;
		char buf[4096];
		for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) text.append(buf, n);
		fclose(f);
		m.set_ranking_names(text);
	}
	uint32_t rank_saved = m.ranking_names_version();
	// Game > Customize's looks (looks.h): each player's profile's look worn by each fighter, made on their carrier when
	// they pick it (model2a::set_custom_looks, at the boot below). Read once here; the Customize screen writes it
	const std::string looks_path = data + "/looks.ini";
	looks::Book look_book;
	if (vf2net::CUSTOMIZE_ON) look_book.load(looks_path);   // (off: the file left as it is, never read nor written; the book empty, so no look is worn, sent or saved)
	// (a look's parts the game would refuse on its fighter, a looks.ini written by hand or another build's, taken off,
	// the file saved again and the player told once the menu's up: looks_left_out)
	int looks_left_out = 0;
	for (looks::Profile &pr : look_book.profiles)
		for (int fi = 0; fi < looks::FIGHTERS; fi++)
			for (looks::Slot &sl : pr.slots[size_t(fi)]) {
				bool parts = false;
				for (int8_t v : sl.look.part) parts |= v != fighter_look::OWN;
				// (Lion, fighter 10: Customize shows player 1's profile his other record, costume 1, and lets its parts be
				// chosen there; a look that fits either record kept, as the screen allows it, not stripped at each start)
				if (parts && fi == 10 && !m.check_look(looks::normalise(sl.look), fi, 1).refused()) continue;
				if (parts) looks_left_out += customise::drop_refused(sl.look, fi, 0, [&m](const looks::Look &l, int f, int c) { return m.check_look(l, f, c); });
			}
	if (looks_left_out && !look_book.save(looks_path)) fprintf(stderr, "Customize: couldn't save the looks to %s\n", looks_path.c_str());
	// (the look this player takes online: Player 1's looks' online fighter's, OnlineSettings::look)
	auto online_look = [&] {
		const looks::Profile &p = look_book.profiles[size_t(std::clamp(look_book.player[0], 0, looks::PROFILES - 1))];
		const int f = p.online_fighter();
		return f < 0 ? std::string() : looks::online_extra(f, p.worn(f));
	};
	cfg.online.look = online_look();
	// Each player's fighter as the last boot gave the game: Cheats', or Practice's own as Practice starts (practice_boot:
	// Practice > Your fighter and Dummy's fighter, the same forms; offline only, never a match's board)
	bool practice_boot = false;
	std::string booted_random[2];
	auto apply_looks = [&] {   // (each player's profile's worn looks; none for one Cheats gives a fighter)
		for (int p = 0; p < 2; p++) {
			const std::array<looks::Look, looks::FIGHTERS> worn = booted_random[p].empty() ? look_book.worn_by(p) : std::array<looks::Look, looks::FIGHTERS>{};
			m.set_custom_looks(p, worn.data(), int(worn.size()));
		}
	};
	// The backup as loaded: the autosave writes it once it differs (free play set at boot, the
	// game's first settings, an arcade setting changed in the first seconds).
	auto nvram_hash = [&] { return fnv(m.eeprom_cells(), 128, fnv(m.backup_ram().data(), m.backup_ram().size())); };
	uint64_t saved_hash = nvram_hash();
	bg_saver saver;   // (the autosave's writes, off the game's thread)
	bool nv_put = false;   // (the backup handed to it: the last save at quit writes it whatever, in case its write failed)
	auto save_nvram = [&](bool now) {
		if (quit_after >= 0 && !test_saves) return;   // test runs leave the saves alone
		if (g_match_board) return;   // (an online match's board holds the host's: this player's are given back after it)
		if (m.ranking_names_version() != rank_saved) {   // (the ranking's names: a few lines, written at once)
			std::filesystem::create_directories(data, ec);
			const std::string text = m.ranking_names();
			if (save_blob(rank_path, reinterpret_cast<const uint8_t *>(text.data()), text.size())) rank_saved = m.ranking_names_version();
		}
		const uint64_t h = nvram_hash();
		if (h == saved_hash && !(now && nv_put)) return;
		std::filesystem::create_directories(data, ec);
		if (!now) {
			nv_put = true;   // (play: handed to the writer; a failed write says so in the log, tried at the next change)
			saver.put(backup_path, m.backup_ram().data(), m.backup_ram().size());
			saver.put(eeprom_path, m.eeprom_cells(), 64 * sizeof(u16));
			saved_hash = h;
			return;
		}
		if (save_blob(backup_path, m.backup_ram().data(), m.backup_ram().size()) &&
			save_blob(eeprom_path, m.eeprom_cells(), 64 * sizeof(u16)))
			saved_hash = h;
		else fprintf(stderr, "couldn't save the NVRAM in %s\n", data.c_str());
	};
	// The PC way: the FREE PLAY notices blanked (always free play: nothing to say); the arcade way: shown
	auto apply_play_style = [&] {
		if (!g_pc_mode) m.show_free_play_text();
		else if (m.hide_free_play_text() != 2) fprintf(stderr, "not the data known: the FREE PLAY notices stay\n");
	};
	apply_play_style();

	// Boot. The settings as this host has them (the ring's width; in the PC way, free play) are put
	// into the game's own before it reads them; a board that has never run writes its settings in
	// its first frames, so those run first. Then, the PC way, the boot runs unseen up to the attract
	// (see the top).
	auto skip_boot = [&] { return g_pc_mode && !show_boot && !getenv("VF2_SCRIPT"); };
	if (skip_boot() && !m.shorten_warning())
		fprintf(stderr, "not the program known: the boot's WARNING runs in full (unseen)\n");
	uint64_t game_frame = 0;   // frames drawn since the boot (the script's frame numbers)
	auto boot = [&] {
		// (Arcade settings > Debug mode: never on in the boot's frames, which a restart that turned it off ran with it
		// on, from the frame before. The main loop turns it on again, offline, from the first frame after.)
		m.set_debug_mode(false);
		if (m.assignment(model2a::game_assignment::difficulty) < 0) {
			m.reset();
			for (int i = 0; i < 120 && m.assignment(model2a::game_assignment::difficulty) < 0; i++) m.run_frame();
			// A new player's game starts on Version 2.1 (the factory's is the original game, NORMAL):
			// only here, the board's first run, when the game has just written its settings; a
			// player's own choice after that (the menu's Version, the test mode) is kept. (The
			// MAME comparisons are vf2run's, from MAME's own factory settings, not this.)
			if (m.assignment(model2a::game_assignment::version) == 0) m.set_assignment(model2a::game_assignment::version, 1);
			// and two players' matches first to 3 rounds, as VF3's and SEGA's tournaments (the factory's is 2); the
			// player's choice after that kept
			m.set_assignment(model2a::game_assignment::match_vs, 3);
		}
		// (settings.ini from before version 5, or none: a 2, the old default, to 3 once, as a new player's; settings.ini
		// written, so a 2 chosen after stays)
		if (cfg.vs_rounds_to_3) {
			cfg.vs_rounds_to_3 = false;
			cfg_dirty = true;
			if (m.assignment(model2a::game_assignment::match_vs) == 2 && m.set_assignment(model2a::game_assignment::match_vs, 3)) {
				fprintf(stderr, "settings: Rounds to win (vs player) 2 (the old default) moved to 3, the new one\n");
				save_nvram(false);
			}
		}
		m.set_ring_width(cfg.ring);
		// Cheats' fighters (random_fighter.cpp): each player's; a name no seed gives now plays as Random. A player's
		// random fighter is made in MUE's or KOJAC's place, so the Secret character's MUE and KOJAC are off meanwhile
		for (int p = 0; p < 2; p++) {
			std::string *const want = practice_boot ? cfg.practice_random : cfg.random_player, *const named = practice_boot ? cfg.practice_named : cfg.random_named;
			if (!m.set_random_player(p, want[p])) {
				if (named[p] == want[p]) named[p].clear();
				want[p] = "*";
				m.set_random_player(p, "*");
				cfg_dirty = true;
			}
			booted_random[p] = want[p];
		}
		m.set_random_opponents(cfg.random_cpu);
		// (each player's looks, by fighter: worn when they pick one, a player on Normal only; a look as made, nothing)
		apply_looks();
		const bool random_players = !booted_random[0].empty() || !booted_random[1].empty() || look_book.any();
		const int secret = random_players && (cfg.secret == 11 || cfg.secret == 12) ? 0 : cfg.secret;
		// (Practice: yours only. In the dummy's Akira's place too, a dummy set to Akira wasn't on the select, and it took
		// the fighter its cursor stood on, Lion. A Dural dummy keeps her there, her portrait shown)
		const bool both = !practice_boot || (secret == practice::DURAL && practice::FIGHTER_ID[cfg.practice_fighter] == practice::DURAL);
		if (!m.set_secret_character(secret, both)) fprintf(stderr, "secret character: not the program known\n");
		if (!m.apply_random_fighters()) fprintf(stderr, "random fighters: not the program known\n");
		// The PC way plays free: the arcade's coin setting is kept (settings.ini's arcade_coins) before
		// FREE PLAY replaces it, and the arcade way gives it back. Free play the PC way set before it
		// was kept (earlier builds) gives back the factory's (a coin a credit); FREE PLAY the player
		// chose in the arcade's test mode stays.
		if (const int coin = m.coin_setting(); coin >= 0) {
			int keep = cfg.arcade_coin;
			if (g_pc_mode) {
				if (coin != model2a::COIN_FREE_PLAY) keep = coin;
				else if (keep == -2) keep = model2a::COIN_FACTORY;
				m.force_free_play();
			} else {
				if (coin == model2a::COIN_FREE_PLAY && keep != -1) m.set_coin_setting(keep >= 0 ? keep : model2a::COIN_FACTORY);
				keep = -1;
			}
			if (keep != cfg.arcade_coin) { cfg.arcade_coin = keep; cfg_dirty = true; }
			if (g_pc_mode && !m.free_play()) fprintf(stderr, "the PC way: couldn't set FREE PLAY in the game's settings (coin setting %d)\n", m.coin_setting());
		}
		m.reset();
		m.forget_boot();
		m.m_audio_out.clear();
		game_frame = 0;
		if (!skip_boot()) return;
		while (!m.past_boot() && game_frame < BOOT_FRAMES) {
			m.run_frame();
			m.m_audio_out.clear();
			game_frame++;
		}
	};
	const auto boot_t = std::chrono::steady_clock::now();
	boot();
	if (pace_log)
		fprintf(stderr, "boot: %llu frames in %.3f s%s\n", (unsigned long long)game_frame, seconds_since(boot_t), skip_boot() ? ", unseen" : "");

#ifdef _WIN32
	// Windows only lets the program in front hand over the foreground: started from another program,
	// the game could open behind it with the keys going there. SDL's raise can force it.
	SDL_SetHint(SDL_HINT_FORCE_RAISEWINDOW, "1");
#endif
	if (getenv("VF2_PAD_KEYS") || getenv("VF2_TEST_VJOY")) SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");   // (tests: the window may not have the focus)
#ifdef __ANDROID__
	// Android's Back button: kept by the app (the key comes to us as AC_BACK), so it opens the menu
	// instead of closing the game (the SDLActivity's onBackPressed asks for this hint by name)
	SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
#endif
	if (!SDL_Init(SDL_INIT_VIDEO)) return fail(tr::line(tr::FAIL_VIDEO, { { "why", SDL_GetError() } }));
	if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) fprintf(stderr, "no gamepads: %s\n", SDL_GetError());
	// VF2_TEST_VJOY (tests): a virtual stick SDL doesn't know (10 buttons, a hat, 2 axes), pressed as it says (below)
	SDL_Joystick *test_vjoy = nullptr;
	auto attach_vjoy = [&] {
		SDL_VirtualJoystickDesc d;
		SDL_INIT_INTERFACE(&d);
		d.type = SDL_JOYSTICK_TYPE_UNKNOWN;
		d.vendor_id = 0x1234;
		d.product_id = 0x5678;
		d.naxes = 2;
		d.nbuttons = 10;
		d.nhats = 1;
		d.name = "VF2 Test Stick";
		const SDL_JoystickID id = SDL_AttachVirtualJoystick(&d);
		test_vjoy = id ? SDL_OpenJoystick(id) : nullptr;
		fprintf(stderr, "test: a virtual stick: %s, %s\n", id ? joystick_guid(id).c_str() : SDL_GetError(),
		        id && SDL_IsGamepad(id) ? "a gamepad to SDL" : "not a gamepad to SDL");
	};
	if (const char *v = getenv("VF2_TEST_VJOY"); v && !strchr(v, 'p')) attach_vjoy();   // (p@N: plugged in at pass N instead)
	load_pad_mappings(data, program_folder(), cfg.pad_mappings);
	give_unknown_sticks();
	if (sound && !SDL_InitSubSystem(SDL_INIT_AUDIO)) fprintf(stderr, "no sound: %s\n", SDL_GetError());
	int win_w = 1366, win_h = 768;   // 16:9 (within 90% of a smaller screen)
	// testing: VF2_WINDOW=WxH, the window's size in points (a hidden one as large as a player's screen)
	const bool fixed_window = getenv("VF2_WINDOW") && sscanf(getenv("VF2_WINDOW"), "%dx%d", &win_w, &win_h) == 2;
	bool win_placed = false;   // (the window put where it was last left; not on a phone, whose window is the screen)
	int win_x = 0, win_y = 0;
	if (!fixed_window) {
		SDL_Rect usable;
		if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable) && usable.w > 0 && usable.h > 0) {
			const float k = std::min({ 1.0f, usable.w * 0.9f / win_w, usable.h * 0.9f / win_h });
			win_w = int(win_w * k); win_h = int(win_h * k);
		}
#if !defined(__ANDROID__)
		// The window as last left (settings.ini's window_w ...): there if it's still all on a connected screen's usable
		// area; else at that size (no larger than the screen) in the middle of the screen it was most on, or the primary
		if (cfg.window_w > 0) {
			int n = 0;
			SDL_DisplayID *ds = SDL_GetDisplays(&n);
			const SDL_Rect r{ cfg.window_x, cfg.window_y, cfg.window_w, cfg.window_h };
			SDL_Rect best{ 0, 0, 0, 0 };
			long long best_area = -1;
			for (int i = 0; ds && i < n; i++) {
				SDL_Rect u, in;
				if (!SDL_GetDisplayUsableBounds(ds[i], &u) || u.w <= 0 || u.h <= 0) continue;
				const long long a = SDL_GetRectIntersection(&r, &u, &in) ? (long long)in.w * in.h : 0;
				if (r.x >= u.x && r.y >= u.y && r.x + r.w <= u.x + u.w && r.y + r.h <= u.y + u.h) { best = u; best_area = LLONG_MAX; break; }
				if (a > best_area || (best_area <= 0 && ds[i] == SDL_GetPrimaryDisplay())) { best = u; best_area = a; }
			}
			SDL_free(ds);
			if (best.w > 0) {
				win_w = std::min(cfg.window_w, best.w);
				win_h = std::min(cfg.window_h, best.h);
				if (best_area == LLONG_MAX) { win_x = cfg.window_x; win_y = cfg.window_y; }
				else { win_x = best.x + (best.w - win_w) / 2; win_y = best.y + (best.h - win_h) / 2; }
				win_placed = true;
				fprintf(stderr, "the window as last left: %d x %d at %d, %d%s%s\n", win_w, win_h, win_x, win_y,
				        best_area == LLONG_MAX ? "" : " (centred: not all on a screen now)", cfg.window_max ? ", maximised" : "");
			}
		}
#endif
	}
	// hidden until it has the game's first picture to show
	// A phone's window is the screen, and it can't be resized. SDL_WINDOW_RESIZABLE there also has
	// SDL ask Android for "any orientation, as the player locked the rotation" (SDLActivity's
	// setOrientationBis: a resizable window with no orientation hint is SCREEN_ORIENTATION_FULL_USER)
	// instead of the landscape the manifest asks for: a session on a phone held with the rotation
	// locked came up portrait, 1220 x 2421 in the log, its picture a 4:3 band down the middle.
	// Fullscreen's way (Config's fs_window): a borderless window over the screen and a line past it, so no driver
	// takes it for a game's own fullscreen (VF3's issue #7: AMD's Vulkan on Windows froze there, every frame waiting),
	// the window's place, size and maximised kept for the way back; or the system's own (SDL_WINDOW_FULLSCREEN)
#ifdef _WIN32
	static constexpr bool FS_BORDERLESS_DEFAULT = true;
#else
	static constexpr bool FS_BORDERLESS_DEFAULT = false;   // (a Mac's green button and Spaces, the Deck's gamescope)
#endif
	auto fs_borderless = [&] { return !cfg.fs_exclusive && (FS_BORDERLESS_DEFAULT || cfg.fs_window); };
	SDL_PropertiesID wp = SDL_CreateProperties();
	SDL_SetStringProperty(wp, SDL_PROP_WINDOW_CREATE_TITLE_STRING, "Virtua Fighter 2");
	SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, win_w);
	SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, win_h);
	if (win_placed) {
		SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_X_NUMBER, win_x);
		SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_Y_NUMBER, win_y);
	}
	SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER,
#if defined(__ANDROID__)
		SDL_WINDOW_HIGH_PIXEL_DENSITY | (fullscreen ? SDL_WINDOW_FULLSCREEN : 0) | SDL_WINDOW_HIDDEN);
#else
		SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (fullscreen && !fs_borderless() ? SDL_WINDOW_FULLSCREEN : 0) |
		(win_placed && cfg.window_max ? SDL_WINDOW_MAXIMIZED : 0) | SDL_WINDOW_HIDDEN);
#endif
	SDL_Window *win = SDL_CreateWindowWithProperties(wp);
	bool fs_win_on = false, fs_win_max = false;
	SDL_Rect fs_win_was{ 0, 0, 0, 0 };
	auto is_fullscreen = [&] { return fs_win_on || (SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN) != 0; };
	SDL_DestroyProperties(wp);
	if (!win) return fail(tr::line(tr::FAIL_WINDOW, { { "why", SDL_GetError() } }));
	SDL_HideCursor();
	int focus_checks = 600;   // about 5 s: going fullscreen on a Mac moves to a new Space, which takes a while
	SDL_Renderer *ren = nullptr;
	// Why the 3D is on the CPU when the setting isn't CPU: said on screen, not only in the log (a player whose GPU
	// couldn't be used just saw a slow game). cpu_why_new: not said yet.
	// (its words, tr: why, what to do, and the scale cut for the run said with it: cpu_notice)
	std::string cpu_why;          // (why, in English: empty none said)
	tr::line cpu_why_line, cpu_todo;
	bool cpu_why_new = false, cpu_why_cut = false;
	bool gpu_crashed = false;   // (the last start closed while starting the GPU: the menu's row says so until a choice there)
	// No SDL_GPU here at all (SDL_GPU has Vulkan, Direct3D 12 and Metal, no OpenGL): an older board or a computer without a
	// Vulkan driver (a Raspberry Pi 3, Mali-400, Mali Midgard; Linux on an old card). SDL's usual renderer (OpenGL or
	// OpenGL ES there) shows the picture and the CPU draws the 3D, as before; said as it is, not "update the driver", and
	// the render scale the game picks itself is 1x (the CPU's 3D at 2x is 4 times the work). (VF3's)
	bool no_gpu_here = false;
	bool gpu_soft_here = false;     // (its only SDL_GPU one a GPU drawn on the CPU: SDL's usual renderer instead)
	bool gpu_unavailable = false;   // (the gpu renderer won't start here, or isn't tried (CRT Emudriver): the row's not "from the next start")
	// (why: what happened, in a player's words; then what to do. None with a renderer chosen by hand, SDL_RENDER_DRIVER)
#ifdef __APPLE__
	static const tr::text UPDATE = tr::CPU_TODO_UPDATE_MAC;
#else
	static const tr::text UPDATE = tr::CPU_TODO_UPDATE;
#endif
	// (every start tries the GPU again, a failure remembered only for Windows' order of drivers: only a crashed start
	// waits for the player)
	static const tr::text RETRY = tr::CPU_TODO_RETRY;
	auto on_cpu_because = [&](tr::text why, tr::text what_to_do) {
		if (cpu_why.empty() && !getenv("SDL_RENDER_DRIVER")) { cpu_why_line = why; cpu_todo = what_to_do; cpu_why = cpu_why_line.en(); cpu_why_new = true; }
	};
	auto cpu_notice = [&] { return tr::line(cpu_why_cut ? tr::CPU_NOTICE_CUT : tr::CPU_NOTICE, { { "why", cpu_why_line }, { "todo", cpu_todo } }); };
	// (the GPU start's marker kept through the first 15 s of play, its shaders, first pictures and checks too, a driver
	// that closes the game there caught as well as one in its start; taken away then, or on quitting)
	std::string marker_live;
	uint64_t marker_until = 0;
	auto marker_done = [&](bool now) {
		if (marker_live.empty() || (!now && SDL_GetTicks() < marker_until)) return;
		SDL_RemovePath(marker_live.c_str());
		marker_live.clear();
	};
#ifdef VF2_GPU3D_SDL
	// The 3D on the GPU wanted (Auto or GPU, the setting or VF2_3D): SDL's "gpu" renderer (Direct3D
	// 12 on Windows, Vulkan on Linux and the Deck), whose device the 3D's compute shares, its
	// pictures its textures. Else, or if it can't start here, SDL's usual one (and the CPU's 3D).
	// (SDL_RENDER_DRIVER, SDL's own, chooses over this.)
	{
		const char *e = getenv("VF2_3D");
		// (2026-10-15, vf2-recomp #6: an HD 7800 with CRT Emudriver closed inside the gpu renderer's start,
		// no message, every start since v0.1.2. A marker is left while it starts: there next time, it
		// crashed then, so SDL's usual renderer and the CPU's 3D, said so. Deleting gpu-start.crashed
		// tries again.)
		const std::string marker = data + "/gpu-start.crashed";
		// (and a driver known to crash there isn't tried at all: CRT Emudriver, the modified AMD driver
		// arcade cabinets use, names itself in the card's name)
		const std::string cards = sysinfo::gpu_names();
		const bool known_bad = cards.find("CRT Emudriver") != std::string::npos;
		if (known_bad && (e ? strcmp(e, "cpu") != 0 : cfg.renderer3d != 0))
			{ gpu_unavailable = true; fprintf(stderr, "SDL's gpu renderer: not tried with CRT Emudriver (its start crashes there): SDL's usual renderer, the CPU's 3D\n"); on_cpu_because(tr::CPU_WHY_EMUDRIVER, tr::CPU_TODO_CHOOSE_CPU); }
		// (the marker holds the build that left it: another build's, a driver or a fix since, the GPU tried again)
		std::string marker_build;
		bool marker_there = false;
		if (SDL_GetPathInfo(marker.c_str(), nullptr)) {
			marker_there = true;
			size_t n = 0;
			if (void *d = SDL_LoadFile(marker.c_str(), &n)) { marker_build.assign(static_cast<const char *>(d), n); SDL_free(d); }
		}
		bool crashed = known_bad || (marker_there && marker_build == settings::BUILD);
		auto failed_before = [&](const char *d) { return (" " + cfg.gpu3d_failed + " ").find(std::string(" ") + d + " ") != std::string::npos; };
#ifdef _WIN32
		// (Windows: the driver that start was on passed over for this build and the other tried now, not the CPU: a
		// Vulkan driver that closes the game goes to Direct3D 12 by itself, and the other way round. Both: the CPU.)
		if (crashed && !known_bad && !getenv("SDL_GPU_DRIVER")) {
			const bool card = !cards.empty() && !(cards.rfind("Microsoft", 0) == 0 && cards.find(", ") == std::string::npos);
			const bool was_vk = (failed_before("direct3d12") || (card && cfg.graphics == 0)) && !failed_before("vulkan");
			const char *drv = was_vk ? "vulkan" : "direct3d12", *other = was_vk ? "direct3d12" : "vulkan";
			if (!failed_before(other)) {
				fprintf(stderr, "SDL's gpu renderer: the last start closed while starting it on %s: %s this start\n", drv, other);
				if (!failed_before(drv)) cfg.gpu3d_failed += (cfg.gpu3d_failed.empty() ? "" : " ") + std::string(drv);
				cfg.save(settings_path);   // (now: should the other close the game too, the next start knows both did)
				crashed = false;
				marker_there = false;   // (said)
			}
		}
#endif
		if (crashed && !known_bad && (e ? strcmp(e, "cpu") != 0 : cfg.renderer3d != 0) && !getenv("SDL_RENDER_DRIVER"))
			{ fprintf(stderr, "SDL's gpu renderer: the last start closed while starting it (%s): SDL's usual renderer, the CPU's 3D (a new build tries it again)\n", marker.c_str()); gpu_crashed = !getenv("SDL_RENDER_DRIVER"); on_cpu_because(tr::CPU_WHY_CLOSED, RETRY); }
		else if (marker_there && !known_bad && !crashed && (e ? strcmp(e, "cpu") != 0 : cfg.renderer3d != 0) && !getenv("SDL_RENDER_DRIVER"))
			fprintf(stderr, "SDL's gpu renderer: %s closed while starting it: this build tries it again\n", marker_build.empty() ? "an older build" : marker_build.c_str());
		if (!crashed && (e ? strcmp(e, "cpu") != 0 : cfg.renderer3d != 0) && !getenv("SDL_RENDER_DRIVER")) {
			write_marker(marker, settings::BUILD);   // (flushed to the disk: a crash that takes the machine down keeps it)
			const auto t0 = std::chrono::steady_clock::now();
			// (a driver whose 3D failed its check here before is passed over: Direct3D 12's for Vulkan,
			// SDL's other on Windows (some older cards draw nothing on one and are fine on the other);
			// SDL_GPU_DRIVER, SDL's own, chooses over this)
			// (vf2-recomp #19: an RX 9070 on Direct3D 12 took 15 s to start and ~29 ms to take each
			// picture, 30 a second at any scale; on Vulkan 6x ran at the screen's rate. A Radeon's
			// Vulkan first then, and since #21 and #22 (NVIDIA: ~100 ms a 3D picture on Direct3D 12,
			// ~5-10 on Vulkan) any card's on Windows, not Microsoft's software one; Direct3D 12 if
			// Vulkan won't start or draws no 3D, remembered, or if Display > Graphics driver says so)
#ifdef _WIN32
			const bool card = !cards.empty() && !(cards.rfind("Microsoft", 0) == 0 && cards.find(", ") == std::string::npos);
#else
			const bool card = false;
#endif
			const bool vk_first = card && cfg.graphics == 0 && !failed_before("vulkan") && !getenv("SDL_GPU_DRIVER");
			const bool try_vulkan = (failed_before("direct3d12") || vk_first) && !failed_before("vulkan") && !getenv("SDL_GPU_DRIVER");
			if (try_vulkan) {
				fprintf(stderr, "SDL's gpu renderer: Vulkan (%s)\n", failed_before("direct3d12") ? "the 3D failed on Direct3D 12 here before" : "Windows: Vulkan first");
				SDL_SetHint(SDL_HINT_GPU_DRIVER, "vulkan");
			}
			ren = SDL_CreateRenderer(win, "gpu");
			if (!ren && try_vulkan) {   // (no Vulkan here: Direct3D 12 again, the 3D on the CPU)
				fprintf(stderr, "SDL's gpu renderer: Vulkan won't start (%s): Direct3D 12\n", SDL_GetError());
				cfg.gpu3d_failed += " vulkan";
				cfg_dirty = true;
				SDL_ResetHint(SDL_HINT_GPU_DRIVER);
				ren = SDL_CreateRenderer(win, "gpu");
			}
			// A first look, before anything is drawn: the made-up test scene on the renderer's device
			// and on the CPU, and if the GPU's comes back empty where the CPU's is drawn (vf2-recomp #3:
			// a GTX 970 drew nothing on Direct3D 12), the renderer made again on Vulkan at once, not
			// from the next start. (Only that case: the full check, pixel for pixel, comes later as
			// before.) 1 drawn, 0 empty, -1 not looked at.
			auto draws_3d = [&](SDL_Renderer *r) -> int {
				SDL_GPUDevice *gd = r ? SDL_GetGPURendererDevice(r) : nullptr;
				std::unique_ptr<gpu3d> dev = gd ? gpu3d_create_sdlgpu(gd) : nullptr;
				if (!dev) return -1;
				model2_video &v = m.video();
				int w = 0, h = 0;
				v.render_size(w, h);
				if (w <= 0 || h <= 0) return -1;
				v.bench_make(1500);
				std::vector<gpu3d_poly> list;
				v.bench_export(list);
				gpu3d_rams rams;
				v.gpu_rams(rams);
				dev->set_rams(rams);
				gpu3d_frame f;
				f.w = w; f.h = h; f.scale = std::max(1, h / 384);
				if (!dev->submit(list.data(), list.size(), f, -1) || !dev->finish()) return 0;
				std::vector<uint32_t> gp(size_t(w) * h, 0);
				if (!dev->read_picture(gp.data(), size_t(w))) return -1;
				v.bench_cpu(0, 1);
				const bitmap_rgb32 &c = v.bench_picture();
				if (c.width() != w || c.height() != h) return -1;
				long long cpu_drawn = 0, gpu_drawn = 0;
				for (int y = 0; y < h; y++)
					for (int x = 0; x < w; x++) { cpu_drawn += (c.pix(y, x) & 0xffffff) != 0; gpu_drawn += (gp[size_t(y) * w + x] & 0xffffff) != 0; }
				const long long px = (long long)w * h;
				return cpu_drawn > px / 2 && gpu_drawn < px / 100 ? 0 : 1;
			};
			if (ren && !getenv("SDL_GPU_DRIVER") && !getenv("VF2_GPU3D_NO_PROBE") && !(failed_before("direct3d12") && failed_before("vulkan"))) {
				SDL_GPUDevice *gd = SDL_GetGPURendererDevice(ren);
				const char *drv = gd ? SDL_GetGPUDeviceDriver(gd) : nullptr;
				if (drv && !strcmp(drv, "vulkan") && vk_first && !failed_before("direct3d12") && draws_3d(ren) == 0) {
					// (Vulkan chosen first draws nothing: Direct3D 12, as before #19)
					fprintf(stderr, "SDL's gpu renderer: Vulkan draws no 3D here: Direct3D 12 instead\n");
					cfg.gpu3d_failed += (cfg.gpu3d_failed.empty() ? "" : " ") + std::string("vulkan");
					cfg_dirty = true;
					SDL_DestroyRenderer(ren);
					SDL_ResetHint(SDL_HINT_GPU_DRIVER);
					ren = SDL_CreateRenderer(win, "gpu");
				} else if (drv && !strcmp(drv, "direct3d12") && draws_3d(ren) == 0) {
					fprintf(stderr, "SDL's gpu renderer: Direct3D 12 draws no 3D here: Vulkan instead\n");
					if (!failed_before("direct3d12")) { cfg.gpu3d_failed += (cfg.gpu3d_failed.empty() ? "" : " ") + std::string("direct3d12"); cfg_dirty = true; }
					SDL_DestroyRenderer(ren);
					SDL_SetHint(SDL_HINT_GPU_DRIVER, "vulkan");
					ren = SDL_CreateRenderer(win, "gpu");
					const int vk = ren ? draws_3d(ren) : -1;
					if (!ren || vk == 0) {   // (no Vulkan, or no 3D on it either: Direct3D 12 for the 2D, the 3D on the CPU)
						fprintf(stderr, "SDL's gpu renderer: Vulkan %s: Direct3D 12, the 3D on the CPU\n", ren ? "draws no 3D either" : "won't start");
						if (ren) SDL_DestroyRenderer(ren);
						if (!failed_before("vulkan")) { cfg.gpu3d_failed += " vulkan"; cfg_dirty = true; }
						SDL_ResetHint(SDL_HINT_GPU_DRIVER);
						ren = SDL_CreateRenderer(win, "gpu");
					} else fprintf(stderr, "SDL's gpu renderer: Vulkan draws the 3D here\n");
				}
			}
			marker_live = marker; marker_until = SDL_GetTicks() + 15000;
			// (a GPU drawn on the CPU: Mesa's llvmpipe or lavapipe, SwiftShader (vf1-recomp#51). Auto put the 3D on the CPU
			// there and still showed every picture through software Vulkan, slow, and said to install a driver: as with no
			// Vulkan driver instead, SDL's usual renderer (OpenGL), the CPU's 3D, 1x, said so. Not with the 3D set to GPU)
			// (Not on Windows: SDL's OpenGL there, asked for by name, is GDI's OpenGL 1.1 on Microsoft's Basic Render Driver
			// (WARP): its gpu renderer's kept, as before)
#ifndef _WIN32
			if (ren && !(e ? !strcmp(e, "gpu") : cfg.renderer3d == 1)) {   // (1: GPU, R3D_GPU below)
				SDL_GPUDevice *gd = SDL_GetGPURendererDevice(ren);
				const std::string dn = gd ? SDL_GetStringProperty(SDL_GetGPUDeviceProperties(gd), SDL_PROP_GPU_DEVICE_NAME_STRING, "") : "";
				if (strstr(dn.c_str(), "llvmpipe") || strstr(dn.c_str(), "lavapipe") || strstr(dn.c_str(), "softpipe") || strstr(dn.c_str(), "SwiftShader") ||
				    strstr(dn.c_str(), "Software") || strstr(dn.c_str(), "Basic Render")) {
					fprintf(stderr, "SDL's gpu renderer: on %s, a GPU drawn on the CPU: SDL's usual renderer instead, the 3D on the CPU\n", dn.c_str());
					SDL_DestroyRenderer(ren);
					ren = nullptr;
					no_gpu_here = gpu_soft_here = gpu_unavailable = true;
#if !defined(_WIN32) && !defined(__APPLE__)
					on_cpu_because(tr::CPU_WHY_NO_VULKAN, tr::CPU_TODO_CHOOSE_CPU);
#endif
				}
			}
#endif
			if (!ren && !gpu_soft_here) {
				fprintf(stderr, "SDL's gpu renderer: %s (SDL's usual renderer, the CPU's 3D)\n", SDL_GetError());
				// (any SDL_GPU backend here at all? None: no Vulkan driver (Direct3D 12 and Metal aside), so nothing to update or retry)
				no_gpu_here = !SDL_GPUSupportsShaderFormats(SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_DXIL | SDL_GPU_SHADERFORMAT_MSL, nullptr);
				if (no_gpu_here) fprintf(stderr, "SDL_GPU: no backend here (no Vulkan driver): SDL's usual renderer shows the picture, the CPU draws the 3D\n");
#if !defined(_WIN32) && !defined(__APPLE__)
				if (no_gpu_here) on_cpu_because(tr::CPU_WHY_NO_VULKAN, tr::CPU_TODO_CHOOSE_CPU);
				else
#endif
				on_cpu_because(tr::CPU_WHY_RENDERER, UPDATE);
				gpu_unavailable = true;
			}
			else if (ren) fprintf(stderr, "SDL's gpu renderer started in %.0f ms\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
		}
	}
#endif
	if (!ren && gpu_soft_here)   // (OpenGL by name: SDL's own order has its Vulkan renderer next, on the same software Vulkan)
		for (const char *r : { "opengl", "opengles2" })
			if (!ren) ren = SDL_CreateRenderer(win, r);
	if (!ren) ren = SDL_CreateRenderer(win, nullptr);
	if (!ren) return fail(tr::line(tr::FAIL_GRAPHICS, { { "why", SDL_GetError() } }));
	// Display's two settings for the renderer in use (the menu's rows call this too):
	//
	// vsync: on, the picture is shown in step with the screen (no tearing, and every picture waits
	// for the screen's next refresh); off, no waiting at all.
	//
	// frames in flight: SDL's own gpu renderer makes this 1 the moment it starts, for the shortest
	// delay between a finger and the screen. What that costs is invisible on a desktop and heavy on
	// a phone: every SDL_RenderPresent waits for the picture before it to have been drawn, so the
	// drawing and the GPU's work are one step after another instead of alongside, and the GPU's own
	// time for a picture lands in the frame's (a picture shown still drawing's fence is what the log
	// prints as "a picture N ms on the GPU"). 2 or 3 let the drawing get ahead of the GPU: the same
	// pictures, more of them a second, one or two frames more delay. Whatever's asked for here, the
	// log's render state line and the 10 s pace lines are where it's seen.
	// (an online match, played or watched (VF4's, 10 Dec): the presents never wait for the screen, V-Sync off for the
	// renderer till it ends. The match's steps run on this thread between presents, so with V-Sync a step a little late
	// cost a whole refresh (testers' 30-40 a second on a slower PC). Online each frame's picture comes as it's run: the
	// game's own clock paces them, at most its pictures a second)
	bool net_pace = false;
	auto apply_display_settings = [&] {
		const int want_vsync = getenv("VF2_NO_VSYNC") || net_pace ? 0 : cfg.vsync;   // (VF2_NO_VSYNC=1: tests, as a driver forcing it off)
		if (!SDL_SetRenderVSync(ren, want_vsync)) fprintf(stderr, "vsync %d: %s\n", want_vsync, SDL_GetError());
		const char *rname = SDL_GetRendererName(ren);
		SDL_GPUDevice *gd = rname && !strcmp(rname, "gpu") ? SDL_GetGPURendererDevice(ren) : nullptr;
		if (gd && !SDL_SetGPUAllowedFramesInFlight(gd, Uint32(cfg.frames_in_flight)))
			fprintf(stderr, "the GPU's frames in flight (%d): %s\n", cfg.frames_in_flight, SDL_GetError());
		// What the driver was asked for and which driver it is. vsync off asks for mailbox first,
		// then immediate, and only then the screen's own pace (SDL_render_gpu.c's ChoosePresentMode)
		// - which of the three the phone's window accepts is not otherwise visible, and mailbox is
		// what the phone's own numbers said pay for a high picture rate. The driver's name, version
		// and info are worth a line of their own: Android's graphics drivers arrive with system
		// updates, and Arm's own advice is tied to driver releases.
		if (gd) {
			const bool mailbox = SDL_WindowSupportsGPUPresentMode(gd, win, SDL_GPU_PRESENTMODE_MAILBOX);
			const bool immediate = SDL_WindowSupportsGPUPresentMode(gd, win, SDL_GPU_PRESENTMODE_IMMEDIATE);
			const char *mode = want_vsync ? "vsync" : mailbox ? "mailbox" : immediate ? "immediate" : "vsync";
			SDL_PropertiesID pr = SDL_GetGPUDeviceProperties(gd);
			const char *dn = SDL_GetStringProperty(pr, SDL_PROP_GPU_DEVICE_DRIVER_NAME_STRING, nullptr);
			const char *dv = SDL_GetStringProperty(pr, SDL_PROP_GPU_DEVICE_DRIVER_VERSION_STRING, nullptr);
			const char *di = SDL_GetStringProperty(pr, SDL_PROP_GPU_DEVICE_DRIVER_INFO_STRING, nullptr);
			std::string drv = std::string(dn ? dn : "?") + " " + (dv ? dv : "?");
			if (di && *di) drv += " (" + std::string(di) + ")";
			fprintf(stderr, "the GPU's present mode: %s (vsync %s; mailbox%s, immediate%s); the driver: %s\n",
				mode, want_vsync ? "on" : "off", mailbox ? "" : " no", immediate ? "" : " no", drv.c_str());
		}
	};
	apply_display_settings();
	// Android's performance hints (sysinfo::perf_hints_*, ADPF): a session over the threads a frame's
	// work runs on, with the frame's own 17.4 ms as its target, so the phone's scheduler keeps their
	// cores - and the GPU's clocks - up instead of taking the game for a program in the background
	// (MediaTek's PowerHAL is said to; the Android counterpart of tune()'s Windows power throttling).
	// The work each pass really took is reported back further down the loop. Display > Performance
	// hints turns it off to be compared, and VF2_NO_PERF_HINTS=1 does the same for a run.
	bool perf_hints_up = false;
	auto apply_perf_hints = [&] {
		sysinfo::perf_hints_stop();
		perf_hints_up = false;
#if defined(__ANDROID__)
		if (cfg.perf_hints && !getenv("VF2_NO_PERF_HINTS"))
			perf_hints_up = sysinfo::perf_hints_start(row_pool::get().worker_tids(), int64_t(1e9 / FRAME_HZ));
#endif
	};
	// The picture's shape: the chosen one, or the window's (fit: between 4:3 and 80:9)
	auto window_aspect = [&] {
		int w = 0, h = 0;
		SDL_GetWindowSizeInPixels(win, &w, &h);
		if ((SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN) && (SDL_GetWindowFlags(win) & SDL_WINDOW_HIDDEN))   // (it takes the screen's size once shown)
			if (const SDL_DisplayMode *dm = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay())) { w = dm->w; h = dm->h; }
		return h > 0 ? std::clamp(float(w) / float(h), 4.0f / 3.0f, 80.0f / 9.0f) : 16.0f / 9.0f;
	};
	auto apply_aspect = [&] {   // true if the picture's shape changed
		const float a = ASPECTS[aspect_i] > 0 ? ASPECTS[aspect_i] : window_aspect();
		if (std::fabs(a - m.aspect()) < 0.001f) return false;
		const int ext = m.side_columns();
		m.set_aspect(a);
		if (g_match_board) m.set_scenery_culling(vf2net::MATCH_CULLING);   // (a match plays the same program on both sides, whatever the shape)
		return m.side_columns() != ext;
	};
	apply_aspect();
	// 496 x 384 fills the cabinet's 4:3 tube: shown as 512 x 384 (wider, 384 * its width / 372),
	// letterboxed in the window
	auto present_shape = [&] {
		SDL_SetRenderLogicalPresentation(ren, int(std::lround(384.0 * m.width() / 372.0)), 384, SDL_LOGICAL_PRESENTATION_LETTERBOX);
	};
	present_shape();

	// The render scale: the player's, else the one whose picture is at least as tall as the
	// window's (4:3 in it), at least 2x and within DEFAULT_MAX_SCALE, less on a CPU with few threads
	// (3x from 6, 4x from 8: the 3D is drawn on the CPU). Antialiasing draws larger and averages down:
	// within 8x the arcade's size in all (at 32:9 that's already 10,576 x 3,072).
	int scale = cfg.scale, aa = cfg.aa;   // as in use (the governor may lower them for this run)
	if (!scale) {
		int pw = 0, ph = 0;
		SDL_GetWindowSizeInPixels(win, &pw, &ph);
		if (fullscreen) {   // (the window takes the screen's size once it's shown)
			if (const SDL_DisplayMode *dm = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay())) {
				pw = int(dm->w * dm->pixel_density); ph = int(dm->h * dm->pixel_density);
			}
		}
		const int tall = std::min(double(ph), pw * 372.0 / m.width());
		const int cores = int(std::thread::hardware_concurrency());
		const int most = cores >= 8 ? DEFAULT_MAX_SCALE : cores >= 6 ? 3 : 2;
		scale = std::clamp(int(std::ceil(tall / double(model2a::HEIGHT) - 0.1)), 2, std::max(2, most));
		// (no SDL_GPU here: the CPU draws every picture's 3D, ~4 times the work at 2x: 1x until the player chooses a scale)
		if (no_gpu_here) {   // (only set where the GPU was wanted: Auto or GPU)
			scale = 1;
			fprintf(stderr, "render scale: 1x (no GPU for the 3D here; Display > Quality > Render scale chooses another)\n");
		}
	}
	// The picture drawn at most as wide as 32:9 at 8x (10,576 pixels: 80:9's 3,306 at 8x would be 26,448, and
	// its buffers 1.5 GB): wider shapes at a lower scale and antialiasing, the player's own kept for narrower
	auto scale_most = [&] { return std::max(1, (model2a::WIDTH + 2 * 413) * 8 / m.width()); };
	int scale_wanted = scale;   // (the scale asked for, the player's or the governor's, before the width's limit)
	scale = std::min(scale, scale_most());
	auto aa_fit = [&](int s, int a) { return std::max(1, std::min({ a, 8 / s, scale_most() / std::max(1, s) })); };   // (0, Low: at the scale, the 3D's edges smoothed)
	m.set_render_scale(scale * aa_fit(scale, aa));
	m.set_edge_aa(aa == 0);
	auto aa_now = [&] { return std::max(1, m.render_scale() / std::max(1, scale)); };   // the antialiasing in use (1 at least: never a division by 0)
	// The picture's texture, the render scale's size (antialiasing averaged into it): a card that
	// can't make one that large gets a lower scale.
	SDL_Texture *tex = nullptr;
	char title_base[96] = "";
	// Pipelining, when running a frame and then drawing it no longer fit in a frame's time (see the
	// governor): each picture is drawn alongside the next frame (model2a::render_async) into a
	// second texture, held locked meanwhile, which goes up a pass later in place of the first.
	// The same pictures, a frame later.
	const int pipeline_force = getenv("VF2_PIPELINE") ? atoi(getenv("VF2_PIPELINE")) : -1;   // tests: 0 never, 1 always
	bool pipelined = pipeline_force == 1;
	SDL_Texture *tex_next = nullptr;   // (made when first needed, at tex's size)
	bool async_pending = false;
	// The 2D on the GPU (gpu_picture.h): the board's picture in parts, put together by the renderer
	// in its target texture, on show in place of `tex` (gpu.shown); the same pixels (the
	// background filter's smooth enlargement within a level or two). From 2x: at 1x putting the
	// picture together is cheaper than handing the GPU its 3D (on an M4: 1.1 ms a picture on the
	// CPU, 1.3 on the GPU; 2x even; at 4x the GPU's 5-9% quicker, with 5-9% less CPU). Not with
	// antialiasing (drawn larger, then averaged on the CPU), nor on SDL's software renderer or an
	// OpenGL drawn on the CPU (their blending is slower than the board's own: in the Steam Runtime
	// container, Mesa's llvmpipe, 2x went from 86 pictures a second to 25-43), nor in render test
	// mode (its 3D goes between the 2D's passes): those are drawn on the CPU as before. VF2_GPU: 0
	// never, 1 at any scale and even on the software renderer. The 3D's texture is held locked while the board draws: smooth motion's 3D
	// goes straight into it, a frame's own is copied in from where it was drawn (on every core);
	// VF2_GPU_3D=update: the renderer copies it in instead. VF2_GPU_CHECK=n: every n-th picture read
	// back and checked (the log).
	bool deck = false;
	gpu_picture gpu_pic(ren);
	struct { bool on = false, any_scale = false, shown = false, pending = false; model2a::picture_parts parts; } gpu;
	bool soft_render = false;   // (the renderer is the CPU's: SDL's software one, llvmpipe, SwiftShader. Auto measures there)
	{
		const char *g = getenv("VF2_GPU");
		const char *name = SDL_GetRendererName(ren);
		// (OpenGL drawn on the CPU, Mesa's llvmpipe say, as in a container: as the software renderer)
		const char *gl = nullptr;
		if (name && !strncmp(name, "opengl", 6))
			if (auto get = reinterpret_cast<const unsigned char *(*)(unsigned)>(SDL_GL_GetProcAddress("glGetString")))
				gl = reinterpret_cast<const char *>(get(0x1F01));   // GL_RENDERER
		if (gl) {   // (and which OpenGL: a board's driver's version, as VF1's and VF3's say it)
			const char *v = nullptr;
			if (auto get = reinterpret_cast<const unsigned char *(*)(unsigned)>(SDL_GL_GetProcAddress("glGetString"))) v = reinterpret_cast<const char *>(get(0x1F02));   // GL_VERSION
			fprintf(stderr, "OpenGL: %s, %s\n", v ? v : "?", gl);
		}
		// (SDL's gpu renderer: the device's name, as GL_RENDERER: Mesa's llvmpipe is Vulkan drawn on the CPU)
		if (SDL_GPUDevice *gd = name && !strcmp(name, "gpu") ? SDL_GetGPURendererDevice(ren) : nullptr) {
			gl = SDL_GetStringProperty(SDL_GetGPUDeviceProperties(gd), SDL_PROP_GPU_DEVICE_NAME_STRING, nullptr);
			fprintf(stderr, "SDL_GPU: %s, %s\n", SDL_GetGPUDeviceDriver(gd), gl ? gl : "?");
		}
		deck = getenv("SteamDeck") || (gl && (strstr(gl, "vangogh") || strstr(gl, "VANGOGH")));   // (a Steam Deck's GPU, Steam or not)
		const bool soft_gl = gl && (strstr(gl, "llvmpipe") || strstr(gl, "softpipe") || strstr(gl, "Software") || strstr(gl, "SwiftShader"));
		soft_render = (name && !strcmp(name, "software")) || soft_gl;
		gpu.on = g ? atoi(g) != 0 : !(name && !strcmp(name, "software")) && !soft_gl;
		gpu.any_scale = g && atoi(g) == 1;
		if (const char *c = getenv("VF2_GPU_CHECK")) gpu_pic.check_every = std::max(0, atoi(c));
		fprintf(stderr, "renderer %s: the 2D %s\n", name ? name : "?", !gpu.on ? "put together on the CPU" : gpu.any_scale ? "put together on the GPU" : "put together on the GPU from 2x");
	}
	// Pipelined from the first frame where it will be wanted: on a Steam Deck (a fight at 2x is
	// about 16 ms of its 17.4 a frame, and switched on in the first fight the pictures dipped for a
	// moment there), and at the scale a run before needed it at (the player's change of scale
	// forgets that). A frame's delay, and no picture is lost to the switch.
	auto pipeline_wanted = [&] { return pipeline_force == 1 || (pipeline_force < 0 && (deck || (cfg.pipelined_at && cfg.pipelined_at == scale))); };
	pipelined = pipeline_wanted();
	const bool gpu_lock3d = !(getenv("VF2_GPU_3D") && !strcmp(getenv("VF2_GPU_3D"), "update"));
	// A texture is held locked across a present (pipelining: drawn into alongside the next frame)
	// only on renderers whose textures can't vanish meanwhile. Direct3D 11 and 12 and Vulkan free
	// them all on a device reset, and Direct3D 9 makes them again on a reset (a window's new size):
	// there a picture drawn alongside goes into memory of the host's, sent up when it's done.
	bool lock_across = false;
	if (const char *n = SDL_GetRendererName(ren))
		for (const char *ok : { "metal", "opengl", "opengles2", "software" }) lock_across |= !strcmp(n, ok);
	// The board draws straight into a locked texture only on those same renderers, where a lock
	// hands out memory of the host's own (Metal's shared memory, SDL's buffer for OpenGL, the
	// software renderer's surface). Direct3D 11 makes a new staging texture at each lock (a
	// fresh allocation, its pages faulted in by the drawing threads, in memory the CPU writes
	// through uncached on most cards), Direct3D 12 and Vulkan a new upload buffer: drawing a
	// picture there, smooth motion's 3D or the whole picture on the CPU's way (antialiasing Low
	// reading it back), went at a fraction of its speed, the more so the higher the scale
	// (vf2-recomp #3: an i9-14900KF short of pictures from 2x). There, as vf1-recomp always does,
	// the picture is drawn in the host's memory, then copied into the texture on every core
	// (send_rows: on Direct3D 11 into the texture itself, mapped, d3d11_map.h). The same pixels
	// either way. VF2_DRAW_LOCKED=0 or 1 (tests) chooses.
	bool draw_locked = lock_across;
	if (const char *d = getenv("VF2_DRAW_LOCKED")) draw_locked = atoi(d) != 0;
	std::vector<uint32_t> async_buf;   // (else: the picture drawn alongside, until it's sent up)
	bool async_in_buf = false;
	auto gpu_free = [&] { gpu_pic.free(); gpu.shown = false; };
	// (drawn alongside where textures can vanish, or anywhere the board doesn't draw into a
	// locked texture: the 3D into the host's memory, not left where the board drew it, which its
	// next frame may draw over before it's sent up)
	std::vector<u32> gpu_buf;
	bool gpu_in_buf = false;
	auto gpu_lock = [&](u32 *&px, size_t &stride, bool across) {
		px = nullptr; stride = 0;
		gpu_in_buf = false;
		if ((across && !lock_across) || (!draw_locked && gpu_lock3d)) {
			const size_t W = size_t(m.width()) * m.render_scale();
			if (gpu_buf.size() != W * model2a::HEIGHT * m.render_scale()) gpu_buf.assign(W * model2a::HEIGHT * m.render_scale(), 0);
			px = gpu_buf.data(); stride = W; gpu_in_buf = true;
		} else if (gpu_lock3d) gpu_pic.lock(m.width(), m.render_scale(), px, stride);
	};
	auto gpu_unlock = [&] { gpu_pic.unlock(); gpu_in_buf = false; };
	auto gpu_put = [&](model2a::picture_parts &p) -> bool {
		if (gpu_in_buf) {   // (the 3D drawn into the host's memory: sent up from there)
			p.map3d = gpu_buf.data(); p.map_stride = size_t(p.w) * p.s;
			gpu_in_buf = false;
		}
		if (!gpu_pic.put(p)) return false;   // (no textures that size here: checked before drawing, gpu_pic.ready)
		gpu.shown = true;
		return true;
	};
	// ---- The 3D on the GPU (src/gpu/gpu3d.h; Display > 3D renderer) ----
	// The board hands the GPU its 3D's list (model2a::render_parts' gpu3d hook) in place of drawing
	// it on the CPU; the GPU draws it into one of three textures of the renderer's (a shared surface:
	// nothing copied back), which the 2D's parts are put together around (gpu_picture), as the
	// CPU's 3D is. The same pixels as the CPU's (gpu3d_quality::exact), with smooth motion, the wide
	// pictures' sides and every scale; antialiasing 2x and 3x draw it larger and average it down
	// on the GPU (each block's share drawn its alpha, put over the 2D premultiplied: the CPU's
	// averaging of the whole picture, where the 2D beneath is one colour across a block, as it is
	// but at a moved backdrop's edges), Low smooths its edges there as the CPU's does (edge_smooth's
	// sums, the 2D beneath from the parts). A 4:3 screen in a wide picture (its sides go by the 3D's
	// edges) and render test mode are drawn on the CPU. Metal only for now (Macs).
	//
	// Auto (the choice of the faster here): before the first picture, unseen, both draw a made-up
	// scene the size of a fight's (model2_video::bench_make) at the scale and antialiasing in use,
	// a few times each (the GPU's first ones its warm-up: its shaders and buffers made then, not in
	// play); the GPU is taken if it's clearly quicker (under 85% of the CPU's time; once on it, it
	// stays while it's no slower). Checked again, on the game's own scene, when the scale,
	// antialiasing or shape change and when the governor finds the pictures short, but only at a
	// moment nothing moves on screen (the menu, paused, a scene change held by scene sync), where a
	// switch can't be seen either. What it found is kept per scale and antialiasing (settings.ini's
	// auto_3d), so a later start begins there (and checks it again). Any GPU error: the CPU from
	// then on, for this run.
	//   VF2_3D=cpu|gpu|auto  the renderer, over the setting; VF2_GPU3D_FAST=1 the fast quality
	//   VF2_GPU3D_SLOW=n     tests: the GPU's drawing done n times over (a slow GPU)
	//   VF2_GPU3D_CHECK=n    every n-th GPU picture also drawn on the CPU and compared (the log)
	//   VF2_AUTO_RECHECK=p,..  Auto checked again from these passes on (at the next quiet moment;
	//                        VF2_AUTO_ANYTIME=1: at once, wherever it is: tests of its numbers)
	//   VF2_GPU3D_TEST_DIFF=n  tests: the GPU's picture checked made to differ in n pixels (-1: all)
	enum { R3D_CPU, R3D_GPU, R3D_AUTO };
	// SDL_GPU's check of its pictures against the CPU's: how many differing pixels are rounding
	// (some graphics cards' drivers, NVIDIA's on Direct3D 12, put pixels a hair off), the GPU kept.
	// Judged by how wrong: colours within GPU_ROUNDING_COLOUR anywhere are rounding; beyond that,
	// up to 1% of the picture's pixels, and up to 5% drawn on one and not the other (edges a hair
	// apart). When the player chose the GPU (not Auto): 10% and 25%, only a picture mostly wrong
	// (a GPU drawing nothing, or garbage) going to the CPU.
	constexpr long long GPU_ROUNDING_PX = 64;
	constexpr int GPU_ROUNDING_COLOUR = 8;
	constexpr double GPU_WRONG_COLOUR = 0.01, GPU_WRONG_COVER = 0.05, GPU_WRONG_COLOUR_CHOSEN = 0.10, GPU_WRONG_COVER_CHOSEN = 0.25;
	static const char *R3D_NAMES[] = { "CPU", "GPU", "Auto" };
	constexpr int G3_TARGETS = 5;   // (see gpu3d_state::tex)
	struct gpu3d_state {
		std::unique_ptr<gpu3d> dev;
		int mode = R3D_CPU;         // the player's choice (or VF2_3D's)
		bool on = false;            // drawing on the GPU now
		bool failed = false;        // an error: the CPU for this run
		bool forced_mode = false;
		bool tried = false;         // the GPU's renderer started (dev, or none here)
		bool next_start = false;    // none now, but there will be at the next start (SDL_GPU: the renderer's chosen as the game starts)
		int verify = 0;             // SDL_GPU: its pictures still to be checked against the CPU's (1 the test scene's, 2 the game's own)
		// The GPU's pictures go into G3_TARGETS targets in turn, read by the renderer (SDL's own
		// queue, which Metal doesn't order against ours) when it puts the picture together. The
		// renderer may still have up to three frames on the way; pipelined, a picture is put together
		// a pass after it's drawn: five, so a target is never drawn into again before its frame is done.
		SDL_Texture *tex[G3_TARGETS] = {};
		int w = 0, h = 0, next = 0, pending_t = -1, pending_ss = 1;
		bool pending = false;       // a picture drawn alongside the next frame (pipelined)
		std::vector<gpu3d_poly> list;
		gpu3d_rams rams;
		gpu3d_frame frame;
		// Auto
		struct bench {
			bool active = false, real = false, ready = false;   // (ready: its turns done, the choice to make)
			double last_turn = 0;
			int i = 0, reps = 3, scale = 0, aa = 0, parts = 1, band = 0;
			double cur_c = 0;
			double best_g = 1e30, best_c = 1e30, gpu_only = 1e30, took = 0;
			std::string why;
			gpu3d_frame f;
		} b;                             // a check under way
		double cpu_ms = 0, gpu_ms = 0;   // the last check's (ms a picture)
		double gpu_only_ms = 0;          // (of which the GPU's own time)
		const char *checked_on = "";     // its scene
		bool recheck = false;
		std::string recheck_why;
		uint64_t last_check = 0;
		std::vector<int64_t> recheck_at;
		bool anytime = getenv("VF2_AUTO_ANYTIME") != nullptr;   // (tests: checked at once, not at a quiet moment)
		bool want_real = false;   // the start's check was of the test scene: once more on a fight's
		// in play: the GPU's pictures, its time and the CPU's setting them up
		double sum_gpu = 0, sum_cpu = 0; uint64_t pictures = 0;
		uint64_t unwaited = 0;   // (shown still drawing: the renderer after it on the GPU, the CPU not waiting)
		// VF2_GPU3D_CHECK
		int check_every = 0;
		uint64_t checked = 0, check_px = 0, check_diff = 0, check_bad = 0;
		int check_max = 0;
		struct shown_count { uint64_t checked = 0, px = 0, diff = 0, bad = 0; int most = 0, saved = 0; } shown[2];   // (as put together for the screen: read back at once, later)
		int ref_w = 0, ref_h = 0, late_w = 0, late_h = 0, late_wait = 0;
		bool late_smooth = false;
		SDL_Texture *late = nullptr;
		std::vector<uint32_t> late_ref;
		bool ref_pending = false, ref_smooth = false;
		std::vector<uint32_t> ref;
		std::vector<u32> check_cpu, check_gpu;
	} g3;
	{
		const char *e = getenv("VF2_3D");
		g3.mode = cfg.renderer3d;
		if (e) { g3.forced_mode = true; g3.mode = !strcmp(e, "gpu") ? R3D_GPU : !strcmp(e, "auto") ? R3D_AUTO : R3D_CPU; }
		if (const char *c = getenv("VF2_GPU3D_CHECK")) g3.check_every = std::max(0, atoi(c));
		if (const char *r = getenv("VF2_AUTO_RECHECK"))
			for (const char *q = r; *q; ) { g3.recheck_at.push_back(atoll(q)); while (*q && *q != ',') q++; if (*q) q++; }
	}
	// the GPU's renderer started (its shaders compiled) when first wanted: not at all for the CPU's
	auto g3_start = [&] {
		if (g3.dev || g3.tried) return;
		g3.tried = true;
		const auto t0 = std::chrono::steady_clock::now();
		const char *rn = SDL_GetRendererName(ren);
#ifdef VF2_GPU3D_METAL
		if (rn && !strcmp(rn, "metal"))
			if (void *layer = SDL_GetRenderMetalLayer(ren)) g3.dev = gpu3d_create_metal_layer(layer);
#endif
#ifdef VF2_GPU3D_SDL
		// (on SDL's gpu renderer's device, its pictures checked against the CPU's before they're
		// trusted: the start's test scene, then the game's own; any difference, the CPU's 3D)
		if (rn && !strcmp(rn, "gpu")) {
			if (SDL_GPUDevice *gd = SDL_GetGPURendererDevice(ren)) g3.dev = gpu3d_create_sdlgpu(gd);
			g3.verify = g3.dev ? 2 : 0;
		} else if (!getenv("SDL_RENDER_DRIVER") && !gpu_unavailable) g3.next_start = true;
#endif
		if (g3.dev) {
			g3.dev->set_quality(cfg.gpu_quality || getenv("VF2_GPU3D_FAST") ? gpu3d_quality::fast : gpu3d_quality::exact);
			if (const char *sl = getenv("VF2_GPU3D_SLOW")) g3.dev->test_repeat = std::max(1, atoi(sl));
		}
		fprintf(stderr, "the 3D on the GPU: %s (%.0f ms to start)\n", g3.dev ? g3.dev->name() : g3.next_start ? "from the next start (the CPU's 3D)" : "no GPU renderer for it here (the CPU's 3D)",
				std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
#if defined(VF2_GPU3D_METAL) || defined(VF2_GPU3D_SDL)
		if (!g3.dev && !g3.next_start && g3.mode != R3D_CPU) on_cpu_because(tr::CPU_WHY_NO_RENDERER, UPDATE);
#endif
	};
	fprintf(stderr, "the 3D: %s%s\n", R3D_NAMES[g3.mode], g3.forced_mode ? " (VF2_3D)" : "");
	if (g3.mode != R3D_CPU) g3_start();
	auto g3_free = [&] {
		if (g3.dev) g3.dev->finish();
		for (SDL_Texture *&t : g3.tex) if (t) { SDL_DestroyTexture(t); t = nullptr; }
		g3.w = g3.h = 0;
		g3.pending = false;
	};
	// (keep: the driver it failed on saved, the next start tries SDL's other. Only for its start's check
	// and its textures: a picture failing in play (a suspend and resume, a reset) is the CPU for this
	// run only; saved, one bad moment on a Deck, Vulkan its only driver, put every later start on the CPU)
	// The 3D gone to the CPU in play: the scale the player chose for the GPU, 3x with 2x antialiasing, was 0.5 pictures
	// a second there (vf3-recomp #26's device lost). 1x without antialiasing for this run (cpu_cut, at the pass's end,
	// said with the notice); the settings saved stay the player's (a graphics setting changed puts them back). Drawing
	// only: the game's the same
	bool cpu_cut = false;
	auto g3_fail = [&](const char *why, bool keep = true) {
		fprintf(stderr, "the 3D on the GPU: %s: on the CPU for this run%s\n", why, keep ? " (the driver noted for Windows' order)" : "");
		cpu_cut = true;
		// (its start's check or its textures: kept for this build, the menu tries again; a picture failing in play, a
		// sleep or a GPU reset: for this run only)
		bool other_next = false;   // (Windows: the other driver not tried yet, so the next start tries it by itself)
		auto say = [&] {
			if (g3.mode == R3D_CPU) return;
			if (keep && strstr(why, "no targets that size")) on_cpu_because(tr::CPU_WHY_TOO_LARGE, tr::CPU_TODO_LOWER_SCALE);
			else if (keep) on_cpu_because(strstr(why, "aren't the CPU's") ? tr::CPU_WHY_WRONG : tr::CPU_WHY_FAILED,
			                              other_next ? tr::CPU_TODO_OTHER_DRIVER : UPDATE);
			else on_cpu_because(tr::CPU_WHY_STOPPED, tr::CPU_TODO_NEXT_START);
		};
		g3.failed = true; g3.on = false;
		g3_free();
#ifdef VF2_GPU3D_SDL
		// the driver it failed on, kept: the next start tries SDL's other (Direct3D 12, then Vulkan)
		if (!keep || strstr(why, "no targets that size")) { say(); return; }   // (too large for any driver: none blamed)
		if (SDL_GPUDevice *d = static_cast<SDL_GPUDevice *>(SDL_GetPointerProperty(SDL_GetRendererProperties(ren), SDL_PROP_RENDERER_GPU_DEVICE_POINTER, nullptr)))
			if (const char *drv = SDL_GetGPUDeviceDriver(d); drv && (" " + cfg.gpu3d_failed + " ").find(std::string(" ") + drv + " ") == std::string::npos) {
				cfg.gpu3d_failed += (cfg.gpu3d_failed.empty() ? "" : " ") + std::string(drv);
				cfg_dirty = true;
				if (!strcmp(drv, "direct3d12") && cfg.gpu3d_failed.find("vulkan") == std::string::npos)
					fprintf(stderr, "the 3D on the GPU: the next start tries Vulkan\n");
#ifdef _WIN32
				const char *other = !strcmp(drv, "vulkan") ? "direct3d12" : !strcmp(drv, "direct3d12") ? "vulkan" : nullptr;
				other_next = other && (" " + cfg.gpu3d_failed + " ").find(std::string(" ") + other + " ") == std::string::npos && !getenv("SDL_GPU_DRIVER");
#endif
			}
#endif
		say();
	};
	// the targets, the picture's size (false: none here, the CPU's 3D)
	auto g3_targets = [&](int w, int h) -> bool {
		if (g3.w == w && g3.h == h && g3.tex[0]) return true;
		g3_free();
		if (!g3.dev->make_targets(w, h, G3_TARGETS)) { g3_fail("no targets that size"); return false; }
		for (int i = 0; i < G3_TARGETS; i++) {
			SDL_PropertiesID pr = SDL_CreateProperties();
			SDL_SetNumberProperty(pr, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, g3.dev->targets_rgba() ? SDL_PIXELFORMAT_ABGR8888 : SDL_PIXELFORMAT_ARGB8888);
			SDL_SetNumberProperty(pr, SDL_PROP_TEXTURE_CREATE_ACCESS_NUMBER, SDL_TEXTUREACCESS_STATIC);
			SDL_SetNumberProperty(pr, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, w);
			SDL_SetNumberProperty(pr, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, h);
#ifdef VF2_GPU3D_SDL
			SDL_SetPointerProperty(pr, SDL_PROP_TEXTURE_CREATE_GPU_TEXTURE_POINTER, g3.dev->target_handle(i));
#else
			SDL_SetPointerProperty(pr, SDL_PROP_TEXTURE_CREATE_METAL_PIXELBUFFER_POINTER, g3.dev->target_handle(i));
#endif
			g3.tex[i] = SDL_CreateTextureWithProperties(ren, pr);
			SDL_DestroyProperties(pr);
			if (!g3.tex[i]) { fprintf(stderr, "the 3D on the GPU: %s\n", SDL_GetError()); g3_fail("the renderer won't show its targets"); return false; }
			SDL_SetTextureBlendMode(g3.tex[i], SDL_BLENDMODE_BLEND_PREMULTIPLIED);
			SDL_SetTextureScaleMode(g3.tex[i], SDL_SCALEMODE_NEAREST);
		}
		g3.w = w; g3.h = h;
		return true;
	};
	// a picture's list handed to the GPU (render_parts' hook: the RAMs as its frame left them)
	auto g3_submit = [&](model2_video &v, int pic, int target) -> bool {
		v.export_picture(pic, g3.list);
		v.gpu_rams(g3.rams);
		g3.dev->set_rams(g3.rams);
		const model2a::picture_parts &p = gpu.parts;
		gpu3d_frame &f = g3.frame;
		f.w = m.width() * scale; f.h = model2a::HEIGHT * scale;
		f.scale = scale; f.ss = aa_now();
		f.edge = aa == 0 && f.ss == 1;
		f.backdrop = p.backdrop; f.mid = p.mid; f.w2d = p.w; f.pad = model2a::picture_parts::PAD;
		f.bdx = p.bdx; f.bdy = p.bdy; f.filter = p.filter; f.version2d = p.version;
		if (!g3.dev->submit(g3.list.data(), g3.list.size(), f, target)) { g3_fail("a picture couldn't be drawn", false); return false; }
		return true;
	};
	// the GPU's picture finished (its timings counted)
	auto g3_finish = [&]() -> bool {
		if (!g3.dev || !g3.dev->busy()) return !g3.failed;
		double gms = 0, cms = 0;
		if (!g3.dev->finish(&gms, &cms)) { g3_fail("a picture failed on the GPU", false); return false; }
		g3.sum_gpu += gms; g3.sum_cpu += cms; g3.pictures++;
		return true;
	};
	// the GPU's picture about to be shown: not waited for where the renderer comes after it on the same
	// queue (see gpu3d::settle); its timings counted when it had finished, else at the next submit's
	auto g3_settle = [&]() -> bool {
		if (!g3.dev || !g3.dev->busy()) return !g3.failed;
		double gms = 0, cms = 0;
		if (!g3.dev->settle(&gms, &cms)) { g3_fail("a picture failed on the GPU", false); return false; }
		if (gms >= 0) { g3.sum_gpu += gms; g3.sum_cpu += cms; g3.pictures++; } else g3.unwaited++;
		return true;
	};
	// Auto's check: the CPU's and the GPU's time for a picture (ms: the GPU's from handing it over
	// to finished, the quickest after two to warm up; the CPU's on every core, the quickest), of the
	// game's own scene (the picture shown) if it has a fight's polygons, else the made-up one. Its
	// pictures go nowhere the game shows. In turns (g3_bench_step: one picture each way, a few ms),
	// so that a check in play is spread over the quiet passes; a moment of other work on the machine
	// falls on both alike.
	auto g3_bench_begin = [&](const char *why, bool real, int parts) {
		model2_video &v = m.video();   // (waits for a picture drawn alongside)
		int pic = real ? v.shown_index() : -1;
		if (pic >= 0 && v.polygons_shown() < 400) pic = -1;
		if (pic >= 0) v.bench_take(pic); else v.bench_make(1500);
		g3.checked_on = pic >= 0 ? "the game's scene" : "a test scene";
		v.bench_export(g3.list);
		v.gpu_rams(g3.rams);
		g3.dev->set_rams(g3.rams);
		auto &b = g3.b;
		b = {};
		b.active = true; b.why = why; b.real = real; b.scale = scale; b.aa = aa; b.parts = std::clamp(parts, 1, 32);
		b.f.w = m.width() * scale; b.f.h = model2a::HEIGHT * scale; b.f.scale = scale; b.f.ss = aa_now();
	};
	// (a turn: the GPU's picture, then the CPU's a band of rows at a time, b.parts of them, their
	// times added up: each step a millisecond or so, for a pass with time to spare)
	auto g3_bench_step = [&]() -> bool {   // true: done (or given up: b.active false)
		auto &b = g3.b;
		if (b.scale != scale || b.aa != aa || b.f.w != m.width() * scale) { const std::string why = b.why; g3_bench_begin(why.c_str(), b.real, b.parts); }   // (a new size meanwhile: again)
		model2_video &v = m.video();
		using clk = std::chrono::steady_clock;
		const auto t0 = clk::now();
		if (b.band == 0) {
			double gms = 0;
			if (!g3.dev->submit(g3.list.data(), g3.list.size(), b.f, -1) || !g3.dev->finish(&gms)) { b.active = false; g3_fail("a test picture failed"); return true; }
			if (b.i >= 2) b.best_g = std::min(b.best_g, std::chrono::duration<double, std::milli>(clk::now() - t0).count()), b.gpu_only = std::min(b.gpu_only, gms);
			b.cur_c = 0;
			if (b.i == 0) { b.i++; b.took += std::chrono::duration<double, std::milli>(clk::now() - t0).count(); return false; }   // (the first: the GPU's warm-up alone)
			b.band = 1;
			if (b.parts > 1) { b.took += std::chrono::duration<double, std::milli>(clk::now() - t0).count(); return false; }
		}
		b.cur_c += v.bench_cpu(b.band - 1, b.parts);
		b.took += std::chrono::duration<double, std::milli>(clk::now() - t0).count();
		if (b.band++ < b.parts) return false;
		b.band = 0;
		b.best_c = std::min(b.best_c, b.cur_c);
		return ++b.i >= b.reps + 2;
	};
	// Auto's choice kept per scale and antialiasing (settings.ini's auto_3d: "3x1:g 2x0:c")
	auto auto_key = [&] { return std::to_string(scale) + "x" + std::to_string(aa) + ":"; };
	auto auto_kept = [&]() -> int {   // 1 the GPU, 0 the CPU, -1 none kept
		const std::string k = auto_key();
		for (size_t at = 0; (at = cfg.auto3d.find(k, at)) != std::string::npos; at++)
			if (at == 0 || cfg.auto3d[at - 1] == ' ') return at + k.size() < cfg.auto3d.size() && cfg.auto3d[at + k.size()] == 'g';
		return -1;
	};
	auto auto_keep = [&](bool gpu_wins) {
		const std::string k = auto_key();
		std::string out;
		for (size_t a = 0; a < cfg.auto3d.size();) {
			size_t b = cfg.auto3d.find(' ', a);
			if (b == std::string::npos) b = cfg.auto3d.size();
			const std::string tok = cfg.auto3d.substr(a, b - a);
			if (!tok.empty() && tok.compare(0, k.size(), k)) out += (out.empty() ? "" : " ") + tok;
			a = b + 1;
		}
		out += (out.empty() ? "" : " ") + k + (gpu_wins ? "g" : "c");
		if (out != cfg.auto3d) { cfg.auto3d = out; cfg_dirty = true; }
	};
	// The renderer for the scale and antialiasing now: the player's choice, or Auto's check (the
	// GPU's warm-up too, whichever is chosen): its numbers in, the choice made
	// SDL_GPU: the check's scene drawn once more each way, at once, and compared (render scale,
	// before the 2D), pixel for pixel; a difference: the CPU's 3D from now on. Once on the start's
	// test scene, once on the game's own (its textures).
	auto g3_verify = [&]() -> bool {
		auto &b = g3.b;
		model2_video &v = m.video();
		int w = 0, h = 0;
		v.render_size(w, h);
		std::vector<uint32_t> gp(size_t(w) * h);
		long long cover = 0;   // (of the differing pixels, drawn on one and not the other: an edge's)
		int most = 0;          // (the largest difference in a colour channel, of those drawn on both)
		long long big = 0;     // (of those drawn on both, the ones a colour channel is off by more than rounding)
		auto differ = [&]() -> long long {
			if (!g3.dev->read_picture(gp.data(), size_t(w))) return -1;
			const bitmap_rgb32 &c = v.bench_picture();
			if (c.width() != w || c.height() != h) return -1;
			// tests: VF2_GPU3D_TEST_DIFF=n, the GPU's picture made to differ in n pixels (-1: all of it garbage)
			if (const char *t = getenv("VF2_GPU3D_TEST_DIFF")) {
				const long long k = atoll(t);
				for (size_t i = 0; i < gp.size() && (k < 0 || (long long)i < k); i++) gp[(i * 7919) % gp.size()] ^= 0x00102030u;
			}
			long long n = 0;
			for (int y = 0; y < h; y++) {
				const u32 *r = &c.pix(y);
				const uint32_t *g = gp.data() + size_t(y) * w;
				for (int x = 0; x < w; x++) {
					if (!((r[x] == 0) != (g[x] == 0) || ((r[x] ^ g[x]) & 0xffffff))) continue;
					n++;
					if ((r[x] == 0) != (g[x] == 0)) { cover++; continue; }
					int off = 0;
					for (int sh = 0; sh < 24; sh += 8) off = std::max(off, std::abs(int((r[x] >> sh) & 255) - int((g[x] >> sh) & 255)));
					most = std::max(most, off);
					if (off > GPU_ROUNDING_COLOUR) big++;
				}
			}
			return n;
		};
		// (both drawn again now, from the check's list: the game's own pictures go through g3.list too,
		// and its RAMs may have moved since the check's turns)
		v.bench_export(g3.list);
		v.gpu_rams(g3.rams);
		g3.dev->set_rams(g3.rams);
		if (!g3.dev->submit(g3.list.data(), g3.list.size(), b.f, -1) || !g3.dev->finish()) { g3_fail("a test picture failed"); return false; }
		v.bench_cpu(0, 1);
		const long long d = differ();
		const bool game = !strcmp(g3.checked_on, "the game's scene");
		if (d < 0) { g3_fail("its picture couldn't be read back"); return false; }
		if (d != 0) {
			// A few pixels apart is rounding (a graphics card's driver doing a sum or an edge a hair
			// differently), not a broken GPU: the GPU's kept. Beyond that the CPU's 3D from now on;
			// when the player chose the GPU (not Auto), only for a picture that's mostly wrong.
			// Judged by how wrong, not how many: colours off by a little, or edges a hair apart,
			// anywhere, are a driver's rounding; only a picture plainly wrong (much of it drawn on one
			// and not the other, as a GPU drawing nothing; or colours well off) goes to the CPU.
			const long long px = (long long)w * h;
			const bool chosen = g3.mode == R3D_GPU;
			const long long ok = std::max(GPU_ROUNDING_PX, (long long)(px * (chosen ? GPU_WRONG_COLOUR_CHOSEN : GPU_WRONG_COLOUR)));
			const long long ok_cover = std::max(GPU_ROUNDING_PX, (long long)(px * (chosen ? GPU_WRONG_COVER_CHOSEN : GPU_WRONG_COVER)));
			if (big <= ok && cover <= ok_cover) {
				fprintf(stderr, "the 3D on the GPU: its picture of %s: %lld of %d x %d pixels differ by rounding (%lld at an edge, %lld by more than %d, colours by %d at most; up to %lld and %lld kept): keeping the GPU\n",
						g3.checked_on, d, w, h, cover, big, GPU_ROUNDING_COLOUR, most, ok_cover, ok);
				if (game) g3.verify = 0;
				return true;
			}
			fprintf(stderr, "the 3D on the GPU: its picture of %s isn't the CPU's (%lld of %d x %d pixels differ, %lld drawn on one only, %lld by more than %d, colours by %d at most; over the %lld and %lld kept)\n",
					g3.checked_on, d, w, h, cover, big, GPU_ROUNDING_COLOUR, most, ok_cover, ok);
			g3_fail("its pictures aren't the CPU's");
			return false;
		}
		fprintf(stderr, "the 3D on the GPU: its picture of %s is the CPU's, pixel for pixel (%d x %d)\n", g3.checked_on, w, h);
		if (game) g3.verify = 0;
		return true;
	};
	auto g3_bench_done = [&] {
		auto &b = g3.b;
		if (g3.verify && !g3_verify()) { b.active = false; g3.recheck = false; return; }
		b.active = false;
		g3.recheck = false;
		g3.cpu_ms = b.best_c; g3.gpu_ms = b.best_g; g3.gpu_only_ms = b.gpu_only;
		const bool was = g3.on;
		bool on = true;
		if (g3.mode == R3D_AUTO) {
			// the GPU unless it's clearly slower in a way that matters: over 1.5x the CPU's time and
			// over 14 ms (0.8 of the frame's 17.4: the GPU draws alongside the next frame, pipelined,
			// so only near a whole frame is the frame at risk); back to it within 1.3x or under 12 ms.
			// (It was 8 ms, half the frame: a Radeon 780M at 6x (vf2-recomp #10) takes ~9.5 ms on any
			// scene, its pixels' passes a floor, and a light scene checked after the menu put the 3D
			// on the CPU (4.8 ms there), which then took ~28 ms on a fight's and dropped to 30 fps.)
			// (now, as VF1's since 18 Oct: the GPU whenever it works, its check of the pictures passed; the
			// CPU after a GPU error. VF2_AUTO_MEASURE=1: tests, the old choice by the two times)
			const double c = g3.cpu_ms, g = g3.gpu_ms;
			static const bool measure = getenv("VF2_AUTO_MEASURE") != nullptr;
			// (a GPU drawn on the CPU, llvmpipe in a container or a VM, measured as before: it's several times slower)
			on = (!measure && !soft_render) || (was || !g3.last_check ? !(g > 1.5 * c && g > 14.0) : (g <= 1.3 * c || g < 12.0));
			if (!on && soft_render) on_cpu_because(tr::CPU_WHY_NO_DRIVER, tr::CPU_TODO_INSTALL);
			auto_keep(on);
		}
		g3.on = on;
		g3.last_check = SDL_GetTicksNS();
		if (g3.verify) { g3.recheck = g3.want_real = true; g3.recheck_why = "the game's own scene"; }   // (SDL_GPU: not yet checked on it)
		fprintf(stderr, "the 3D (%s, %s): a picture %.2f ms on the CPU (%d threads), %.2f on the GPU (%.2f its own; %s, %s, %dx, antialiasing %s): on the %s%s; the check took %.0f ms in all\n",
				R3D_NAMES[g3.mode], b.why.c_str(), g3.cpu_ms, row_pool::get().threads(), g3.gpu_ms, g3.gpu_only_ms, g3.dev->quality() == gpu3d_quality::exact ? "exact" : "fast", g3.checked_on, scale,
				aa == 0 ? "Low" : aa_now() > 1 ? (aa_now() == 2 ? "2x" : "3x") : "off", on ? "GPU" : "CPU", on == was ? "" : " (switched)", b.took);
	};
	// ... all at once (the start, the menu: nothing moves on screen)
	auto g3_decide = [&](const char *why, bool real) {
		g3.recheck = false;
		g3.b.active = false;
		if (!g3.dev || g3.failed || g3.mode == R3D_CPU) {
			if (g3.on || !g3.last_check) fprintf(stderr, "the 3D (%s, %s): on the CPU (%s)\n", R3D_NAMES[g3.mode], why,
				g3.mode == R3D_CPU ? "the player's setting" : g3.failed ? "the GPU failed" : "no GPU 3D here");
			g3.on = false; g3.last_check = SDL_GetTicksNS();
			return;
		}
		g3_bench_begin(why, real, 1);
		while (!g3_bench_step()) {}
		if (g3.b.active) g3_bench_done();
	};
	std::function<void()> g3_check_shown;   // (VF2_GPU3D_CHECK: below)
	auto finish_async = [&](bool show) -> bool {   // the picture being drawn: finished, and up next (or dropped)
		if (!async_pending) return false;
		m.render_wait();
		async_pending = false;
		if (g3.pending) {   // (the 3D on the GPU: finished, put together now)
			g3.pending = gpu.pending = false;
			const bool ok = show ? g3_settle() : g3_finish();
			if (!show || !ok) { gpu_unlock(); return false; }
			if (!gpu_pic.put(gpu.parts, gpu.parts.has3d ? g3.tex[g3.pending_t] : nullptr, g3.pending_ss)) return false;
			g3_check_shown();
			gpu.shown = true;
			return true;
		}
		if (gpu.pending) {   // (the 2D on the GPU: the 3D drawn, put together now)
			gpu.pending = false;
			if (!show) { gpu_unlock(); return false; }
			return gpu_put(gpu.parts);   // (from the host's memory, if it was drawn there)
		}
		if (async_in_buf) { async_in_buf = false; if (show) send_rows(tex_next, nullptr, async_buf.data(), size_t(m.width()) * m.render_scale()); }
		else SDL_UnlockTexture(tex_next);
		if (!show) return false;
		std::swap(tex, tex_next);
		gpu.shown = false;
		return true;
	};
	std::string pass_note, gov_note;   // (VF2_PICTURE_LOG's)
	struct knockout { int player = 0; uint64_t from = 0, to = UINT64_MAX; } test_ko;   // VF2_KO
	if (const char *k = getenv("VF2_KO")) {
		char *e;
		test_ko.player = int(strtol(k, &e, 10));
		if (*e == '@') { test_ko.from = strtoull(e + 1, &e, 10); if (*e == '-') test_ko.to = strtoull(e + 1, &e, 10); }
	}
	auto make_texture = [&]() -> bool {
		pass_note += "texture,";
		finish_async(false);   // (a new size: what's on show is drawn again)
		gpu_free();
		g3_free();
		if (tex_next) SDL_DestroyTexture(tex_next);
		tex_next = nullptr;
		if (tex) SDL_DestroyTexture(tex);
		for (;;) {
			const int w = m.width() * scale, h = model2a::HEIGHT * scale;
			tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
			if (tex || scale == 1) break;
			fprintf(stderr, "a %d x %d picture is too large here (%s): trying %dx\n", w, h, SDL_GetError(), scale - 1);
			scale--;
			m.set_render_scale(scale * aa_fit(scale, aa));
		}
		if (!tex) return false;
		SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_NONE);
		SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR);
		if (aspect_i) snprintf(title_base, sizeof title_base, "Virtua Fighter 2  %dx  %s", scale, ASPECT_NAMES[aspect_i]);
		else snprintf(title_base, sizeof title_base, "Virtua Fighter 2  %dx  fit (%.2f:1)", scale, m.width() / 372.0);
		SDL_SetWindowTitle(win, title_base);
		return true;
	};
	if (!make_texture()) {   // (the GPU's 3D let go first, as at the end: before the renderer whose device it may share)
		const tr::line why(tr::FAIL_PICTURE, { { "why", SDL_GetError() } });
		g3_free();
		g3.dev.reset();
		return fail(why);
	}
	// Antialiasing: each aa x aa block of the picture drawn averaged into one pixel of what's shown.
	// Red and blue added together in one word (0x00ff00ff lanes), green in another.
	auto aa_into = [&](const bitmap_rgb32 &src_bm, uint32_t *dst, size_t stride) {
		const int k = aa_now(), w = src_bm.width() / k, h = src_bm.height() / k, sw = src_bm.width();
		const uint32_t *src = src_bm.data();
		parallel_rows(h, [&](int y0, int y1) {
			for (int y = y0; y < y1; y++) {
				uint32_t *d = dst + size_t(y) * stride;
				const uint32_t *r0 = src + size_t(y * k) * sw;
				if (k == 2) {
					const uint32_t *r1 = r0 + sw;
					for (int x = 0; x < w; x++) {
						const uint32_t a0 = r0[2 * x], a1 = r0[2 * x + 1], b0 = r1[2 * x], b1 = r1[2 * x + 1];
						const uint32_t rb = (a0 & 0xff00ff) + (a1 & 0xff00ff) + (b0 & 0xff00ff) + (b1 & 0xff00ff);
						const uint32_t g = (a0 & 0xff00) + (a1 & 0xff00) + (b0 & 0xff00) + (b1 & 0xff00);
						d[x] = 0xff000000 | ((rb >> 2) & 0xff00ff) | ((g >> 2) & 0xff00);
					}
				} else {
					for (int x = 0; x < w; x++) {
						uint32_t r = 0, g = 0, b = 0;
						for (int j = 0; j < k; j++) {
							const uint32_t *p = r0 + size_t(j) * sw + x * k;
							for (int i = 0; i < k; i++) { r += (p[i] >> 16) & 0xff; g += (p[i] >> 8) & 0xff; b += p[i] & 0xff; }
						}
						const uint32_t n = k * k;
						d[x] = 0xff000000 | (r / n) << 16 | (g / n) << 8 | (b / n);
					}
				}
			}
		});
	};
	// a picture (at the render scale) into the texture
	// VF2_GPU3D_CHECK's second look: the picture as put together for the screen (the GPU's 3D, the
	// 2D around it) against the one the CPU's way shows for the same moment (render / render_smooth,
	// antialiased as upload_picture does): what the player sees, not only the 3D
	// (the CPU's picture for the moment, taken when the GPU's is handed over: pipelined, it's put
	// together a pass later, the game a frame on by then)
	auto g3_check_ref = [&](bool smooth_now, float alpha) {
		const bitmap_rgb32 &b = smooth_now ? m.render_smooth(alpha) : m.render(true);
		const int ss = aa_now();
		g3.ref_w = b.width() / ss; g3.ref_h = b.height() / ss;
		g3.ref.resize(size_t(g3.ref_w) * g3.ref_h);
		if (ss == 1) for (int y = 0; y < g3.ref_h; y++) memcpy(&g3.ref[size_t(y) * g3.ref_w], &b.pix(y), size_t(g3.ref_w) * 4);
		else aa_into(b, g3.ref.data(), size_t(g3.ref_w));
		g3.ref_smooth = smooth_now;
		g3.ref_pending = true;
	};
	// (a picture read back and set against the CPU's: tag "as shown" or "as shown, read later")
	auto g3_compare = [&](SDL_Texture *t, const std::vector<uint32_t> &want, int w, int h, bool smooth, bool late) {
		SDL_SetRenderTarget(ren, t);
		SDL_Surface *shot = SDL_RenderReadPixels(ren, nullptr);
		SDL_SetRenderTarget(ren, nullptr);
		if (!shot) return;
		SDL_Surface *x = SDL_ConvertSurface(shot, SDL_PIXELFORMAT_XRGB8888);
		SDL_DestroySurface(shot);
		if (!x) return;
		uint64_t diff = 0;
		int most = 0;
		auto &k = g3.shown[late];
		if (x->w == w && x->h == h)
			for (int y = 0; y < h; y++) {
				const uint32_t *g = (const uint32_t *)((const uint8_t *)x->pixels + size_t(y) * x->pitch);
				for (int i = 0; i < w; i++) {
					const uint32_t a = g[i], c = want[size_t(y) * w + i];
					const int d = std::max({ std::abs(int(a >> 16 & 255) - int(c >> 16 & 255)), std::abs(int(a >> 8 & 255) - int(c >> 8 & 255)), std::abs(int(a & 255) - int(c & 255)) });
					if (d > 2) {   // (the 2D averaged on the GPU: within a level or two)
						if (k.bad < 3 && diff == 0)
							fprintf(stderr, "gpu3d check: picture %llu as shown%s: at %d,%d the CPU's %06x, the GPU's %06x (scale %d, antialiasing %d, smooth %d, pipelined %d)\n", (unsigned long long)g3.pictures, late ? ", read later" : "", i, y, c & 0xffffff, a & 0xffffff, scale, aa_now(), int(smooth), int(pipelined));
						diff++;
						most = std::max(most, d);
					}
				}
			}
		else diff = uint64_t(w) * h;
		if (diff > 50 && k.saved < 4 && getenv("VF2_GPU3D_CHECK_DIR")) {
			k.saved++;
			const std::string base = std::string(getenv("VF2_GPU3D_CHECK_DIR")) + (late ? "/late" : "/shown") + std::to_string(g3.pictures);
			write_png((base + "_cpu.png").c_str(), want.data(), w, h);
			std::vector<uint32_t> got(size_t(w) * h);
			for (int y = 0; y < h && x->w == w; y++) memcpy(&got[size_t(y) * w], (const uint8_t *)x->pixels + size_t(y) * x->pitch, size_t(w) * 4);
			write_png((base + "_gpu.png").c_str(), got.data(), w, h);
		}
		SDL_DestroySurface(x);
		k.checked++; k.px += uint64_t(w) * h; k.diff += diff; k.bad += diff > 50; k.most = std::max(k.most, most);
	};
	// Reading the picture back at once makes the renderer finish it there and then; every other
	// one is copied (by the renderer, in its turn) and read back some passes later instead, as the
	// screen got it: a target of the GPU's drawn again before the renderer had used it shows there
	g3_check_shown = [&] {
		if (!g3.ref_pending) return;
		g3.ref_pending = false;
		if ((g3.shown[0].checked + g3.shown[1].checked + (g3.late_wait > 0)) % 2 == 0) { g3_compare(gpu_pic.target(), g3.ref, g3.ref_w, g3.ref_h, g3.ref_smooth, false); return; }
		if (g3.late_wait > 0) return;
		float tw = 0, th = 0;
		SDL_GetTextureSize(gpu_pic.target(), &tw, &th);
		if (g3.late && (g3.late->w != int(tw) || g3.late->h != int(th))) { SDL_DestroyTexture(g3.late); g3.late = nullptr; }
		if (!g3.late) g3.late = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, int(tw), int(th));
		if (!g3.late) return;
		SDL_BlendMode bm = SDL_BLENDMODE_NONE;
		SDL_GetTextureBlendMode(gpu_pic.target(), &bm);
		SDL_SetTextureBlendMode(gpu_pic.target(), SDL_BLENDMODE_NONE);
		SDL_SetRenderTarget(ren, g3.late);
		SDL_RenderTexture(ren, gpu_pic.target(), nullptr, nullptr);
		SDL_SetRenderTarget(ren, nullptr);
		SDL_SetTextureBlendMode(gpu_pic.target(), bm);
		g3.late_ref = g3.ref; g3.late_w = g3.ref_w; g3.late_h = g3.ref_h; g3.late_smooth = g3.ref_smooth;
		g3.late_wait = 6;
	};
	auto upload_picture = [&](const bitmap_rgb32 &b) {
		void *px;
		int pitch;
		if (aa_now() > 1 && SDL_LockTexture(tex, nullptr, &px, &pitch)) {
			aa_into(b, static_cast<uint32_t *>(px), size_t(pitch) / 4);
			SDL_UnlockTexture(tex);
		} else if (aa_now() == 1) send_rows(tex, nullptr, b.data(), size_t(b.width()));
		gpu.shown = false;
	};
	// the picture as shown (antialiased), for a screenshot
	std::shared_ptr<const model2a::picture_desc> shown_pic, pending_pic;   // (see redraw_shown)
	auto shown_pixels = [&](std::vector<uint32_t> &out, int &w, int &h) {
		const bitmap_rgb32 &b = shown_pic ? m.redraw(*shown_pic) : m.render(true);
		w = b.width() / aa_now(); h = b.height() / aa_now();
		out.resize(size_t(w) * h);
		if (aa_now() == 1) memcpy(out.data(), b.data(), out.size() * 4);
		else aa_into(b, out.data(), size_t(w));
	};
	// Screen filters (host_common.h's screen_glass): Scanlines and CRT over the arcade's 384 lines
	screen_glass glass;
	// CRT colours, brightness and gamma (crt_colours.h): the game's picture drawn through them as it goes to the window
	crt::Colours crt_paint;
	bool crt_on = false;   // (any of them set: the menu says when this renderer can't)
	auto draw_filter = [&] {
		SDL_FRect pic;
		if (!cfg.filter || !SDL_GetRenderLogicalPresentationRect(ren, &pic)) return;
		// over the picture, under the menu: in the window's own pixels (the logical presentation off for it)
		int lw = 0, lh = 0;
		SDL_RendererLogicalPresentation mode = SDL_LOGICAL_PRESENTATION_DISABLED;
		SDL_GetRenderLogicalPresentation(ren, &lw, &lh, &mode);
		SDL_SetRenderLogicalPresentation(ren, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
		glass.draw(ren, pic, cfg.filter, 384.0f);
		SDL_SetRenderLogicalPresentation(ren, lw, lh, mode);
	};

	SDL_AudioStream *audio = nullptr;
	SDL_AudioStream *chime_stream = nullptr;   // (the match found chime's: opened the first time)
	if (sound) {
#ifdef __ANDROID__
		// AAudio takes this hint as the stream's usage, AAUDIO_USAGE_GAME: without it the sound is
		// declared as the system's default for media, which is where Android's own effects (an
		// equaliser, ducking) and its game mode look. SDL's own other backends default to "Game".
		SDL_SetHint(SDL_HINT_AUDIO_DEVICE_STREAM_ROLE, "Game");
#endif
		SDL_AudioSpec spec{ SDL_AUDIO_S16, 2, model2a::SOUND_RATE };
		audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
		if (audio) {
			if (hidden) SDL_SetAudioStreamGain(audio, 0.0f);   // tests: silent
			SDL_ResumeAudioStreamDevice(audio);
		} else fprintf(stderr, "no audio: %s\n", SDL_GetError());
	}
	// Pacing: the game's frames by the clock, one every 1/57.52 s, evenly, so that each is shown.
	// The sound card's clock is the one that counts: the frame clock is nudged (1% at most) to
	// keep about QUEUED frames of sound queued on average, and a queue running low gets its frames
	// at once. Up to 8 frames late are caught up (a pause of 140 ms loses no game time); later,
	// the clock starts again from now. (Running frames whenever the queue was under 3 frames
	// followed the device's pulls, a frame's sound or more at a time: frames came in pairs and,
	// one picture a pass, a quarter of them were never shown.) Without sound, the clock alone.
	const int frame_bytes = int(model2a::SOUND_RATE / FRAME_HZ) * 4;
	constexpr double QUEUED = 3.5;

	SDL_Gamepad *pads[2] = { nullptr, nullptr };
	bool pads_swapped = false;           // two pads that look alike (same GUID): swapped by hand
	auto guid_of = [](SDL_JoystickID id) {
		char g[64];
		SDL_GUIDToString(SDL_GetGamepadGUIDForID(id), g, sizeof g);
		return std::string(g);
	};
	// each player's pad: the one chosen (by its GUID) if it is there, else the next free one
	// ("auto"), or none
	pad_seats seats;                     // (who holds which: pad_seats.h)
	bool pads_looked = false;
	auto seat_pressed = [&](const SDL_Event &e) {   // (a pad being played on is never taken for another player; a stick from where read_inputs has it moving)
		if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) seats.pressed(e.gbutton.which, SDL_GetTicks());
		else if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && std::abs(int(e.gaxis.value)) > 12000) seats.pressed(e.gaxis.which, SDL_GetTicks());
	};
	auto open_pads = [&](bool afresh = true) {   // (afresh: the player's choice in the menu, all dealt out and opened again; else pads came or went: only those)
		if (afresh) {
			for (auto &pd : pads) if (pd) { SDL_CloseGamepad(pd); pd = nullptr; }
			seats.forget();
		}
		const uint64_t t0 = SDL_GetTicksNS();
		give_unknown_sticks();   // (a joystick that came without its own event)
		int n = 0;
		SDL_JoystickID *ids = SDL_GetGamepads(&n);
		std::vector<pad_seats::seen> there;
		for (int i = 0; i < n; i++) there.push_back({ ids[i], guid_of(ids[i]), g_stick_guids.count(guid_of(ids[i])) != 0 });
		SDL_free(ids);
		const uint32_t was[2] = { seats.held[0], seats.held[1] };
		const std::string choice[2] = { cfg.ctl[0].pad_choice, cfg.ctl[1].pad_choice };
		seats.deal(there, choice, SDL_GetTicks());
		if (afresh && pads_swapped && seats.held[0] && seats.held[1]) seats.swap();
		SDL_Gamepad *const old[2] = { pads[0], pads[1] };
		for (int p = 0; p < 2; p++) {   // (one still held is kept open, whoever's it is now: closing and opening it lets its buttons go)
			pads[p] = nullptr;
			for (int q = 0; q < 2; q++) if (old[q] && seats.held[p] && was[q] == seats.held[p]) pads[p] = old[q];
			if (!pads[p] && seats.held[p] && !(pads[p] = SDL_OpenGamepad(seats.held[p]))) {
				fprintf(stderr, "player %d's pad: couldn't be opened: %s\n", p + 1, SDL_GetError());
				seats.held[p] = 0;   // (tried again as the next one comes or goes)
			}
		}
		for (int q = 0; q < 2; q++) if (old[q] && old[q] != pads[0] && old[q] != pads[1]) SDL_CloseGamepad(old[q]);
		for (int p = 0; p < 2; p++)
			if (pads[p] && pads[p] != old[p]) fprintf(stderr, "player %d: %s\n", p + 1, SDL_GetGamepadName(pads[p]));
			else if (!pads[p] && old[p]) fprintf(stderr, "player %d: no pad now\n", p + 1);
		if (const double ms = double(SDL_GetTicksNS() - t0) / 1e6; pads_looked && ms > 15) fprintf(stderr, "pads: %.0f ms to open what came\n", ms);
		pads_looked = true;
		if (!pads[0] && !pads[1]) {   // (said, for a log from a player whose pad does nothing)
			int nj = 0;
			SDL_free(SDL_GetJoysticks(&nj));
			fprintf(stderr, "pads: none (%d gamepads, %d joysticks seen)\n", n, nj);
		}
	};
	open_pads();

	auto write_window = [&](const char *path) {
		int lw, lh;
		SDL_RendererLogicalPresentation mode;
		SDL_GetRenderLogicalPresentation(ren, &lw, &lh, &mode);
		SDL_SetRenderLogicalPresentation(ren, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
		if (SDL_Surface *shot = SDL_RenderReadPixels(ren, nullptr)) {
			if (SDL_Surface *x = SDL_ConvertSurface(shot, SDL_PIXELFORMAT_XRGB8888)) {
				std::vector<uint32_t> px(size_t(x->w) * x->h);
				for (int y = 0; y < x->h; y++) memcpy(&px[size_t(y) * x->w], (uint8_t *)x->pixels + y * x->pitch, x->w * 4);
				write_png(path, px.data(), x->w, x->h);
				SDL_DestroySurface(x);
			}
			SDL_DestroySurface(shot);
		}
		SDL_SetRenderLogicalPresentation(ren, lw, lh, mode);
	};

	bool running = true, paused = false;
	const uint64_t start_ns = SDL_GetTicksNS();
	double frame_clock = 0;       // game frames due since the loop began (the paced clock)
	uint64_t frames_run = 0, clock_t = start_ns;
	double queue_avg = QUEUED * frame_bytes;   // the sound queued, averaged over about half a second
	uint64_t next_save = start_ns + 3000000000ull;
	bool new_picture = true;
	// the 3D's renderer, before the first picture (unseen): Auto starts on what it found here before
	// at this scale and antialiasing, and checks it; the GPU warmed up either way
	if (g3.dev && g3.mode != R3D_CPU) {
		g3.on = g3.mode == R3D_GPU || auto_kept() == 1;
		g3_decide("the start", false);
		if (g3.on) g3_targets(m.width() * scale, model2a::HEIGHT * scale);
		// (the test scene is like a fight, not one: checked again on the game's own once one's on show)
		if ((g3.mode == R3D_AUTO || g3.verify) && !g3.failed) { g3.recheck = g3.want_real = true; g3.recheck_why = "the game's own scene"; }
	}
	const bitmap_rgb32 *picture = &m.render(true);
	// The picture on show, as it can be drawn again (model2a::redraw): a change of scale, shape or
	// filter draws that same picture (the same moment, the same frame's 2D) at the new size, and
	// never runs the game. pending_pic: the one being drawn alongside (pipelining).
	shown_pic = m.last_picture();
	auto show_drawn = [&](const bitmap_rgb32 &b) { picture = &b; new_picture = true; shown_pic = m.last_picture(); };
	auto redraw_shown = [&] {
		picture = shown_pic ? &m.redraw(*shown_pic) : &m.render(true);
		new_picture = true;
	};
	auto restart_clock = [&] { clock_t = SDL_GetTicksNS(); frame_clock = double(frames_run); };

	// The load governor (a computer that can't keep up at this render scale): when, over a
	// 2-second window, the game runs at under 56.5 frames a second (of its 57.52) or under 55 of
	// them are shown, or when, for three windows in a row, running the game, drawing it and
	// uploading the picture (not the wait for the screen) take over 90% of the time, or the sound
	// runs dry while they take over 60%: antialiasing goes off, then the scale goes down a step.
	// Not while the window is out of sight. It never goes back up; the player's own change starts
	// it afresh. For this run: what's saved is the player's choice. Not in test runs (VF2_HIDDEN,
	// VF2_QUIT_AFTER) unless VF2_GOVERN is set.
	const bool govern = (!hidden && quit_after < 0) || getenv("VF2_GOVERN");
	// (as VF1's since 18 Oct: no cuts. The player's render scale, antialiasing and smooth motion
	// always; the governor only turns pipelining on. Its cuts lowered a fast computer whose first
	// seconds were busy, or whose 3D Auto had put on the CPU, to 1x for the run (vf2-recomp #19).
	// VF2_GOVERN_CUTS=1: tests, as before)
	const bool govern_cuts = getenv("VF2_GOVERN_CUTS") != nullptr;
	struct load_window { uint64_t since = 0, work = 0, frames = 0, starved = 0, worst = 0; int over = 0; bool first = true; int slow = 0; } load;
	// the ordinary passes of the window (see below, at the end of a pass): time, work, frames,
	// pictures, the sound running dry; gov_quiet: passes still to skip after a scene change's
	struct gov_window { uint64_t time = 0, work = 0, frames = 0, pictures = 0, starved = 0; } gov;
	int gov_quiet = 0;
	// Pipelining's own look, quicker than the governor's 2 s windows: half a second of ordinary
	// frames over 85% of their time switches it on (on a Steam Deck at 2x a fight was 16.2 ms a
	// frame of its 17.4 against the menus' far less: judged by the 2 s windows, after the scene
	// change's settling, it came 2-3 s into the first fight, which showed 40 pictures a second
	// until then). It costs a frame's delay and nothing else, so it's not held back at the start.
	struct { uint64_t work = 0, frames = 0; } pipe_look;
	// The governor's start: nothing judged in the first 10 s the game is on show (the first shader
	// and texture work, the OS and Steam settling: on a Steam Deck the first half minute is far
	// busier than the rest, and judged then the governor went from 3x down to 1x and stayed). And it
	// gives back what it took: after 10 s of calm (well under the load it lowers at), the scale or
	// antialiasing it lowered goes back up a step towards the player's, unless a step back up was
	// lowered again in this run.
	float test_screen_hz = 0;   // VF2_SCREEN_HZ=n: tests, the governor's screen as n Hz
	float screen_hz_now = 0;    // (the screen's refresh as the last 2 s window found it: Auto's spare passes; the rate the presents show where slower, present_rate.h)
	double reported_hz = 0;     // (the Hz the screen says)
	PresentRate present_rate("VF2_TEST_SCREEN_HZ");
	int vsync_now = -1;         // (the renderer's vsync as it reports it, looked at with the refresh: -1 not yet)
	uint64_t gov_from = UINT64_MAX;
	double test_load_ms = 0, test_load_s = 0;   // VF2_TEST_LOAD=ms:s (tests: a slow start)
	if (const char *tl = getenv("VF2_TEST_LOAD")) sscanf(tl, "%lf:%lf", &test_load_ms, &test_load_s);
	if (const char *hz = getenv("VF2_SCREEN_HZ")) test_screen_hz = float(atof(hz));
	int gov_calm = 0;
	bool gov_raised = false;
	int gov_calm_need = 5;   // calm windows (2 s) before a step back up: doubled each time one doesn't hold, to 30
	int player_scale = scale, player_aa = aa;   // the scale and antialiasing the governor goes back up to (the player's)
	// VF2_PACE_LOG's (and F9's) breakdown of a 2 s window: time in each step, passes, pictures, the sound queue
	// every 10 s, in the log whatever the settings (for a player's log from a machine we can't run):
	// frames and pictures a second, the load, and a picture's time in each step
	struct pace_ten { double secs = 0, frames = 0, pictures = 0, work = 0, emu = 0, draw = 0, upload = 0, present = 0, passes = 0, ahead = 0; } ten;   // (ahead: frames run during the present)
	struct pace_window { uint64_t emu = 0, waited = 0, waited_after = 0, draw = 0, upload = 0, blit = 0, present = 0, delay = 0, passes = 0, pictures = 0, held = 0; int qmin = 1 << 30, qmax = 0; } pace;
	bool timings = cfg.timings;
	// Smooth motion (Display > Smooth motion): besides each frame's picture, pictures for the
	// moments between frames, at most 120 a second (60 once the governor limits them): a budget,
	// not a minimum gap, which would skip a 120 Hz screen's refreshes that come a little early.
	bool smooth_limit = false;
	auto smooth_on = [&] { return cfg.smooth; };
	double smooth_budget = 1;
	uint64_t smooth_budget_t = SDL_GetTicksNS();
	bool last_shown = true;   // the newest frame is shown (not held by scene sync)
	load.since = SDL_GetTicksNS();
	scene_sync sync;      // clean scene changes (scene_sync.h): which picture to show
	sync.enabled = !no_scene_sync;
	m.defer_3d(sync.enabled);   // (every frame's 3D set up, drawn only if it's shown)

	// ---- the menu (Esc, or View on a pad) ----
	game_menu menu;
	// Online play's flags on the HUD, beside each player's name (m2hud::draw leaves their place in the box): the
	// countries' flags (assets/ui/flags.png, 48 x 36 each, as they are) drawn over the game's picture there, 12 x 9 of
	// the arcade's pixels in the middle of the letters' rows, its edges on the window's own pixels (sharp at any
	// size), after the picture and before the screen filter; as VF1's
	SDL_Surface *flag_atlas = nullptr;
	SDL_Texture *flag_tex[2] = { nullptr, nullptr };
	std::string hud_country[2], flag_made[2];   // (each player's, as the lobby has it: "" none; and the one each texture holds)
	auto hud_flag = [&](int p) -> SDL_Texture * {
		const int i = flags::index_of(hud_country[p]);
		if (i < 0) return nullptr;
		if (flag_tex[p] && flag_made[p] == hud_country[p]) return flag_tex[p];
		if (!flag_atlas)
			if (SDL_Surface *f = SDL_LoadSurface((find_assets(data) + "/ui/flags.png").c_str())) {
				flag_atlas = SDL_ConvertSurface(f, SDL_PIXELFORMAT_ABGR8888);
				SDL_DestroySurface(f);
			}
		if (!flag_atlas) return nullptr;
		const int x0 = i % flags::COLS * flags::CELL_W + 1, y0 = i / flags::COLS * flags::CELL_H + 1;
		if (x0 + flags::W > flag_atlas->w || y0 + flags::H > flag_atlas->h) return nullptr;
		if (flag_tex[p]) SDL_DestroyTexture(flag_tex[p]);
		flag_tex[p] = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, flags::W, flags::H);
		if (!flag_tex[p]) return nullptr;
		SDL_UpdateTexture(flag_tex[p], nullptr, static_cast<const uint8_t *>(flag_atlas->pixels) + size_t(y0) * size_t(flag_atlas->pitch) + size_t(x0) * 4, flag_atlas->pitch);
		SDL_SetTextureScaleMode(flag_tex[p], SDL_SCALEMODE_LINEAR);
		SDL_SetTextureBlendMode(flag_tex[p], SDL_BLENDMODE_BLEND);
		flag_made[p] = hud_country[p];
		return flag_tex[p];
	};
	auto draw_hud_flags = [&] {
		if (hud_country[0].empty() && hud_country[1].empty()) return;
		int lw = 0, lh = 0;
		SDL_RendererLogicalPresentation mode;
		SDL_FRect out;
		SDL_GetRenderLogicalPresentation(ren, &lw, &lh, &mode);
		if (lw <= 0 || lh <= 0 || !SDL_GetRenderLogicalPresentationRect(ren, &out) || out.w <= 0) return;
		// (the arcade's pixels to the logical size's, and the logical size's to the window's: each edge put on a whole
		// window pixel, so the flag's never blurred into the box around it)
		const float sx = float(lw) / float(m.width()), sy = float(lh) / float(model2a::HEIGHT), wx = out.w / float(lw), wy = out.h / float(lh);
		auto snap_x = [&](float v) { return (std::round(out.x + v * sx * wx) - out.x) / wx; };
		auto snap_y = [&](float v) { return (std::round(out.y + v * sy * wy) - out.y) / wy; };
		for (int p = 0; p < 2; p++) {
			int x = 0, y = 0;
			if (!m.hud_flag_at(p, x, y)) continue;
			if (SDL_Texture *t = hud_flag(p)) {
				const float l = snap_x(float(x)), r = snap_x(float(x) + 12), top = snap_y(float(y) + 3.5f), bottom = snap_y(float(y) + 12.5f);   // (12 x 9, in the middle of the letters' rows)
				const SDL_FRect dst{ l, top, r - l, bottom - top };
				SDL_RenderTexture(ren, t, nullptr, &dst);
			}
		}
	};
	if (!menu.init(win, ren, find_assets(data)))
		fprintf(stderr, "menu: couldn't load assets/ui (the game runs without it)\n");
	menu.set_footer(std::string("Virtua Fighter 2 Recomp ") + VF2_VERSION + (*BUILD_MARK ? std::string(" (") + BUILD_MARK + ")" : std::string()) + (*VF2_DATE ? std::string(" · ") + VF2_DATE : ""));
	// The render state in use, to the log: at the start, at each change of scale, shape or
	// antialiasing (the player's or the governor's), each step the governor takes, and as the menu
	// closes (a fresh start and a run after a change can be told apart from the log alone)
	auto log_state = [&](const char *why) {
		int vsync = 0, pw = 0, ph = 0;
		SDL_GetRenderVSync(ren, &vsync);
		SDL_GetWindowSizeInPixels(win, &pw, &ph);
		float hz = 0;
		if (const SDL_DisplayMode *dm = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win))) hz = dm->refresh_rate;
		const char *rn = SDL_GetRendererName(ren);
		const bool gpu2d = gpu.on && aa_now() == 1 && (scale >= 2 || gpu.any_scale);
		const i960rec::runtime *rec = m.recompiled();
		char r3d[160];
		if (!g3.dev || g3.mode == R3D_CPU) snprintf(r3d, sizeof r3d, "the CPU (%s%s)", R3D_NAMES[g3.mode], g3.dev ? "" : ", no GPU renderer");
		else snprintf(r3d, sizeof r3d, "the %s (%s%s, %s; last check CPU %.2f ms, GPU %.2f)", g3.on ? "GPU" : "CPU", R3D_NAMES[g3.mode], g3.failed ? ", the GPU failed" : "",
					  g3.dev->quality() == gpu3d_quality::exact ? "exact" : "fast", g3.cpu_ms, g3.gpu_ms);
		const std::string hints = sysinfo::perf_hints_available() ? std::string(", performance hints ") + (perf_hints_up ? "on" : "off") : std::string();
		fprintf(stderr, "render state (%s): %dx (drawn at %dx), antialiasing %s, %s %.2f:1, pipelined %s, the 3D on %s, the 2D on the %s (%s), drawn %s, smooth motion %s, governor %s (over %d, short %d), %d threads, vsync %d, frames in flight %d%s, screen %.2f Hz, window %d x %d, i960 %s\n",
				why, scale, m.render_scale(), aa == 0 ? "Low" : aa_now() > 1 ? (aa_now() == 2 ? "2x" : aa_now() == 3 ? "3x" : "on") : "off", ASPECT_NAMES[aspect_i], m.width() / 372.0,
				pipelined ? "yes" : "no", r3d, gpu2d || g3.on ? "GPU" : "CPU", rn ? rn : "?", draw_locked ? "into the texture" : "in memory, then sent up", !cfg.smooth ? "off" : smooth_limit ? "on (60 a second)" : "on",
				govern_cuts ? "on" : govern ? "pipelining only" : "off", load.over, load.slow, row_pool::get().threads(), vsync, cfg.frames_in_flight, hints.c_str(), hz, pw, ph,
				!rec ? "interpreted" : rec->nentry ? "native" : "recompiled C++");
	};
	// a new render scale or antialiasing: a new picture size
	auto set_scale = [&](int v, bool by_player = true) {
		v = std::clamp(v, 1, MAX_SCALE);
		scale_wanted = v;
		scale = std::min(v, scale_most());
		if (by_player) {
			cfg.scale = v; aa = cfg.aa; cfg_dirty = true;
			load = load_window{ SDL_GetTicksNS() }; gov = gov_window{};   // the player's own choice starts the governor afresh
			if (cfg.pipelined_at != scale) cfg.pipelined_at = 0;   // (what a run needed at another scale says nothing here)
			pipelined = pipeline_wanted();            // (and the pipelining, and smooth motion's limit)
			smooth_limit = false;
			gov_calm = 0; gov_raised = false; gov_calm_need = 5;
		}
		m.set_render_scale(scale * aa_fit(scale, aa));
		m.set_edge_aa(aa == 0);
		if (!make_texture()) { running = false; return; }
		if (by_player) { player_scale = v; player_aa = aa; }
		if (g3.mode == R3D_AUTO && (soft_render || getenv("VF2_AUTO_MEASURE"))) { g3.recheck = true; g3.want_real = false; g3.recheck_why = by_player ? "the player's scale or antialiasing" : "the governor's scale or antialiasing"; }   // (Auto measures no more: the GPU)
		redraw_shown();   // the picture on show, at the new size
		log_state(by_player ? "the player's scale or antialiasing" : "the governor's");
	};
	// a new shape: a new picture size (the 3D drawn from the next frame on)
	auto reshape = [&] {
		// the scale within the width's limit: lowered for a wider shape, back up to the player's (or the
		// governor's) for a narrower one
		scale = std::min(scale_wanted, scale_most());
		if (m.render_scale() != scale * aa_fit(scale, aa)) { m.set_render_scale(scale * aa_fit(scale, aa)); m.set_edge_aa(aa == 0); }
		if (!make_texture()) { running = false; return; }
		present_shape();
		redraw_shown();   // the picture on show, at the new shape (the 3D's lists set up again for the width)
		load = load_window{ SDL_GetTicksNS() }; gov = gov_window{};
		if (g3.mode == R3D_AUTO && (soft_render || getenv("VF2_AUTO_MEASURE"))) { g3.recheck = true; g3.want_real = false; g3.recheck_why = "a new shape"; }
		pipelined = pipeline_wanted();
		smooth_limit = false;
		log_state("a new shape");
	};
	// The player's own change of a setting the governor looks at (scale, antialiasing, smooth
	// motion, shape, fullscreen): every cut it made lifted and the governor started afresh. (Only
	// the changed setting's own was: smooth motion held to 60 stayed when the scale went down, and
	// a lowered scale stayed when the antialiasing changed, until 10 calm seconds judged against
	// the old settings, which might never come.)
	auto gov_fresh = [&] {
		if (scale != player_scale || aa != player_aa) { aa = player_aa; set_scale(player_scale); }   // (by the player: all of it afresh)
		load = load_window{ SDL_GetTicksNS() }; gov = gov_window{};
		smooth_limit = false;
		gov_calm = 0; gov_raised = false; gov_calm_need = 5;
	};
	// Display > Window size: the window k times the arcade's 384 lines high, in the window's own pixels (a Mac's
	// Retina window is sized in points: the pixel density's share of them), its width the picture shape's at that
	// height (4:3 and Fit: 512 x k, the 496 x 384 picture on its 4:3 tube; wider shapes the picture's own width, its
	// 384 * width / 372, times k), so the picture fills it and each arcade line is k of the screen's; only the sizes
	// that fit the screen's usable area. In fullscreen it waits for the window. Resized by hand: Free again. Not on a
	// phone (its window is the screen).
	int win_expect_w = 0, win_expect_h = 0;   // (the window's pixels as Window size made them)
	int win_set_w = 0, win_set_h = 0;         // (and its points)
	bool window_moved = false;                // (moved, resized, maximised: remembered after the pass's events)
	bool window_rescale = false;              // (made again after this pass's events: out of the OS's fullscreen, or
	                                          // moved to a screen of another pixel density)
	auto window_target = [&](int k, int &w, int &h) {
		h = 384 * k;
		w = aspect_i <= 1 ? 512 * k : int(std::lround(384.0 * m.width() / 372.0)) * k;
	};
	auto window_fits = [&](int k) {
		int w, h;
		window_target(k, w, h);
		const float d = std::max(SDL_GetWindowPixelDensity(win), 0.25f);
		SDL_Rect usable;
		if (!SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(win), &usable) || usable.w <= 0 || usable.h <= 0) return k == 1;
		int top = 0, left = 0, bottom = 0, right = 0;
		if (!SDL_GetWindowBordersSize(win, &top, &left, &bottom, &right)) top = left = bottom = right = 0;
		return w / d + left + right <= usable.w && h / d + top + bottom <= usable.h;
	};
	auto window_scale_most = [&] {
		int k = 0;
		while (k < 16 && window_fits(k + 1)) k++;
		return k;
	};
	auto apply_window_scale = [&] {
#if defined(__ANDROID__)
		return;
#endif
		if (cfg.window_scale <= 0 || is_fullscreen() || fixed_window) return;
		const int most = window_scale_most();
		if (cfg.window_scale > most) {
			fprintf(stderr, "window size %dx: larger than the screen, %s\n", cfg.window_scale, most ? "the largest that fits" : "Free");
			cfg.window_scale = most;
			cfg_dirty = true;
			if (!most) return;
		}
		int w, h;
		window_target(cfg.window_scale, w, h);
		if (SDL_GetWindowFlags(win) & SDL_WINDOW_MAXIMIZED) { SDL_RestoreWindow(win); SDL_SyncWindow(win); }
		const float d = std::max(SDL_GetWindowPixelDensity(win), 0.25f);
		int pw = int(std::lround(w / d)), ph = int(std::lround(h / d));
		SDL_SetWindowSize(win, pw, ph);
		SDL_SyncWindow(win);
		int gw = 0, gh = 0;
		SDL_GetWindowSizeInPixels(win, &gw, &gh);
		if ((gw != w || gh != h) && gw > 0 && gh > 0) {   // (a fractional density's rounding: a point more or less)
			pw += gw < w ? 1 : gw > w ? -1 : 0;
			ph += gh < h ? 1 : gh > h ? -1 : 0;
			SDL_SetWindowSize(win, pw, ph);
			SDL_SyncWindow(win);
			SDL_GetWindowSizeInPixels(win, &gw, &gh);
		}
		win_expect_w = gw; win_expect_h = gh;
		win_set_w = pw; win_set_h = ph;
		SDL_FlushEvent(SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED);   // (its own sizes on the way: not the player's resize)
		fprintf(stderr, "window size %dx: %d x %d pixels (%d x %d points, density %.2f)%s\n", cfg.window_scale, gw, gh, pw, ph, d,
		        gw == w && gh == h ? "" : ": not the size asked");
		if (!aspect_i && apply_aspect()) reshape();   // (Fit: the picture's shape the window's new one)
	};
	// the window's place and size kept in the settings as the player leaves them, in a window only (not fullscreen;
	// maximised: said so, the size under it kept); not for VF2_WINDOW's tests, nor a phone
	auto remember_window = [&] {
#if defined(__ANDROID__)
		return;
#endif
		if (fixed_window || is_fullscreen()) return;
		const SDL_WindowFlags fl = SDL_GetWindowFlags(win);
		if (fl & SDL_WINDOW_MINIMIZED) return;
		const bool mx = (fl & SDL_WINDOW_MAXIMIZED) != 0;
		int w = cfg.window_w, h = cfg.window_h, x = cfg.window_x, y = cfg.window_y;
		if (!mx || w <= 0) { SDL_GetWindowSize(win, &w, &h); SDL_GetWindowPosition(win, &x, &y); }   // (maximised from the first: its size then)
		if (w <= 0 || h <= 0) return;
		if (w == cfg.window_w && h == cfg.window_h && x == cfg.window_x && y == cfg.window_y && mx == cfg.window_max) return;
		cfg.window_w = w; cfg.window_h = h; cfg.window_x = x; cfg.window_y = y; cfg.window_max = mx;
		cfg_dirty = true;
	};
	auto set_window_scale = [&](int k) { cfg.window_scale = std::max(k, 0); cfg_dirty = true; apply_window_scale(); };
	auto set_shape = [&](int v) {
		aspect_i = cfg.aspect = v; cfg_dirty = true;
		apply_aspect();
		reshape();   // (the title too)
		apply_window_scale();   // (Window size: the new shape's width)
		gov_fresh();
	};
	auto set_fullscreen = [&](bool on) {
		cfg.fullscreen = on; cfg_dirty = true;
		SDL_Rect b;
		if (on && !fs_win_on && fs_borderless() && SDL_GetDisplayBounds(SDL_GetDisplayForWindow(win), &b)) {
			if (SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN) { SDL_SetWindowFullscreen(win, false); SDL_SyncWindow(win); }
			fs_win_max = (SDL_GetWindowFlags(win) & SDL_WINDOW_MAXIMIZED) != 0;
			if (fs_win_max) { SDL_RestoreWindow(win); SDL_SyncWindow(win); }   // (the size under it, for the way back)
			SDL_GetWindowPosition(win, &fs_win_was.x, &fs_win_was.y);
			SDL_GetWindowSize(win, &fs_win_was.w, &fs_win_was.h);
			SDL_SetWindowBordered(win, false);
			SDL_SetWindowPosition(win, b.x, b.y);
			SDL_SetWindowSize(win, b.w, b.h + 1);
			fs_win_on = true;
			fprintf(stderr, "fullscreen: a borderless window, %d x %d%s\n", b.w, b.h + 1,
			        cfg.fs_window ? " (fullscreen_window)" : " (fullscreen_exclusive = 1 for the driver's own)");
		} else if (!on && fs_win_on) {
			SDL_SetWindowBordered(win, true);
			if (fs_win_was.w > 0) { SDL_SetWindowSize(win, fs_win_was.w, fs_win_was.h); SDL_SetWindowPosition(win, fs_win_was.x, fs_win_was.y); }
			if (fs_win_max) SDL_MaximizeWindow(win);
			fs_win_on = false;
		} else if (!fs_win_on) SDL_SetWindowFullscreen(win, on);
		SDL_SyncWindow(win);     // macOS animates into fullscreen: wait for it to finish
		if (!on) apply_window_scale();
		gov_fresh();
	};
	// borderless fullscreen from the start: the window (made at its remembered place and size) over the screen
	if (cfg.fullscreen && fs_borderless()) { const bool d = cfg_dirty; set_fullscreen(true); cfg_dirty = d; }
	apply_window_scale();   // (the saved Window size from the start; VF2_WINDOW's tests: the size they ask)
	// The game on a thread of its own while the screen waits (VF3's job_start and job_wait, VF1's
	// game thread): with smooth motion, a frame that will be due by the next refresh is run during
	// the present's wait for vsync, its inputs set as the frame before it ended (as ever); what
	// follows it (scene sync, its sound, the next frame's inputs, the hotkeys) as the present
	// returns, and its picture drawn at the next pass, as if it had run there. Meanwhile nothing
	// else touches the board: the present only, a picture drawn alongside (pipelined) going on as
	// it does beside any frame. The same frames, the same pictures. VF2_NO_EMU_THREAD=1: off.
	const bool emu_threaded = getenv("VF2_NO_EMU_THREAD") == nullptr && getenv("VF2_RECORD") == nullptr;   // (a recording: its frames by its own clock)
	// VF2_RECORD: the recording (see the top)
	struct {
		std::string dir;
		uint64_t from = 0, to = UINT64_MAX, n = 0, base = 0, stopped_n = 0;   // game frames; n: the pictures recorded (stopped_n of them while the game stood still); base: frames_run then
		bool on = false;
		FILE *video = nullptr, *wav = nullptr;
		uint32_t wav_bytes = 0;
		uint64_t silent = 0;
		int w = 0, h = 0, hz = 60;
	} rec;
	if (const char *d = getenv("VF2_RECORD")) {
		rec.dir = d;
		std::error_code rec_ec;
		std::filesystem::create_directories(rec.dir, rec_ec);
		if (const char *f = getenv("VF2_RECORD_FROM")) rec.from = strtoull(f, nullptr, 10);
		if (const char *f = getenv("VF2_RECORD_TO")) rec.to = strtoull(f, nullptr, 10);
		if (const char *f = getenv("VF2_RECORD_HZ")) rec.hz = std::clamp(atoi(f), 1, 240);
	}
	auto wav_header = [&] {
		const uint32_t rate = model2a::SOUND_RATE, br = rate * 4, sz = 36 + rec.wav_bytes, sixteen = 16;
		const uint16_t fmt = 1, ch = 2, align = 4, bits = 16;
		fseek(rec.wav, 0, SEEK_SET);
		fwrite("RIFF", 1, 4, rec.wav); fwrite(&sz, 4, 1, rec.wav); fwrite("WAVEfmt ", 1, 8, rec.wav);
		fwrite(&sixteen, 4, 1, rec.wav); fwrite(&fmt, 2, 1, rec.wav); fwrite(&ch, 2, 1, rec.wav);
		fwrite(&rate, 4, 1, rec.wav); fwrite(&br, 4, 1, rec.wav); fwrite(&align, 2, 1, rec.wav); fwrite(&bits, 2, 1, rec.wav);
		fwrite("data", 1, 4, rec.wav); fwrite(&rec.wav_bytes, 4, 1, rec.wav);
		fseek(rec.wav, 0, SEEK_END);
	};
	auto rec_stop = [&] {
		if (rec.video) pclose(rec.video);
		if (rec.wav) { wav_header(); fclose(rec.wav); }
		if (rec.on) fprintf(stderr, "record: %llu pictures, %.2f s, to %s\n", (unsigned long long)rec.n, rec.n / double(rec.hz), rec.dir.c_str());
		rec.video = rec.wav = nullptr;
		rec.on = false;
	};
	fprintf(stderr, "the game's thread: %s\n", emu_threaded ? "on (with smooth motion, the next frame run during the present's wait)" : "off (VF2_NO_EMU_THREAD)");
	background_job emu_job;
	struct { bool carried = false, into = false, held = false; } ahead;   // (that frame's picture, for the next pass)
	// Reset (the menu, F3): the menu closes, a paused game unpauses, and the screen goes black at
	// once while the boot runs unseen, not the last picture held.
	// the arcade settings as their page opened (and the ring): see arcade_page
	std::optional<std::array<int, 12>> assign_before;
	// Arcade settings > Debug mode changed: the board powered on before the restart, its backup RAM and EEPROM kept (as
	// the netplay adapter's cold start). A restart keeps the work RAM, where the debug mode's bit (14 of 0x508000) and
	// what it wrote stay: the game then as from a start, exactly
	auto cold_start = [&] {
		if (g_match_board) return;
		finish_async(false);
		const std::vector<u8> backup = m.backup_ram();
		u16 eeprom[64];
		memcpy(eeprom, m.eeprom_cells(), sizeof eeprom);
		m.power_on();
		m.backup_ram() = backup;
		memcpy(m.eeprom_cells(), eeprom, sizeof eeprom);
	};
	std::function<void()> practice_restarted;   // (Practice ended by a restart: set with practice_state below)
	auto reset_game = [&] {
		// (never on a match's board: the host's settings booted, the same on both sides; end_match gives this player's
		// back first)
		if (g_match_board) { fprintf(stderr, "(no restart: an online match's board)\n"); return; }
		finish_async(false);
		ahead = {};   // (a frame run during the last present: its picture not drawn)
		shown_pic.reset();
		assign_before.reset();   // a restart applies them
		menu.close();
		paused = false;
		SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
		SDL_RenderClear(ren);
		SDL_RenderPresent(ren);
		boot();
		g_test_frames = 0;
		save_nvram(false);
		fprintf(stderr, "the game restarted\n");
		std::vector<uint32_t> black(size_t(m.width()) * scale * model2a::HEIGHT * scale, 0xff000000);
		SDL_UpdateTexture(tex, nullptr, black.data(), m.width() * scale * 4);
		gpu.shown = false;
		new_picture = false;
		restart_clock();
		if (practice_restarted) practice_restarted();   // (any restart (a setting changed, F3, ...) ends Practice; its own Start sets it up again after)
	};
	// the settings as the player chose them (not what the governor lowered them to for now)
	auto save_settings = [&] {
		cfg.aspect = aspect_i;
		cfg.timings = timings;
		return cfg.save(settings_path);
	};
	auto on_off = [](bool b) { return std::string(b ? tr::ON : tr::OFF); };
	auto wrap = [](int v, int n) { return (v % n + n) % n; };
	// The on-screen controls (a touch screen): a d-pad, Guard, Punch and Kick, Start and a Menu
	// button over the picture (src/host/touch_controls.h). Auto shows them while player 1 has no
	// pad; On always; never over the menu (its own touch UI is there). Fingers are followed in the
	// event loop, where the renderer is at hand to place them (finger's x, y are of the window).
	touch_controls touch;
	bool touch_present = false;   // (a touch screen here: asked of SDL once, and a finger means one)
	// (hotfix 6: SDL 3.4's own pretend devices aren't a screen: "pen_input" (SDL_PEN_TOUCHID, -2) on every machine, its
	// pen's touch events on by default, and "mouse_input" (SDL_MOUSE_TOUCHID, -1) when the mouse makes touches. Counted, a
	// desktop with a keyboard had Auto's controls over the game. By value: SDL 3.2's headers have no SDL_PEN_TOUCHID)
	auto real_touch = [](SDL_TouchID id) { return id != SDL_TouchID(-1) && id != SDL_TouchID(-2); };
	{
		int n = 0;
		SDL_TouchID *devs = SDL_GetTouchDevices(&n);
		for (int i = 0; devs && i < n; i++)
			if (real_touch(devs[i])) touch_present = true;
		SDL_free(devs);
	}
	auto touch_shown = [&] {
		return !menu.is_open() && (cfg.on_screen == 2 || (cfg.on_screen == 1 && touch_present && !pads[0]));
	};
	// (Display > Picture's row for them: on Android, or with a touch screen here; and while they're On, so they can
	// always be turned off. A saved Auto without a touch screen shows nothing, as ever)
	auto on_screen_row = [&] {
#if defined(__ANDROID__)
		return true;
#else
		return touch_present || cfg.on_screen == 2;
#endif
	};
	auto back_item = [&] { return menu_item{ tr::BACK, tr::BACK_HELP, {}, {}, [&] { menu.pop(); } }; };
	// Game > Language: the setting, and the menus made again in the language at once (the page it's on kept)
	std::function<void()> menus_relabelled;   // (set below, with the pages)
	auto language_choice = [&] { tr::choice c; tr::choice_from(cfg.language, c); return c; };
	auto set_language = [&](tr::choice c) {
		cfg.language = tr::choice_key(c);
		cfg_dirty = true;
		tr::set(tr::resolve(c));
		fprintf(stderr, "Game > Language: %s (the menus in %s)\n", cfg.language.c_str(), tr::code(tr::current()));
		menu.set_language();
		if (menus_relabelled) menus_relabelled();
	};
	auto x_n = [](int n) { return tr::fill(tr::N_X, { { "n", std::to_string(n) } }); };
	// The free camera (see the top): on; the menu's choice (taken as the menu closes); the speed (the wheel's, LB and
	// RB's); kept off while an online match is being played (fc_blocked: set once online's made, below)
	bool freecam = false, fc_menu = false;
	double fc_speed = 1;
	std::function<bool()> fc_blocked = [] { return false; };
	std::function<void(bool, bool)> set_freecam = [](bool, bool) {};
	// Display's rows in three pages of their own, each a row of Display with what it's set to in a few words (a page
	// is 14 rows at most: menu.rcss): Picture, Quality, Screen filter and colours. Each row as it was.
	auto picture_page = [&] {
		menu_page p{ tr::D_PICTURE, "", {} };
		p.items.push_back({ tr::D_SHAPE, tr::D_SHAPE_HELP,
			[&] { return std::string(aspect_i ? ASPECT_NAMES[aspect_i] : tr::D_SHAPE_FIT.c_str()); },
			[&](int d) { set_shape(wrap(aspect_i + d, N_ASPECTS)); } });
#if !defined(__ANDROID__)
		p.items.push_back({ tr::D_WINDOW_SIZE, tr::D_WINDOW_SIZE_HELP,
			[&] {
				if (cfg.window_scale <= 0) return std::string(tr::D_FREE);
				int w, h;
				window_target(cfg.window_scale, w, h);
				return tr::fill(is_fullscreen() ? tr::D_WINDOW_N_IN_WINDOW : tr::D_WINDOW_N, { { "n", std::to_string(cfg.window_scale) }, { "w", std::to_string(w) }, { "h", std::to_string(h) } });
			},
			[&](int d) { set_window_scale(wrap(cfg.window_scale + d, window_scale_most() + 1)); } });
#endif
		p.items.push_back({ tr::D_FULLSCREEN, tr::D_FULLSCREEN_HELP,
			[&] { return on_off(is_fullscreen()); },
			[&](int) { set_fullscreen(!is_fullscreen()); } });
#ifdef _WIN32
		p.items.push_back({ tr::D_FS_MODE, tr::D_FS_MODE_HELP,
			[&] { return std::string(fs_borderless() ? tr::D_BORDERLESS : tr::D_STANDARD); },
			[&](int) {
				const bool was = is_fullscreen();
				if (was) set_fullscreen(false);
				cfg.fs_exclusive = fs_borderless(); cfg_dirty = true;
				if (was) set_fullscreen(true);
				menu.refresh();
			} });
#endif
		p.items.push_back({ tr::D_HUD, tr::D_HUD_HELP,
			[&] { return on_off(cfg.hud); },
			[&](int) { cfg.hud = !cfg.hud; cfg_dirty = true; m.set_hud_hidden(!cfg.hud); redraw_shown(); } });
		p.items.push_back({ tr::D_SHOW_FPS, tr::D_SHOW_FPS_HELP,
			[&] { return on_off(cfg.show_fps); },
			[&](int) { cfg.show_fps = !cfg.show_fps; cfg_dirty = true; if (!cfg.show_fps) menu.set_fps(""); } });
		if (on_screen_row())
			p.items.push_back({ tr::D_ON_SCREEN, tr::D_ON_SCREEN_HELP,
				[&] { return std::string(cfg.on_screen == 0 ? tr::OFF : cfg.on_screen == 2 ? tr::ON : tr::D_ON_SCREEN_AUTO); },
				[&](int d) { cfg.on_screen = wrap(cfg.on_screen + d, 3); cfg_dirty = true; if (!touch_shown()) touch.release(); } });
		p.items.push_back(back_item());
		return p;
	};
	auto quality_page = [&] {
		menu_page p{ tr::D_QUALITY, "", {} };
		p.items.push_back({ tr::D_SCALE, tr::D_SCALE_HELP,
			[&] { return scale < scale_wanted ? tr::fill(tr::D_SCALE_NARROWER, { { "n", std::to_string(scale) }, { "want", std::to_string(scale_wanted) } }) : x_n(scale); },
			[&](int d) { set_scale(std::clamp(scale_wanted + d, 1, MAX_SCALE)); } });
		p.items.push_back({ tr::D_AA, tr::D_AA_HELP,
			[&] { return aa == 0 ? std::string(tr::D_AA_LOW) : aa_now() == 1 ? std::string(aa > 1 ? tr::D_AA_OFF_TOO_LARGE : tr::OFF) : x_n(aa_now()); },
			[&](int d) {
				static const int ORDER[] = { 1, 0, 2, 3 };   // Off, Low, 2x, 3x (as vf1-recomp)
				int i = 0;
				while (i < 3 && ORDER[i] != cfg.aa) i++;
				cfg.aa = ORDER[std::clamp(i + d, 0, 3)]; aa = cfg.aa; set_scale(player_scale);   // (a scale the governor lowered: the player's again)
			} });
		p.items.push_back({ tr::D_RENDERER, tr::D_RENDERER_HELP,
			[&] {
				const tr::text names[] = { tr::R3D_CPU, tr::R3D_GPU, tr::AUTO };   // (R3D_NAMES' order: the log's English)
#if !defined(VF2_GPU3D_METAL) && !defined(VF2_GPU3D_SDL)
				return std::string(tr::D_R3D_NO_BUILD);
#endif
				if (!g3.dev && gpu_crashed) return std::string(tr::D_R3D_CRASHED);
				if (!g3.dev && g3.next_start && g3.mode != R3D_CPU) return tr::fill(tr::D_R3D_NEXT_START, { { "what", names[g3.mode] } });
				if (!g3.dev) return std::string(g3.mode == R3D_CPU ? tr::R3D_CPU : g3.tried ? tr::D_R3D_NO_GPU : names[g3.mode]);
				if (g3.mode == R3D_AUTO) return tr::fill(tr::AUTO_IS, { { "what", g3.on ? tr::R3D_GPU : tr::R3D_CPU } });
				return std::string(g3.failed && g3.mode == R3D_GPU ? tr::D_R3D_FAILED : names[g3.mode]);
			},
			[&](int d) {
#if !defined(VF2_GPU3D_METAL) && !defined(VF2_GPU3D_SDL)
				return;   // (no GPU's 3D: the setting kept as it is)
#endif
				// (after a crashed start the first press only tries the GPU again, the setting kept: one press on to CPU
				// would have left it there)
				if (!gpu_crashed) {
					static const int ORDER[] = { R3D_AUTO, R3D_CPU, R3D_GPU };
					int i = 0;
					while (i < 2 && ORDER[i] != g3.mode) i++;
					g3.mode = cfg.renderer3d = ORDER[wrap(i + d, 3)]; cfg_dirty = true;
				}
				cfg.gpu3d_failed.clear();   // (the player's choice: every GPU driver tried again from the next start, a crashed start too)
				cfg.auto3d.clear();   // (and Auto's choices made again)
				cfg_dirty = true;
				SDL_RemovePath((data + "/gpu-start.crashed").c_str());
				gpu_crashed = false;
				menu.toast("");   // (its advice followed: the notice taken down)
				finish_async(false);
				if (g3.mode != R3D_CPU) g3_start();
				g3_decide("the player's choice", true);   // (the menu's open: nothing moves)
				redraw_shown();
				log_state("the player's 3D renderer");
			} });
#ifdef _WIN32
		p.items.push_back({ tr::D_DRIVER, tr::D_DRIVER_HELP,
			[&] { return std::string(cfg.graphics ? "Direct3D 12" : tr::D_DRIVER_AUTO.c_str()); },
			[&](int) {
				cfg.graphics = !cfg.graphics; cfg_dirty = true;
				SDL_RemovePath((data + "/gpu-start.crashed").c_str());   // (another driver: a crashed start tried again with it)
				gpu_crashed = false;
				cfg.gpu3d_failed.clear();   // (and the drivers' failures forgotten: they'd choose the order over this)
				cfg.auto3d.clear();
				menu.toast("");
			} });
#endif
		if (g3.dev && !strcmp(g3.dev->name(), "metal")) p.items.push_back({ tr::D_GPU_QUALITY, tr::D_GPU_QUALITY_HELP,
			[&] { return std::string(cfg.gpu_quality ? tr::D_FAST : tr::D_EXACT); },
			[&](int) {
				cfg.gpu_quality = !cfg.gpu_quality; cfg_dirty = true;
				if (!g3.dev) return;
				finish_async(false);
				g3.dev->set_quality(cfg.gpu_quality ? gpu3d_quality::fast : gpu3d_quality::exact);
				g3_decide("the player's GPU quality", true);
				redraw_shown();
			} });
		p.items.push_back({ tr::D_BG_FILTER, tr::D_BG_FILTER_HELP,
			[&] { return std::string(cfg.smooth_bg ? tr::D_SMOOTH : tr::OFF); },
			[&](int) {
				cfg.smooth_bg = !cfg.smooth_bg; cfg_dirty = true;
				m.set_backdrop_filter(cfg.smooth_bg);
				redraw_shown();
			} });
		p.items.push_back({ tr::D_SMOOTH_MOTION, tr::D_SMOOTH_MOTION_HELP,
			[&] { return on_off(cfg.smooth); },
			[&](int) { cfg.smooth = !cfg.smooth; cfg_dirty = true; gov_fresh(); } });   // (the picture on show stays)
		{
			int now = 0;
			if (SDL_GetRenderVSync(ren, &now))
				p.items.push_back({ tr::D_VSYNC, tr::D_VSYNC_HELP,
					[&] { int v = 0; SDL_GetRenderVSync(ren, &v); return on_off(v != 0); },
					[&](int) { cfg.vsync = !cfg.vsync; cfg_dirty = true; apply_display_settings(); } });
		}
		p.items.push_back({ tr::D_FRAME_LIMIT, tr::D_FRAME_LIMIT_HELP,
			[&] {
				if (cfg.frame_limit == 0) return std::string(tr::OFF);
				if (cfg.frame_limit < 0) {
					const SDL_DisplayMode *dm = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win));
					return tr::fill(tr::D_FRAME_LIMIT_SCREEN, { { "n", std::to_string(int(std::lround(dm && dm->refresh_rate > 0 ? dm->refresh_rate : 60.0f))) } });
				}
				return std::to_string(cfg.frame_limit);
			},
			[&](int d) {
				static const int ORDER[] = { 0, 30, 60, 120, 144, -1 };
				int i = 0;
				while (i < 5 && ORDER[i] != cfg.frame_limit) i++;
				cfg.frame_limit = ORDER[wrap(i + d, 6)];
				cfg_dirty = true;
				fprintf(stderr, "Display > Frame limit: %d (0 none, -1 the screen's)\n", cfg.frame_limit);
			} });
		if (const char *renderer_now = SDL_GetRendererName(ren); renderer_now && !strcmp(renderer_now, "gpu"))
			p.items.push_back({ tr::D_FRAMES_IN_FLIGHT, tr::D_FRAMES_IN_FLIGHT_HELP,
				[&] { return std::to_string(cfg.frames_in_flight); },
				[&](int d) { cfg.frames_in_flight = std::clamp(cfg.frames_in_flight + d, 1, 3); cfg_dirty = true; apply_display_settings(); } });
#if defined(__ANDROID__)
		if (sysinfo::perf_hints_available())
			p.items.push_back({ tr::D_PERF_HINTS, tr::D_PERF_HINTS_HELP,
				[&] { return on_off(cfg.perf_hints); },
				[&](int) { cfg.perf_hints = !cfg.perf_hints; cfg_dirty = true; apply_perf_hints(); } });
#endif
		p.items.push_back(back_item());
		return p;
	};
	auto screen_page = [&] {
		menu_page p{ tr::D_SCREEN, "", {} };
		p.items.push_back({ tr::D_SCREEN_FILTER, tr::D_SCREEN_FILTER_HELP,
			[&] { const tr::text names[] = { tr::OFF, tr::D_SCANLINES, tr::D_CRT }; return std::string(names[cfg.filter]); },
			[&](int d) { cfg.filter = wrap(cfg.filter + d, 3); cfg_dirty = true; } });
		p.items.push_back({ tr::D_CRT_COLOURS, tr::D_CRT_COLOURS_HELP,
			[&] {
				const tr::text names[] = { tr::OFF, tr::CRT_SEGA, tr::CRT_SONY, tr::CRT_NTSC_JP, tr::CRT_NTSC_US, tr::CRT_PAL };
				static_assert(sizeof names / sizeof names[0] == crt::N_PRESETS, "a name for each of crt::PRESETS");
				const std::string n = names[cfg.crt_colours];
				return n;
			},
			[&](int d) { cfg.crt_colours = wrap(cfg.crt_colours + d, crt::N_PRESETS); cfg_dirty = true; } });
		p.items.push_back({ tr::D_BRIGHTNESS, tr::D_BRIGHTNESS_HELP,
			[&] { return tr::fill(tr::N_PERCENT, { { "n", std::to_string(cfg.brightness) } }); },
			[&](int d) { cfg.brightness = std::clamp(cfg.brightness + 5 * d, crt::BRIGHT_MIN, crt::BRIGHT_MAX); cfg_dirty = true; } });
		p.items.push_back({ tr::D_GAMMA, tr::D_GAMMA_HELP,
			[&] { return tr::fill(tr::N_PERCENT, { { "n", std::to_string(cfg.gamma) } }); },
			[&](int d) { cfg.gamma = std::clamp(cfg.gamma + 5 * d, crt::GAMMA_MIN, crt::GAMMA_MAX); cfg_dirty = true; } });
		// (a renderer that can't paint them: said under each of the three, their values as set)
		for (size_t i = 1; i < p.items.size(); i++)
			p.items[i].below = [&] { return crt_on && crt_paint.failed() ? std::string(tr::D_NOT_WITH_RENDERER) : std::string(); };
		p.items.push_back(back_item());
		return p;
	};
	// (a list as a sentence has it, in the language: the pages' helps name their rows, the summaries their parts)
	auto listed = [](std::initializer_list<std::string> parts) {
		std::string out;
		for (const std::string &x : parts) if (!x.empty()) out = out.empty() ? x : tr::fill(tr::LIST_PAIR, { { "a", out }, { "b", x } });
		return out;
	};
	auto display_page = [&] {
		menu_page p{ tr::P_DISPLAY, "", {} };
		// Picture: its shape, and fullscreen or the window's size ("16:9, Fullscreen", "4:3, Window 2x")
		p.items.push_back({ tr::D_PICTURE,
			listed({ tr::D_SHAPE,
#if !defined(__ANDROID__)
				tr::D_WINDOW_SIZE,
#endif
				tr::D_FULLSCREEN,
#ifdef _WIN32
				tr::D_FS_MODE,
#endif
				tr::D_HUD, tr::D_SHOW_FPS, on_screen_row() ? std::string(tr::D_ON_SCREEN) : std::string() }),
			[&] {
				return listed({ std::string(aspect_i ? ASPECT_NAMES[aspect_i] : tr::D_SUM_FIT.c_str()),
				                is_fullscreen() ? std::string(tr::D_FULLSCREEN)
				                : cfg.window_scale > 0 ? tr::fill(tr::D_SUM_WINDOW_N, { { "n", std::to_string(cfg.window_scale) } }) : std::string(tr::D_SUM_WINDOW) });
			}, {}, [&] { menu.push(picture_page()); } }); p.items.back().opens = true;
		// Quality: the render scale, the antialiasing in use if any, and the 3D renderer drawing ("3x, AA 2x, GPU")
		p.items.push_back({ tr::D_QUALITY,
			listed({ tr::D_SCALE, tr::D_AA, tr::D_RENDERER,
#ifdef _WIN32
				tr::D_DRIVER,
#endif
				g3.dev && !strcmp(g3.dev->name(), "metal") ? std::string(tr::D_GPU_QUALITY) : std::string(),
				tr::D_BG_FILTER, tr::D_SMOOTH_MOTION, tr::D_VSYNC, tr::D_FRAME_LIMIT,
				SDL_GetRendererName(ren) && !strcmp(SDL_GetRendererName(ren), "gpu") ? std::string(tr::D_FRAMES_IN_FLIGHT) : std::string(),
#if defined(__ANDROID__)
				sysinfo::perf_hints_available() ? std::string(tr::D_PERF_HINTS) : std::string(),
#endif
				}),
			[&] {
				const int k = aa_now();
				return listed({ x_n(scale),
				                aa == 0 ? tr::fill(tr::D_SUM_AA, { { "n", std::string(tr::D_AA_LOW) } }) : k > 1 ? tr::fill(tr::D_SUM_AA, { { "n", x_n(k) } }) : std::string(),
				                std::string(g3.on ? tr::R3D_GPU : tr::R3D_CPU) });
			}, {}, [&] { menu.push(quality_page()); } }); p.items.back().opens = true;
		// Screen filter and colours: the filter, and the CRT colours if on ("Scanlines", "Off, CRT colours")
		p.items.push_back({ tr::D_SCREEN, listed({ tr::D_SCREEN_FILTER, tr::D_CRT_COLOURS, tr::D_BRIGHTNESS, tr::D_GAMMA }),
			[&] {
				const tr::text names[] = { tr::OFF, tr::D_SCANLINES, tr::D_CRT };
				return listed({ std::string(names[cfg.filter]), cfg.crt_colours ? std::string(tr::D_CRT_COLOURS) : std::string() });
			}, {}, [&] { menu.push(screen_page()); } }); p.items.back().opens = true;
		p.items.push_back({ tr::D_FREECAM, tr::D_FREECAM_HELP,
			[&] { return fc_blocked() ? std::string(tr::D_FREECAM_NOT_ONLINE) : on_off(fc_menu); },
			[&](int) { if (fc_blocked()) menu.toast(tr::FREECAM_NOT_ONLINE); else fc_menu = !fc_menu; } });   // (on or off as the menu closes; in a match of the player's own, the toast)
		p.items.push_back(back_item());
		return p;
	};
	auto sound_page = [&] {
		menu_page p{ tr::P_SOUND, "", {} };
		p.items.push_back({ tr::S_VOLUME, tr::S_VOLUME_HELP,
			[&] { return tr::fill(tr::N_PERCENT, { { "n", std::to_string(cfg.volume) } }); },
			[&](int d) {
				cfg.volume = std::clamp(cfg.volume + 10 * d, 0, 100); cfg_dirty = true;
				m.set_level(LEVEL * cfg.volume / 100.0f);
				g_match_volumes = pack_volumes(cfg.volume, cfg.music, cfg.effects);
			} });
		p.items.push_back({ tr::S_MUSIC, tr::S_MUSIC_HELP,
			[&] { return tr::fill(tr::N_PERCENT, { { "n", std::to_string(cfg.music) } }); },
			[&](int d) {
				cfg.music = std::clamp(cfg.music + 10 * d, 0, 100); cfg_dirty = true;
				m.set_volumes(cfg.music / 100.0f, cfg.effects / 100.0f);
				g_match_volumes = pack_volumes(cfg.volume, cfg.music, cfg.effects);
			} });
		p.items.push_back({ tr::S_EFFECTS, tr::S_EFFECTS_HELP,
			[&] { return tr::fill(tr::N_PERCENT, { { "n", std::to_string(cfg.effects) } }); },
			[&](int d) {
				cfg.effects = std::clamp(cfg.effects + 10 * d, 0, 100); cfg_dirty = true;
				m.set_volumes(cfg.music / 100.0f, cfg.effects / 100.0f);
				g_match_volumes = pack_volumes(cfg.volume, cfg.music, cfg.effects);
			} });
		p.items.push_back(back_item());
		return p;
	};
#ifdef VF2_KIDS
	// Game > Version: the program started again as it quits, the other game (Virtua Fighter Kids: kids.h)
	bool restart = false;
	bool inputs_ready = false;   // (the next frame's inputs read already: frame_inputs)
	// (Kids' files there: Version offered; else Add Virtua Fighter Kids, whose file picker answers on its own thread:
	// what it wrote is read once done is set)
	const bool kids_ready = !kids_start.data.empty() && !kids::find_files(kids_start).empty();
	struct zip_pick { std::atomic<bool> done{ false }; bool failed = false; std::vector<std::string> files; };
	std::unique_ptr<zip_pick> add_pick;
	std::string add_error;
#endif
	std::function<bool()> online_busy = [] { return g_match_board; };   // (anything online on: no switch, no Practice. Set once online play is made, below)
	// ---- Game > Customize: its screen (customise.cpp), the fighter drawn live by a hidden board of its own
	// (customise_preview.h), the looks in looks.ini ----
	customise::Host cu{ menu, look_book };
	if (looks_left_out) {
		menu.toast(looks_left_out == 1 ? std::string(tr::CU_PART_LEFT_OUT) : tr::fill(tr::CU_PARTS_LEFT_OUT, { { "n", std::to_string(looks_left_out) } }), 6);
		fprintf(stderr, "Customize: looks.ini: %d part(s) refused on their fighter, left out\n", looks_left_out);
	}
	// Looks put on or taken off without a restart: random fighters' path is on while a look's worn (or Cheats wants it),
	// switched between frames where it's safe (the attract, no player on a carrier: model2a::looks_switch_safe), the
	// main loop's (looks_due below); meanwhile a change of look is the machine's at once (set_custom_looks: worn from
	// the next pick)
	bool looks_due = false;
	auto looks_want_on = [&] { return look_book.any() || !booted_random[0].empty() || !booted_random[1].empty() || cfg.random_cpu; };
	cu.changed = [&] {
		if (!look_book.save(looks_path)) {   // (every change kept at once, as VF4's; not saved: said, the old file left as it was, tried again at the next change)
			menu.toast(std::string(tr::CU_NOT_SAVED), 4);
			fprintf(stderr, "Customize: couldn't save the looks to %s\n", looks_path.c_str());
		}
		cfg.online.look = online_look();
		if (g_match_board) return;    // (an online match's board: this player's looks are the machine's again after it)
		if (looks_want_on() == m.random_fighters_on()) { apply_looks(); looks_due = false; return; }
		// (off to on, or on to off: at the attract, now if it's there (the menu closing), else said)
		finish_async(false);   // (the game's own thread idle, as cu.fit)
		if (!looks_due && !m.looks_switch_safe()) menu.toast(tr::CU_AT_TITLE, 3);
		looks_due = true;
	};
	cu.fit = [&](const looks::Look &l, int f, int c) -> model2a::look_fit {
		if (g_match_board) return {};   // (an online match's board is the match's: nothing read from it here)
		finish_async(false);            // (the game's own thread idle: the menu holds the game meanwhile)
		return m.check_look(l, f, c);
	};
	cu.swatch = [&](int rec) { return m.outfit_colour(rec); };
	for (int k = 0; k <= vf2net::STAGES; k++) cu.stages.push_back(k);
	cu.stage_name = [](int k) -> std::string {
		return k == vf2net::STAGES ? std::string(tr::A_STAGE_DURAL) : tr::fill(tr::A_STAGE_N, { { "n", std::to_string(std::max(k, 0) + 1) } });
	};
	// (the picture: started when the Game page first opens, so it's ready, or nearly, by the time Customize is; held
	// while the screen isn't shown)
	std::unique_ptr<customise_preview::Preview> preview;
	// (a preview let go on a thread of its own, not the main loop's: its thread may still be loading or booting, and
	// joining it here stalled the game as play went on (0.6 s, VF3). Each done one joined at the next, the rest at quit,
	// before the game's own board goes)
	struct PreviewReaper {
		struct One { std::thread t; std::shared_ptr<std::atomic<bool>> done; };
		std::vector<One> going;
		void put(std::unique_ptr<customise_preview::Preview> p)
		{
			for (auto it = going.begin(); it != going.end();)
				if (it->done->load()) { it->t.join(); it = going.erase(it); } else ++it;
			// (no cap on how many are still going: waiting for the oldest here stalled the game 1.6-2.5 s when a menu was
			// opened and closed again and again (VF4's, a tester's log); each ends on its own thread)
			auto done = std::make_shared<std::atomic<bool>>(false);
			going.push_back({ std::thread([q = std::move(p), done]() mutable { q.reset(); done->store(true); }), done });
		}
		~PreviewReaper() { for (One &o : going) if (o.t.joinable()) o.t.join(); }
	} preview_reaper;
	SDL_Texture *preview_tex = nullptr;
	int preview_w = 0, preview_h = 0, preview_said = -1;
	uint64_t preview_seq = 0, preview_drawn = 0;
	std::vector<uint32_t> preview_px;
	float preview_zoom = 1, preview_mid = 0.5f;
	float preview_shown = 1, preview_middle = 0.5f;   // (Customize's: the part of the picture the box shows, the fighter's middle in it)
	// (the preview's picture drawn with the match's own render settings, as in use now: the render scale, antialiasing
	// (drawn larger and averaged down), Low's edges, the background filter; VF2_PREVIEW_SCALE a scale of its own (tests).
	// `lines`: the window's height in its own pixels)
	// Its 3D is drawn on the CPU on its own thread, whatever the match's is on: at most about 8 million pixels (VF3
	// Recomp's cap), the antialiasing lowered first, then the scale. Uncapped, a GPU player's 6x or 4x with 2x
	// antialiasing had every core drawing 9-16 million pixels a frame for a picture a few times a second.
	// And as many as the machine draws in a frame's time or so (VF3 Recomp's, 4eae9d6): the match's settings to begin
	// with; a picture taking over 40 ms, a step down (the antialiasing first, then the scale, to 1x at the least; as far
	// at once as its time says); under 22 ms, a step up again. Over or under for 0.7 s on end, and a step at most each
	// 0.7 s; one that proved too slow isn't tried again for 30 s, then 60, to 10 minutes. And up past the match's scale
	// to as many lines as the window has pixels, within the 8 million (VF1's 1651a6c): a retina window's 1,900 lines
	// want 5x, where the match's 4x (the most the scale fits a window to by itself) was shown enlarged 1.24x. It drew the match's settings
	// whatever they took: 4x in a 2560 x 1600 window 120 to 170 ms a picture on two cores here (6 to 8 a second), now
	// 1x in 18
	struct {
		int sc_m = 0, avg_m = 0, sc_top = 0, wide = 0;   // (the steps as made: the match's settings capped, the window's scale, the picture's width)
		int level = 0;
		double px = 0;                                   // (the pixels drawn at the step chosen by a picture's time: kept as near as may be when the steps change)
		uint64_t at = 0, barred[16] = {}, bar_ms[16] = {};
		uint64_t slow_from = 0, fast_from = 0;           // (since when its pictures have taken over 40 ms, under 22: 0 not so)
	} pv_fit;
	auto preview_shape = [&](float aspect, int lines) {
		const int fixed = getenv("VF2_PREVIEW_SCALE") ? std::clamp(atoi(getenv("VF2_PREVIEW_SCALE")), 1, 6) : 0;
		int avg = fixed ? 1 : aa_now(), sc = fixed ? fixed : std::max(1, m.render_scale() / avg);
		const double wide = std::max(double(model2a::WIDTH), double(aspect) * model2a::WIDTH * 0.75);   // (the board's width in arcade pixels: set_aspect's)
		auto drawn = [&](int sc, int avg) { const double s = double(sc) * double(avg); return wide * s * model2a::HEIGHT * s; };
		while (!fixed && avg > 1 && drawn(sc, avg) > 8e6) avg--;
		while (!fixed && sc > 1 && drawn(sc, avg) > 8e6) sc--;
		if (fixed) { preview->shape(aspect, sc, avg, false, m.backdrop_filter()); return; }
		int top = sc;
		while (model2a::HEIGHT * top < lines && (top + 1) * avg <= 8 && drawn(top + 1, avg) <= 8e6) top++;
		// (the steps, from 1x up: the scale to the match's, its antialiasing, the scale on to the window's)
		const int n = std::min(16, sc + (avg - 1) + (top - sc));
		auto step = [&](int i, int &s, int &a) {
			if (i < sc) s = i + 1, a = 1;
			else if (i < sc + avg - 1) s = sc, a = i - sc + 2;
			else s = sc + (i - (sc + avg - 2)), a = avg;
		};
		auto px_at = [&](int i) { int s, a; step(i, s, a); return drawn(s, a); };
		auto &f = pv_fit;
		const uint64_t now = SDL_GetTicksNS();
		if (f.sc_m != sc || f.avg_m != avg || f.sc_top != top || f.wide != int(wide)) {   // (other steps: the match's, or as many pixels as a picture's time chose)
			f.sc_m = sc, f.avg_m = avg, f.sc_top = top, f.wide = int(wide);
			f.level = sc + avg - 2;
			if (f.px > 0) { f.level = 0; while (f.level + 1 < n && px_at(f.level + 1) <= f.px * 1.05) f.level++; }
			std::fill(std::begin(f.barred), std::end(f.barred), 0);
			std::fill(std::begin(f.bar_ms), std::end(f.bar_ms), 0);
			f.at = now, f.slow_from = f.fast_from = 0;
		}
		f.level = std::clamp(f.level, 0, n - 1);
		static const double test_ms = getenv("VF2_TEST_PREVIEW_MS") ? atof(getenv("VF2_TEST_PREVIEW_MS")) : 0;   // (tests: a picture's time taken as this)
		const bool recording = rec.on || getenv("VF2_RECORD");   // (a recording's pictures wait for the preview's: the match's settings, whatever they take)
		if (recording) f.level = std::max(f.level, sc + avg - 2);
		else if (const double ms = preview->step_ms() > 0 && test_ms > 0 ? test_ms : preview->step_ms(); ms > 0 && now - f.at > 700000000ull) {
			const int was = f.level;
			// (so for 0.7 s on end: one slow picture, another program's moment, isn't the machine's speed)
			if (ms > 40) { if (!f.slow_from) f.slow_from = now; } else f.slow_from = 0;
			if (ms < 22) { if (!f.fast_from) f.fast_from = now; } else f.fast_from = 0;
			const bool slow = f.slow_from && now - f.slow_from > 700000000ull, fast = f.fast_from && now - f.fast_from > 700000000ull;
			if (slow && f.level > 0) {
				f.bar_ms[was] = f.bar_ms[was] ? std::min<uint64_t>(f.bar_ms[was] * 2, 600000) : 30000;
				f.barred[was] = now + f.bar_ms[was] * 1000000ull;
				const double p = px_at(was);
				do f.level--; while (f.level > 0 && ms * px_at(f.level) / p > 30);
			} else if (fast && f.level + 1 < n && now >= f.barred[f.level + 1]) f.level++;
			if (f.level != was) {
				f.at = now, f.px = px_at(f.level), f.slow_from = f.fast_from = 0;
				if (static const bool tl = getenv("VF2_TEST_LOG") != nullptr; tl) {
					int s, a; step(f.level, s, a);
					fprintf(stderr, "(test) preview: a picture took %.1f ms: step %d to %d of %d, %dx antialiasing %d\n", ms, was, f.level, n - 1, s, a);
				}
			}
		}
		step(f.level, sc, avg);
		preview->shape(aspect, sc, avg, m.edge_aa(), m.backdrop_filter());
	};
	auto start_preview = [&] {
		if (!vf2net::CUSTOMIZE_ON || preview || getenv("VF2_TEST_NO_PREVIEW")) return;   // (tests: the screen without its picture)
		preview = std::make_unique<customise_preview::Preview>();
		int ww = 0, wh = 0;
		SDL_GetWindowSizeInPixels(win, &ww, &wh);
		preview_shape(ww > 0 && wh > 0 ? std::clamp(float(ww) / float(wh), 4.0f / 3, 21.0f / 9) : 16.0f / 9, wh);
		preview->stage(cfg.customize_stage);
		preview->open(sound_roms);   // (the game's own set, however the player gave it: never a zip path, the player's own game has none)
		preview->hold(true);
	};
	cu.show = [&](int f, int c, int s, const looks::Look &l) { if (preview) preview->want(f, c, l, s); };
	cu.demo = [&](const std::string &script, bool opponent) { if (preview) preview->demo(script, opponent); };
	// (nearer than PICTURE_AT the 3D camera stays there and the picture's enlarged instead, the height the point of it at
	// the box's middle (0 its top, 1 its foot), so the head and the shoes are always there to be seen: VF4 Recomp's)
	cu.camera = [&](float yaw, float d, float h) {
		preview_zoom = d < customise::PICTURE_AT ? customise::PICTURE_AT / d : 1;
		preview_mid = h;
		if (preview) preview->camera(yaw, std::max(d, customise::PICTURE_AT), 0);
	};
	cu.shown = [&] { return preview_shown; };
	cu.middle = [&] { return preview_middle; };
	cu.status = [&] {
		if (!preview) return 3;
		switch (preview->state()) {
		case customise_preview::Preview::State::showing: return 2;
		case customise_preview::Preview::State::failed: return 3;
		default: return preview_seq ? 1 : 0;
		}
	};
	cu.stage_changed = [&](int k) { cfg.customize_stage = k; cfg_dirty = true; if (preview) preview->stage(k); };
	// A spinner over the picture while a change loads (VF4's: three quarters of a ring going round, the menu's yellow)
	auto draw_spinner = [](SDL_Renderer *r, float cx, float cy, float radius, float width) {
		const float start = float(SDL_GetTicks() % 1000) / 1000.0f * 6.2831853f, sweep = 6.2831853f * 0.75f, f = 0.75f;
		const float radii[4] = { radius - width - f, radius - width + f, radius - f, radius + f }, alpha[4] = { 0, 1, 1, 0 };
		constexpr int N = 96;
		std::vector<SDL_Vertex> v;
		std::vector<int> idx;
		v.reserve((N + 1) * 4);
		for (int i = 0; i <= N; i++) {
			const float u = float(i) / N, a = start + sweep * u, end = std::min(1.0f, std::min(u, 1 - u) * 20);
			for (int k = 0; k < 4; k++) v.push_back({ { cx + radii[k] * std::cos(a), cy + radii[k] * std::sin(a) }, { 0xf2 / 255.0f, 0xd1 / 255.0f, 0x4b / 255.0f, alpha[k] * end }, {} });
		}
		for (int i = 0; i < N; i++)
			for (int k = 0; k < 3; k++) { const int a = i * 4 + k, b = a + 4; idx.insert(idx.end(), { a, b, b + 1, a, b + 1, a + 1 }); }
		SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
		SDL_RenderGeometry(r, nullptr, v.data(), int(v.size()), idx.data(), int(idx.size()));
	};
	// The picture fills the window (it's made in the window's shape), the fighter's middle drawn at the #picture box's
	// (the preview's across: its camera moved so); nearer than PICTURE_AT it's enlarged, the point of it the height names
	// at the box's middle, never leaving a gap at an edge
	cu.picture = [&, draw_spinner](SDL_Renderer *r, const SDL_FRect &box) {
		preview_drawn = SDL_GetTicks();
		if (const int st = cu.status(); st != preview_said) {   // (its words: made again)
			preview_said = st;
			menu.refresh();
			// (tests, tools/launchtest.sh: the preview's first picture, or none, said; the game then quits)
			if ((st == 2 || st == 3) && getenv("VF2_TEST_PREVIEW")) {
				fprintf(stderr, "customize: %s\n", st == 2 ? "the preview shows its first picture" : "no preview");
				running = false;
			}
		}
		if (!preview) return;
		preview->hold(false);
		if (rec.on || getenv("VF2_RECORD")) { preview->paced(true); preview->tick(); cu.paced_dt = 1.0f / float(rec.hz); }   // (a recording: the showroom a frame a picture)
		int ow = 0, oh = 0;
		SDL_GetCurrentRenderOutputSize(r, &ow, &oh);
		const SDL_FRect whole{ 0, 0, float(ow), float(oh) };
		const float fx = box.x + box.w / 2, fy = box.y + box.h / 2;   // (where the fighter's shown)
		if (ow > 0 && oh > 0) {
			preview_shape(std::clamp(float(ow) / float(oh), 4.0f / 3, 21.0f / 9), oh);
			const float ay = std::clamp((whole.h / 2 - fy) / (whole.h / 2), -0.9f, 0.9f);
			preview->across(std::clamp((fx - whole.w / 2) / (whole.w / 2), -0.9f, 0.9f), ay);
			preview_shown = box.h / whole.h, preview_middle = (1 - ay) / 2;   // (Customize's views: the box's share of the picture, the fighter's middle in it)
		}
		int w = 0, h = 0;
		bool fresh = preview->picture(preview_px, w, h, preview_seq);
		if (!fresh && !preview_tex && preview_w > 0 && preview_px.size() == size_t(preview_w) * size_t(preview_h))
			fresh = true, w = preview_w, h = preview_h;   // (its texture let go (a device reset, textures_lost): the last picture put in again)
		if (static const bool tl = getenv("VF2_TEST_LOG") != nullptr; tl && fresh) {   // (tests: its pictures a second)
			static uint64_t t0 = SDL_GetTicksNS();
			static int n = 0;
			n++;
			if (const uint64_t now = SDL_GetTicksNS(); now - t0 >= 2000000000ull) { fprintf(stderr, "(test) preview: %.1f pictures a second (%dx%d), %.1f ms each\n", n * 1e9 / double(now - t0), w, h, preview->step_ms()); t0 = now, n = 0; }
		}
		if (fresh) {
			if (!preview_tex || w != preview_w || h != preview_h) {
				if (preview_tex) SDL_DestroyTexture(preview_tex);
				preview_tex = SDL_CreateTexture(r, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
				SDL_SetTextureScaleMode(preview_tex, SDL_SCALEMODE_LINEAR);
				preview_w = w;
				preview_h = h;
			}
			if (preview_tex) SDL_UpdateTexture(preview_tex, nullptr, preview_px.data(), w * 4);
		}
		const int st = cu.status();
		const float spin_r = box.h * 0.045f, spin_w = std::max(3.0f, box.h * 0.008f);
		if (!preview_tex) {   // (the first boot: a spinner over "Getting the fighter ready", on the screen's dark)
			SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
			SDL_SetRenderDrawColor(r, 11, 16, 38, 255);
			SDL_RenderFillRect(r, &whole);
			if (st < 2) draw_spinner(r, fx, box.y + box.h * 0.43f, spin_r, spin_w);
			return;
		}
		// (nearer than PICTURE_AT: the picture enlarged z times, its point at the box's middle at the height asked for, never
		// a gap at an edge; drawn so by the preview's board at the render scale (Preview::zoom: as sharp as a fight's), the
		// picture shown as it comes, the window's size)
		const float z = preview_zoom, dw = whole.w * z, dh = whole.h * z;
		float dx = fx - fx * z, dy = fy - preview_mid * dh;
		if (static const bool tl = getenv("VF2_TEST_LOG") != nullptr; tl) {   // (tests: Customize's views as drawn)
			static float said = -1, said_z = -1;
			if (said != preview_mid || said_z != preview_zoom) {
				said = preview_mid, said_z = preview_zoom;
				fprintf(stderr, "(test) picture: box %.0f,%.0f %.0fx%.0f zoom %.2f mid %.3f shown %.3f middle %.3f dh %.0f dy %.0f\n", box.x, box.y, box.w, box.h,
				        preview_zoom, preview_mid, preview_shown, preview_middle, dh, std::clamp(dy, whole.h - dh, 0.0f));
			}
		}
		dx = std::clamp(dx, whole.w - dw, 0.0f);
		dy = std::clamp(dy, whole.h - dh, 0.0f);
		// (the point the enlargement holds still: dx + z p = p, a share of the picture's width and height)
		if (z > 1.0001f) preview->zoom(z, dx / (1 - z) / whole.w, dy / (1 - z) / whole.h);
		else preview->zoom(1, 0.5f, 0.5f);
		SDL_RenderTexture(r, preview_tex, nullptr, &whole);
		// the panel's dark over the picture's left (VF1's fade: #070b1c at 0.8 to 400dp, then out over 700dp on a smoothstep,
		// no line where it starts or stops) and the footer's shade (150dp, clear to 0.94), drawn here as vertex colours:
		// every renderer draws those alike (SDL's software one drew neither as an RML image or gradient)
		{
			const float dp = box.x / 640.0f;   // (the box's left is 640dp)
			std::vector<SDL_Vertex> v;
			std::vector<int> idx;
			auto quad = [&](float x0, float y0, float x1, float y1, float a0, float a1, bool across) {
				const int b = int(v.size());
				const SDL_FColor c0{ 7 / 255.0f, 11 / 255.0f, 28 / 255.0f, a0 }, c1{ 7 / 255.0f, 11 / 255.0f, 28 / 255.0f, a1 };
				v.push_back({ { x0, y0 }, c0, {} });
				v.push_back({ { x1, y0 }, across ? c1 : c0, {} });
				v.push_back({ { x1, y1 }, c1, {} });
				v.push_back({ { x0, y1 }, across ? c0 : c1, {} });
				idx.insert(idx.end(), { b, b + 1, b + 2, b, b + 2, b + 3 });
			};
			quad(0, 0, 400 * dp, whole.h, 0.8f, 0.8f, true);
			constexpr int N = 28;
			for (int i = 0; i < N; i++) {
				auto a = [](float t) { return 0.8f * (1 - t * t * (3 - 2 * t)); };
				const float t0 = float(i) / N, t1 = float(i + 1) / N;
				quad((400 + 700 * t0) * dp, 0, (400 + 700 * t1) * dp, whole.h, a(t0), a(t1), true);
			}
			quad(0, whole.h - 150 * dp, whole.w, whole.h, 0, 0.94f, false);
			SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
			SDL_RenderGeometry(r, nullptr, v.data(), int(v.size()), idx.data(), int(idx.size()));
		}
		if (st < 2) {   // (a change on its way: the last picture dimmed lightly, a spinner over it, so it never looks stuck)
			SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
			SDL_SetRenderDrawColor(r, 6, 10, 24, 70);
			SDL_RenderFillRect(r, &whole);
			draw_spinner(r, fx, fy, spin_r, spin_w);
		}
	};
	auto open_customise = [&] {
		if (!vf2net::CUSTOMIZE_ON) return;
		if (!online_busy()) start_preview();   // (never while online: its board would be let go again at once)
		cu.stage = cfg.customize_stage;
		preview_said = -1;
		menu.push(customise::page(cu));
	};
	auto game_page = [&] {
		menu_page p{ tr::P_GAME, "", {} };
		if (!online_busy()) start_preview();   // (Customize's fighter booted unseen, nearly ready when it's chosen)
		p.items.push_back({ tr::G_LANGUAGE, tr::G_LANGUAGE_HELP,
			[&] {
				const tr::choice c = language_choice();
				return c.automatic() ? tr::fill(tr::LANG_AUTO_IS, { { "lang", tr::info(tr::system()).name } }) : tr::choice_name(c);
			},
			[&](int d) { set_language(tr::step(language_choice(), d)); } });
		p.items.push_back({ tr::G_PLAY_STYLE, tr::G_PLAY_STYLE_HELP,
			[&] { return std::string(cfg.arcade ? tr::G_ARCADE : tr::G_PC); },
			[&](int) {
				cfg.arcade = !cfg.arcade; g_pc_mode = !cfg.arcade; cfg_dirty = true;
				apply_play_style();
				reset_game();   // (boot gives the coin setting to the style now in use)
			} });
		for (int pl = 0; vf2net::CUSTOMIZE_ON && pl < 2; pl++)   // (whose saved looks each player wears)
			p.items.push_back({ pl ? tr::G_LOOKS_P2 : tr::G_LOOKS_P1, tr::G_LOOKS_HELP,
				[&, pl] { return look_book.profiles[size_t(look_book.player[size_t(pl)])].name; },
				[&, pl](int d) {
					look_book.player[size_t(pl)] = (look_book.player[size_t(pl)] + d + looks::PROFILES) % looks::PROFILES;
					cu.changed();
				} });
		p.items.push_back({ tr::G_RESET, tr::G_RESET_HELP,
			{}, {}, [&] { reset_game(); } });
		p.items.push_back({ tr::G_LOG, tr::G_LOG_HELP,
			[&] { return on_off(cfg.log); }, [&](int) { cfg.log = !cfg.log; cfg_dirty = true; }, [&] { cfg.log = !cfg.log; cfg_dirty = true; } });
		if (update_check::AVAILABLE) {   // (Off: no request at all; the main page's line gone at once, the pages made again as a language change's)
			auto flip = [&] { cfg.update_check = !cfg.update_check; cfg_dirty = true; if (menus_relabelled) menus_relabelled(); };
			p.items.push_back({ tr::G_UPDATES, tr::G_UPDATES_HELP, [&] { return on_off(cfg.update_check); }, [flip](int) { flip(); }, flip });
		}
#ifdef VF2_KIDS
		// Version: the other game, Virtua Fighter Kids (its files there), asked first: the switch starts the program
		// again in it. Not with anything online on. Without its files: Add Virtua Fighter Kids, which asks for them
		if (kids_ready) {
			auto ask = [&] {
				if (online_busy()) { menu.toast(tr::G_SWITCH_NOT_ONLINE); return; }
				menu_page q{ tr::fill(tr::G_SWITCH_Q, { { "game", "Virtua Fighter Kids" } }), "", {} };
				q.items.push_back({ tr::G_SWITCH_RESTART, tr::fill(tr::G_SWITCH_RESTART_HELP, { { "game", "Virtua Fighter Kids" } }), {}, {},
					[&] {
						cfg.game = "kids";
						cfg_dirty = true;
						fprintf(stderr, "Game > Version: Virtua Fighter Kids, the game starts again\n");
						restart = true;
						running = false;
					} });
				q.items.push_back({ tr::CANCEL, tr::fill(tr::G_STAY_IN, { { "game", "Virtua Fighter 2" } }), {}, {}, [&] { menu.pop(); } });
				q.start = 1;   // (Cancel: a press too many changes nothing)
				menu.push(q);
			};
			p.items.push_back({ tr::G_VERSION, tr::G_VERSION_HELP, [] { return std::string("Virtua Fighter 2"); }, [ask](int) { ask(); }, ask });
			// (its name under it, always there: the row alone read as this program's version (AdriM1985, #48))
			p.items.back().below = [] { return tr::fill(tr::G_SWITCH_Q, { { "game", "Virtua Fighter Kids" } }); };
			p.items.back().good = [] { return true; };   // (not a mistake's red)
		} else if (!kids_start.data.empty()) {
			p.items.push_back({ tr::G_ADD_KIDS, tr::G_ADD_KIDS_HELP,
				[&] { return add_pick ? std::string(tr::G_CHOOSING) : std::string("vfkids.zip"); }, {},
				[&] {
					if (add_pick) return;
					if (online_busy()) { menu.toast(tr::G_SWITCH_NOT_ONLINE); return; }
					add_error.clear();
					add_pick = std::make_unique<zip_pick>();
					static std::string filter_name;   // (kept: the dialog reads it later)
					filter_name = tr::G_ZIP_FILTER;
					static SDL_DialogFileFilter filters[] = { { "", "zip" } };
					filters[0].name = filter_name.c_str();
					SDL_ShowOpenFileDialog([](void *ud, const char *const *list, int) {
						auto *c = static_cast<zip_pick *>(ud);
						if (!list) c->failed = true;
						else for (; *list; list++) c->files.push_back(*list);
						c->done.store(true, std::memory_order_release);
					}, add_pick.get(), win, filters, 1, nullptr, true);   // (both zips at once, or vfkids.zip with stvbios.zip beside it)
				} });
			p.items.back().below = [&] { return add_error; };   // (why the last try didn't add it: under the row, whole)
		}
#endif
		p.items.push_back(back_item());
		return p;
	};
	// ---- the arcade's own settings (test mode's GAME ASSIGNMENT): the game reads them as it
	// starts, so closing the menu after changing one restarts it (only if something is different) ----
	using ga = model2a::game_assignment;
	constexpr int N_ASSIGN = 7;
	static_assert(std::tuple_size_v<decltype(assign_before)::value_type> == N_ASSIGN + 5);
	auto assignments_now = [&] {
		std::array<int, N_ASSIGN + 5> v;
		for (int i = 0; i < N_ASSIGN; i++) v[i] = m.assignment(ga(i));
		v[N_ASSIGN] = cfg.ring;
		v[N_ASSIGN + 1] = cfg.secret;   // (Cheats: the select sets the fighter as it opens, so it restarts too)
		v[N_ASSIGN + 2] = cfg.random_cpu;   // (and the random fighters: each player's, Random opponents)
		v[N_ASSIGN + 3] = int(std::hash<std::string>{}(cfg.random_player[0] + "/" + cfg.random_player[1]));
		v[N_ASSIGN + 4] = cfg.debug_mode;   // (Debug mode: off, the game as ever from its start)
		return v;
	};
	auto arcade_page = [&] {
		if (!assign_before) assign_before = assignments_now();
		menu_page p{ tr::P_ARCADE, "", {} };   // always in view
		auto choice = [&](tr::text label, tr::text help, ga a, std::function<std::string(int)> name) {
			p.items.push_back({ label, help,
				[&m, a, name] { int v = m.assignment(a); return v < 0 ? std::string("-") : name(v); },
				[&m, a](int d) { int v = m.assignment(a); if (v >= 0) m.set_assignment(a, v + d); } });
		};
		static const tr::text DIFFICULTY[] = { tr::A_EASY, tr::A_NORMAL, tr::A_HARD, tr::A_HARDEST };
		choice(tr::A_DIFFICULTY, tr::A_DIFFICULTY_HELP, ga::difficulty, [](int v) { return std::string(DIFFICULTY[v]); });
		static const int RINGS[] = { 0, 1300, 1400, 1500, 1600 };   // the arcade's widths (STAGE WIDTH)
		static const tr::text RING_NAMES[] = { tr::A_RING_DEFAULT, tr::A_RING_SMALL, tr::A_RING_MEDIUM, tr::A_RING_LARGE, tr::A_RING_XL };
		p.items.push_back({ tr::A_RING, tr::A_RING_HELP,
			[&] { return std::string(RING_NAMES[std::find(std::begin(RINGS), std::end(RINGS), cfg.ring) - std::begin(RINGS)]); },
			[&](int d) {
				int i = int(std::find(std::begin(RINGS), std::end(RINGS), cfg.ring) - std::begin(RINGS));
				cfg.ring = RINGS[std::clamp(i + d, 0, int(std::size(RINGS)) - 1)];
				cfg_dirty = true;
				m.set_ring_width(cfg.ring);
			} });
		choice(tr::A_ROUNDS_CPU, tr::A_ROUNDS_CPU_HELP, ga::match_1p, [](int v) { return std::to_string(v); });
		choice(tr::A_ROUNDS_VS, tr::A_ROUNDS_VS_HELP, ga::match_vs, [](int v) { return std::to_string(v); });
		choice(tr::A_CONTINUE, tr::A_CONTINUE_HELP, ga::continues, [&](int v) { return on_off(v); });
		choice(tr::A_DEMO_SOUND, tr::A_DEMO_SOUND_HELP, ga::advertise_sound, [&](int v) { return on_off(v); });
		choice(tr::A_AFTER_VS, tr::A_AFTER_VS_HELP, ga::vs_finish, [](int v) { return std::string(v ? tr::A_BOTH_STOP : tr::A_WINNER_ON); });
		choice(tr::A_VERSION, tr::A_VERSION_HELP, ga::version, [](int v) { return v ? std::string("2.1") : std::string(tr::A_ORIGINAL); });
		// (Stage select, issue #33: offline only, an online match's board never; no restart, from the next Start)
		p.items.push_back({ tr::A_STAGE_SELECT, tr::A_STAGE_SELECT_HELP,
			[&] { return cfg.stage < 0 ? std::string(tr::OFF) : cfg.stage == vf2net::STAGES ? std::string(tr::A_STAGE_DURAL) : tr::fill(tr::A_STAGE_N, { { "n", std::to_string(cfg.stage + 1) } }); },
			[&](int d) { const int v = std::clamp(cfg.stage + d, -1, vf2net::STAGES); cfg.stage = v == 0 ? (d > 0 ? 1 : -1) : v; cfg_dirty = true; } });   // (Stage 1 is Off's)
		// (Debug mode: Cheats' before, settings.ini's debug_mode key as it was; offline only, never on a match's board)
		p.items.push_back({ tr::A_DEBUG, tr::A_DEBUG_HELP,
			[&] { return on_off(cfg.debug_mode); },
			[&](int) { cfg.debug_mode = !cfg.debug_mode; cfg_dirty = true; } });   // (applied as the game restarts)
		p.items.push_back({ tr::A_SERVICE, tr::A_SERVICE_HELP,
			{}, {}, [&] { menu.close(); paused = false; g_test_pending = true; } });
		p.items.push_back(back_item());
		return p;
	};
	// ---- cheats: each player's fighter (random fighters), Random opponents, the secret characters (in Akira's place) ----
	// A fighter's rows, Cheats' and Practice's: its kind (Normal, Random, Seed), and under it, when it's Seed, a row of its
	// own for the seed (typed right in it, a mistake said under it). Its state: typing a seed in it, what was typed, a
	// mistake; where the page put the rows (to make it again with the same one selected)
	struct seed_entry { bool typing = false, pending = false; std::string typed; tr::line error; };   // (pending: Seed chosen, none typed yet: plays as Random)
	struct fighter_rows {
		std::string *setting = nullptr, *named = nullptr;   // (cfg's: random_player's forms, "" Normal, "*" Random, a seed; the last seed)
		tr::text label, help, seed_help;
		seed_entry st;
		int row = 0, sub = -1;
		std::function<void(int)> rebuild;              // (the page made again, this row selected)
		std::function<void()> changed;                 // (after the setting's changed)
		std::function<std::string()> in_use;           // (Random: the seed of the fighter playing now, offered first by Seed and said under the row; "" none)
		std::function<void(std::vector<menu_item> &)> normal_rows;   // (Normal: rows of its own under it; none)
	};
	static const tr::text KINDS[] = { tr::FIGHTER_NORMAL, tr::FIGHTER_RANDOM, tr::FIGHTER_SEED };
	auto add_fighter_rows = [&](std::vector<menu_item> &items, std::shared_ptr<fighter_rows> fr) {
		seed_entry *const st = &fr->st;
		auto kind = [fr] { const std::string &v = *fr->setting; return fr->st.typing || fr->st.pending ? 2 : v.empty() ? 0 : v == "*" ? 1 : 2; };
		auto set_kind = [fr](const std::string &v) { *fr->setting = v; if (v != "" && v != "*") *fr->named = v; if (fr->changed) fr->changed(); };
		auto entry = std::make_shared<std::function<bool(const SDL_Event &)>>();
		auto start_typing = [&, fr, st, entry] {
			st->typing = true; st->typed.clear(); st->error.clear();
			fr->rebuild(fr->sub >= 0 ? fr->sub : fr->row);
			menu.capture(tr::SEED_HINT, *entry, [fr, st] { st->typing = false; st->error.clear(); fr->rebuild(fr->row); });
		};
		*entry = [&, fr, st, set_kind](const SDL_Event &e) {
			bool enter = false;
			if (e.type == SDL_EVENT_KEY_DOWN) {
				const SDL_Scancode sc = e.key.scancode;
				SDL_Keycode k = e.key.key;   // (the letter on the key, the keyboard's layout: AZERTY's A is the scancode's Q)
				if (k == SDLK_UNKNOWN && sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z) k = SDLK_A + (sc - SDL_SCANCODE_A);   // (none given: by its place)
				if (k >= SDLK_A && k <= SDLK_Z) { if (st->typed.size() < 12) st->typed += char('A' + (k - SDLK_A)); }
				else if (sc == SDL_SCANCODE_BACKSPACE) { if (!st->typed.empty()) st->typed.pop_back(); }
				else if (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER) enter = true;
				else return false;
			} else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
				std::string &t = st->typed;
				auto turn = [&](int d) { if (t.empty()) t.push_back('A'); else t.back() = char('A' + ((t.back() - 'A' + d) % 26 + 26) % 26); };
				switch (e.gbutton.button) {
				case SDL_GAMEPAD_BUTTON_EAST: st->typing = false; st->error.clear(); fr->rebuild(fr->row); return true;   // (B: as it was)
				case SDL_GAMEPAD_BUTTON_SOUTH: enter = true; break;
				case SDL_GAMEPAD_BUTTON_DPAD_UP: turn(+1); break;
				case SDL_GAMEPAD_BUTTON_DPAD_DOWN: turn(-1); break;
				case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: if (t.size() < 12) t.push_back(t.empty() ? 'A' : t.back()); break;
				case SDL_GAMEPAD_BUTTON_DPAD_LEFT: if (!t.empty()) t.pop_back(); break;
				default: return false;
				}
			} else
				return false;
			st->error.clear();
			if (enter) {
				if (st->typed.empty()) st->error = tr::SEED_TYPE_ONE;
				else if (!m.random_fighter_names().count(st->typed)) st->error = tr::line(tr::SEED_NONE, { { "seed", st->typed } });
				else { set_kind(st->typed); st->typing = st->pending = false; fr->rebuild(fr->sub >= 0 ? fr->sub : fr->row); return true; }
			}
			menu.refresh();
			return false;
		};
		fr->row = int(items.size());
		menu_item kr{ fr->label, fr->help,
			[fr, kind] { return std::string(KINDS[kind()]); },
			[&, fr, st, set_kind, kind](int d) {
				const int k = (kind() + d + 3) % 3;
				st->typing = st->pending = false; st->error.clear();
				const std::string now = fr->in_use ? fr->in_use() : std::string();   // (Seed: the fighter playing now first, then the last seed)
				if (k == 0) set_kind("");
				else if (k == 1) set_kind("*");
				else if (!now.empty() && m.random_fighter_names().count(now)) set_kind(now);
				else if (!fr->named->empty() && m.random_fighter_names().count(*fr->named)) set_kind(*fr->named);
				else { st->pending = true; set_kind("*"); }   // (no seed yet: Random until one is typed in its row)
				fr->rebuild(fr->row);
			},
			{}, false,
			[fr, st, set_kind] { st->typing = st->pending = false; set_kind(""); fr->rebuild(fr->row); } };
		if (fr->in_use) {   // (Random: the seed playing now said under it, to be typed again later)
			kr.below = [fr, kind] { const std::string n = kind() == 1 ? fr->in_use() : std::string(); return n.empty() ? n : tr::fill(tr::PR_SEED_NOW, { { "seed", n } }); };
			kr.good = [] { return true; };
		}
		items.push_back(kr);
		fr->sub = -1;
		if (kind() == 0 && fr->normal_rows) fr->normal_rows(items);
		if (kind() == 2) {
			fr->sub = int(items.size());
			menu_item it{ tr::FIGHTER_SEED, fr->seed_help,
				[fr, st] { return st->typing ? st->typed + "_" : st->pending ? std::string(tr::SEED_PENDING) : *fr->setting; },
				{}, start_typing };
			it.below = [st] { return st->typing ? st->error.str() : std::string(); };
			it.sub = true;
			items.push_back(it);
		}
	};
	std::function<menu_page()> cheats_page;
	std::shared_ptr<fighter_rows> cheat_rows[2];
	for (int pl = 0; pl < 2; pl++) {
		auto fr = cheat_rows[pl] = std::make_shared<fighter_rows>();
		fr->setting = &cfg.random_player[pl]; fr->named = &cfg.random_named[pl];
		fr->label = pl ? tr::C_P2_FIGHTER : tr::C_P1_FIGHTER; fr->help = tr::C_FIGHTER_HELP; fr->seed_help = tr::C_SEED_HELP;
		fr->rebuild = [&](int sel) { menu_page pg = cheats_page(); menu.replace(std::move(pg), sel); };
		fr->changed = [&] { cfg_dirty = true; };
	}
	// Fight switches: a page of its own, as VF1's (Infinite energy, One-hit KO, No time limit, Ring). None restarts the
	// game: each is written into the fight's RAM before each frame, offline only (an online match's board never)
	auto fight_page = [&] {
		menu_page p{ tr::C_FIGHT_SWITCHES, "", {} };
		static const tr::text WHO[] = { tr::OFF, tr::P_PLAYER_1, tr::P_PLAYER_2, tr::C_BOTH };
		p.items.push_back({ tr::C_INFINITE, tr::C_INFINITE_HELP,
			[&] { return std::string(WHO[cfg.infinite_energy]); },
			[&](int d) { cfg.infinite_energy = wrap(cfg.infinite_energy + d, 4); cfg_dirty = true; } });
		p.items.push_back({ tr::C_ONE_HIT, tr::C_ONE_HIT_HELP,
			[&] { return on_off(cfg.one_hit_ko); },
			[&](int) { cfg.one_hit_ko = !cfg.one_hit_ko; cfg_dirty = true; } });
		p.items.push_back({ tr::C_NO_TIME, tr::C_NO_TIME_HELP,
			[&] { return on_off(cfg.no_time_limit); },
			[&](int) { cfg.no_time_limit = !cfg.no_time_limit; cfg_dirty = true; } });
		static const tr::text RING[] = { tr::C_RING_NORMAL, tr::C_RING_TINY, tr::C_RING_HUGE };
		p.items.push_back({ tr::C_RING, tr::C_RING_HELP,
			[&] { return std::string(RING[cfg.ring_cheat]); },
			[&](int d) { cfg.ring_cheat = wrap(cfg.ring_cheat + d, 3); cfg_dirty = true; } });
		static const tr::text BIRD[] = { tr::C_BIRD_CLASSIC, tr::C_BIRD_EASY, tr::C_BIRD_ALWAYS };
		p.items.push_back({ tr::C_BIRD, tr::C_BIRD_HELP,
			[&] { return std::string(BIRD[cfg.jacky_bird]); },
			[&](int d) { cfg.jacky_bird = wrap(cfg.jacky_bird + d, 3); cfg_dirty = true; } });
		p.items.push_back({ tr::C_KAGE_MASK, tr::C_KAGE_MASK_HELP,
			[&] { return on_off(cfg.kage_mask); },
			[&](int) { cfg.kage_mask = !cfg.kage_mask; cfg_dirty = true; } });
		p.items.push_back(back_item());
		return p;
	};
	cheats_page = [&] {
		if (!assign_before) assign_before = assignments_now();
		menu_page p{ tr::P_CHEATS_PAGE, "", {} };
		auto heading = [&](tr::text t) { menu_item h{ t, "", {}, {}, {}, true }; h.heading = true; p.items.push_back(h); };
		heading(tr::C_FIGHTERS);
		// Each player's fighter (Normal, Random, Seed), and under it, when it's Seed, a row of its own for the seed
		// (typed right in it, a mistake said under it). Anything but Normal is picked for that player at the select
		for (int pl = 0; pl < 2; pl++) add_fighter_rows(p.items, cheat_rows[pl]);
		p.items.push_back({ tr::C_RANDOM_CPU, tr::C_RANDOM_CPU_HELP,
			[&] { return on_off(cfg.random_cpu); },
			[&](int) { cfg.random_cpu = !cfg.random_cpu; cfg_dirty = true; } });   // (applied as the game restarts)
		heading(tr::C_FIGHT_HEAD);
		p.items.push_back({ tr::C_FIGHT_SWITCHES, listed({ tr::C_INFINITE, tr::C_ONE_HIT, tr::C_NO_TIME, tr::C_RING, tr::C_BIRD, tr::C_KAGE_MASK }),
			[&] { return on_off(cfg.infinite_energy || cfg.one_hit_ko || cfg.no_time_limit || cfg.ring_cheat || cfg.jacky_bird || cfg.kage_mask); },
			{}, [&] { menu.push(fight_page()); } }); p.items.back().opens = true;
		heading(tr::C_SECRET_HEAD);
		static const int SECRET[] = { 0, 9, 11, 12 };
		static const char *SECRET_NAMES[] = { "Off", "Dural", "MUE", "KOJAC" };   // (the fighters' names as they are; Off the language's)
		p.items.push_back({ tr::C_SECRET, tr::C_SECRET_HELP,
			[&] { const auto i = std::find(std::begin(SECRET), std::end(SECRET), cfg.secret) - std::begin(SECRET); return i ? std::string(SECRET_NAMES[i]) : std::string(tr::OFF); },
			[&](int d) {
				const int i = int(std::find(std::begin(SECRET), std::end(SECRET), cfg.secret) - std::begin(SECRET));
				const int n = int(std::size(SECRET));
				cfg.secret = SECRET[(i + d + n) % n];
				cfg_dirty = true;   // (applied as the game restarts: boot)
			} });
		p.items.push_back(back_item());
		return p;
	};
	// ---- controls: per player, keys and pad buttons, and which pad ----
	// The controls' names in the language on (CONTROL_NAMES: the log's and the settings' English), and a pad button's
	auto control_name = [](int a) -> std::string {
		static const tr::text names[C_COUNT] = { tr::CTL_UP, tr::CTL_DOWN, tr::CTL_LEFT, tr::CTL_RIGHT, tr::CTL_GUARD, tr::CTL_PUNCH, tr::CTL_KICK,
			tr::CTL_GUARD_PUNCH, tr::CTL_PUNCH_KICK, tr::CTL_GUARD_KICK, tr::CTL_ALL_THREE, tr::CTL_START, tr::CTL_COIN, tr::CTL_MENU };
		return a >= 0 && a < C_COUNT ? std::string(names[a]) : std::string();
	};
	auto pad_label = [](int code) -> std::string {   // (the buttons' printed names as they are: A, B, LB, Start, View)
		switch (code) {
		case SDL_GAMEPAD_BUTTON_LEFT_STICK: return tr::PAD_LEFT_STICK;
		case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return tr::PAD_RIGHT_STICK;
		case SDL_GAMEPAD_BUTTON_TOUCHPAD: return tr::PAD_TOUCHPAD;
		case SDL_GAMEPAD_BUTTON_DPAD_UP: return tr::PAD_DPAD_UP;
		case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return tr::PAD_DPAD_DOWN;
		case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return tr::PAD_DPAD_LEFT;
		case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return tr::PAD_DPAD_RIGHT;
		default: return player_controls::pad_label(code);
		}
	};
	auto key_name = [](SDL_Scancode k) {
		if (!k) return std::string("-");
		const char *n = SDL_GetScancodeName(k);   // (the keys' own names, as they're printed: not translated)
		return n && *n ? std::string(n) : tr::fill(tr::CTL_KEY_N, { { "n", std::to_string(int(k)) } });
	};
	auto pad_name = [&](int p) {
		const std::string &c = cfg.ctl[p].pad_choice;
		const char *nm = pads[p] ? SDL_GetGamepadName(pads[p]) : nullptr;
		std::string now = pads[p] ? (nm && *nm ? nm : tr::CTL_GAMEPAD.c_str()) : "";
		if (c == "none") return std::string(tr::CTL_NONE);
		if (c == "auto") return now.empty() ? std::string(tr::CTL_ANY_PAD_NONE) : tr::fill(tr::CTL_ANY_PAD, { { "pad", now } });
		return now.empty() ? std::string(tr::CTL_CHOSEN_PAD_GONE) : now;
	};
	// the pad choices: any free pad, each connected pad, none
	auto cycle_pad = [&](int p, int d) {
		std::vector<std::string> opts = { "auto" };
		int n = 0;
		SDL_JoystickID *ids = SDL_GetGamepads(&n);
		for (int i = 0; i < n; i++) opts.push_back(guid_of(ids[i]));
		SDL_free(ids);
		opts.push_back("none");
		auto it = std::find(opts.begin(), opts.end(), cfg.ctl[p].pad_choice);
		int i = it == opts.end() ? 0 : int(it - opts.begin());
		cfg.ctl[p].pad_choice = opts[wrap(i + d, int(opts.size()))];
		// a pad chosen by one player is no longer the other's
		if (cfg.ctl[p].pad_choice != "auto" && cfg.ctl[p].pad_choice != "none" && cfg.ctl[1 - p].pad_choice == cfg.ctl[p].pad_choice)
			cfg.ctl[1 - p].pad_choice = "auto";
		cfg_dirty = true;
		open_pads();
	};
	// (slot 0 a control's key or button, 1 its second: Controls > Second keys, Second pad buttons)
	auto key_of = [&](int p, int slot, int a) -> SDL_Scancode & { return slot ? cfg.ctl[p].key2[a] : cfg.ctl[p].key[a]; };
	auto pad_of = [&](int p, int slot, int a) -> int & { return slot ? cfg.ctl[p].pad2[a] : cfg.ctl[p].pad[a]; };
	// A player's keys: the directions, the buttons, Start, Coin and Menu; the four combinations (Guard + Punch and
	// the rest) on a page of their own from it, Button combinations (14 rows and Back were more than a page's 14)
	std::function<menu_page(int, int, bool)> keys_page = [&](int p, int slot, bool combos) {
		menu_page pg{ combos ? tr::CTL_COMBOS : slot ? (p ? tr::P_P2_KEYBOARD2 : tr::P_P1_KEYBOARD2) : (p ? tr::P_P2_KEYBOARD : tr::P_P1_KEYBOARD), "", {} };
		for (int a = 0; a < C_COUNT; a++) {
			const bool combo = a >= C_GUARD_PUNCH && a <= C_ALL_THREE;
			if (!combos && a == C_GUARD_PUNCH)
				pg.items.push_back({ tr::CTL_COMBOS, tr::fill(tr::CTL_COMBOS_HELP, { { "list", listed({ control_name(C_GUARD_PUNCH), control_name(C_PUNCH_KICK), control_name(C_GUARD_KICK), control_name(C_ALL_THREE) }) } }),
					{}, {}, [&, p, slot] { menu.push(keys_page(p, slot, true)); } });
			if (combo != combos) continue;
			pg.items.push_back({ control_name(a), a == C_COIN ? tr::CTL_KEY_HELP_COIN : a == C_MENU ? tr::CTL_KEY_HELP_MENU : tr::CTL_KEY_HELP,
				[&, p, slot, a] { return key_name(key_of(p, slot, a)); }, {},
				[&, p, slot, a] {
					menu.capture(tr::fill(p ? tr::CTL_PRESS_KEY_P2 : tr::CTL_PRESS_KEY_P1, { { "control", control_name(a) } }),
						[&, p, slot, a](const SDL_Event &e) {
							if (e.type != SDL_EVENT_KEY_DOWN) return false;
							const SDL_Scancode k = e.key.scancode == SDL_SCANCODE_BACKSPACE || e.key.scancode == SDL_SCANCODE_DELETE ? SDL_SCANCODE_UNKNOWN : e.key.scancode;
							// the game's own keys (pause, reset, the menu's shortcuts, the cabinet's coin and
							// test buttons) stay theirs: wait for another key
							static const SDL_Scancode RESERVED[] = { SDL_SCANCODE_P, SDL_SCANCODE_TAB, SDL_SCANCODE_F3, SDL_SCANCODE_F4,
								SDL_SCANCODE_F5, SDL_SCANCODE_F6, SDL_SCANCODE_F9, SDL_SCANCODE_F11, SDL_SCANCODE_F12 };
							for (SDL_Scancode r : RESERVED) if (k == r) return false;
							for (const auto &sk : SYS_KEYS) if (k == sk.key) return false;
							// a key does one thing: take it off whatever had it
							if (k) for (auto &c : cfg.ctl) { for (auto &x : c.key) if (x == k) x = SDL_SCANCODE_UNKNOWN; for (auto &x : c.key2) if (x == k) x = SDL_SCANCODE_UNKNOWN; }   // (first or second)
							key_of(p, slot, a) = k;
							cfg_dirty = true;
							return true;
						});
				}, false, [&, p, slot, a] { key_of(p, slot, a) = SDL_SCANCODE_UNKNOWN; cfg_dirty = true; } });
		}
		pg.items.push_back(back_item());
		return pg;
	};
	auto pad_buttons_page = [&](int p, int slot) {
		menu_page pg{ slot ? (p ? tr::P_P2_PAD2 : tr::P_P1_PAD2) : (p ? tr::P_P2_PAD : tr::P_P1_PAD), "", {} };
		for (int a = C_GUARD; a < C_COUNT; a++)
			pg.items.push_back({ control_name(a), a == C_COIN ? tr::CTL_PADB_HELP_COIN : a == C_MENU ? tr::CTL_PADB_HELP_MENU : tr::CTL_PADB_HELP,
				[&, p, slot, a] { return pad_label(pad_of(p, slot, a)); }, {},
				[&, p, slot, a] {
					menu.capture(tr::fill(a >= C_COIN && !slot ? (p ? tr::CTL_PRESS_PAD_P2 : tr::CTL_PRESS_PAD_P1) : (p ? tr::CTL_PRESS_PAD_VIEW_P2 : tr::CTL_PRESS_PAD_VIEW_P1), { { "control", control_name(a) } }),
						[&, p, slot, a](const SDL_Event &e) {
							int code = PAD_NONE;
							if (e.type == SDL_EVENT_KEY_DOWN) {
								if (e.key.scancode != SDL_SCANCODE_DELETE && e.key.scancode != SDL_SCANCODE_BACKSPACE) return false;
								pad_of(p, slot, a) = PAD_NONE;
								cfg_dirty = true;
								return true;
							}
							if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
								// View: keep it (View is for the menu's hotkeys, not moves), unless it's for Coin or Menu
								if (e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK && (a < C_COIN || slot)) return true;   // (a second button never takes View)
								code = e.gbutton.button;
							} else if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && e.gaxis.value > 16000 &&
									   (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER))
								code = e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? PAD_LT : PAD_RT;
							else return false;
							for (int b = C_GUARD; b < C_COUNT; b++) { if (cfg.ctl[p].pad[b] == code) cfg.ctl[p].pad[b] = PAD_NONE; if (cfg.ctl[p].pad2[b] == code) cfg.ctl[p].pad2[b] = PAD_NONE; }   // (first or second)
							pad_of(p, slot, a) = code;
							cfg_dirty = true;
							return true;
						});
				}, false, [&, p, slot, a] { pad_of(p, slot, a) = PAD_NONE; cfg_dirty = true; } });
		pg.items.push_back(back_item());
		return pg;
	};
	// Set up buttons (host_common.h's pad_setup, Kids' too): each of the game's controls asked for in turn, a mapping made
	// of them for the pad's GUID
	pad_setup setup{ menu, cfg, cfg_dirty, pads };
	auto player_page = [&](int p) {
		menu_page pg{ p ? tr::P_PLAYER_2 : tr::P_PLAYER_1, "", {} };
		pg.items.push_back({ tr::CTL_PAD, tr::CTL_PAD_HELP,
							 [&, p] { return pad_name(p); }, [&, p](int d) { cycle_pad(p, d); } });
		pg.items.push_back({ tr::CTL_KEYBOARD, tr::CTL_KEYBOARD_HELP, {}, {}, [&, p] { menu.push(keys_page(p, 0, false)); } });
		pg.items.push_back({ tr::CTL_KEYBOARD2, tr::CTL_KEYBOARD2_HELP, {}, {}, [&, p] { menu.push(keys_page(p, 1, false)); } });
		pg.items.push_back({ tr::CTL_PAD_BUTTONS, tr::CTL_PAD_BUTTONS_HELP,
							 {}, {}, [&, p] { menu.push(pad_buttons_page(p, 0)); } });
		pg.items.push_back({ tr::CTL_PAD_BUTTONS2, tr::CTL_PAD_BUTTONS2_HELP,
							 {}, {}, [&, p] { menu.push(pad_buttons_page(p, 1)); } });
		pg.items.push_back({ tr::CTL_SETUP, tr::CTL_SETUP_HELP,
							 {}, {}, [&, p] { setup.start(p); } });
		pg.items.push_back({ tr::CTL_RESET, tr::CTL_RESET_HELP, {}, {},
							 [&, p] {
								 // (a pad's set-up buttons forgotten: SDL keeps a mapping for the run, so its own is back next start)
								 // (not while the other player's pad is the same kind: the mapping's theirs too)
								 if (pads[p]) {
									 const std::string g = joystick_guid(SDL_GetGamepadID(pads[p]));
									 if (pads[1 - p] && joystick_guid(SDL_GetGamepadID(pads[1 - p])) == g)
										 menu.toast(tr::CTL_RESET_SAME_KIND);
									 else if (setup.forget_mapping(g))
										 menu.toast(tr::CTL_RESET_FORGOTTEN);
								 }
								 cfg.ctl[p] = player_controls::defaults(p);
								 // the default keys may be the other player's now: take them off there
								 for (auto k : cfg.ctl[p].key)
									 if (k) { for (auto &x : cfg.ctl[1 - p].key) if (x == k) x = SDL_SCANCODE_UNKNOWN; for (auto &x : cfg.ctl[1 - p].key2) if (x == k) x = SDL_SCANCODE_UNKNOWN; }
								 cfg_dirty = true;
								 open_pads();
							 } });
		pg.items.push_back(back_item());
		return pg;
	};
	auto controls_page = [&] {
		menu_page pg{ tr::P_CONTROLS, "", {} };
		pg.items.push_back({ tr::P_PLAYER_1, tr::CTL_P1_HELP, [&] { return pad_name(0); }, {},
							 [&] { menu.push(player_page(0)); } }); pg.items.back().opens = true;
		pg.items.push_back({ tr::P_PLAYER_2, tr::CTL_P2_HELP, [&] { return pad_name(1); }, {},
							 [&] { menu.push(player_page(1)); } }); pg.items.back().opens = true;
		pg.items.push_back({ tr::CTL_SWAP, tr::CTL_SWAP_HELP, {}, {},
							 [&] {
								 auto choice = [&](int p) { return pads[p] ? guid_of(SDL_GetGamepadID(pads[p])) : std::string("none"); };
								 std::string a = choice(0), b = choice(1);
								 if (a == b) {          // alike (same model, Steam Input): swap who holds which
									 pads_swapped = !pads_swapped;
									 std::swap(pads[0], pads[1]); seats.swap();
									 return;
								 }
								 cfg.ctl[0].pad_choice = b;
								 cfg.ctl[1].pad_choice = a;
								 cfg_dirty = true;
								 open_pads();
							 } });
		pg.items.push_back(back_item());
		return pg;
	};
	// ---- Online play (online.h): matches through the session; in a match the board holds the host's NVRAM and
	// settings, and this player's own wait here ----
	static Online online(m);
	online.set_room2_file(data + "/room2.txt");   // (a Rooms 2 room's membership: taken back after a crash, within 30 s)
	if (const char *r = getenv("VF2_ROOM2_READY")) online.room2_test_ready = r;
	if (const char *r = getenv("VF2_ROOM2_REGATHER_S")) online.room2_regather_ms = std::max(5.0, atof(r)) * 1000;
	online_busy = [&] { return online.phase() != Online::Phase::off || g_match_board; };
	std::vector<uint8_t> own_backup;
	uint16_t own_eeprom[64] = {};
	bool match_on = false, resimmed = false;
	std::string hud_player[2];   // (a match's: the players' names for the HUD, each shown while they're in the game)
	std::string hud_tag[2];      // (and a Rooms 2 room's run of wins, "3 WINS", where the game's CHAMPION is)
	int hud_in_shown = -1;
	std::string hud_tags_shown[2];
	bool menu_closed_elsewhere = false;   // (the menu closed by a match starting: its closing's bookkeeping still owed)
	// The match's sound: a sound board alone (model2a::set_sound_only) on a thread of its own, to the real clock,
	// fed the bytes the match's board sends its (held: the same on both sides); the queue kept topped up whatever
	// the frames do (held back for the other side, slowed to keep in time), so it never drops out or changes pitch
	struct match_sound_t {
		std::unique_ptr<model2a> board;
		std::thread th;
		std::mutex mx;
		std::vector<uint8_t> in;
		std::atomic<bool> quit{ false };
		std::atomic<uint64_t> frames{ 0 }, bytes_in{ 0 };   // (the log's: what it played)
		// (a watcher's frames caught up unseen, for the board to run through unheard as fast as it can, in time while it
		// keeps up (vf2net::UnheardQueue, bounded): after in's first unheard_at bytes; while there are some, put's go
		// after them (heard), so the bytes keep their order)
		vf2net::UnheardQueue unheard = [] { vf2net::UnheardQueue q; q.most_timed = vf2net::UNHEARD_CATCH_UP; return q; }();   // (none let go catching up: vf2_netplay.h)
		size_t unheard_at = 0;
		std::atomic<bool> unheard_on{ false };
		// (a watcher catching up, unseen: the board runs through what it's given unheard, and nothing more, not on to the
		// real clock meanwhile; heard again at the live point, from where those frames left it: Online::watch_hushed)
		std::atomic<bool> held{ false };
		void put(const std::vector<uint8_t> &b)
		{
			std::lock_guard<std::mutex> lk(mx);
			if (unheard_on) unheard.heard(b);
			else in.insert(in.end(), b.begin(), b.end());
			bytes_in += b.size();
		}
		void put_unheard(const std::vector<uint8_t> &b)
		{
			if (!th.joinable()) return;   // (no board playing: none to run them through)
			std::lock_guard<std::mutex> lk(mx);
			if (!unheard_on) unheard_at = in.size();
			unheard.frame(b);
			unheard_on = true;
		}
		size_t unheard_waiting()   // (frames caught up the board has still to run through: the catch-up waits past UNHEARD_AHEAD)
		{
			if (!th.joinable()) return 0;
			std::lock_guard<std::mutex> lk(mx);
			return unheard.frames();
		}
		void stop()
		{
			if (th.joinable()) {
				quit = true;
				th.join();
				fprintf(stderr, "online: the match's sound board played %llu frames, %llu bytes from the game; %llu frames caught up let go\n", (unsigned long long)frames.load(), (unsigned long long)bytes_in.load(), (unsigned long long)unheard.dropped);
			}
			quit = false;
			frames = bytes_in = 0;
		}
	} msound;
	auto match_sound_start = [&] {
		msound.stop();
		if (!audio || !sound) return;
		if (!msound.board) {
			msound.board = std::make_unique<model2a>(romset::result(sound_roms));
			msound.board->set_draw_3d(false);
		}
		model2a *bp = msound.board.get();
		model2a &b = *bp;
		b.set_sound(true);
		b.set_sound_only(true);
		b.set_byte_link(true);
		g_match_volumes = pack_volumes(cfg.volume, cfg.music, cfg.effects);
		b.reset();
		{ std::lock_guard<std::mutex> lk(msound.mx); msound.in.clear(); msound.unheard.clear(); msound.unheard_on = false; }
		SDL_ClearAudioStream(audio);
		const int target = int(frame_bytes * QUEUED);
		msound.th = std::thread([&, target, bp, boot = online.adapter.boot_sound] {
			model2a &b = *bp;
			std::vector<uint8_t> bytes;
			uint32_t volumes = ~0u;   // (the volumes it plays at: the Sound page's, as they change mid-match)
			auto take_volumes = [&] {
				const uint32_t v = g_match_volumes;
				if (v == volumes) return;
				volumes = v;
				b.set_volumes(float((v >> 8) & 0xff) / 100.0f, float((v >> 16) & 0xff) / 100.0f);
				b.set_level(LEVEL * float(v & 0xff) / 100.0f);
			};
			take_volumes();
			// (booted as the match's board booted, a frame for each of its, unheard: its program started and set up
			// before the match's first frame, as the arcade's, so a Start pressed at once is heard, the select's
			// music after it)
			for (const std::vector<uint8_t> &f : boot) {
				if (msound.quit) break;
				b.sound_bytes(f.data(), f.size());
				b.run_frame();
				b.m_audio_out.clear();
			}
			while (!msound.quit) {
				if (msound.unheard_on) {   // (a watcher's frames caught up unseen: run through unheard, the bytes put before them first)
					vf2net::UnheardQueue::Piece piece;
					{
						std::lock_guard<std::mutex> lk(msound.mx);
						const size_t at = std::min(msound.unheard_at, msound.in.size());
						b.sound_bytes(msound.in.data(), at);
						msound.in.erase(msound.in.begin(), msound.in.begin() + ptrdiff_t(at));
						msound.unheard_at = 0;
						if (!msound.unheard.next(piece)) { msound.unheard_on = false; continue; }
					}
					vf2net::run_unheard(b, piece);
					continue;
				}
				if (msound.held) { SDL_DelayNS(1000000); continue; }   // (catching up: no sound to the real clock, none sped up)
				if (SDL_GetAudioStreamQueued(audio) >= target) { SDL_DelayNS(1000000); continue; }
				{ std::lock_guard<std::mutex> lk(msound.mx); bytes.swap(msound.in); }
				take_volumes();
				b.sound_bytes(bytes.data(), bytes.size());
				bytes.clear();
				b.run_frame();
				msound.frames++;
				static FILE *wav = [] { const char *w = getenv("VF2_MATCH_SOUND"); return w ? fopen(w, "wb") : nullptr; }();   // (tests: the raw 16-bit stereo it played)
				if (wav && !b.m_audio_out.empty()) { fwrite(b.m_audio_out.data(), 2, b.m_audio_out.size(), wav); fflush(wav); }
				if (!b.m_audio_out.empty()) SDL_PutAudioStreamData(audio, b.m_audio_out.data(), int(b.m_audio_out.size() * sizeof(int16_t)));
				b.m_audio_out.clear();
			}
		});
	};
	online.adapter.run = [&](bool resim) {
		// (a frame run again after a rollback: no picture of its own, but with scene sync its 3D set up, as every frame's
		// offline: deferred, drawn only if shown, as the next frame's two frames late is. Not set up, the 3D shown after
		// a rollback was the frames taken back's)
		m.set_draw_3d(!resim || sync.enabled);
		m.run_frame();
		m.set_draw_3d(true);
		if (resim) resimmed = true;
		else sysinfo::note_frame();
	};
	online.adapter.settle = [&] { m.render_wait(); };
	// (hotfix 5: the boot's seconds, a watcher's (WATCH just pressed) or a seat's: the versus screen and its line drawn on,
	// never the last picture frozen under it)
	online.adapter.booting = [&] {
		SDL_PumpEvents();
		if (!menu.versus_showing()) return;
		menu.keep_versus(1.0);
		SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
		SDL_RenderClear(ren);
		menu.render(false);
		SDL_RenderPresent(ren);
	};
	online.adapter.on_begin = [&] {
		finish_async(false);
		ahead = {};
		if (!g_match_board) {   // (this player's own, given back after the match)
			own_backup = m.backup_ram();
			memcpy(own_eeprom, m.eeprom_cells(), sizeof own_eeprom);
			g_match_board = true;
		}
		paused = false;
		shown_pic.reset();
		g_test_frames = 0;
		if (practice_restarted) practice_restarted();   // (a match ends Practice: its board switches off)
	};
	online.adapter.sound_out = [&](const std::vector<uint8_t> &b) { msound.put(b); };
	// (a watcher's: its sound board started as its first frame runs, not at its first picture, so the frames it catches
	// up unseen run through it unheard, in time (Adapter::sound_unheard): the stage's music on when the picture's up)
	bool watch_sound_started = false;
	online.adapter.sound_begin = [&] { match_sound_start(); watch_sound_started = true; };
	online.adapter.sound_unheard = [&](const std::vector<uint8_t> &b) { msound.put_unheard(b); };
	online.adapter.sound_unheard_waiting = [&] { return msound.unheard_waiting(); };
	// The identity for the handshake: the online version, with vf2net::RANDOM_TAG after it for a random fighter (Online >
	// Settings > Your fighter Random or Seed: such players meet only each other); Normal the plain version, as v0.1.16's
	bool online_ready = false;   // (made: again after Your fighter changes between Normal and a random fighter)
	auto online_identity = [&] {
		if (online_ready) return;   // (the ROMs' hash for the handshake, once; again after the fighter's kind changed)
		finish_async(false);
		const bool random = !cfg.online.fighter.empty();
		online.release = VF2_VERSION;
		online.identity = { "vf2", vf2net::online_version(VF2_VERSION) + (random ? vf2net::RANDOM_TAG : ""), vf2net::content_hash(m), "" };   // (the online version, not the release's)
		// (Random and rooms across Your fighter: the pool, each player's own fighter; and an older build's "+random")
		online.pool = vf2net::pool_version(vf2net::online_version(VF2_VERSION));
		online.accepts = { std::string(vf2net::RANDOM_TAG).substr(1) };
		online_ready = true;
	};
	auto online_page = [&] {
		online_identity();
		cfg.online.seed_name = cfg.random_named[0];   // (the Cheats page's seed name, offered as a fighter)
		cfg.online.seed_ok = [&](const std::string &n) { return m.random_fighter_names().count(n) > 0; };
		return online_menu::page(online, cfg.online, menu, [&] {
			cfg_dirty = true;
			if (cfg.online.fighter.empty() == vf2net::random_version(online.identity.build)) { online_ready = false; online_identity(); }   // (Your fighter: at once)
		});
	};
	// ---- Practice (Main menu > Practice): a versus against a dummy, offline. Start restarts the game and plays its way
	// in: player 1's Start, then at the select player 2's, its cursor steered to the dummy's fighter (player 1 picks
	// their own). In the fight both energies are kept full, the clock held and the ring huge (Cheats' switches, forced
	// for practice only, never saved); player 2's inputs are the dummy's. See practice.h
	struct practice_state {
		enum { OFF, STARTING, SELECT, FIGHT } phase = OFF;
		practice::DummyInput dummy;
		practice::Damage dmg[2];      // (dmg[p]: the hits on fighter p)
		practice::InputLog log[2];
		uint64_t frame = 0, phase_at = 0;
		bool picked = false;
		int stage = 0;                // (this fight's, as cfg.practice_stage's: Random's drawn as the select comes; 0 the game's own)
		std::vector<uint8_t> start_state;   // (the machine as the fight began: a ring out goes back to it)
		int music = -1;               // (the stage's music as the fight began, the sound board's number)
		uint64_t out_at = 0;          // (the frame the round ended, a ring out; 0 none)
		bool was_recording = false;
		bool dummy_left = false;   // (the dummy on the left of the screen, facing right: the sides switched)
		bool recording = false;       // (Record dummy: player 1's controls on the dummy, into dummy.recs[rec_into])
		bool rec_wait = false;        // (Record dummy from the menu: nothing recorded, the dummy still, until the controls are let go once: the button that chose the row isn't the recording's first move)
		int rec_into = 0;
		bool start_was = false;       // (Start in the fight: Reset position)
		int reset_log = 0;            // (tests: frames still to log after a reset)
		bool reset = false;           // (Reset position asked: done with a ring out's way back, at once)
		bool redo_cpu = false;        // (the dummy to or from the CPU in a fight: the select again too)
		bool redo = false;            // (the dummy's fighter or the stage changed in a fight: the select again once the menu's closed)
	} prac;
	// Practice's hitboxes (Practice > Hitboxes): each fighter's collision spheres as the game tests them (the board's
	// hitbox_frame: its record's 30, the world's) put on the picture through the game's camera of that list, as see-through
	// discs: player 1's green, player 2's blue, a sphere the move on hits with red while it can hit (and 20 frames after,
	// fading), the spheres a strike struck yellow (orange guarded) 30 frames, fading (the board's hitbox_snapshot). Only the picture's:
	// the game's RAM is only read, and never online, nor with the free camera (another camera's picture)
	bool hb_fades_shown = false;   // (tests, VF2_TEST_HITBOXES_SHOT: the picture has a fading attack and a struck sphere)
	auto draw_hitboxes = [&] {
		hb_fades_shown = false;
		if (prac.phase != practice_state::FIGHT || !cfg.practice_hitboxes || freecam || online.phase() != Online::Phase::off || g_match_board) return;
		const model2a::hitboxes h = m.hitbox_frame();
		if (!h.ok || h.width <= 0) return;
		int lw = 0, lh = 0;
		SDL_RendererLogicalPresentation mode;
		SDL_GetRenderLogicalPresentation(ren, &lw, &lh, &mode);
		if (lw <= 0 || lh <= 0) return;
		const float sx = float(lw) / float(h.width), sy = float(lh) / float(model2a::HEIGHT);
		const float *c = h.cam;
		struct disc { float x, y, r, z; SDL_FColor fill, edge; int layer; };   // (layer: 0 bodies, 1 struck, 2 attacks)
		std::vector<disc> ds;
		for (int p = 0; p < 2; p++)
			for (const auto &q : h.s[p]) {
				if (q.r <= 0) continue;
				const float vx = q.x * c[0] + q.y * c[3] + q.z * c[6] + c[9];
				const float vy = q.x * c[1] + q.y * c[4] + q.z * c[7] + c[10];
				const float vz = q.x * c[2] + q.y * c[5] + q.z * c[8] + c[11];
				if (vz < 0.1f) continue;   // (behind the camera, or at it)
				disc d;
				d.x = (h.origin[0] + vx * h.focus[0] / vz) * sx;
				d.y = (h.origin[1] - vy * h.focus[1] / vz) * sy;
				d.r = q.r * h.focus[0] / vz * sx;
				d.z = vz;
				const SDL_FColor col = q.attack ? SDL_FColor{ 1.0f, 0.12f, 0.1f, 1 } : p == 0 ? SDL_FColor{ 0.15f, 1.0f, 0.3f, 1 } : SDL_FColor{ 0.2f, 0.55f, 1.0f, 1 };
				d.fill = col; d.fill.a = q.attack ? 0.45f : 0.22f;
				d.edge = col; d.edge.a = 0.9f;
				d.layer = q.attack ? 2 : 0;
				ds.push_back(d);
				if (q.struck > 0) {   // (struck by a strike: yellow, orange guarded, fading; over the body)
					const SDL_FColor sc = h.guarded[p] ? SDL_FColor{ 1.0f, 0.55f, 0.0f, 1 } : SDL_FColor{ 1.0f, 0.95f, 0.1f, 1 };
					d.fill = sc; d.fill.a = 0.5f * q.struck; d.edge = sc; d.edge.a = q.struck; d.layer = 1;
					ds.push_back(d);
				}
				if (q.linger > 0.3f && q.linger < 0.8f)
					for (const auto &o : h.s[p ^ 1]) hb_fades_shown |= o.struck > 0.3f;
				if (q.linger > 0) {   // (an attack just over: red, fading)
					d.fill = SDL_FColor{ 1.0f, 0.12f, 0.1f, 0.45f * q.linger }; d.edge = SDL_FColor{ 1.0f, 0.12f, 0.1f, 0.9f * q.linger }; d.layer = 2;
					ds.push_back(d);
				}
			}
		// (the far ones first; the attack's last, on top)
		std::stable_sort(ds.begin(), ds.end(), [](const disc &a, const disc &b) { return a.layer != b.layer ? a.layer < b.layer : a.z > b.z; });
		constexpr int N = 24;
		std::vector<SDL_Vertex> v;
		std::vector<int> ix;
		for (const disc &d : ds) {
			const int b = int(v.size());
			v.push_back({ { d.x, d.y }, d.fill, { 0, 0 } });
			for (int k = 0; k < N; k++) {
				const float a = float(k) * 6.2831853f / N;
				v.push_back({ { d.x + d.r * std::cos(a), d.y + d.r * std::sin(a) }, d.fill, { 0, 0 } });
			}
			for (int k = 0; k < N; k++) { ix.push_back(b); ix.push_back(b + 1 + k); ix.push_back(b + 1 + (k + 1) % N); }
			// (the edge: a ring a pixel wide)
			const int e = int(v.size());
			const float w = 0.9f;
			for (int k = 0; k < N; k++) {
				const float a = float(k) * 6.2831853f / N, ca = std::cos(a), sa = std::sin(a);
				v.push_back({ { d.x + d.r * ca, d.y + d.r * sa }, d.edge, { 0, 0 } });
				v.push_back({ { d.x + (d.r - w) * ca, d.y + (d.r - w) * sa }, d.edge, { 0, 0 } });
			}
			for (int k = 0; k < N; k++) {
				const int o0 = e + 2 * k, o1 = e + 2 * ((k + 1) % N);
				ix.insert(ix.end(), { o0, o0 + 1, o1, o1, o0 + 1, o1 + 1 });
			}
		}
		if (v.empty()) return;
		SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
		SDL_RenderGeometry(ren, nullptr, v.data(), int(v.size()), ix.data(), int(ix.size()));
	};
	auto practice_hide = [&] { for (int p = 0; p < 2; p++) menu.set_practice(p, "", ""); };
	// (a restart into Practice: the game booted with Practice's own fighters, Your fighter and Dummy's fighter, in
	// Cheats' place; any other restart, Cheats' again)
	auto practice_reset = [&] { practice_boot = true; reset_game(); practice_boot = false; };
	practice_restarted = [&] {
		if (prac.phase == practice_state::OFF) return;
		fprintf(stderr, "practice: off\n");
		prac = practice_state();
		practice_hide();
		m.set_practice_hud(false);
		m.set_test_chamber(false);
		m.set_side_watch(false);
		m.set_hitbox_watch(false);   // (not left reading through an online match)
	};
	auto practice_stop = [&] {
		if (prac.phase == practice_state::OFF) return;
		prac = practice_state();
		practice_hide();
		m.set_practice_hud(false);
		m.set_test_chamber(false);
		m.set_side_watch(false);
		m.set_hitbox_watch(false);   // (not left reading through an online match)
		reset_game();
	};
	std::function<menu_page()> practice_page;
	std::function<menu_page()> practice_fighters_page;
	// Your fighter and the dummy's: Normal, Random or a Seed, as Cheats' rows (add_fighter_rows), Practice's own
	// (cfg.practice_random), given the game as Practice starts. The dummy's Normal: the fighter under it, picked for it
	// at the select. Random's seed said under it while it plays, and kept (Seed offers it)
	std::shared_ptr<fighter_rows> practice_rows[2];
	for (int pl = 0; pl < 2; pl++) {
		auto fr = practice_rows[pl] = std::make_shared<fighter_rows>();
		fr->setting = &cfg.practice_random[pl]; fr->named = &cfg.practice_named[pl];
		fr->label = pl ? tr::PR_FIGHTER : tr::F_YOUR_FIGHTER; fr->help = pl ? tr::PR_DUMMY_FIGHTER_HELP : tr::PR_YOUR_FIGHTER_HELP; fr->seed_help = tr::C_SEED_HELP;
		fr->rebuild = [&](int sel) { menu.replace(practice_fighters_page(), sel); };
		fr->changed = [&] { cfg_dirty = true; if (prac.phase != practice_state::OFF) prac.redo = true; };   // (in a fight: the select again once the menu's closed)
		fr->in_use = [&, pl] { return prac.phase == practice_state::FIGHT && booted_random[pl] == "*" ? m.random_fighter_name(pl) : std::string(); };
	}
	practice_rows[1]->normal_rows = [&](std::vector<menu_item> &items) {
		menu_item it{ tr::PR_CAST, tr::PR_FIGHTER_HELP,
			[&] { return std::string(practice::FIGHTER_NAME[cfg.practice_fighter]); },
			[&](int d) { cfg.practice_fighter = wrap(cfg.practice_fighter + d, practice::N_FIGHTERS); cfg_dirty = true; if (prac.phase != practice_state::OFF) prac.redo = true; } };
		it.sub = true;
		items.push_back(it);
	};
	// Practice > Fighters: your fighter and the dummy's, a page of their own (VF1's). The row's value both, "Random / Lau"
	auto practice_fighter_value = [&](int pl) {
		const std::string &v = cfg.practice_random[pl];
		if (v == "*") return std::string(tr::FIGHTER_RANDOM);
		if (!v.empty()) return v;
		return pl ? std::string(practice::FIGHTER_NAME[cfg.practice_fighter]) : std::string(tr::FIGHTER_NORMAL);
	};
	practice_fighters_page = [&] {
		menu_page p{ tr::PR_FIGHTERS, "", {} };
		for (int pl = 0; pl < 2; pl++) add_fighter_rows(p.items, practice_rows[pl]);
		p.items.push_back(back_item());
		return p;
	};
	practice_page = [&] {
		menu_page p{ tr::PR_PAGE, "", {} };
		static const tr::text DUMMY[] = { tr::PR_D_STAND, tr::PR_D_CROUCH, tr::PR_D_GUARD, tr::PR_D_GUARD_LOW, tr::PR_D_GUARD_ALL, tr::PR_D_CPU, tr::PR_D_COUNTER, tr::PR_D_PLAYBACK };
		static const tr::text INPUTS[] = { tr::OFF, tr::P_PLAYER_1, tr::C_BOTH };
		if (prac.phase == practice_state::OFF)
			p.items.push_back({ tr::PR_START, tr::PR_START_HELP, {}, {}, [&] {
				if (online_busy()) { menu.toast(tr::PR_NOT_ONLINE); return; }
				practice_reset();   // (closes the menu)
				prac = practice_state();
				prac.phase = practice_state::STARTING;
				if (cfg.practice_dummy == practice::PLAYBACK) cfg.practice_dummy = practice::GUARD;   // (Playback left from a Practice ended: nothing recorded now)
				prac.dummy.kind = cfg.practice_dummy;
				fprintf(stderr, "practice: on (dummy %d, fighter %d, yours %s, the dummy's %s)\n", cfg.practice_dummy, cfg.practice_fighter, booted_random[0].empty() ? "normal" : booted_random[0].c_str(), booted_random[1].empty() ? "normal" : booted_random[1].c_str());
			} });
		p.items.push_back({ tr::PR_DUMMY, tr::PR_DUMMY_HELP,
			[&] { return std::string(DUMMY[cfg.practice_dummy]); },
			[&](int d) {
				const bool had_row = cfg.practice_dummy == practice::COUNTER;
				cfg.practice_dummy = wrap(cfg.practice_dummy + d, practice::N_DUMMY); if (cfg.practice_dummy == practice::CPU) cfg.practice_dummy = wrap(cfg.practice_dummy + d, practice::N_DUMMY); cfg_dirty = true;   // (CPU left out: the arcade's opponent and stage can't be chosen cleanly)
				if (had_row != (cfg.practice_dummy == practice::COUNTER))   // (the Counter row comes or goes at once, Dummy still selected)
					menu.replace(practice_page(), prac.phase == practice_state::OFF ? 1 : 0);
				// (live in a fight; to or from the CPU (the select's), the select again once the menu's closed. Scrolled
				// past CPU, the one landed on takes over)
				if (prac.phase == practice_state::OFF) return;
				prac.redo_cpu = (cfg.practice_dummy == practice::CPU) != (prac.dummy.kind == practice::CPU);
				if (!prac.redo_cpu) { prac.dummy.kind = cfg.practice_dummy; prac.dummy.restart(); }
			} });
		if (cfg.practice_dummy == practice::COUNTER)
			p.items.push_back({ tr::PR_COUNTER, tr::PR_COUNTER_HELP,
				[&] { return std::string(practice::COUNTERS[cfg.practice_counter].name); },
				[&](int d) { cfg.practice_counter = wrap(cfg.practice_counter + d, practice::N_COUNTERS); cfg_dirty = true; } });
		if (prac.phase == practice_state::FIGHT && prac.dummy.kind != practice::CPU) {
			// (Recording: which one Record dummy makes and Playback plays, each with its length; Random, one of those
			// made each time round)
			p.items.push_back({ tr::PR_SLOT, tr::PR_SLOT_HELP,
				[&] {
					if (cfg.practice_slot >= practice::N_SLOTS) return std::string(tr::FIGHTER_RANDOM);
					const size_t n = prac.dummy.recs[cfg.practice_slot].size();
					char len[16];
					snprintf(len, sizeof len, "%.1f", double(n) / 60.0);
					return n ? tr::fill(tr::PR_SLOT_LEN, { { "n", std::to_string(cfg.practice_slot + 1) }, { "s", len } })
					         : tr::fill(tr::PR_SLOT_EMPTY, { { "n", std::to_string(cfg.practice_slot + 1) } });
				},
				[&](int d) { cfg.practice_slot = wrap(cfg.practice_slot + d, practice::N_SLOTS + 1); cfg_dirty = true; prac.dummy.slot = cfg.practice_slot; prac.dummy.restart(); } });
			p.items.push_back({ prac.recording ? tr::PR_RECORD_STOP : tr::PR_RECORD, tr::PR_RECORD_HELP, {}, {}, [&] {
				if (prac.recording) { prac.recording = false; menu.close(); return; }   // (stopped: the frame loop puts it on Playback)
				prac.dummy.slot = cfg.practice_slot;
				prac.rec_into = prac.dummy.record_slot();
				prac.dummy.recs[prac.rec_into].clear(); prac.dummy.made[prac.rec_into] = 0; prac.recording = true; prac.rec_wait = true;
				menu.close();
				menu.toast(tr::fill(tr::PR_RECORDING, { { "n", std::to_string(prac.rec_into + 1) } }), 3);
			} });
		}
		if (prac.phase == practice_state::FIGHT)
			p.items.push_back({ tr::PR_RESET, tr::PR_RESET_HELP, {}, {}, [&] { prac.reset = true; menu.close(); } });
			// (the select again without ending Practice, to change who you play: foops' ask. It was only reached by changing a Fighters row)
			p.items.push_back({ tr::PR_CHANGE, tr::PR_CHANGE_HELP, {}, {}, [&] { prac.redo = true; menu.close(); } });
		p.items.push_back({ tr::PR_COUNTER_HIT, tr::PR_COUNTER_HIT_HELP,
			[&] { return on_off(cfg.practice_counter_hit); },
			[&](int) { cfg.practice_counter_hit = !cfg.practice_counter_hit; cfg_dirty = true; } });
		p.items.push_back({ tr::PR_FIGHTERS, tr::PR_FIGHTERS_HELP,   // (yours and the dummy's: a page of their own as VF1's, Practice's rows fitting whole)
			[&] { return practice_fighter_value(0) + " / " + practice_fighter_value(1); },
			{}, [&] {
				for (auto &fr : practice_rows) fr->st.typing = fr->st.pending = false;   // (a Seed left with none typed plays as Random: shown as Random again)
				menu.push(practice_fighters_page());
			} }); p.items.back().opens = true;
		p.items.push_back({ tr::PR_STAGE, tr::PR_STAGE_HELP,
			[&] { return cfg.practice_stage ? tr::fill(tr::PR_STAGE_OF, { { "fighter", practice::STAGE_FIGHTER[cfg.practice_stage - 1] } }) : std::string(tr::FIGHTER_RANDOM); },
			[&](int d) { cfg.practice_stage = wrap(cfg.practice_stage + d, 12); cfg_dirty = true; if (prac.phase != practice_state::OFF) prac.redo = true; } });
		{
			static const tr::text PRING[] = { tr::C_RING_NORMAL, tr::C_RING_TINY, tr::C_RING_HUGE };
			p.items.push_back({ tr::C_RING, tr::C_RING_HELP,   // (live: a ring out puts both back where a round starts)
				[&] { return std::string(PRING[cfg.practice_ring]); },
				[&](int d) { cfg.practice_ring = wrap(cfg.practice_ring + d, 3); cfg_dirty = true; if (!prac.start_state.empty() && !prac.out_at) prac.out_at = prac.frame > 60 ? prac.frame - 60 : 1; } });   // (both back to the start: a place outside the new ring's a ring out)
		}
		p.items.push_back({ tr::PR_INPUTS, tr::PR_INPUTS_HELP,
			[&] { return std::string(INPUTS[cfg.practice_inputs]); },
			[&](int d) { cfg.practice_inputs = wrap(cfg.practice_inputs + d, 3); cfg_dirty = true; } });
		p.items.push_back({ tr::PR_DAMAGE, tr::PR_DAMAGE_HELP,
			[&] { return on_off(cfg.practice_damage); },
			[&](int) { cfg.practice_damage = !cfg.practice_damage; cfg_dirty = true; } });
		p.items.push_back({ tr::PR_HITBOXES, tr::PR_HITBOXES_HELP,
			[&] { return on_off(cfg.practice_hitboxes); },
			[&](int) { cfg.practice_hitboxes = !cfg.practice_hitboxes; cfg_dirty = true; } });
		if (prac.phase != practice_state::OFF)
			p.items.push_back({ tr::PR_STOP, tr::PR_STOP_HELP, {}, {}, [&] { practice_stop(); } });
		p.items.push_back(back_item());
		return p;
	};
	if (getenv("VF2_TEST_HITBOXES")) cfg.practice_hitboxes = true;   // (tests: Practice's hitboxes)
	if (const char *tp = getenv("VF2_TEST_PRACTICE")) {   // (tests: practice from the start: "dummy,fighter")
		int d = 2, f = 0;
		sscanf(tp, "%d,%d", &d, &f);
		cfg.practice_dummy = std::clamp(d, 0, practice::N_DUMMY - 1); cfg.practice_fighter = std::clamp(f, 0, practice::N_FIGHTERS - 1);
		if (const char *ts = getenv("VF2_TEST_PRACTICE_SEEDS")) {   // (tests: Practice's Your fighter and Dummy's fighter, "p1,p2": - Normal, * Random, a seed)
			char a[16] = {}, b[16] = {};
			sscanf(ts, "%15[^,],%15s", a, b);
			cfg.practice_random[0] = strcmp(a, "-") ? a : ""; cfg.practice_random[1] = strcmp(b, "-") ? b : "";
			practice_reset();
		}
		prac.phase = practice_state::STARTING; prac.dummy.kind = cfg.practice_dummy;
	}
	int online_at = 5;   // (the main page's Online row, as main_page last made it: where a match's end opens the Online page)
	auto online_row = [&] { return online_at; };
	// a newer release out, to be said: the check on, nothing online going on (never in or around a match)
	auto update_out = [&] {
		return update_check::AVAILABLE && cfg.update_check && update_check::newer(cfg.update_tag, VF2_VERSION) && update_check::page_ok(cfg.update_url, "vf2-recomp") &&
		       online.phase() == Online::Phase::off && !online.in_room2() && !g_match_board;
	};
	auto main_page = [&] {
		menu_page p{ "", "", {} };
		if (online.playing() || g_match_board) {   // (the match goes on under the menu; or it's starting, on its board)
			p.items.push_back({ tr::M_RESUME, tr::M_RESUME_MATCH_HELP, {}, {}, [&] { menu.close(); } });
			online_menu::match_rows(online, cfg.online, menu, [&] { cfg_dirty = true; }, p.items);
			p.items.push_back({ tr::P_DISPLAY, tr::M_DISPLAY_HELP, {}, {}, [&] { menu.push(display_page()); } });
			p.items.push_back({ tr::P_SOUND, tr::M_SOUND_HELP, {}, {}, [&] { menu.push(sound_page()); } });
			p.items.push_back({ tr::P_CONTROLS, tr::M_CONTROLS_MATCH_HELP, {}, {}, [&] { menu.push(controls_page()); } });
			return p;
		}
		p.items.push_back({ tr::M_RESUME, tr::M_RESUME_HELP, {}, {}, [&] { menu.close(); } });
		p.items.push_back({ tr::P_DISPLAY, tr::M_DISPLAY_HELP, {}, {}, [&] { menu.push(display_page()); } });
		p.items.push_back({ tr::P_SOUND, tr::M_SOUND_HELP, {}, {}, [&] { menu.push(sound_page()); } });
		p.items.push_back({ tr::P_GAME, tr::M_GAME_HELP, {}, {}, [&] { menu.push(game_page()); } });
		// (Customize a row of its own after Game, VF4 Recomp's; its fighter booted when it or the Game page opens, offline)
		if (vf2net::CUSTOMIZE_ON) p.items.push_back({ tr::G_CUSTOMISE, tr::G_CUSTOMISE_HELP, {}, {}, [&] { open_customise(); } });
		p.items.push_back({ tr::M_ARCADE, tr::M_ARCADE_HELP, {}, {}, [&] { menu.push(arcade_page()); } });   // (next to Game and Customize, as VF1's and VF3's)
		p.items.push_back({ tr::P_PRACTICE, tr::M_PRACTICE_HELP, {}, {}, [&] { menu.push(practice_page()); } });
		online_at = int(p.items.size());
		p.items.push_back({ tr::P_ONLINE, tr::M_ONLINE_HELP, {}, {}, [&] { menu.push(online_page()); } });
		p.items.push_back({ tr::P_CONTROLS, tr::M_CONTROLS_HELP, {}, {}, [&] { menu.push(controls_page()); } });
		p.items.push_back({ tr::P_CHEATS, tr::M_CHEATS_HELP, {}, {}, [&] { menu.push(cheats_page()); } });
		if (update_out()) {   // (Version X is out: Get it opens the release's page; selected the first time it's seen)
			const std::string url = cfg.update_url;
			p.items.push_back({ tr::fill(tr::UPD_OUT, { { "v", update_check::shown(cfg.update_tag) } }), tr::UPD_OUT_HELP, [] { return std::string(tr::UPD_GET); }, {},
				[url] {
					if (SDL_OpenURL(url.c_str())) fprintf(stderr, "updates: opened %s\n", url.c_str());
					else fprintf(stderr, "updates: couldn't open %s: %s\n", url.c_str(), SDL_GetError());
				} });
			if (cfg.update_seen != cfg.update_tag) { p.start = int(p.items.size()) - 1; cfg.update_seen = cfg.update_tag; cfg_dirty = true; }
		}
		p.items.push_back({ tr::M_QUIT, tr::M_QUIT_HELP, {}, {}, [&] {   // (asked first, Back selected: the menu wraps, so one Up from Resume is Quit)
			menu.push(menu_page{ tr::M_QUIT, "", { back_item(), { tr::M_QUIT, tr::M_QUIT_HELP, {}, {}, [&] { fprintf(stderr, "%s: quit from the menu\n", "vf2"); running = false; } } } });
		} });
		return p;
	};
	// the menu pauses the game and its sound: however it opened (Esc, the pad's View, the frames'
	// hotkey) or closed, the sound device follows at once (its queue doesn't drain meanwhile)
	bool sound_paused = false;
	// Android sends these as the app leaves and comes back (WILL_ENTER_BACKGROUND, then
	// DID_ENTER_FOREGROUND): nothing runs while it's away, and the clock is forgotten so the
	// frames it missed aren't run at once on return.
	bool suspended = false;
	auto sync_menu_sound = [&] {
		const bool pause = menu.is_open() && !online.playing();   // (a match goes on, its sound too)
		if (!audio || pause == sound_paused) return;
		sound_paused = pause;
		if (sound_paused) SDL_PauseAudioStreamDevice(audio); else SDL_ResumeAudioStreamDevice(audio);
	};
	auto menu_title = [&] { return std::string(online.watching() ? tr::TITLE_WATCHING : online.playing() ? tr::TITLE_ONLINE_MATCH : tr::TITLE_PAUSED); };
	menus_relabelled = [&] {   // (Game > Language changed: the title, the main page and Game made again in it, Language selected)
		const int row = menu.selected();
		menu.set_title(menu_title());
		menu_page root = main_page();
		int game_row = 0;
		for (size_t i = 0; i < root.items.size(); i++) if (root.items[i].label == tr::P_GAME.c_str()) game_row = int(i);
		menu.open(std::move(root));
		menu.select_row(game_row);
		menu.push(game_page());
		menu.select_row(row);
	};
	// (tests: VF2_TEST_FREECAM_PATH, the free camera flown along a path: free_cam_path.h; at the clock of the picture
	// being set up, fc_path_clock: the hooks' clock, between two frames as far as the picture is)
	freecam::Path fc_path;
	double fc_path_clock = 0;
	if (const char *pf = getenv("VF2_TEST_FREECAM_PATH")) {
		if (!fc_path.load(pf)) fprintf(stderr, "(test) the free camera's path: %s\n", fc_path.error.c_str());
		else {
			fprintf(stderr, "(test) the free camera's path: %zu keys, %zu orbits, %zu events\n", fc_path.keys.size(), fc_path.orbits.size(), fc_path.events.size());
			m.set_freecam_pilot([&](model2_video::freecam_pilot_state &st) { fc_path.fly(st, fc_path_clock); });
		}
	}
	fc_blocked = [&] { return online.playing() && !online.watching(); };
	set_freecam = [&](bool on, bool pad) {
		if (on && fc_blocked()) { menu.toast(tr::FREECAM_NOT_ONLINE); fc_menu = false; return; }
		fc_menu = on;
		if (on == freecam) return;
		freecam = on;
		m.set_freecam(on);
		fc_speed = 1;
		if (on && !fc_path.no_toast) menu.toast(pad ? tr::FREECAM_ON_PAD : tr::FREECAM_ON_KEYS);
		if (paused && !on && shown_pic) redraw_shown();   // (paused: the picture on show from the game's camera again)
		fprintf(stderr, "free camera: %s\n", on ? "on" : "off");
	};
	auto open_menu = [&] {
		fc_menu = freecam;
		touch.release();
		finish_async(false);
		menu.set_title(menu_title());
		if (menu.ready() && !menu.is_open()) {
			menu_page root = main_page();
			int prac_row = -1;   // (practice on: straight to its page, the main page under it (Back))
			if (prac.phase != practice_state::OFF && !online.playing() && !g_match_board)
				for (size_t i = 0; i < root.items.size(); i++) if (root.items[i].label == tr::P_PRACTICE.c_str()) prac_row = int(i);
			menu.open(std::move(root));
			if (prac_row >= 0) { menu.select_row(prac_row); menu.push(practice_page()); }
		}
		sync_menu_sound();
	};
	pad_state pstate[2];
	int shot = 0;   // F12's screenshots: the next number to try

	// A step that couldn't run (the other side behind, or keeping in time) takes no input: what was pressed for it
	// goes with the next one tried, so a tap of Start or Coin then isn't lost
	uint16_t step_carry = 0;
	const bool room2_spam = getenv("VF2_ROOM2_SPAM_START") != nullptr;   // (tests: Start pressed over and over in a Rooms 2 room, whatever's on)
	bool room2_shot = false;   // (VF2_ROOM2_SHOT: the window, the ready check's banner on it)
	std::string story_shot;    // (VF2_TEST_STORY_AT's shot: the window to build/<this>.png after this pass's drawing)
	std::string room2_far_note;   // (Max ping's note as it was said: not kept for a later match once the room's own screen has said it)
	online.clock = [] { return double(SDL_GetTicksNS()) / 1e6; };   // (poll's own clock: a session dates each packet as it reads it)
	constexpr uint16_t ONE_SHOT = vf2net::START_BUTTON | vf2net::COIN_BUTTON;
	Online::Phase online_was = Online::Phase::off;
	std::string online_code_was;   // (the room code: its page made again when the lobby gives it)
	uint64_t online_refresh_t = 0;
	auto end_match = [&] {   // back to playing on its own, from the boot, with this player's NVRAM and settings
		finish_async(false);
		const bool reopen = match_on || g_match_board;   // (a match, or one that started and never got going)
		if (match_on) fprintf(stderr, "online: the match ended at frame %llu; back to playing alone\n", (unsigned long long)game_frame);
		match_on = false;
		msound.stop();
		{ const std::string none[2]; m.set_hud_names(none); hud_country[0].clear(); hud_country[1].clear(); }
		for (int p = 0; p < 2; p++) { hud_tag[p].clear(); hud_tags_shown[p].clear(); }
		if (audio) SDL_ClearAudioStream(audio);
		menu.set_notice("");
		menu.set_banner("");
		menu.hide_versus();
		menu.set_net("", 0);
		step_carry = 0;
		if (g_match_board) {
			memcpy(m.backup_ram().data(), own_backup.data(), std::min(own_backup.size(), m.backup_ram().size()));
			memcpy(m.eeprom_cells(), own_eeprom, sizeof own_eeprom);
			g_match_board = false;
		}
		// this player's own again: the sound board running, the culling for their picture's shape, the FREE PLAY
		// notices as their play style has them (the secret character and the ring: boot's)
		m.set_sound(sound);
		m.set_scenery_culling(m.side_columns() ? 2 : 0);
		if (!skip_boot()) m.restore_warning();   // (the match's shortened WARNING: whole again for a boot that's seen)
		apply_play_style();
		menu.set_title(tr::TITLE_PAUSED);
		reset_game();
		// back on the Online page: what ended the match, and the same again a press away
		if (reopen && menu.ready()) {
			if (menu.is_open()) menu.close();
			menu.open(main_page());
			menu.select_row(online_row());
			menu.push(online_page());
		}
		sync_menu_sound();
	};
	// A Rooms 2 room's seat over (or its watched match), the player still in the room: what was the match's shown no
	// more, but the NVRAM and settings not given back nor the game restarted (the room's next match, watched or played,
	// comes at once on the match's board; the room left, end_match does it all)
	auto end_seat = [&] {
		finish_async(false);
		if (match_on) fprintf(stderr, "online: Rooms 2: the room's match over for this player at frame %llu; still in the room\n", (unsigned long long)game_frame);
		match_on = false;
		msound.stop();
		{ const std::string none[2]; m.set_hud_names(none); hud_country[0].clear(); hud_country[1].clear(); }
		for (int p = 0; p < 2; p++) { hud_tag[p].clear(); hud_tags_shown[p].clear(); }
		if (audio) SDL_ClearAudioStream(audio);
		menu.set_notice("");
		menu.hide_versus();
		menu.set_net("", 0);
		step_carry = 0;
	};
	// The button this player presses for Start, as their pad or keyboard has it (online, Player 1's controls)
	auto start_button = [&]() -> std::string {
		const int b = cfg.ctl[0].pad[C_START];
		if (pads[0] && b != PAD_NONE) {
			if (b != SDL_GAMEPAD_BUTTON_START) {
				const char *bn = b == PAD_LT ? "LT" : b == PAD_RT ? "RT" : SDL_GetGamepadStringForButton(SDL_GamepadButton(b));
				std::string n = bn ? bn : "START";
				for (char &ch : n) ch = char(toupper(uint8_t(ch)));
				return n;
			}
			const char *nm = SDL_GetGamepadName(pads[0]);
			if (nm && strstr(nm, "Steam Deck")) return "MENU";
			switch (SDL_GetGamepadType(pads[0])) {
			case SDL_GAMEPAD_TYPE_PS3: case SDL_GAMEPAD_TYPE_PS4: case SDL_GAMEPAD_TYPE_PS5: return "OPTIONS";
			case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
			case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return "+";
			case SDL_GAMEPAD_TYPE_XBOXONE: return "MENU";
			default: return "START";
			}
		}
		std::string k = key_name(cfg.ctl[0].key[C_START]);
		for (char &ch : k) ch = char(toupper(uint8_t(ch)));
		return k;
	};
	auto online_pass = [&] {
		online.poll(double(SDL_GetTicksNS()) / 1e6);
		msound.held = online.watch_hushed();
		Online::Notice n;
		while (online.next_notice(n)) {
			if (n.kind == Online::Notice::called) {   // (a Rooms 2 room's line: this player's turn, the ready check: as a match found)
				if (cfg.online.chime) chime::play(chime_stream, win, audio && !hidden ? float(cfg.volume) / 100.0f : 0.0f, coin.get(), coin_sound::RATE);
				fprintf(stderr, "online: %s\n", Online::log_masked(n.text.en()).c_str());
				continue;
			}
			if (n.kind == Online::Notice::left_room) { menu.toast(n.text.str(), 8); fprintf(stderr, "online: %s\n", Online::log_masked(n.text.en()).c_str()); continue; }
			if (n.kind == Online::Notice::watch_failed) {   // (release: a room's watch that never got going: said, the room's page (its WATCH to try again))
				menu.toast(n.text.str(), 8);
				fprintf(stderr, "online: %s\n", Online::log_masked(n.text.en()).c_str());
				menu.hide_versus();
				if (menu.ready() && !menu.is_open()) {   // (6b: a page the player has open (settings, a key being set) left as it is: the toast says it)
					menu.open(main_page());
					menu.select_row(online_row());
					online_menu::room2_start_on_leave = true;   // (6c: WATCH selected to try again, never READY)
					menu.push(online_page());
					online_menu::room2_start_on_leave = false;
				}
				continue;
			}
			if (n.kind == Online::Notice::tip && online.in_room2()) {
				menu.toast(n.text.str(), 6);
				room2_far_note = n.too_far ? n.text.str() : std::string();
				fprintf(stderr, "online: %s\n", Online::log_masked(n.text.en()).c_str());
				continue;
			}
			if (n.kind == Online::Notice::joined || n.kind == Online::Notice::watching) {
				const bool watching = n.kind == Online::Notice::watching;
				if (cfg.online.chime && !watching) chime::play(chime_stream, win, audio && !hidden ? float(cfg.volume) / 100.0f : 0.0f, coin.get(), coin_sound::RATE);
				match_on = true;
				if (!watching || !watch_sound_started) match_sound_start();   // (a watcher's going since its first frame)
				watch_sound_started = false;
				// the players' names under the energy bars (the names the two sides were sent; a watched match's, as its
				// host sent them)
				for (int p = 0; p < 2; p++) {
					hud_player[p] = online.player_name(p);
					hud_country[p] = online.player_country(p);
				}
				hud_in_shown = -1;   // (set on the HUD below, for the players in the game)
				game_frame = vf2net::BOOT_FRAMES;
				assign_before.reset();   // (the board's arcade settings are the host's now: no restart for them)
				if (menu.is_open()) { menu.close(); menu_closed_elsewhere = true; }
				restart_clock();
				sync_menu_sound();
				// who's playing who, over the title screen for a moment (the host is player 1)
				const std::string host = online.player_name(0), guest = online.player_name(1);
				const int ms = online.ping();
				// (with each one's fighter under the name: Random, a seed's, Cheats' random fighters)
				// (RANDOM and a seed's number in the language on; a seed's own name as it is)
				auto fighter_said = [&](int pl) -> std::string {
					const std::string x0 = online.player_extra(pl);   // (Customize's: a look's "LOOK AKIRA", or what it says after C=)
					const std::string x = x0.size() > 2 && x0[0] == 'C' && x0[1] == '=' ? x0.substr(2) : x0, w = vf2net::fighter_words(x, m);
					if (x == "R") return tr::VS_FIGHTER_RANDOM;
					if (w.rfind("SEED ", 0) == 0) return tr::fill(tr::VS_FIGHTER_SEED, { { "n", w.substr(5) } });
					if (w.rfind("LOOK ", 0) == 0) return tr::fill(tr::VS_FIGHTER_LOOK, { { "fighter", w.substr(5) } });
					return w;
				};
				const std::string ft[2] = { fighter_said(0), fighter_said(1) };
				if (watching && online.in_room2()) online.room2_next_on();   // (the loser's banner not over the next match)
				if (watching)
					menu.show_versus({ tr::VS_PLAYER_1, host, tr::VS_PLAYER_2, guest, tr::WATCHING_BEHIND, tr::WATCHING_HOW_TO_STOP, false, online.player_country(0), online.player_country(1), ft[0], ft[1] });
				else
					menu.show_versus({ tr::VS_PLAYER_1_HOST, host, tr::VS_PLAYER_2, guest,
					                   ms > 0 ? tr::fill(online.via_relay() ? tr::VS_RELAY_MS : tr::VS_DIRECT_MS, { { "ms", std::to_string(ms) } }) : std::string(online.via_relay() ? tr::VS_RELAY : tr::VS_DIRECT),
					                   online.slow_local() ? std::string(tr::VS_MAC_LOCAL) : online.in_room2() ? std::string() : std::string(tr::VS_BOTH_PRESS_START),   // (a room's seat presses Start itself: no "Both press Start" there; the text only, the set-up round it as ever)
					                   online.via_relay(),
					                   online.player_country(0), online.player_country(1), ft[0], ft[1] });
				static bool said_local = false;   // (said once a session, not every match: VF4's toasts don't nag)
				if (!watching && online.look_left_out() && !said_local) { menu.toast(std::string(tr::CU_LOOK_LOCAL_ONLY), 6); said_local = true; }   // (Customize's: the other's game doesn't know looks)
			}
			fprintf(stderr, "online: %s\n", Online::log_masked(n.text.en()).c_str());
		}
		for (int p = 0; p < 2; p++) {   // (a Rooms 2 room's run of wins, over its holder's bar where the game's CHAMPION is, in the game's letters: never translated)
			const int k = match_on ? online.room2_streak(p) : 0;
			hud_tag[p] = k > 0 ? std::to_string(k) + (k == 1 ? " WIN" : " WINS") : std::string();
		}
		// (and the game's own CHAMPION n WINS over the bars not drawn in a room's match, played or watched: two counts of
		// wins would disagree, the game's only of this session's; the room's is drawn there. The picture only: the board's state is the same)
		m.set_hide_champion(match_on && online.in_room2());
		if (match_on) {   // (each player's name and flag on the HUD only while they're in the game: a side the CPU has, the game's own)
			const int in = online.players_in_game();
			if (in != hud_in_shown || hud_tag[0] != hud_tags_shown[0] || hud_tag[1] != hud_tags_shown[1]) {
				hud_tags_shown[0] = hud_tag[0];
				hud_tags_shown[1] = hud_tag[1];
				hud_in_shown = in;
				fprintf(stderr, "online: the HUD's names: %s\n", in == 3 ? "both players'" : in == 1 ? "player 1's (player 2 the CPU's)" : in == 2 ? "player 2's (player 1 the CPU's)" : "the game's own (no one in the game yet)");
				std::string names[2];
				m2hud::Flag f[2];   // (their places only: the host draws them, draw_hud_flags)
				for (int p = 0; p < 2; p++) {
					if (!(in >> p & 1)) continue;
					names[p] = hud_player[p];
					if (flags::index_of(hud_country[p]) >= 0) { f[p].w = flags::W / 4; f[p].h = flags::H / 4; }
				}
				const m2hud::Flag *fl[2] = { &f[0], &f[1] };
				const std::string tags[2] = { in & 1 ? hud_tag[0] : std::string(), in & 2 ? hud_tag[1] : std::string() };
				m.set_hud_names(names, fl, tags);
			}
		}
		if (online.in_room2()) { if (match_on && !online.playing()) end_seat(); }   // (a room's seat or watched match over: still in the room)
		else if ((match_on && !online.playing()) || (g_match_board && !online.playing() && !online.starting())) end_match();   // (ended, left, or never got going)
		{   // (release, items 5 and 7; 6b) in a room, nothing of it on here (no seat starting or on, nothing watched): never a
			// still picture that looks stuck (P1 keeps the board still in a room). Alone at the table after a match here: the
			// room's page after a moment ("Waiting for a challenger"), LEAVE ROOM selected (never READY: a mashing player's A
			// would turn it off); never between YOU LOST and the next versus (R-50), nor while a watch is coming. The menu
			// closed (or never opened: a room just made over the player's own game), the room's own screen over the board:
			// this player waiting for a challenger, the two at the table, or "Your turn" connecting (a challenger seated,
			// waiting for the holder's game, room2_wait_holder); the room's code, Esc for its page (once a spell: then the
			// menu as ever, Settings and Controls a press away). Opened here and the room's match back on: closed again
			static uint64_t idle_since = 0;
			static bool idle_paged = false, idle_opened = false, idle_menu_was = false, idle_pushed = false;
			const RoomMember *im = online.room2();
			const bool idle = online.in_room2() && online.phase() == Online::Phase::off && im && im->have_state;
			const bool alone = idle && im->pos == 0 && (im->has_a != im->has_b);   // (at the table, nobody to play)
			if (!idle) {
				if (idle_opened && menu.is_open() && menu.depth() <= 2 && menu.top_name() == tr::P_ONLINE.c_str() && !menu.capturing() &&
				    (online.watching() || online.starting() || online.playing())) menu.close();
				idle_since = 0;
				idle_paged = idle_opened = idle_pushed = false;
			} else {
				if (!idle_since) idle_since = SDL_GetTicks();
				if (!idle_paged && alone && g_match_board && SDL_GetTicks() - idle_since > 3000 && menu.ready()) {
					idle_paged = true;
					if (!menu.is_open()) {
						idle_opened = idle_pushed = true;
						fprintf(stderr, "online: Rooms 2: alone at the table: the room's page\n");
						menu.open(main_page());
						menu.select_row(online_row());
						online_menu::room2_start_on_leave = true;   // (LEAVE ROOM selected, not READY)
						menu.push(online_page());
						online_menu::room2_start_on_leave = false;
					}
				} else if (menu.is_open() && !idle_menu_was && !idle_pushed && menu.depth() == 1 && !menu.capturing() && menu.ready()) {
					idle_pushed = true;   // (Esc: the room's page at once, the menu under it; once a spell)
					menu.select_row(online_row());
					online_menu::room2_start_on_leave = true;   // (6c: not opened on READY: an Enter there would make this player AWAY)
					menu.push(online_page());
					online_menu::room2_start_on_leave = false;
				}
				if (!menu.is_open()) {
					const bool two = im->has_a && im->has_b, seated = two && im->pos == 0;
					const std::string left = im->has_a ? im->a.name : std::string("?"), right = im->has_b ? im->b.name : std::string("?");
					// (Max ping: the next in line kept from the one at the table. Said here: the one passed over in place of
					// "Waiting for a challenger" (they are one), the one at the table under it, where the room's code is. Its
					// note is held back while this screen's up: after a while of this screen saying it, not kept for the next
					// match, where it would come up late)
					const std::string too_far = online.room2_far_line(true);
					if (!too_far.empty() && !room2_far_note.empty() && SDL_GetTicks() - idle_since > 8000) {
						if (menu.toast_text() == room2_far_note) menu.toast("");
						room2_far_note.clear();
					}
					menu.show_versus({ tr::VS_PLAYER_1, left, tr::VS_PLAYER_2, right,
					                   seated ? std::string(tr::ROOM2_CHIP_YOUR_TURN) + " \xC2\xB7 " + std::string(tr::ST_CONNECTING_OPPONENT) :
					                   !too_far.empty() && im->pos != 0 ? too_far : two ? std::string() : std::string(tr::ROOM2_WAITING),
					                   (!too_far.empty() && im->pos == 0 ? too_far : tr::fill(tr::ROOM2_CODE, { { "code", online.room_code() } })) + "  \xC2\xB7  " + std::string(tr::ROOM2_IDLE_HINT), false,
					                   im->has_a ? im->a.country : std::string(), im->has_b ? im->b.country : std::string() }, 1.0);
				}
			}
			idle_menu_was = menu.is_open();
		}
		static bool said_interrupted = false;
		const bool interrupted = online.playing() && online.interrupted() && (said_interrupted || (online.hold_left() <= 6 && !menu.versus_showing()));
		said_interrupted = interrupted;
		// who's to press Start: at the match's start until both have, and after a match the loser, for a rematch
		int wait = online.playing() && !menu.is_open() && !menu.versus_showing() && !interrupted ? online.start_wait() : 0;
		static uint64_t other_out_since = 0;
		if (wait != 4) other_out_since = 0;
		else if (!other_out_since) other_out_since = SDL_GetTicks();
		else if (SDL_GetTicks() - other_out_since > 8000) wait = 0;
		static int said_wait = 0;
		if (wait != said_wait && online.playing()) {
			static const char *what[5] = { "no one", "this player (the match's start)", "the other (the match's start)", "this player (a rematch)", "the other (a rematch)" };
			fprintf(stderr, "online: to press Start: %s\n", what[wait]);
		}
		said_wait = wait;
		if (online.in_room2() && wait != 3) wait = 0;   // (hotfix 4: in a room, "press Start" only for this player's rematch)
		const bool press = wait == 1 || wait == 3;
		// (a room's host, someone in its line: the guest about to make way for them, said for the moment before)
		std::string r2_name;
		const int r2_banner = online.room2_banner(r2_name), r2_ready = online.room2_ready_left();
		const RoomMember *r2m = online.room2();
		if (online.making_way()) menu.set_banner(tr::BANNER_NEXT_IN_LINE, tr::fill(tr::BANNER_MAKES_WAY, { { "name", online.opponent() } }));
		else if (r2_ready >= 0) {   // (a Rooms 2 room's ready check: this player called, its seconds counting down)
			const std::string stays = !r2m ? "" : r2m->holder == "a" ? r2m->a.name : r2m->holder == "b" ? r2m->b.name : r2m->has_a ? r2m->a.name : r2m->b.name;
			menu.set_banner(tr::fill(tr::ROOM2_GET_READY_N, { { "n", std::to_string(r2_ready) } }), (stays.empty() ? std::string(tr::ROOM2_CHIP_YOUR_TURN) : tr::fill(tr::ROOM2_YOU_PLAY, { { "name", stays } })));   // (hotfix 4: no AWAY hint here, too quick to read; the menu says it)
			static uint64_t ready_since = 0;
			static bool shot_taken = false;
			if (!ready_since) ready_since = SDL_GetTicks();
			if (getenv("VF2_ROOM2_SHOT") && !shot_taken && SDL_GetTicks() - ready_since > 1000) { shot_taken = true; room2_shot = true; }
		} else if (r2_banner == 1) menu.set_banner(tr::fill(tr::ROOM2_LOST_NEXT, { { "name", r2_name } }), tr::ROOM2_TO_LINE);
		// (no HERE COMES A NEW CHALLENGER nor the winner's "you stay on" over the game (2, 4): the versus screen says who's on
		// next, nothing tacked on between the room's matches)
		else if (r2_banner == 3) menu.set_banner(tr::ROOM2_YOURE_NEXT);
		else if (r2_banner == 5 && r2m) menu.set_banner(room2_streak_text(r2m->streak), tr::fill(tr::ROOM2_FORFEIT, { { "name", r2_name } }));
		else menu.set_banner(press ? std::string(tr::BANNER_PRESS) : wait ? tr::fill(tr::BANNER_WAITING_FOR, { { "name", online.opponent() } }) : "",
		                     wait == 2 ? std::string(tr::BANNER_TO_PRESS_START) : wait == 3 ? std::string(tr::BANNER_FOR_REMATCH) : wait == 4 ? std::string(tr::BANNER_TO_PRESS_REMATCH) : "", press ? start_button() : "");
		if (menu.is_open() && online.in_room2()) menu.set_banner("");   // (a Rooms 2 room's banners never over the menu's buttons: its page says the same)
		// (a Rooms 2 room's next match, seated or watched, on its way: its versus screen, the two at the table as the lobby has
		// them, held over the last picture till the match is up, how it's going in its line (connecting, catching up), never a
		// notice's card come and gone between the room's matches: one versus screen from the seat to the fight)
		const bool r2_next_vs = r2m && online.in_room2() && r2m->has_a && r2m->has_b && (r2m->phase == "CONNECTING" || r2m->phase == "PLAYING") &&
		                        !interrupted && (online.starting() || (online.waiting() && r2m->in_seat) || online.watch_between() ||
		                                         (online.watching() && !online.watch_showing()) ||
		                                         (online.watching() && r2m->phase == "CONNECTING" && online.watch_still(700)));
		// (release: a watched match shown runs on while the next pair connects, its ending and replay seen (the owner: "let the
		// replay play a bit longer"); 6b: its frames stopped (side a's stream ends at the loser's out), the versus screen over
		// it at once, hotfix 4's cover, never a still picture till the 6 s let-go)
		static uint64_t r2_vs_since = 0;   // (its line says how it's going only after a moment: a quick start never shows "catching up")
		static int r2_vs_pct = -1;   // (6h: the highest "Catching up n%" said for this match's catch-up: never lower after it, the owner's 80, 90, 95, then 0%)
		static uint64_t r2_vs_match = 0;   // (the match it's for: a new match's catch-up counts from its own start)
		static bool r2_vs_short = false;   // (that match's catch-up a few seconds' worth when it began: no percentage, its picture in a moment)
		if (!r2_next_vs) { r2_vs_since = 0; r2_vs_pct = -1; r2_vs_match = 0; r2_vs_short = false; }
		else if (!r2_vs_since) r2_vs_since = SDL_GetTicks();
		// (hotfix 2, foops: a watcher in the line who opened the room page saw it flash: the versus screen set again each frame
		// under it. One owner: the room page while it's open, the versus screen down meanwhile)
		if (r2_next_vs && menu.is_open()) menu.hide_versus();
		else if (r2_next_vs) {
			// (6h: the percentage only while catching up for real, and never down on one versus screen: a joiner's catch-up of the
			// match over (the lobby's frames of it run out) then the next pair's, from its own start, said as getting the match till
			// it's past the last said or shown; else the watch's own words: getting the match, its start, over)
			// (12: the lobby's count grows with the live match as it's caught up, so frame/total dips a little at each answer: the
			// highest said stays up (never "Getting the match..." back and forth), till this match's watch is over or another's begins)
			const bool catching = online.watching() && online.watch_has_match() && !online.watch_showing() && !online.watch_between();
			const int pct = catching && online.watch_catching() ? online.watch_progress() : -1;
			if (pct >= 0 && online.watch_match_id() != r2_vs_match) {
				r2_vs_match = online.watch_match_id();
				r2_vs_pct = -1;
				r2_vs_short = online.watch_behind() < 300;   // (5 s of frames: the next pair's match just begun, or a moment behind: "1%" then the picture said as getting it)
			}
			if (pct > r2_vs_pct && pct > 0 && !r2_vs_short) r2_vs_pct = pct;   // (0%: no frame run yet, said as getting the match)
			const bool said = catching && r2_vs_pct > 0 && online.watch_match_id() == r2_vs_match;
			const std::string how = said ? tr::fill(tr::WATCH_CATCHING_UP, { { "pct", std::to_string(r2_vs_pct) } })
			                       : pct >= 0 ? std::string(tr::WATCH_GETTING)   // (hotfix 5: from WATCH on)
			                       : SDL_GetTicks() - r2_vs_since < 3000 && !online.watching() ? std::string() : online.watching() ? online.watch_status() : online.status();
			menu.show_versus({ tr::VS_PLAYER_1, r2m->a.name, tr::VS_PLAYER_2, r2m->b.name, how, online.watching() ? std::string(tr::WATCHING_HOW_TO_STOP) : std::string(),
			                   false, r2m->a.country, r2m->b.country }, 1.0);
		}
		if (interrupted)
			menu.set_notice(tr::fill(tr::BANNER_WAITING_FOR, { { "name", online.opponent() } }), tr::fill(tr::NOTICE_DROPPED, { { "n", std::to_string(online.hold_left()) } }),
			                tr::NOTICE_CARRIES_ON);
		else if (r2_next_vs || (online.in_room2() && online.watch_between())) menu.set_notice("");   // (said in the versus screen's line; between the room's matches nothing)
		// (10 Dec, VF4's: a room's watcher whose two left before their match began kept STARTING THE MATCH, "Getting the
		// match...", up over the room page, the two fighting for the top. In a Rooms 2 room it's said only while a match
		// is on at its table, and never over its page: the room page says what's going on)
		else if (online.in_room2() && online.watching() && (menu.is_open() || !(r2m && (r2m->phase == "CONNECTING" || r2m->phase == "PLAYING"))))
			menu.set_notice("");
		else if (online.starting()) menu.set_notice(tr::NOTICE_STARTING, online.status());
		else if (online.watch_between()) menu.set_notice(tr::MATCH_OVER, online.watch_status());   // (a watched match over: not its last picture, still)
		else menu.set_notice("");
		std::string line;
		if (cfg.online.show_connection && online.waiting() && !online.starting())   // (playing alone meanwhile: still waiting, and where)
			line = online.phase() == Online::Phase::hosting && online.by_code() && !online.is_random()
				? (online.room_code().empty() ? std::string(tr::LINE_HOSTING_A_ROOM) : tr::fill(tr::LINE_HOSTING_ROOM, { { "code", online.room_code() } })) + "   " + online.status()
				: online.phase() == Online::Phase::hosting && !online.by_code()
				? tr::fill(tr::LINE_HOSTING_AT, { { "address", online.local_address().empty() ? std::string(tr::LINE_NO_NETWORK) : online.local_address() } }) + "   " + online.status()
				: online.status();
		static game_menu::net_cells cells;
		static uint64_t cells_at = 0;
		static bool had_cells = false;
		if (!online.playing() || (!cfg.online.show_connection && !online.watching()) || menu.versus_showing()) {
			had_cells = false;
			menu.set_net(menu.versus_showing() ? std::string() : line, 0);
		} else if (!had_cells || SDL_GetTicks() - cells_at >= 250 || online.interrupted() != cells.interrupted) {
			had_cells = online.connection(cells, cfg.online.show_connection == 2 && !online.watching());
			cells_at = SDL_GetTicks();
			if (had_cells) menu.set_net(cells);
			else menu.set_net(std::string(), 0);
		}
		// the Online page as things change: its rows made again with the phase, its status lines a few times a second
		static int room2_was = 0;
		const int room2_now = online.room2_version();
		if (menu.is_open() && room2_now != room2_was && menu.top_name() == tr::P_ONLINE.c_str() && !menu.capturing()) {
			room2_was = room2_now;   // (a Rooms 2 room's page: the table, the line, watching or not)
			menu.replace(online_page(), -1);
		} else if (menu.is_open() && online.room2_ready_left() >= 0 && menu.top_name() == tr::P_ONLINE.c_str() && SDL_GetTicks() - online_refresh_t > 250) {
			online_refresh_t = SDL_GetTicks();   // (its ready check's countdown)
			menu.refresh();
		} else if (menu.is_open() && (online.phase() != online_was || online.room_code() != online_code_was) && menu.top_name() == tr::P_ONLINE.c_str() && !menu.capturing())
			menu.replace(online_page(), -1);
		else if (menu.is_open() && online.phase() != online_was && !menu.capturing())
			menu.refresh();
		else if (menu.is_open() && online.playing() && !menu.capturing() && SDL_GetTicks() - online_refresh_t > 500) {
			online_refresh_t = SDL_GetTicks();
			menu.refresh();
		}
		else if (menu.is_open() && online.waiting() && SDL_GetTicks() - online_refresh_t > 250) {
			online_refresh_t = SDL_GetTicks();
			static std::string said;
			if (const std::string now = online.status(); now != said) { said = now; menu.refresh(); }
		}
		else if (menu.is_open() && online.phase() == Online::Phase::off && menu.top_name() == tr::P_ONLINE.c_str() && !menu.capturing())
			// (the Online screen, the room browser: the rooms asked for every 15 s and the page made again as they change,
			// the room selected kept; how many play at random, as the lobby says. Not a match's end, nor a try that failed)
			online_menu::keep_up(online, cfg.online, menu, online_page);
		online_was = online.phase();
		if (!menu.capturing()) online_code_was = online.room_code();
	};

	// ---- test hooks ----
	std::vector<std::pair<SDL_Scancode, uint64_t>> test_keys;   // VF2_KEYS
	if (const char *k = getenv("VF2_KEYS"))
		for (std::string all = std::string(k) + ","; !all.empty(); all.erase(0, all.find(',') + 1)) {
			const std::string t = all.substr(0, all.find(','));
			const size_t at = t.find('@');
			if (at != std::string::npos)
				test_keys.push_back({ SDL_GetScancodeFromName(t.substr(0, at).c_str()), strtoull(t.c_str() + at + 1, nullptr, 10) });
		}
	uint64_t window_shot = 0;   // the frame of a VF2_KEYS press whose window to write, 3 frames on
	std::vector<std::string> menu_keys;   // VF2_MENU_KEYS
	if (const char *k = getenv("VF2_MENU_KEYS"))
		for (std::string t, all = std::string(k) + ","; !all.empty(); all.erase(0, all.find(',') + 1))
			if (!(t = all.substr(0, all.find(','))).empty()) menu_keys.push_back(t);
	// VF2_FLICKER=dir: each new picture on show read back and set against the two before it (pixels
	// that change and change back: a flicker), counted in dir/flicker.txt, the worst saved
	const int test_stage = getenv("VF2_STAGE") ? atoi(getenv("VF2_STAGE")) : -1;
	const char *flicker_dir = getenv("VF2_FLICKER");
	struct { FILE *log = nullptr; std::vector<u32> prev1, prev2; int w = 0, h = 0, n = 0, saved = 0; uint64_t total = 0, pics = 0, worst = 0, save_from = 0, save_min = 200; } flicker;
	if (const char *f = getenv("VF2_FLICKER_MIN")) flicker.save_min = strtoull(f, nullptr, 10);
	if (const char *f = getenv("VF2_FLICKER_FROM")) flicker.save_from = strtoull(f, nullptr, 10);
	if (flicker_dir) flicker.log = fopen((std::string(flicker_dir) + "/flicker.txt").c_str(), "w");
	if (flicker_dir && !flicker.log) flicker_dir = nullptr;
	std::vector<int64_t> shots_at;        // VF2_SHOT_AT
	if (const char *k = getenv("VF2_SHOT_AT"))
		for (std::string all = std::string(k) + ","; !all.empty(); all.erase(0, all.find(',') + 1))
			if (all.find(',') > 0) shots_at.push_back(atoll(all.c_str()));
	// VF2_TEST_VJOY=b3@200,h1@260,+0@300,q@900,...: the virtual stick's button 3, its hat up (1, 2 right, 4 down,
	// 8 left), axis 0 to its + end held from those passes of the loop (8 passes); q: quit then (a run that saves)
	struct vjoy_press { char what; int n; int64_t at; };
	std::vector<vjoy_press> vjoy_presses;
	if (const char *k = getenv("VF2_TEST_VJOY"))
		for (std::string all = std::string(k) + ","; !all.empty(); all.erase(0, all.find(',') + 1)) {
			const std::string t = all.substr(0, all.find(','));
			const size_t at = t.find('@');
			if (t.size() < 2 || at == std::string::npos) continue;
			vjoy_presses.push_back({ t[0], atoi(t.c_str() + 1), atoll(t.c_str() + at + 1) });
		}
	// VF2_PAD_KEYS: virtual pads (SDL's), plugged and pressed at passes
	struct pad_event { int64_t at; int pad; std::vector<std::string> buttons; int hold; };
	std::vector<pad_event> pad_events;
	std::vector<std::pair<SDL_JoystickID, SDL_Joystick *>> vpads;
	std::vector<std::unique_ptr<std::string>> vpad_names;   // (each kept while its pad is plugged in)
	if (const char *k = getenv("VF2_PAD_KEYS"))
		for (std::string all = std::string(k) + ","; !all.empty(); all.erase(0, all.find(',') + 1)) {
			const std::string t = all.substr(0, all.find(','));
			const size_t at = t.find('@');
			if (at == std::string::npos) continue;
			pad_event ev{ atoll(t.c_str() + at + 1), -1, {}, 4 };
			if (const size_t sl = t.find('/', at); sl != std::string::npos) ev.hold = atoi(t.c_str() + sl + 1);
			const std::string what = t.substr(0, at);
			if (what == "plug" || what == "unplug") ev.buttons = { what };
			else if (const size_t c = what.find(':'); c != std::string::npos) {
				ev.pad = atoi(what.c_str()) - 1;
				for (std::string b, rest = what.substr(c + 1) + "+"; !rest.empty(); rest.erase(0, rest.find('+') + 1))
					if (!(b = rest.substr(0, rest.find('+'))).empty()) ev.buttons.push_back(b);
			}
			pad_events.push_back(ev);
		}
	auto pad_hooks = [&](int64_t pass) {
		for (const pad_event &ev : pad_events) {
			if (ev.buttons.size() == 1 && ev.buttons[0] == "plug" && ev.at == pass) {
				SDL_VirtualJoystickDesc d;
				SDL_INIT_INTERFACE(&d);
				d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
				d.naxes = SDL_GAMEPAD_AXIS_COUNT;
				d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
				d.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
				d.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
				vpad_names.push_back(std::make_unique<std::string>("Virtual pad " + std::to_string(vpads.size() + 1)));
				const std::string &name = *vpad_names.back();
				d.name = name.c_str();
				d.product_id = Uint16(0x100 + vpads.size());   // (each its own GUID)
				const SDL_JoystickID id = SDL_AttachVirtualJoystick(&d);
				vpads.push_back({ id, id ? SDL_OpenJoystick(id) : nullptr });
				fprintf(stderr, "test: %s plugged in at pass %lld\n", name.c_str(), (long long)pass);
			} else if (ev.buttons.size() == 1 && ev.buttons[0] == "unplug" && ev.at == pass && !vpads.empty()) {
				if (vpads.back().second) SDL_CloseJoystick(vpads.back().second);
				SDL_DetachVirtualJoystick(vpads.back().first);
				vpads.pop_back();
				fprintf(stderr, "test: a virtual pad unplugged at pass %lld\n", (long long)pass);
			} else if (ev.pad >= 0 && ev.pad < int(vpads.size()) && vpads[ev.pad].second && (pass == ev.at || pass == ev.at + ev.hold)) {
				const bool down = pass == ev.at;
				for (const std::string &b : ev.buttons) {
					if (b == "lefttrigger" || b == "righttrigger")
						SDL_SetJoystickVirtualAxis(vpads[ev.pad].second, b == "lefttrigger" ? SDL_GAMEPAD_AXIS_LEFT_TRIGGER : SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, down ? 32767 : -32768);
					else
						SDL_SetJoystickVirtualButton(vpads[ev.pad].second, SDL_GetGamepadButtonFromString(b.c_str()), down);
				}
			}
		}
	};
	if (std::any_of(pad_events.begin(), pad_events.end(), [](const pad_event &ev) { return ev.at <= 0; })) {
		pad_hooks(0);   // the pads plugged in from the start
		SDL_UpdateJoysticks();
		open_pads();
	}

	bool shown = false;   // the window: shown with its first picture
	// The renderer's textures gone (Direct3D 11/12 and Vulkan after a device reset: every handle
	// still there, the texture behind it not; Direct3D 9's render targets after a reset): every
	// texture let go of and made again, whatever is on show (playing, paused, the menu, a picture
	// drawn on the CPU or the GPU, one being drawn alongside), and the picture on show drawn again
	// as it was. VF2_RESET_AT=pass,...: tests, as if the device had been reset at those passes.
	auto textures_lost = [&](bool device) {
		if (device) {
			crt_paint.lost();
			for (auto &t : flag_tex) if (t) { SDL_DestroyTexture(t); t = nullptr; }   // (made again when next drawn)
			if (preview_tex) { SDL_DestroyTexture(preview_tex); preview_tex = nullptr; }   // (Customize's preview: made again from its last picture when next drawn)
		}
		fprintf(stderr, "the renderer's %s reset: its textures made again\n", device ? "device" : "targets");
		if (async_pending) {   // (its texture may be gone: nothing unlocked into it, the picture dropped)
			m.render_wait();
			if (g3.dev) g3.dev->finish();
			async_pending = gpu.pending = async_in_buf = g3.pending = false;
		}
		gpu_pic.lost();
		g3_free();
		gpu.shown = false;
		glass.drop();
		menu.textures_lost();
		if (!make_texture()) { running = false; return; }
		redraw_shown();
	};
	std::vector<int64_t> resets_at;
	if (const char *r = getenv("VF2_RESET_AT"))
		for (const char *q = r; *q; ) { resets_at.push_back(atoll(q)); while (*q && *q != ',') q++; if (*q) q++; }
	// VF2_PICTURE_LOG=file: a line a pass of the loop (tests: where time goes around scene changes):
	// the pass, game frame, frames run, the picture (new, smooth at a moment, held by scene sync,
	// or the same one again), and ms running, waiting for the drawing, drawing, sending up, putting
	// on screen, the pass in all; the 3D drawn early for a change of its RAMs (deferred pictures);
	// the RAM changes; scene sync's delay; pipelining; the scale; and what else happened (pass_note:
	// textures made, the governor's steps).
	FILE *picture_log = getenv("VF2_PICTURE_LOG") ? fopen(getenv("VF2_PICTURE_LOG"), "w") : nullptr;
	if (picture_log) fprintf(picture_log, "pass frame due picture alpha run wait draw upload blit present pass_ms deferred_ms deferred_n ram_changes delay pipelined scale moment3d notes polygons\n");
	int64_t passes = 0;   // passes of the loop (the test hooks')
	int fps_shown = 0;    // new pictures shown (Show FPS), counted over half a second
	bool hold_on = false; // the last frame run held back by scene sync on purpose (counted as shown)
	uint64_t fps_since = SDL_GetTicksNS();
	apply_perf_hints();
#if defined(__ANDROID__)
	if (cfg.perf_hints && !getenv("VF2_NO_PERF_HINTS")) {
		if (perf_hints_up)
			fprintf(stderr, "performance hints: a session on %d threads, %.2f ms a frame\n", row_pool::get().threads(), 1000.0 / FRAME_HZ);
		else if (sysinfo::perf_hints_available())
			fprintf(stderr, "performance hints: the session wouldn't start\n");
		else
			fprintf(stderr, "performance hints: none this phone has (Android 13 and up)\n");
	}
#endif
	// Fullscreen: F11, Alt+Enter, or F (F only while no player has it as a control; the menu takes
	// keys first, so a key being bound there isn't one)
	auto fullscreen_key = [&](const SDL_KeyboardEvent &k) {
		if (k.scancode == SDL_SCANCODE_RETURN && (k.mod & SDL_KMOD_ALT)) return true;
		if (k.scancode != SDL_SCANCODE_F || (k.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI))) return false;
		for (const auto &c : cfg.ctl)
			for (int a = 0; a < C_COUNT; a++) if (c.key[a] == SDL_SCANCODE_F || c.key2[a] == SDL_SCANCODE_F) return false;   // (first or second)
		return true;
	};
	// The free camera each pass: flown by the time passed (the keys held, the mouse's moves the events gathered, the
	// pads), View + R3 on any pad turning it on and off, off as an online match is played; the mouse captured while
	// it's flown (not with the menu open, nor the window out of focus). And VF2_TEST_FREECAM's steps.
	float fc_mouse[2] = { 0, 0 };
	uint64_t fc_t = SDL_GetTicksNS(), fc_clock_stopped = 0;
	struct fc_step { uint64_t at; std::string what, arg; };
	std::vector<fc_step> fc_steps;
	if (const char *t = getenv("VF2_TEST_FREECAM")) {
		std::string all = t;
		for (size_t i = 0; i < all.size();) {
			size_t j = all.find(',', i);
			// (a move's own commas: its three numbers)
			std::string item = all.substr(i, j == std::string::npos ? std::string::npos : j - i);
			if (item.rfind("move@", 0) == 0) for (int k = 0; k < 2 && j != std::string::npos; k++) j = all.find(',', j + 1);
			item = all.substr(i, j == std::string::npos ? std::string::npos : j - i);
			const size_t at = item.find('@'), eq = item.find('=');
			if (at != std::string::npos)
				fc_steps.push_back({ uint64_t(atoll(item.c_str() + at + 1)), item.substr(0, at), eq == std::string::npos ? "" : item.substr(eq + 1) });
			if (j == std::string::npos) break;
			i = j + 1;
		}
	}
	auto freecam_pass = [&] {
		const uint64_t now = SDL_GetTicksNS();
		const double dt = std::clamp(double(now - fc_t) / 1e9, 0.0, 0.1);
		fc_t = now;
		static bool combo_was[2], y_was[2], lb_was[2], rb_was[2];
		for (int p = 0; p < 2; p++) {
			SDL_Gamepad *g = pads[p];
			const bool combo = g && SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_BACK) && SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_RIGHT_STICK);
			if (combo && !combo_was[p] && !menu.is_open()) set_freecam(!freecam, true);
			combo_was[p] = combo;
		}
		if (freecam && fc_blocked()) set_freecam(false, false);   // (an online match being played: off)
		const bool fly = freecam && !menu.is_open() && !suspended;
		const bool focus = !hidden && SDL_GetKeyboardFocus() == win;
		if (SDL_GetWindowRelativeMouseMode(win) != (fly && focus)) SDL_SetWindowRelativeMouseMode(win, fly && focus);
		if (fly) {
			constexpr double MOUSE = 0.12, ARROWS = 90, STICK = 120;   // (degrees a pixel; a second)
			double fwd = 0, right = 0, up = 0, mul = 1;
			double yaw = fc_mouse[0] * MOUSE, pitch = -fc_mouse[1] * MOUSE;
			if (focus) {
				const bool *ks = SDL_GetKeyboardState(nullptr);
				fwd += ks[SDL_SCANCODE_W] - ks[SDL_SCANCODE_S];
				right += ks[SDL_SCANCODE_D] - ks[SDL_SCANCODE_A];
				up += (ks[SDL_SCANCODE_E] || ks[SDL_SCANCODE_SPACE]) - (ks[SDL_SCANCODE_Q] || ks[SDL_SCANCODE_LCTRL] || ks[SDL_SCANCODE_RCTRL]);
				if (ks[SDL_SCANCODE_LSHIFT] || ks[SDL_SCANCODE_RSHIFT]) mul *= 4;
				if (ks[SDL_SCANCODE_LALT] || ks[SDL_SCANCODE_RALT]) mul *= 0.25;
				yaw += ARROWS * dt * (ks[SDL_SCANCODE_RIGHT] - ks[SDL_SCANCODE_LEFT]);
				pitch += ARROWS * dt * (ks[SDL_SCANCODE_UP] - ks[SDL_SCANCODE_DOWN]);
			}
			for (int p = 0; p < 2; p++) {
				SDL_Gamepad *g = pads[p];
				if (!g || (p == 1 && pads[1] == pads[0])) continue;
				auto axis = [&](SDL_GamepadAxis a) {   // (a dead zone of 0.15, then squared)
					const double v = std::clamp(SDL_GetGamepadAxis(g, a) / 32767.0, -1.0, 1.0), m = (std::fabs(v) - 0.15) / 0.85;
					return m <= 0 ? 0.0 : std::copysign(m * m, v);
				};
				auto btn = [&](SDL_GamepadButton b) { return SDL_GetGamepadButton(g, b); };
				fwd -= axis(SDL_GAMEPAD_AXIS_LEFTY);
				right += axis(SDL_GAMEPAD_AXIS_LEFTX);
				up += axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) - axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
				yaw += STICK * dt * axis(SDL_GAMEPAD_AXIS_RIGHTX);
				pitch -= STICK * dt * axis(SDL_GAMEPAD_AXIS_RIGHTY);
				if (btn(SDL_GAMEPAD_BUTTON_LEFT_STICK)) mul *= 4;
				const bool lb = btn(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER), rb = btn(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER), y = btn(SDL_GAMEPAD_BUTTON_NORTH);
				if (lb && !lb_was[p]) fc_speed = std::max(fc_speed / 1.25, 1.0 / 16);
				if (rb && !rb_was[p]) fc_speed = std::min(fc_speed * 1.25, 16.0);
				if (y && !y_was[p]) m.freecam_reset();
				lb_was[p] = lb; rb_was[p] = rb; y_was[p] = y;
			}
			fwd = std::clamp(fwd, -1.0, 1.0); right = std::clamp(right, -1.0, 1.0); up = std::clamp(up, -1.0, 1.0);
			// (a ring's width in about 3 s at the speed's start)
			const double step = m.freecam_unit() / 3 * fc_speed * mul * dt;
			if (fwd || right || up || yaw || pitch) m.freecam_fly(float(fwd * step), float(right * step), float(up * step), float(yaw), float(pitch));
		}
		fc_mouse[0] = fc_mouse[1] = 0;
		// (tests)
		const bool stopped_now = suspended || (!online.playing() && (paused || menu.is_open() || online.starting() || online.in_room2()));
		if (stopped_now) fc_clock_stopped++;
		const uint64_t clock = game_frame + fc_clock_stopped;
		if (fc_path.loaded) {
			m.freecam_fighters();   // (where the fighters are, for the path's picture: read only)
			for (freecam::Path::Event &e : fc_path.events) {
				if (e.done || double(clock) < e.t) continue;
				e.done = true;
				fprintf(stderr, "(test) the free camera's path: %s at %llu (frame %llu)\n", e.what.c_str(), (unsigned long long)clock, (unsigned long long)game_frame);
				if (e.what == "on") set_freecam(true, false);
				else if (e.what == "off") set_freecam(false, false);
				else if (e.what == "pause") paused = true;
				else if (e.what == "unpause") paused = false;
				else if (e.what == "quit") running = false;
			}
		}
		while (!fc_steps.empty() && clock >= fc_steps.front().at) {
			const fc_step st = fc_steps.front();
			fc_steps.erase(fc_steps.begin());
			const double v = atof(st.arg.c_str()), u = m.freecam_unit();
			fprintf(stderr, "test: free camera: %s %s at frame %llu (clock %llu)\n", st.what.c_str(), st.arg.c_str(), (unsigned long long)game_frame, (unsigned long long)clock);
			if (st.what == "on") set_freecam(true, false);
			else if (st.what == "off") set_freecam(false, false);
			else if (st.what == "reset") m.freecam_reset();
			else if (st.what == "yaw") m.freecam_fly(0, 0, 0, float(v), 0);
			else if (st.what == "pitch") m.freecam_fly(0, 0, 0, 0, float(v));
			else if (st.what == "move") {
				double f = 0, r = 0, up = 0;
				sscanf(st.arg.c_str(), "%lf,%lf,%lf", &f, &r, &up);
				m.freecam_fly(float(f * u), float(r * u), float(up * u), 0, 0);
			} else if (st.what == "pause") paused = true;
			else if (st.what == "resume") paused = false;
			else if (st.what == "shot") {
				std::vector<uint32_t> px;
				int w = 0, h = 0;
				shown_pixels(px, w, h);
				write_png(("build/host_fc_" + st.arg + ".png").c_str(), px.data(), w, h);
			}
		}
	};
	while (running) {
		const int64_t pass = passes++;
		marker_done(false);
		// (tests: a room hosted, or joined with its code, or a random opponent looked for, as the menu would, once the
		// game's past its start)
		if ((arg_host || !arg_join.empty()) && pass == 60) {   // (--host, --join: by address, the Online screen showing it)
			online_page();   // (the identity, as opening the Online page sets it)
			OnlineSettings os = cfg.online;
			if (os.name.empty()) os.name = "PLAYER";   // (no name asked for: the command line's)
			if (arg_port) os.port = arg_port;
			if (!arg_join.empty()) os.address = cfg.online.address = online_menu::clean_address(arg_join);   // (the Online screen says where)
			tr::line err;
			if (!(arg_host ? online.host(os, err) : online.join(os, err))) fprintf(stderr, "online: %s: %s\n", arg_host ? "--host" : "--join", err.en().c_str());
			else fprintf(stderr, "online: %s from the command line\n", arg_host ? "hosting by address" : ("joining " + os.address).c_str());
			if (menu.ready()) {
				if (menu.is_open()) menu.close();
				menu.open(main_page());
				menu.select_row(online_row());
				menu.push(online_page());
			}
		}
#ifdef VF2_KIDS
		// (tests: VF2_TEST_ADD_KIDS=a.zip,b.zip: Game > Add Virtua Fighter Kids' picker answering with those, at pass 60)
		if (static const char *t = getenv("VF2_TEST_ADD_KIDS"); t && pass == 60 && !add_pick && !kids_start.data.empty()) {
			add_pick = std::make_unique<zip_pick>();
			for (std::string all = std::string(t) + ","; !all.empty(); all.erase(0, all.find(',') + 1))
				if (const std::string f = all.substr(0, all.find(',')); !f.empty()) add_pick->files.push_back(f);
			add_pick->done = true;
		}
		if (add_pick && add_pick->done.load(std::memory_order_acquire)) {   // (Game > Add Virtua Fighter Kids: the zips chosen)
			if (add_pick->failed) add_error = tr::G_ADD_NO_PICKER;
			else if (!add_pick->files.empty()) {
				add_error = kids::add_files(kids_start, add_pick->files);
				if (add_error.empty()) {
					fprintf(stderr, "Game > Add Virtua Fighter Kids: its files copied to %s; the game starts again in it\n", kids::copy_to(kids_start).c_str());
					cfg.game = "kids";
					cfg_dirty = true;
					restart = true;
					running = false;
				} else fprintf(stderr, "Game > Add Virtua Fighter Kids: %s\n", add_error.c_str());
			}
			add_pick.reset();
			menu.refresh();
		}
#endif
		static const char *test_host_room = getenv("VF2_HOST_ROOM"), *test_join_code = getenv("VF2_JOIN_CODE"), *test_random = getenv("VF2_RANDOM");
		// a link (the command line, a Mac's open-URL event, or handed over by another copy): once the game's up, into
		// the room or the match, as Online > Enter code (only the link's own form: links::parse)
		if (pass % 60 == 0) { std::string handed; if (links::take(data, handed)) arg_link = handed; }
		if (!arg_link.empty() && pass >= 60 && menu.ready()) {
			links::Link l;
			const std::string url = arg_link;
			arg_link.clear();
			if (!links::parse(url, l)) fprintf(stderr, "links: not a link this game takes: %s\n", Online::log_masked(url.substr(0, 40)).c_str());
			else if (const tr::line no = online_menu::link_refused(online); !no.empty()) { menu.toast(no.str()); fprintf(stderr, "links: %s %s: not now (%s)\n", l.action.c_str(), l.code.c_str(), no.en().c_str()); }
			else {
				online_page();   // (the identity, as opening the Online page sets it)
				tr::line err;
				const bool ok = online_menu::follow_link(online, cfg.online, menu, [&] { cfg_dirty = true; }, l.action, l.code, [&] {
					if (menu.is_open()) menu.close();
					menu.open(main_page());
					menu.select_row(online_row());
					menu.push(online_page());
				}, err);
				fprintf(stderr, "links: %s %s%s%s\n", l.action.c_str(), l.code.c_str(), ok ? "" : (": " + err.en()).c_str(), ok && cfg.online.name.empty() && l.action != "watch" ? " (a name asked for first)" : "");
				SDL_RaiseWindow(win);
			}
		}
		// Tests, Rooms 2 (docs/netplay.md): VF2_ROOM2_CREATE=1 creates a room at pass 60, as Online > Create room (the code
		// in log.txt; a lobby without Rooms 2: a room as before); VF2_ROOM2_ENTER=CODE enters that room at pass 60 (its
		// line, watching its match); VF2_ROOM2_READY=now|esc|away READY or AWAY: Start 1 s into GET READY
		// (now: seated at once), Esc then (esc: AWAY, the first time), or AWAY as soon as in the room (away); unset: seated
		// by itself when GET READY's 3 s are up; VF2_ROOM2_FIGHT=win|lose this player's input at the room's table: Start when the match wants it, then
		// random play (win) or nothing (lose), the loser's Start for a rematch only s seconds after they're out with
		// VF2_ROOM2_REMATCH_AFTER=s (and with win, VF2_ROOM2_WINNER_IDLE=1: no input once the match is decided, the computer
		// beating this player, who then presses Start to go on); VF2_ROOM2_LEAVE_AT=N Leave room at pass N; VF2_ROOM2_REGATHER_S=s the room's link
		// gathered again s seconds after it last was (between seats), not 5 hours; VF2_ROOM2_SHOT=1 the window to
		// build/host_room2_ready.png 1 s into GET READY; VF2_TEST_STORY_AT=s:open,s:key:K,s:text:T,s:shot:NAME,
		// s:close,s:leave,s:leaveline,s:joinline,s:closeroom,s:readyon,s:readyoff at s seconds from the start (the Online
		// page opened, a key, a code typed, the window to build/story_NAME.png, the menu closed, Leave room, Leave line,
		// Join the line, Close the room, READY: ON / OFF); VF2_TEST_VS_ROUNDS=n online matches first to n rounds (shorter matches); VF2_TEST_NET_DROP=S,D[,N] a
		// room session's packets dropped from S s for D s, the first N sessions; VF2_TEST_DESYNC_AT=F this process's
		// first room session's desync check out of step from frame F
		static const char *test_r2_create = getenv("VF2_ROOM2_CREATE"), *test_r2_enter = getenv("VF2_ROOM2_ENTER");
		if ((test_r2_create || test_r2_enter) && pass == 60) {
			online_page();   // (the identity, as opening the Online page sets it)
			tr::line err;
			if (getenv("VF2_HOST_PUBLIC")) cfg.online.room_who = 2;
			if (getenv("VF2_ROOM2_RULE_CHANGE")) cfg.online.rule_change = true;   // (tests: the room made with Winner may change character on)
			if (!(test_r2_enter ? online.room2_enter(cfg.online, test_r2_enter, err) : online.room2_create(cfg.online, err)))
				fprintf(stderr, "online: (test) %s\n", err.en().c_str());
		}
		if (static const char *la = getenv("VF2_ROOM2_LEAVE_AT"); la && pass == atoll(la) && online.in_room2()) {
			fprintf(stderr, "online: (test) Leave room\n");
			online.room2_leave(false);
		}
		if (static const char *sa = getenv("VF2_TEST_STORY_AT"); sa) {
			struct Act { uint64_t ms; std::string what; };
			static std::vector<Act> acts = [&] {
				std::vector<Act> v;
				for (std::string all = std::string(sa) + ","; !all.empty(); all.erase(0, all.find(',') + 1)) {
					const std::string a = all.substr(0, all.find(','));
					if (a.find(':') != std::string::npos) v.push_back({ uint64_t(atof(a.c_str()) * 1000), a.substr(a.find(':') + 1) });
				}
				return v;
			}();
			for (auto it = acts.begin(); it != acts.end();) {
				if (SDL_GetTicks() < it->ms) { ++it; continue; }
				const std::string &w = it->what;
				if (w == "open") { if (menu.is_open()) menu.close(); menu.open(main_page()); menu.select_row(online_row()); menu.push(online_page()); }
				else if (w == "close") { if (menu.is_open()) menu.close(); }
				else if (w == "leave") online.room2_leave(false);
				else if (w == "leaveline" || w == "joinline") online.room2_line(w == "joinline");
				else if (w == "closeroom") online.room2_close();
				else if (w == "readyon" || w == "readyoff") online.room2_set_ready(w == "readyon");
				else if (w.rfind("shot:", 0) == 0) story_shot = "story_" + w.substr(5);
				else if (w.rfind("text:", 0) == 0) {   // (typed, as text: a code)
					static std::deque<std::string> kept;
					kept.push_back(w.substr(5));
					SDL_Event te{};
					te.type = SDL_EVENT_TEXT_INPUT;
					te.text.text = kept.back().c_str();
					SDL_PushEvent(&te);
				} else if (w.rfind("key:", 0) == 0) {
					const std::string kk = w.substr(4);
					const SDL_Scancode sc = kk == "esc" ? SDL_SCANCODE_ESCAPE : kk == "up" ? SDL_SCANCODE_UP : kk == "down" ? SDL_SCANCODE_DOWN : kk == "left" ? SDL_SCANCODE_LEFT
					                        : kk == "right" ? SDL_SCANCODE_RIGHT : kk == "enter" ? SDL_SCANCODE_RETURN : SDL_GetScancodeFromName(kk.c_str());
					SDL_Event k{};
					k.type = SDL_EVENT_KEY_DOWN;
					k.key.scancode = sc;
					k.key.key = SDL_GetKeyFromScancode(sc, SDL_KMOD_NONE, true);
					k.key.down = true;
					SDL_PushEvent(&k);
				}
				fprintf(stderr, "(test) story at %.1f s: %s\n", it->ms / 1000.0, w.c_str());
				it = acts.erase(it);
			}
		}
		static const char *test_watch = getenv("VF2_WATCH_CODE");
		if ((test_host_room || test_join_code || test_random || test_watch) && pass == 60) {
			online_page();   // (the identity, as opening the Online page sets it)
			tr::line err;
			if (getenv("VF2_HOST_PUBLIC")) cfg.online.room_who = 2;
			if (!(test_watch ? online.watch(cfg.online, test_watch, err) : test_random ? online.find_random(cfg.online, err)
			      : test_join_code ? online.join_room(cfg.online, test_join_code, err) : online.host_room(cfg.online, err)))
				fprintf(stderr, "online: (test) %s\n", err.en().c_str());
		}
		online_pass();
		const pace_window pace0 = pace;
		bool pass_cut = false;
		uint64_t pass_work = 0, pass_starved = 0;
		const uint64_t pass_t0 = SDL_GetTicksNS();
		pass_note = gov_note;   // (the governor's steps come at the end of a pass: told with the next)
		gov_note.clear();
		for (auto &[key, at] : test_keys)
			if (at && game_frame >= at) {
				SDL_Event k{};
				k.type = SDL_EVENT_KEY_DOWN;
				k.key.scancode = key;
				k.key.down = true;
				SDL_PushEvent(&k);
				window_shot = at;
				at = 0;
			}
		if (pass >= 30 && (pass - 30) % 6 == 0 && size_t((pass - 30) / 6) < menu_keys.size()) {
			static const std::map<std::string, SDL_Scancode> names = {
				{ "esc", SDL_SCANCODE_ESCAPE }, { "up", SDL_SCANCODE_UP }, { "down", SDL_SCANCODE_DOWN },
				{ "left", SDL_SCANCODE_LEFT }, { "right", SDL_SCANCODE_RIGHT }, { "enter", SDL_SCANCODE_RETURN } };
			const std::string &name = menu_keys[(pass - 30) / 6];
			auto it = names.find(name);
			const SDL_Scancode sc = it != names.end() ? it->second : SDL_GetScancodeFromName(name.c_str());
			if (sc != SDL_SCANCODE_UNKNOWN) {
				SDL_Event k{};
				k.type = SDL_EVENT_KEY_DOWN;
				k.key.scancode = sc;
				k.key.down = true;
				SDL_PushEvent(&k);
			}
		}
		if (pass > 0) pad_hooks(pass);
		// Game > Customize: looks put on or taken off where it's safe (cu.changed): the menu closed, offline, at the attract,
		// no player on a carrier; done already by a restart since (boot sets them)
		if (looks_due && looks_want_on() == m.random_fighters_on()) looks_due = false;
		if (looks_due && !menu.is_open() && !g_match_board && !online.playing() && m.looks_switch_safe()) {
			finish_async(false);
			apply_looks();
			if (!m.switch_looks_now()) fprintf(stderr, "looks: not the program known\n");
			looks_due = false;
			fprintf(stderr, "looks: %s without a restart, at the attract (game frame %llu)\n", m.random_fighters_on() ? "put on" : "taken off", (unsigned long long)game_frame);
		}
		if (preview && SDL_GetTicks() - preview_drawn > 500) preview->hold(true);   // (Customize's screen not shown: its board stops)
		// (online: its board let go, and its last picture; and with the menu closed, play on: its memory back, the next
		// menu booting it again, unseen)
		if (preview && (online.phase() != Online::Phase::off || g_match_board || !menu.is_open())) {
			preview_reaper.put(std::move(preview));
			if (preview_tex) SDL_DestroyTexture(preview_tex);
			preview_tex = nullptr;
			preview_seq = 0;
			preview_px.clear();   // (not put in again as textures_lost's would be: a new board's first picture its own)
		}
		// testing (Game > Customize's pictures): VF2_TEST_CUSTOMIZE="pass[:fighter:category:tab[:costume]]" opens the menu at
		// Game > Customize at that pass (the fighter, the category and its tab shown: customise::test_show); VF2_TEST_KEYS=
		// "key@pass,key@pass-pass2" presses a key there (held to pass2: J, L... the camera's), names as VF2_MENU_KEYS',
		// "ctrl+c" with Ctrl, "text:1A2B3C" typed. The window then: VF2_SHOT_AT
		if (static const char *tc = getenv("VF2_TEST_CUSTOMIZE"); vf2net::CUSTOMIZE_ON && tc && pass == atoll(tc)) {
			int f = 0, c = 0, t = 0, k = 0;
			if (const char *q = strchr(tc, ':')) sscanf(q + 1, "%d:%d:%d:%d", &f, &c, &t, &k);
			customise::test_show(f, c, t, k);
			if (!menu.is_open()) open_menu();
			open_customise();   // (from the main page, its row after Game)
		}
		if (static const char *tk = getenv("VF2_TEST_KEYS"); tk)
			for (std::string all = std::string(tk) + ","; !all.empty(); all.erase(0, all.find(',') + 1)) {
				const std::string t = all.substr(0, all.find(','));
				const size_t at = t.find('@');
				if (at == std::string::npos) continue;
				long long from = 0, to = -1;
				if (sscanf(t.c_str() + at + 1, "%lld-%lld", &from, &to) < 1) continue;
				if (to < from) to = from;
				std::string name = t.substr(0, at);
				if (name.rfind("text:", 0) == 0) {   // ("text:1A2B3C@pass": typed, as the keyboard's text comes: a hex colour, a name)
					if (pass != from) continue;
					static std::string typed;   // (kept: the event points at it till it's handled, this pass)
					typed = name.substr(5);
					SDL_Event k{};
					k.type = SDL_EVENT_TEXT_INPUT;
					k.text.text = typed.c_str();
					SDL_PushEvent(&k);
					continue;
				}
				const bool ctrl = name.rfind("ctrl+", 0) == 0;
				if (ctrl) name.erase(0, 5);
				static const std::map<std::string, SDL_Scancode> names = {
					{ "esc", SDL_SCANCODE_ESCAPE }, { "up", SDL_SCANCODE_UP }, { "down", SDL_SCANCODE_DOWN }, { "left", SDL_SCANCODE_LEFT },
					{ "right", SDL_SCANCODE_RIGHT }, { "enter", SDL_SCANCODE_RETURN }, { "delete", SDL_SCANCODE_DELETE }, { "home", SDL_SCANCODE_HOME } };
				const auto it = names.find(name);
				const SDL_Scancode sc = it != names.end() ? it->second : SDL_GetScancodeFromName(name.c_str());
				if (sc == SDL_SCANCODE_UNKNOWN || (pass != from && pass != to + 1)) continue;
				SDL_Event k{};
				k.type = pass == from ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
				k.key.scancode = sc;
				k.key.key = SDL_GetKeyFromScancode(sc, SDL_KMOD_NONE, true);
				k.key.mod = ctrl ? SDL_KMOD_LCTRL : SDL_KMOD_NONE;
				k.key.down = pass == from;
				SDL_PushEvent(&k);
			}
		for (const auto &t : vjoy_presses) {   // VF2_TEST_VJOY: each press held 8 passes
			const bool on = pass >= t.at && pass < t.at + 8;
			if (pass != t.at && pass != t.at + 8) continue;
			if (!test_vjoy && t.what != 'p' && t.what != 'q') continue;
			if (t.what == 'b') SDL_SetJoystickVirtualButton(test_vjoy, t.n, on);
			else if (t.what == 'h') SDL_SetJoystickVirtualHat(test_vjoy, 0, on ? Uint8(t.n) : SDL_HAT_CENTERED);
			else if (t.what == '+' || t.what == '-') SDL_SetJoystickVirtualAxis(test_vjoy, t.n, on ? (t.what == '+' ? 32767 : -32768) : 0);
			else if (t.what == 'q' && on) { SDL_Event q{}; q.type = SDL_EVENT_QUIT; SDL_PushEvent(&q); }
			else if (t.what == 'p' && on && !test_vjoy) attach_vjoy();
			if (on) fprintf(stderr, "test: the virtual stick: %c%d at pass %lld\n", t.what, t.n, (long long)pass);
		}
		for (int64_t at : resets_at)
			if (at == pass) { SDL_Event r{}; r.type = SDL_EVENT_RENDER_DEVICE_RESET; SDL_PushEvent(&r); }
		if (static const char *rs = getenv("VF2_TEST_RESIZE"); rs) {   // (tests: the window resized as by hand, "WxH@pass", "WxH+X+Y@pass")
			int rw = 0, rh = 0, rx = 0, ry = 0;
			long long at = 0;
			if (sscanf(rs, "%dx%d+%d+%d@%lld", &rw, &rh, &rx, &ry, &at) == 5 && pass == at) { SDL_SetWindowSize(win, rw, rh); SDL_SetWindowPosition(win, rx, ry); SDL_SyncWindow(win); }
			else if (sscanf(rs, "%dx%d@%lld", &rw, &rh, &at) == 3 && pass == at) { SDL_SetWindowSize(win, rw, rh); SDL_SyncWindow(win); }
		}
		if (getenv("VF2_TEST_WINDOW_LOG") && pass % 20 == 0) {   // (tests: the window's pixels and Window size)
			int pw = 0, ph = 0, x = 0, y = 0, lw = 0, lh = 0;
			SDL_RendererLogicalPresentation mode;
			SDL_GetWindowSizeInPixels(win, &pw, &ph);
			SDL_GetWindowPosition(win, &x, &y);
			SDL_GetRenderLogicalPresentation(ren, &lw, &lh, &mode);
			fprintf(stderr, "test: pass %lld: the window %d x %d pixels at %d, %d, window_scale %d, the picture %d x %d\n",
			        (long long)pass, pw, ph, x, y, cfg.window_scale, lw, lh);
		}
		if (window_rescale) { window_rescale = false; apply_window_scale(); menu.refresh(); }   // (the last pass's events asked)
		if (window_moved) { window_moved = false; remember_window(); }
		SDL_Event e;
		if (prac.phase != practice_state::OFF) {   // (Practice: its overlay hidden while paused; the dummy's fighter or the stage changed: the select again once the menu's closed, the recording kept)
			if (menu.is_open()) { practice_hide(); prac.start_was = true; }   // (a Start still held as the menu closes isn't a new press: no Reset position)
			else if (prac.redo || prac.redo_cpu) {
				set_freecam(false, false);   // (left on, the free camera kept the stick from the select's cursor)
				practice::DummyInput kept = prac.dummy;
				if ((prac.recording || prac.was_recording) && !kept.recs[prac.rec_into].empty()) { cfg.practice_dummy = practice::PLAYBACK; kept.made[prac.rec_into] = ++kept.n_made; }   // (a recording cut off: played back, as one stopped)
				practice_reset();
				prac = practice_state();
				prac.phase = practice_state::STARTING;
				prac.dummy.kind = cfg.practice_dummy;
				prac.dummy.keep_recordings(kept);
				fprintf(stderr, "practice: again (dummy %d, fighter %d, stage %d)\n", cfg.practice_dummy, cfg.practice_fighter, cfg.practice_stage);
			}
		}
		const bool menu_was_open = menu.is_open();
		while (SDL_PollEvent(&e)) {
			// (a Rooms 2 room's ready check on this player: Start, the keyboard's or a pad's, says ready, whatever's on:
			// watching, the game alone, or the room's page; the press goes on to whatever else takes it)
			if (online.room2_ready_left() >= 0) {
				const player_controls &c = cfg.ctl[0];
				const bool k = e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && (e.key.scancode == c.key[C_START] || (c.key2[C_START] != SDL_SCANCODE_UNKNOWN && e.key.scancode == c.key2[C_START]));
				const bool b = e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && (e.gbutton.button == SDL_GAMEPAD_BUTTON_START || int(e.gbutton.button) == c.pad[C_START] || int(e.gbutton.button) == c.pad2[C_START]);
				if ((k || b) && online.room2_ready()) fprintf(stderr, "online: Rooms 2: Start pressed (%s): ready\n", k ? "keyboard" : "pad");
				// (D-19: no key or button sets AWAY while getting ready; Esc or B opens the menu as ever, its SKIP THIS TURN the way)
			}
			// (a Mac's open-URL event, as SDL gives it: a link from the web, the game running or just started by it)
			if (e.type == SDL_EVENT_DROP_FILE && e.drop.data && links::is_link(e.drop.data)) arg_link = std::string(e.drop.data).substr(0, 64);
			seat_pressed(e);
			if (e.type == SDL_EVENT_JOYSTICK_ADDED) give_unknown_sticks();   // (a gamepad's added event follows for one given a layout)
			if (e.type == SDL_EVENT_WINDOW_MOVED || e.type == SDL_EVENT_WINDOW_RESIZED || e.type == SDL_EVENT_WINDOW_MAXIMIZED ||
				e.type == SDL_EVENT_WINDOW_RESTORED)
				window_moved = true;
			// (fullscreen by the system's own way, a Mac's green button: remembered as the menu's is)
			if ((e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN || e.type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN) && !fs_win_on &&
				cfg.fullscreen != (e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN)) {
				cfg.fullscreen = e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN;
				cfg_dirty = true;
			}
			if (e.type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN && cfg.window_scale > 0) window_rescale = true;
			// Window size: the window resized by hand (a corner dragged, maximised): Free again
			if (e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED && cfg.window_scale > 0 && !window_rescale && !is_fullscreen() &&
				(e.window.data1 != win_expect_w || e.window.data2 != win_expect_h)) {
				int pw = 0, ph = 0;
				SDL_GetWindowSize(win, &pw, &ph);
				if (pw == win_set_w && ph == win_set_h) window_rescale = true;   // (the same points: another density)
				else {
					fprintf(stderr, "window size: resized to %d x %d pixels: Free\n", e.window.data1, e.window.data2);
					cfg.window_scale = 0;
					cfg_dirty = true;
					menu.refresh();
				}
			}
			if (e.type == SDL_EVENT_QUIT) { fprintf(stderr, "vf2: the window was closed (quit event)\n"); running = false; }
			else if (e.type == SDL_EVENT_WILL_ENTER_BACKGROUND) {   // (Android: nothing runs in the background)
				suspended = true;
				touch.release();   // (a lift may not come: the app is going away)
				if (audio && !sound_paused) SDL_PauseAudioStreamDevice(audio);
			}
			else if (e.type == SDL_EVENT_DID_ENTER_FOREGROUND) {
				suspended = false;
				restart_clock();
				if (audio && !sound_paused) SDL_ResumeAudioStreamDevice(audio);
			}
			else if (e.type == SDL_EVENT_RENDER_DEVICE_RESET || e.type == SDL_EVENT_RENDER_TARGETS_RESET) textures_lost(e.type == SDL_EVENT_RENDER_DEVICE_RESET);
			else if (e.type == SDL_EVENT_RENDER_DEVICE_LOST) { fprintf(stderr, "the graphics device was lost: closing\n"); running = false; }
			else if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_AC_BACK && !e.key.repeat) {
				// Android's Back: the menu, not the app (before the menu, which takes every key);
				// a page up at a time, like Esc (and the on-screen controls' Menu button opens it)
				if (menu.is_open()) menu.pop(); else open_menu();
			}
			// (F11 and Alt+Enter with the menu open too, unless it's waiting for a key: Alt+Enter was its Enter; and F, as VF4
			// Recomp's, Customize's screen too, unless a name or a colour's being typed)
			else if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && menu.is_open() && !menu.capturing()
					 && (e.key.scancode == SDL_SCANCODE_F11 || (e.key.scancode == SDL_SCANCODE_RETURN && (e.key.mod & SDL_KMOD_ALT))
					     || (e.key.scancode == SDL_SCANCODE_F && !(e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)) && !menu.typing())))
				set_fullscreen(!is_fullscreen());
			else if (menu.handle_event(e)) continue;
			else if (e.type == SDL_EVENT_FINGER_DOWN || e.type == SDL_EVENT_FINGER_MOTION ||
					 e.type == SDL_EVENT_FINGER_UP || e.type == SDL_EVENT_FINGER_CANCELED) {
				if (!real_touch(e.tfinger.touchID)) continue;   // (a pen's or the mouse's, SDL's own: no touch screen, no controls)
				touch_present = true;
				if (touch_shown())
					touch.finger(ren, win, e.tfinger, e.type == SDL_EVENT_FINGER_DOWN || e.type == SDL_EVENT_FINGER_MOTION);
			}
			else if (e.type == SDL_EVENT_GAMEPAD_ADDED || e.type == SDL_EVENT_GAMEPAD_REMOVED) {
				open_pads(false);
				menu.refresh();
				if (!touch_shown()) touch.release();   // (Auto: a pad arriving takes them away, fingers and all)
			}
			else if (e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED && !aspect_i && apply_aspect()) reshape();
			else if (e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN || e.type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN) {
				menu.refresh();
				if (SDL_GetKeyboardFocus() != win) SDL_RaiseWindow(win);   // (the move to a new Space can lose it)
			}
			else if (e.type == SDL_EVENT_MOUSE_MOTION && freecam && SDL_GetWindowRelativeMouseMode(win)) { fc_mouse[0] += e.motion.xrel; fc_mouse[1] += e.motion.yrel; }
			else if (e.type == SDL_EVENT_MOUSE_WHEEL && freecam) fc_speed = std::clamp(fc_speed * std::pow(1.25, double(e.wheel.y)), 1.0 / 16, 16.0);
			else if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
				if (e.key.scancode == SDL_SCANCODE_ESCAPE) open_menu();
				else if (e.key.scancode == SDL_SCANCODE_F4) set_freecam(!freecam, false);
				else if (e.key.scancode == SDL_SCANCODE_R && freecam) m.freecam_reset();
				else if (e.key.scancode == SDL_SCANCODE_P && !online.playing()) paused = !paused;   // (a match never pauses)
				else if (e.key.scancode == SDL_SCANCODE_F9) {
					timings = !timings; cfg_dirty = true;
					if (!timings) SDL_SetWindowTitle(win, title_base);
				}
				else if (e.key.scancode == SDL_SCANCODE_F3 && !online.playing()) reset_game();   // (never in a match)
				else if (e.key.scancode == SDL_SCANCODE_F5) set_scale(scale_wanted % MAX_SCALE + 1);
				else if (e.key.scancode == SDL_SCANCODE_F6) set_shape((aspect_i + 1) % N_ASPECTS);
				else if (e.key.scancode == SDL_SCANCODE_F11 || fullscreen_key(e.key)) set_fullscreen(!is_fullscreen());
				else if (e.key.scancode == SDL_SCANCODE_F12) {
					// F12: the picture as drawn, into Screenshots in the NVRAM folder (numbered, never overwritten)
					const std::string shots = data + "/Screenshots";
					std::filesystem::create_directories(shots, ec);
					char name[64];
					do snprintf(name, sizeof name, "/vf2_%04d.png", ++shot);   // (past 9999: five digits, vf2_10000.png)
					while (std::filesystem::exists(shots + name, ec) && shot < 99999);
					if (std::filesystem::exists(shots + name, ec)) {   // (no name free: none taken, none written over)
						shot = 0;
						fprintf(stderr, "screenshot: not taken: no free name left in %s (vf2_0001.png to vf2_99999.png there)\n", shots.c_str());
					} else {
						std::vector<uint32_t> px;
						int w = 0, h = 0;
						shown_pixels(px, w, h);
						write_png((shots + name).c_str(), px.data(), w, h);
					}
				}
			}
		}
		setup.poll();
		sync_menu_sound();
		freecam_pass();
		if ((menu.is_open() != menu_was_open && !menu.is_open()) || std::exchange(menu_closed_elsewhere, false)) {
			if (fc_menu != freecam) set_freecam(fc_menu, false);   // (Display > Free camera's choice)
			// (not a match just left from the menu: Leave closes it before end_match has shown MATCH OVER, which it then didn't)
			if (online.phase() == Online::Phase::off && !match_on) { online.set_last_match({}); online.forget_failure(); }   // (MATCH OVER, COULDN'T CONNECT: just after, not for ever)
			log_state("the menu closed");
			// settings changed in the menu are saved as it closes (not only at quit: a crash or a
			// force quit would lose them); test runs save nothing
			if (cfg_dirty && (quit_after < 0 || test_saves)) {
				if (save_settings()) cfg_dirty = false;   // (else tried again within 3 s)
			}
			// the arcade settings are read as the game starts: restart it if one is different
			if (assign_before) {
				const auto now = assignments_now();
				const bool changed = *assign_before != now, cold = (*assign_before)[N_ASSIGN + 4] != now[N_ASSIGN + 4];
				assign_before.reset();
				if (cold) cold_start();   // (Debug mode: a start's game, exactly)
				if (changed) reset_game();
			}
			pstate[0] = pstate[1] = pad_state{};   // the button that closed it isn't a move
			pstate[0].back_was = pstate[1].back_was = true;
			pstate[0].back_combo = pstate[1].back_combo = true;
			pstate[0].start_was = pstate[1].start_was = true;
			pstate[0].start_quiet = pstate[1].start_quiet = true;   // (a Start key or button held as it closed)
			for (pad_state &s : pstate) s.menu_was = s.touch_was = s.sticks_was = true;
			restart_clock();
		}
		// (a match goes on under the menu; one being set up holds the board, which is the match's now;
		// a phone's app in the background stops it all, the clock forgotten on return)
		// (a Rooms 2 room, none of its matches played or watched here now (between seats, connecting, waiting for the next to
		// watch): the board stays still on its last picture, nothing of the player's reaching it. Run alone it played on from the
		// match before, and a Start began a match of its own there (the arcade's continue against the winner, the player's keys
		// on the winner's side), or its select before the seat's session reset it: a match the lobby never seated)
		const bool stopped = suspended || (!online.playing() && (paused || menu.is_open() || online.starting() || online.in_room2()));
		int due = 0;
		bool draw_into_texture = false;   // the newest frame, drawn straight into the texture after the frames
		bool held = false;                // the newest frame held back by scene sync
		const bool ff = !stopped && !online.playing() && SDL_GetKeyboardState(nullptr)[SDL_SCANCODE_TAB];   // Tab held: flat out (never in a match)
		const uint64_t work_t0 = SDL_GetTicksNS();
		bool sound_full = false;   // over 300 ms queued: no frames run this pass
		if (stopped) restart_clock();
		else if (!rec.dir.empty()) {
			// the recording: before it starts, frames as fast as they go (no pictures); then 60 pictures a second by the
			// game's clock
			if (!rec.on && game_frame >= rec.from) {
				rec.on = true;
				rec.from = game_frame;
				rec.base = frames_run;
				int ww = 0, wh = 0;
				SDL_GetCurrentRenderOutputSize(ren, &ww, &wh);
				rec.w = ww & ~1; rec.h = wh & ~1;
				const std::string cmd = "ffmpeg -loglevel error -y -f rawvideo -pix_fmt rgba -s " + std::to_string(rec.w) + "x" + std::to_string(rec.h) +
				                        " -r " + std::to_string(rec.hz) + " -i - -c:v libx264 -preset slow -crf 12 -pix_fmt yuv420p '" + rec.dir + "/video.mp4'";
				rec.video = popen(cmd.c_str(), "w");
				rec.wav = fopen((rec.dir + "/sound.wav").c_str(), "wb");
				if (rec.wav) wav_header();
				fprintf(stderr, "record: from frame %llu, %dx%d\n", (unsigned long long)rec.from, rec.w, rec.h);
			}
			if (!rec.on) { due = 8; frame_clock = double(frames_run + due); }
			else {
				frame_clock = double(rec.base) + double(rec.n - rec.stopped_n + 1) * FRAME_HZ / double(rec.hz);
				due = std::max(0, int(int64_t(std::floor(frame_clock)) - int64_t(frames_run)));
			}
			frames_run += due;
		}
		else {
			// how many frames to run now
			const uint64_t now_ns = SDL_GetTicksNS();
			const double dt = double(now_ns - clock_t) / 1e9;
			clock_t = now_ns;
			double rate = FRAME_HZ;
			int low = 0;   // frames the sound queue needs at once
			if (audio && m.sound() && !online.playing()) {   // (a match's sound: its own thread's, to the real clock)
				const int q = SDL_GetAudioStreamQueued(audio);
				// a sound device that stopped taking sound without going away, or takes it slower than
				// the 1% trim can follow (Wine's on a Mac: about 5%): the queue would grow without end,
				// the sound ever further behind the picture. Over 300 ms queued the game waits for the
				// sound, so the two stay together (as vf1-recomp)
				if (q > frame_bytes * int(FRAME_HZ * 0.3)) {
					static int told = 0;
					if (told++ == 0) fprintf(stderr, "sound: %d ms queued (the device is slow or stalled): the game waits for it\n", int(q * 1000.0 / (frame_bytes * FRAME_HZ)));
					sound_full = true;
				}
				queue_avg += (q - queue_avg) * std::min(1.0, dt / 0.5);
				rate *= 1 - std::clamp((queue_avg / frame_bytes - QUEUED) * 0.005, -0.01, 0.01);
				if (q < frame_bytes * 3 / 2) low = int(std::ceil(QUEUED - double(q) / frame_bytes));
			}
			rate *= 1 - online.slow_down();   // (a match: ahead of the other side, a little slower till it's caught up)
			frame_clock += dt * rate;
			due = int(int64_t(std::floor(frame_clock)) - int64_t(frames_run));
			if (due > 8) due = 1, frame_clock = double(frames_run + 1);    // fell behind: don't race
			due = std::max(due, low);
			if (due > 0) frame_clock = std::max(frame_clock, double(frames_run + due));
			due = std::max(due, 0);
			// After a long pass (a stall, a scene change's work), not a burst of frames back to back
			// to win the time back: at most two a pass, unless the sound needs more now (low); the
			// clock slips the rest, and the pictures carry on at the screen's rate from where it is
			if (!ff && due > 2 && due > low) {
				const int keep = std::max(2, low);
				frame_clock -= due - keep;
				due = keep;
				pass_note += "slip,";
			}
			if (ff) { due = 8; frame_clock = double(frames_run + due); }
			else if (sound_full) { due = 0; frame_clock = std::min(frame_clock, double(frames_run) + 1); }   // (the clock held at the next frame)
			frames_run += due;
		}
		// a frame run on the board: here, or on the game's thread during the present (see emu_job)
		auto run_one = [&](bool last) {
			m.set_draw_3d(last || sync.enabled);
			if (test_stage >= 0 && (m.game_mode() == 7 || m.game_mode() == 8))   // VF2_STAGE (tests: the fight's stage)
				const_cast<std::vector<u8> &>(m.workram())[0x64] = u8(test_stage);
			if (!g_match_board) stage_select(m, cfg.stage);   // Arcade settings > Stage select (offline only)
			m.run_frame();
			sysinfo::note_frame();   // (on the thread that ran it)
			m.set_draw_3d(true);
		};
		// what comes just before a frame, here: its inputs (the script's, the player's as they are now), Practice's part,
		// the cheats, the hotkeys (false: the frame isn't run yet, the menu opened). It was done right after the frame
		// before, so a press waited a whole frame more, about 17 ms, than in VF1, VF3 or a match online (the VF4 session's tip).
		// Once a frame: one asked for but not run (the menu) is run later on what was read here (inputs_ready)
		auto frame_inputs = [&]() -> bool {
			if (inputs_ready) return true;
			if (!game_frame) return true;   // (the first frame after a power-on: nothing read before it, as ever)
			game_frame--;   // (numbered as the frame before's end: a script's inputs "at frame F" are what F + 1 reads)
			// the inputs the game reads during the next frame: the script's, then the player's
			uint8_t ports[input_script::N_PORTS];
			script.apply(game_frame, ports);
			uint8_t live[3];
			const hotkey hk = read_inputs(m, pads, pstate, cfg.ctl, live, touch_shown() ? &touch : nullptr);
			if (freecam) live[0] = live[1] = live[2] = 0;   // (the free camera's: the players' own inputs kept from the game)
			m.m_in0 = ports[input_script::IN0] & ~live[0];
			m.m_in1 = ports[input_script::IN1] & ~live[1];
			m.m_in2 = ports[input_script::IN2] & ~live[2];
			if (prac.phase != practice_state::OFF && !g_match_board && !online.playing() && live[2]) {   // (Practice: a pad set to 2P plays player 1 too: the dummy's player 2)
				live[1] = uint8_t(live[1] | live[2]); live[2] = 0;
				m.m_in1 = ports[input_script::IN1] & ~live[1];
				m.m_in2 = ports[input_script::IN2];
			}
			m.m_sw = ports[input_script::SW];
			// Cheats > Fight switches, into the game's RAM for the next frame: offline only (this loop isn't a match's,
			// and never on a match's board, as Debug mode)
			if (prac.phase != practice_state::OFF && (g_match_board || online.playing())) practice_restarted();
			// (the arcade's test menu asked for in Practice (F2, the menu's Service menu): Practice ends first, a restart, then the
			// test button once past the boot, as the menu's row: the fight isn't the game's own)
			if (prac.phase != practice_state::OFF && ((live[0] & IN0_TEST) || !(m.m_in0 & IN0_TEST) || g_test_pending)) { practice_stop(); g_test_pending = true; fprintf(stderr, "practice: off (the test menu)\n"); }
			m.set_side_watch(prac.phase == practice_state::FIGHT);   // (Practice: the fighters' sides on screen, the picture's)
			m.set_hitbox_watch(prac.phase == practice_state::FIGHT && cfg.practice_hitboxes);   // (Practice's hitboxes: the picture's, never online)
			bool counter_hit = false;   // (Practice's Counter hit set for this frame: else the program as it is)
			if (prac.phase == practice_state::OFF) m.set_random_cpu_side(1, false);   // (Practice's CPU dummy's random fighter: off)
			if (prac.phase != practice_state::OFF) {   // Practice: its way into the fight, the dummy, the damage read before the refill
				prac.frame++;
				const int mode = m.game_mode(), since = int(prac.frame - prac.phase_at);
				const bool cpu = prac.dummy.kind == practice::CPU;
				auto press = [&](uint8_t &port, uint8_t bits) { port = uint8_t(port & ~bits); };   // (active low)
				if (mode == 9 && prac.phase != practice_state::FIGHT) {
					prac.phase = practice_state::FIGHT; prac.phase_at = prac.frame;
					for (auto &d : prac.dmg) d.reset();
					for (auto &l : prac.log) l.reset();
					prac.dummy_left = false;
					if (u32 b[2]; getenv("VF2_TEST_PRACTICE")) {   // (tests: each fighter's record: 13 on the other outfit)
						memcpy(b, &m.workram()[0x804], 8);
						if (b[0] >= 0x500000 && b[1] >= 0x500000 && b[0] - 0x500000 + 0x200 < m.workram().size() && b[1] - 0x500000 + 0x200 < m.workram().size())
							fprintf(stderr, "practice: the records %d, the dummy's %d\n", m.workram()[b[0] - 0x500000 + 0x1b0], m.workram()[b[1] - 0x500000 + 0x1b0]);
					}
					fprintf(stderr, "practice: the fight's on (stage %d)\n", int(m.workram()[0x64]));
				} else if (mode == 7 && prac.phase == practice_state::STARTING) {
					prac.phase = practice_state::SELECT; prac.phase_at = prac.frame; prac.picked = false;
					prac.stage = cfg.practice_stage ? cfg.practice_stage : getenv("VF2_SCRIPT") ? 0 : practice::random_stage(10);   // (not Dural's)
				}
				if (prac.phase == practice_state::STARTING && mode >= 3 && since % 40 < 4) {   // (player 1 in: a coin unless free play, Start)
					if (!m.free_play() && since % 80 < 4) press(m.m_in0, 0x01);
					else press(m.m_in0, 0x10);
				}
				auto &ram = const_cast<std::vector<u8> &>(m.workram());
				if (prac.phase == practice_state::SELECT && prac.stage && (mode == 7 || mode == 8))   // (the stage asked for: the first select after Start, as online's random stage)
					{ ram[0x64] = u8(prac.stage == 11 ? 11 : prac.stage - 1); if (!cpu) ram[0x5b] = ram[0x64]; }   // (CPU: 0x5b is the 1P run's count, its next opponent's: left as it is)
				// (CPU, or Dural (not on the select): the Dummy's fighter: its number in player 2's block (+1b0, +1b1 without the
				// costume) at the VS screen, as the match loads it from there; the other costume if player 1 has it)
				// (the CPU on Random or a Seed: its random fighter made on that number (set_random_cpu_side, as Random opponents'),
				// one that isn't player 1's fighter (both costumes share its tables) nor Dural; made at once (make_random_cpu_now),
				// before the frame that loads it: the board's own look came on the VS screen's first frame, at the game's number)
				const bool cpu_random = cpu && !booted_random[1].empty();
				m.set_random_cpu_side(1, cpu_random);
				if ((cpu || (practice::FIGHTER_ID[cfg.practice_fighter] == practice::DURAL && booted_random[1].empty())) && (mode == 8 || (mode == 7 && ram[0x2a] == 8) || (mode == 9 && ram[0x31] == 0 && prac.phase != practice_state::FIGHT))) {
					u32 b1 = 0, b2 = 0; memcpy(&b1, &ram[0x804], 4); memcpy(&b2, &ram[0x808], 4);
					if (b1 >= 0x500000 && b2 >= 0x500000 && b1 - 0x500000 + 0x200 < ram.size() && b2 - 0x500000 + 0x200 < ram.size()) {
						int id = practice::FIGHTER_ID[cfg.practice_fighter];
						const int theirs = ram[b1 - 0x500000 + 0x1b1] % 13;
						if (cpu_random)
							for (int k = 0; (id == practice::DURAL || id == theirs) && k < practice::N_FIGHTERS; k++) id = practice::FIGHTER_ID[k];
						ram[b2 - 0x500000 + 0x1b1] = u8(id);
						ram[b2 - 0x500000 + 0x1b0] = u8(ram[b1 - 0x500000 + 0x1b1] == id ? id + 13 : id);
						if (cpu_random) m.make_random_cpu_now();
					}
				}
				static const int tp1_late = getenv("VF2_TEST_PRACTICE_LATE") ? atoi(getenv("VF2_TEST_PRACTICE_LATE")) : 0;   // (tests: only from that frame of the select; and it picks once there)
				if (static const int tp1 = getenv("VF2_TEST_PRACTICE_P1") ? atoi(getenv("VF2_TEST_PRACTICE_P1")) : -1; tp1 >= 0 && prac.phase == practice_state::SELECT && mode == 7 && since > tp1_late) {   // (tests: player 1 steered to that fighter (0-9, Practice's numbers))
					int col = -1, want = -1;
					for (int k = 0; k < 10; k++) if (m.select_slot_fighter(k) == practice::FIGHTER_ID[tp1]) { want = k; break; }
					if (m.select_cursor(0, col) && want >= 0 && col != want && since % 12 < 2) press(m.m_in1, col < want ? practice::RIGHT : practice::LEFT);
					else if (tp1_late && col == want && since % 12 >= 6 && since % 12 < 8) press(m.m_in1, practice::P);
				}
				if (prac.phase == practice_state::SELECT && !cpu && mode == 7) {   // (player 2 in, steered to the dummy's fighter)
					int col = -1;
					if (!m.select_cursor(1, col)) {
						if (!prac.picked && since % 40 < 4) { if (!m.free_play() && since % 80 < 4) press(m.m_in0, 0x02); else press(m.m_in0, 0x20); }
					} else if (!booted_random[1].empty()) prac.picked = true;   // (Random or a Seed: in, the random fighters' own pick, select_inputs)
					else {
						int want = -1;
						for (int k = 0; k < 10; k++) if (m.select_slot_fighter(k, 1) == practice::FIGHTER_ID[cfg.practice_fighter]) { want = k; break; }
						const int c = since % 12;
						if (want >= 0 && col != want) { if (c < 2) press(m.m_in2, col < want ? practice::RIGHT : practice::LEFT); }
						else {
							// (a cursor that lands on the fighter the other's on takes their other outfit (the record's +0x1b0, 13
							// on) and keeps it when the other moves off, so the dummy wore it by how soon you'd moved (as VF1's,
							// foops' report, 23 Dec). So it waits there while you're on its fighter, still choosing, and, you gone,
							// steps off and back. Yours picked the same: the dummy's in the other outfit, as ever)
							int theirs = -1;
							const bool choosing = m.select_cursor(0, theirs);
							u32 b1 = 0, b2 = 0; memcpy(&b1, &ram[0x804], 4); memcpy(&b2, &ram[0x808], 4);
							const bool recs = b1 >= 0x500000 && b2 >= 0x500000 && b1 - 0x500000 + 0x200 < ram.size() && b2 - 0x500000 + 0x200 < ram.size();
							const bool other = recs && ram[b2 - 0x500000 + 0x1b0] >= 13;
							const bool same = recs && ram[b1 - 0x500000 + 0x1b1] % 13 == ram[b2 - 0x500000 + 0x1b1] % 13;
							if (choosing && theirs == want) {}
							else if (other && !same) { if (c < 2) press(m.m_in2, want ? practice::LEFT : practice::RIGHT); }
							else if (c >= 4 && c < 6) { press(m.m_in2, practice::P); prac.picked = true; if (recs) fprintf(stderr, "practice: the dummy's fighter picked (record %d)\n", ram[b2 - 0x500000 + 0x1b0]); }
						}
					}
				}
				if (prac.was_recording && !prac.recording) {   // (a recording over, stopped or 10 s: played back)
					prac.dummy.kind = cfg.practice_dummy = practice::PLAYBACK; prac.dummy.restart();
					if (!prac.dummy.recs[prac.rec_into].empty()) prac.dummy.made[prac.rec_into] = ++prac.dummy.n_made;
					fprintf(stderr, "practice: recorded %zu frames into recording %d, played back (frame %llu)\n", prac.dummy.recs[prac.rec_into].size(), prac.rec_into + 1, (unsigned long long)prac.frame);
				}
				prac.was_recording = prac.recording;
				prac.dummy.slot = cfg.practice_slot;
				static const std::vector<long> test_record = [] {   // (tests: Record dummy that many frames into the fight; "f,f,...": again at each, each 3 s)
					std::vector<long> v;
					if (const char *e = getenv("VF2_TEST_RECORD")) for (const char *q = e; *q; ) { v.push_back(atol(q)); while (*q && *q != ',') q++; if (*q) q++; }
					return v;
				}();
				if (prac.phase == practice_state::FIGHT && std::find(test_record.begin(), test_record.end(), long(prac.frame - prac.phase_at)) != test_record.end()) {
					prac.rec_into = prac.dummy.record_slot(); prac.dummy.recs[prac.rec_into].clear(); prac.recording = true; prac.rec_wait = getenv("VF2_TEST_RECORD_WAIT") != nullptr;   // (tests: as the menu's row)
					fprintf(stderr, "practice: recording into %d\n", prac.rec_into + 1);
				}
				if (test_record.size() > 1 && prac.recording && prac.dummy.recs[prac.rec_into].size() >= 180) prac.recording = false;
				if (prac.phase == practice_state::FIGHT && mode == 9) {
					// (which side of the screen the dummy is on: the two fighters' places in the game's camera, as the picture
					// was last set up (the board's fighters_in_view), the dummy's x against player 1's, each over its depth;
					// kept while one stands nearly in front of the other (their x apart less than a fifth of their distance:
					// no flicker). The game's own side bit (each record's +0 bit 1) follows a throw's switch but not a jump
					// over; the old test (the fighters' line turned round in a frame) missed a throw's slow turn)
					{
						float at[2][3];
						if (m.fighters_in_view(at) && at[0][2] > 0 && at[1][2] > 0) {
							const float dx = at[1][0] - at[0][0], dz = at[1][2] - at[0][2];
							const float sx = at[1][0] / at[1][2] - at[0][0] / at[0][2];   // (on screen)
							if (std::abs(dx) > 0.2f * std::sqrt(dx * dx + dz * dz) && (sx < 0) != prac.dummy_left) {
								prac.dummy_left = sx < 0;
								fprintf(stderr, "practice: the sides switched: the dummy on the %s\n", prac.dummy_left ? "left" : "right");
							}
						}
					}
					const bool right = prac.dummy_left;
					if (prac.recording) {   // (Record dummy: player 1's controls the dummy's, player 1 held still; 10 s at most)
						const uint8_t held = uint8_t(live[1] | uint8_t(~ports[input_script::IN1]));   // (the pad's or a script's)
						if (prac.rec_wait && !held) { prac.rec_wait = false; fprintf(stderr, "practice: recording from here (the controls let go, frame %llu)\n", (unsigned long long)prac.frame); }
						const uint8_t mine = prac.rec_wait ? 0 : held;
						auto &rec = prac.dummy.recs[prac.rec_into];
						if (!prac.rec_wait) rec.push_back(right ? practice::mirror(mine) : mine);   // (kept as if facing left: played back the way it then faces)
						live[2] = mine; live[1] = 0;
						m.m_in1 = 0xff;   // (player 1 still: nothing pressed, a script's or the pad's)
						m.m_in2 = ports[input_script::IN2] & ~live[2];
						if (rec.size() >= practice::RECORD_MAX) prac.recording = false;
					} else if (!cpu) {   // (player 2's own pad left out: the dummy's)
						int stun = 0, e, full;
						bool hurt = false;
						u32 rec = 0; memcpy(&rec, &ram[0x808], 4);   // (the dummy's record: its stun at +0x1a4)
						if (rec >= 0x500000 && rec - 0x500000 + 0x228 <= ram.size())
							stun = ram[rec - 0x500000 + 0x1a4];   // (its guard stuns are 3, 1, 5, 4, 2)
						int16_t left = 0;   // (and the stun's own countdown, +0x5de)
						if (rec >= 0x500000 && rec - 0x500000 + 0x5e0 <= ram.size()) memcpy(&left, &ram[rec - 0x500000 + 0x5de], 2);
						if (m.fighter_energy(1, e, full)) hurt = prac.dmg[1].last >= 0 && e < prac.dmg[1].last;
						bool attacked = false;   // (player 1's own attack starting or out, not its recovery: 0x23, 0x21; 0x25, 0x24)
						if (u32 r1 = 0; memcpy(&r1, &ram[0x804], 4), r1 >= 0x500000 && r1 - 0x500000 + 0x228 <= ram.size()) attacked = (ram[r1 - 0x500000 + 0x1a4] & 0x25) == 0x21;
						prac.dummy.counter = cfg.practice_counter;
						live[2] = prac.dummy.next(stun, hurt, right, attacked, left);
						if (static const bool pl = getenv("VF2_TEST_PRACTICE_LOG") != nullptr; pl && prac.dummy.kind == practice::PLAYBACK && prac.dummy.playing >= 0 && prac.dummy.at == 1)
							fprintf(stderr, "practice: frame %llu playing recording %d (%zu frames)\n", (unsigned long long)prac.frame, prac.dummy.playing + 1, prac.dummy.recs[prac.dummy.playing].size());
						if (prac.dummy.kind == practice::COUNTER && prac.dummy.fire == 3) fprintf(stderr, "practice: the dummy guarded, counters with %s\n", practice::COUNTERS[prac.dummy.counter].name);
						m.m_in2 = ports[input_script::IN2] & ~live[2];
						// (a dummy's hit live while it guards or stands idle: a "ghost punch", player 1 hit by a move it isn't doing (Gazuaaa's report).
						// Off before it lands, and what led to it in the log)
						static std::string led[90]; static unsigned at = 0;
						auto of = [&](int p) { u32 r = 0; memcpy(&r, &ram[p ? 0x808 : 0x804], 4); u32 w = 0; int a = 0, n = 0; if (r >= 0x500000 && r - 0x500000 + 0x228 <= ram.size()) { const u8 *q = &ram[r - 0x500000]; memcpy(&w, q + 0x1a4, 4); a = q[0x1a8] | q[0x1a9] << 8; n = q[0x1aa] | q[0x1ab] << 8; } char b[40]; snprintf(b, sizeof b, "%x/%x@%d", w, a, n); return std::string(b); };
						char now[100]; snprintf(now, sizeof now, "%s:%02x %s:%02x", of(0).c_str(), live[1] | uint8_t(~ports[input_script::IN1]), of(1).c_str(), live[2]);
						led[at++ % 90] = now;
						u32 word; int act, move;
						static uint64_t said = 0; static int told = 0;
						if (m.clear_ghost_hit(1, word, act, move) && (told == 0 || prac.frame > said + 300) && told < 5) {
							told++; said = prac.frame;
							fprintf(stderr, "practice: an idle dummy's hit was live, switched off (frame %llu, state %08x, action %x, move %d; counter hit %d, version %s). The 90 frames before, player 1 and the dummy (state/action@frame:input):\n", (unsigned long long)prac.frame, word, act, move, int(cfg.practice_counter_hit), (ram[0x99000 + 0x3351] & 0x40) ? "2.1" : "the first");
							for (unsigned k = 0; k < 90; k++) fprintf(stderr, "%s%s", led[(at + k) % 90].c_str(), k % 6 == 5 ? "\n" : "  ");
						}
					}
					prac.log[0].frame(uint8_t(~m.m_in1));   // (what the game reads: the pad's, a script's, the dummy's)
					prac.log[1].frame(cpu ? 0 : uint8_t(~m.m_in2));
					for (int p = 0; p < 2; p++) {
						int e, full;
						if (!m.fighter_energy(p, e, full)) continue;
						const int was = prac.dmg[p].hits;
						const uint64_t at = prac.dmg[p].at;
						int st = -1;   // (the fighter's state: its record's +0x1a5, +0x1a4 over it; see practice::Damage)
						u32 r = 0; memcpy(&r, &ram[p ? 0x808 : 0x804], 4);
						if (r >= 0x500000 && r - 0x500000 + 0x1a8 <= ram.size()) st = ram[r - 0x500000 + 0x1a5] | ram[r - 0x500000 + 0x1a4] << 8;
						// Counter hit: the dummy, while free (standing or crouching, out of any hit, guard or move of its own),
						// countered by the game's own test as it would be in a standing K's startup (model2a::set_counter_hit): a
						// strike's x1.5 and a major counter's float, a throw's x1.25, only on a hit that starts a combo. Its state
						// as the frame starts; its record untouched
						if (p == 1 && cfg.practice_counter_hit && !g_match_board && !online.playing()) { m.set_counter_hit(true, st >= 0 && ((st & 0xff) == 2 || (st & 0xff) == 8) ? r : 0); counter_hit = true; }
						if (static const bool chl = getenv("VF2_TEST_CH_LOG") != nullptr; chl && r >= 0x500000 && r - 0x500000 + 0x1a8 <= ram.size()) {   // (tests: each fighter's +0x1a4 word, energy, height a frame)
							u32 w = 0; memcpy(&w, &ram[r - 0x500000 + 0x1a4], 4);
							float y = 0, vy = 0; memcpy(&y, &ram[r - 0x500000 + 0x1c], 4); memcpy(&vy, &ram[r - 0x500000 + 0x30], 4);   // (its height, its rise a frame)
							const u32 o = r - 0x500000;
							u16 at_ = 0, from_ = 0; if (o + 0x822 <= ram.size()) { memcpy(&at_, &ram[o + 0x1aa], 2); memcpy(&from_, &ram[o + 0x808], 2); }   // (its move's frame, the first it can hit, and the move)
							fprintf(stderr, "chlog %llu g%llu p%d w=%08x e=%d y=%.3f vy=%.3f at=%d from=%d move=%d in=%02x\n", (unsigned long long)(prac.frame - prac.phase_at), (unsigned long long)game_frame, p + 1, w, e, y, vy, at_, from_, o + 0x822 <= ram.size() ? ram[o + 0x820] : -1, uint8_t(~(p ? m.m_in2 : m.m_in1)));
						}
						prac.dmg[p].frame(e, prac.frame, st);
						if (prac.dmg[p].at != at || prac.dmg[p].hits != was)
							fprintf(stderr, "practice: a hit on player %d: %d (%d of %d left; %s)\n", p + 1, prac.dmg[p].hit, e, full, prac.dmg[p].text().c_str());
					}
				}
				if (prac.phase == practice_state::FIGHT && mode == 9) ram[0x4f] = ram[0x51] = 0;   // (no rounds won, a ring out's either: the match never ends, the stage stays)
				// (a ring out: no replay, win pose or next round's intro. The machine as the fight began (0x35, the round's
				// phase: 2 fighting, more after), put back a second after the round ends)
				if (prac.phase == practice_state::FIGHT && mode == 9) {
					if (ram[0x35] == 2 && prac.start_state.empty()) { m.save_state(prac.start_state); prac.music = m.last_music(); }
					if (static uint64_t t_was = 0; getenv("VF2_TEST_PRACTICE_LOG")) {   // (tests: each frame's time around a reset, and a round's end)
						const uint64_t t = SDL_GetTicksNS();
						if (prac.reset_log > 0 || prac.out_at) { if (prac.reset_log > 0) prac.reset_log--; fprintf(stderr, "practice: frame %llu after %.2f ms%s\n", (unsigned long long)prac.frame, double(t - t_was) / 1e6, prac.out_at ? " (the round over)" : ""); }
						t_was = t;
					}
					if (!prac.start_state.empty() && (ram[0x35] & 0xfc) && !prac.out_at) prac.out_at = prac.frame;
					// Reset position (its row, or Start in the fight, either player's: the game has no use for it there (kept
					// from it: no challenger's Start on a CPU dummy either), and it's on every pad and keyboard, the PC way's
					// too, where Coin isn't) the same, at once
					const bool start = (~m.m_in0 & (IN0_START1 | IN0_START2)) != 0;
					m.m_in0 |= IN0_START1 | IN0_START2;
					if (start && !prac.start_was) prac.reset = true;
					prac.start_was = start;
					if (prac.reset && prac.start_state.empty()) prac.reset = false;   // (not yet: the fight's start not kept)
					if ((prac.out_at && prac.frame - prac.out_at >= 60) || prac.reset) {
						const uint64_t t_load = SDL_GetTicksNS();
						const bool ok = m.load_state_keep_clock(prac.start_state.data(), prac.start_state.size());   // (the clock kept: the sound carries on)
						const double load_ms = double(SDL_GetTicksNS() - t_load) / 1e6;
						prac.reset_log = 40;
						m.play_music(prac.music);   // (the stage's music again: the ring out's tune ended on a note held)
						prac.out_at = 0;
						for (auto &d : prac.dmg) d.reset();
						prac.dummy.guarded = prac.dummy.hit = false; prac.dummy.fire = prac.dummy.rest = 0;
						prac.dummy.restart();   // (Playback from a recording's top again)
						prac.recording = false;   // (a recording stops there: played back from here)
						prac.dummy_left = false;   // (the fight's start: the dummy on the right)
						fprintf(stderr, "practice: %s: back to the start%s (%.2f ms)\n", prac.reset ? "Reset position" : "the round over (a ring out)", ok ? "" : " (failed)", load_ms);
						prac.reset = false;
					}
				}
				m.set_practice_hud(prac.phase == practice_state::FIGHT);
				if (prac.phase == practice_state::FIGHT && prac.frame - prac.phase_at == 60)
					fprintf(stderr, "practice: the fighters' seeds: player 1 %s, the dummy %s\n", m.random_fighter_name(0).empty() ? "-" : m.random_fighter_name(0).c_str(), m.random_fighter_name(1).empty() ? "-" : m.random_fighter_name(1).c_str());
				if (prac.phase == practice_state::FIGHT && mode == 9 && prac.frame % 30 == 0)   // (Random's fighter's seed kept as the last: Seed offers it)
					for (int p = 0; p < 2; p++)
						if (booted_random[p] == "*")
							if (const std::string n = m.random_fighter_name(p); !n.empty() && n != cfg.practice_named[p]) {
								cfg.practice_named[p] = n; cfg_dirty = true;
								fprintf(stderr, "practice: %s's fighter, Random, is seed %s\n", p ? "the dummy" : "player 1", n.c_str());
							}
				if (cfg.practice_ring == 2 && prac.phase == practice_state::FIGHT && mode == 9) memset(&ram[0xa024], 0, 4);   // (Huge, the plain floor: Shun's raft (0xa024, the rocking's count, only moved on his stage) held level)
				m.set_test_chamber(cfg.practice_ring == 2);   // (the stages as they are, the ring's edge seen; Huge, wider than the scenery: the sky over a plain floor)
				// (the energy bars show the damage: nothing put back while a combo's on (the fighter in it till it can act again,
				// however long: a high pounce lands over 2.5 s after the throw before it). The bar held at two fifths instead when a hit
				// takes it lower, more than any one hit of a combo, so none ever knocks them out. It was put back full there, in the
				// middle: at the hit that took it under a third (foops' report). The combo over: full at once from under two fifths,
				// from under two thirds once it's been able to act REFILL_WAIT frames, else SHOW after the last hit.
				// The ring: Practice's Ring size)
				m.fight_cheats(0, false, true, cfg.practice_ring == 2 ? 3 : cfg.practice_ring, cfg.jacky_bird);   // (Huge: Practice's own, endless)
				for (int p = 0; p < 2; p++) {
					int e, full;
					if (!m.fighter_energy(p, e, full)) continue;
					if (const int to = prac.dmg[p].bar(e, full, prac.frame); to != e) { m.set_fighter_energy(p, to); e = to; }
					prac.dmg[p].refilled(e);
				}
				const bool fight = prac.phase == practice_state::FIGHT && mode == 9;
				for (int p = 0; p < 2; p++) {
					const bool in = fight && (cfg.practice_inputs == 2 || (cfg.practice_inputs == 1 && p == 0));
					const std::string L_COMBO = menu_escape(tr::PR_HIT_COMBO), L_DMG = menu_escape(tr::PR_DMG), L_TOTAL = menu_escape(tr::PR_TOTAL), L_BEST = menu_escape(tr::PR_BEST);
					std::string dmg = fight && cfg.practice_damage && prac.dmg[p].shown(prac.frame) ? prac.dmg[p].rml(prac.dmg[p].shown(prac.frame), L_COMBO, L_DMG, L_TOTAL, L_BEST) : std::string();
					// (Shun's drinks, the game's own count, which the arcade never shows: a row under the damage's, always on)
					if (int dr = 0; fight && m.fighter_drinks(p, dr)) dmg += "<div class=\"dr\"><span class=\"dv\">" + std::to_string(dr) + "</span><span class=\"dl\">" + menu_escape(tr::PR_DRINKS) + "</span></div>";
					menu.set_practice(p, in ? prac.log[p].rml() : std::string(), dmg);
				}
			}
			// (Counter hit's code stays in the program from Practice's select on, for nobody (0) outside a round: put in and taken
			// out at each round's start and end it made the whole program again, twice each: a freeze of 100 ms at every ring
			// out (foops' report))
			if (!counter_hit) m.set_counter_hit(cfg.practice_counter_hit && (prac.phase == practice_state::SELECT || prac.phase == practice_state::FIGHT) && !g_match_board && !online.playing(), 0);
			if (prac.phase == practice_state::OFF && !g_match_board && !online.playing())   // (all off too: Ring back to Normal puts the game's width back)
				m.fight_cheats(cfg.infinite_energy, cfg.one_hit_ko, cfg.no_time_limit, cfg.ring_cheat, cfg.jacky_bird);
			if (!g_match_board && !online.playing()) {   // (Kage's mask: the flag 20 wins in a row with Kage toggles, 0x500230, held on; off again: cleared as power-on has it. Offline only: it changes the fight)
				static bool forced = false;
				auto &wr = const_cast<std::vector<u8> &>(m.workram());
				if (wr.size() > 0x233) {
					if (cfg.kage_mask) { wr[0x230] = 1; wr[0x231] = wr[0x232] = wr[0x233] = 0; forced = true; }
					else if (forced) { wr[0x230] = wr[0x231] = wr[0x232] = wr[0x233] = 0; forced = false; }
				}
			}
			game_frame++;
			inputs_ready = true;
			// (tests: the game's work RAM hashed every 30 frames, with the polygon counts it read, VF2_TEST_RAM_LOG=file: the game the same whatever the
			// display's settings, Display > HUD's, V-Sync's, the frame limit's)
			if (static const char *pk = getenv("VF2_TEST_POKE"); pk) {   // (tests: addr=byte@frame, a work RAM byte written once; more after commas)
				unsigned a = 0, v = 0; unsigned long long at = 0;
				for (const char *q = pk; q; q = strchr(q, ','), q = q ? q + 1 : nullptr)
					if (sscanf(q, "%x=%x@%llu", &a, &v, &at) == 3 && game_frame == at && a < m.workram().size()) const_cast<std::vector<u8> &>(m.workram())[a] = u8(v);
			}
			if (static const char *rd = getenv("VF2_TEST_RAM_DUMP"); rd) {   // (tests: the work RAM to dir/ram_<frame>.bin every 10 frames)
				if (game_frame % 10 == 0) if (FILE *f = fopen((std::string(rd) + "/ram_" + std::to_string(game_frame) + ".bin").c_str(), "wb")) { fwrite(m.workram().data(), 1, m.workram().size(), f); fclose(f); }
			}
			if (static FILE *rl = getenv("VF2_TEST_RAM_LOG") ? fopen(getenv("VF2_TEST_RAM_LOG"), "w") : nullptr; rl && game_frame % 30 == 0) {
				fprintf(rl, "%llu %016llx %016llx\n", (unsigned long long)game_frame, (unsigned long long)fnv(m.workram().data(), m.workram().size()),
					(unsigned long long)m.video().m_polygon_count_sum);   // (and every polygon count the game read from the 3D so far)
				fflush(rl);
			}
			switch (hk) {
			case hotkey::menu: open_menu(); break;
			case hotkey::scale: set_scale(scale_wanted % MAX_SCALE + 1); break;   // (as F5: 1x to 6x)
			case hotkey::aspect: set_shape((aspect_i + 1) % N_ASPECTS); break;
			case hotkey::none: break;
			}
			return !menu.is_open() && running;
		};
		// what follows a frame, here: scene sync, the picture to draw (into, held_now), its sound (false: no more frames
		// this pass, the menu opened or a restart)
		auto frame_done = [&](bool last, bool &into, bool &held_now) -> bool {
			if (test_ko.player && game_frame >= test_ko.from && game_frame <= test_ko.to && m.workram()[0x2b] == 9 && m.workram()[0x31] == 9) {
				const u32 block = test_ko.player == 1 ? 0x510980 : 0x512980;   // (as vf2run's --ko)
				if (int16_t(m.peek32(block + 0x1ac)) > 0 && !(m.peek32(block) & 0x20)) {
					m.write_word(block + 0x1ac, 0);
					m.write_dword(block, m.peek32(block) | 0x20);
					pass_note += "ko,";
				}
			}
			if (m.newest_3d_cut()) pass_cut = true;
			const bool show = sync.show(m);   // (every frame: it follows the scene)
			if (show && !last_shown) m.smooth_cut();   // (a hold over: the new scene isn't blended from the old)
			last_shown = show;
			held_now = last && !show;
			hold_on = held_now;
			if (last && script.shots.count(game_frame)) {   // a shot to write: as a bitmap
				const uint64_t td = SDL_GetTicksNS();
				show_drawn(m.render(true));
				pace.draw += SDL_GetTicksNS() - td;
				into = false;
			} else if (last) {
				into = show;
				// (held: a picture made meanwhile, at a new size, still goes up; pipelined too, as this
				// frame's goes up only at the next pass: else the new size's texture, still empty, shows)
				if (show && !pipelined) new_picture = false;
			}
			load.frames++;
			auto [shot_first, shot_last] = script.shots.equal_range(game_frame);
			for (auto it = shot_first; it != shot_last; ++it)
				write_png(("build/host_" + it->second + ".png").c_str(), picture->data(), picture->width(), picture->height());
			if (rec.wav && rec.on && !m.m_audio_out.empty()) {   // (a recording's: to its file)
				fwrite(m.m_audio_out.data(), sizeof(int16_t), m.m_audio_out.size(), rec.wav);
				rec.wav_bytes += uint32_t(m.m_audio_out.size() * sizeof(int16_t));
			}
			if (audio && !ff && !m.m_audio_out.empty() && rec.dir.empty()) {
				SDL_PutAudioStreamData(audio, m.m_audio_out.data(), int(m.m_audio_out.size() * sizeof(int16_t)));
			}
			m.m_audio_out.clear();
			game_frame++;
			if (pace_log && game_frame % 60 == 0)
				fprintf(stderr, "frame %llu at %.3f s, queued %d bytes, made %zu\n", (unsigned long long)game_frame, double(SDL_GetTicksNS() - start_ns) / 1e9, audio ? SDL_GetAudioStreamQueued(audio) : -1, m.m_audio_out.size());
			if (quit_after >= 0 && int64_t(game_frame) >= quit_after) running = false;
			// leaving the service menu: the PC way restarts at once, past the boot
			if (g_left_test_menu) {
				g_left_test_menu = false;
				if (g_pc_mode) { reset_game(); into = held_now = false; return false; }
				m.set_ring_width(cfg.ring);   // (the test mode sets the ring by the difficulty)
			}
			if (menu.is_open()) { into = show; held_now = !show; return false; }   // (this frame is the one on show)
			return true;
		};
		m.set_debug_mode(cfg.debug_mode && !online.playing() && !g_match_board);   // (Arcade settings > Debug mode: offline only)
		if (online.playing()) {
			// A match: each frame through the session, with this player's input (either player's controls play this
			// player's fighter; nothing while the menu's open); a frame that can't run yet (the other side behind, or
			// keeping in time) stays due, and the picture stays
			for (int i = 0; i < due && running && online.playing(); i++) {
				uint8_t ports[input_script::N_PORTS];
				script.apply(game_frame, ports);   // (tests: an input script's players as this player's)
				uint8_t live[3];
				const hotkey hk = read_inputs(m, pads, pstate, cfg.ctl, live, touch_shown() ? &touch : nullptr);
				const uint8_t in0 = uint8_t(ports[input_script::IN0] & ~live[0]), in1 = uint8_t(ports[input_script::IN1] & ~live[1]), in2 = uint8_t(ports[input_script::IN2] & ~live[2]);
				uint16_t bits = menu.is_open() || freecam ? 0 : uint16_t(vf2net::pack(in0, in1, 0) | vf2net::pack(in0, in2, 1) | step_carry);
				static const double r2_away_after = getenv("VF2_ROOM2_AWAY_AFTER") ? atof(getenv("VF2_ROOM2_AWAY_AFTER")) * 1000 : -1;   // (tests: no input at all from s s on: away)
				const bool r2_away = r2_away_after >= 0 && double(SDL_GetTicks()) >= r2_away_after;
				if (static const char *rf = getenv("VF2_ROOM2_FIGHT"); rf && !r2_away && online.in_room2() && online.room2()->in_seat && !online.watching()) {
					// (tests: Start whenever the match wants it from this player (its start, a rematch), tapped; then
					// random play, or none: the other wins)
					static uint64_t rng = 0x9E3779B97F4A7C15ull ^ uint64_t(SDL_GetTicksNS());
					static int tap = 0, hold = 0;
					static uint16_t held = 0;
					const int w = online.start_wait();
					bits = 0;
					static const double rematch_after = getenv("VF2_ROOM2_REMATCH_AFTER") ? atof(getenv("VF2_ROOM2_REMATCH_AFTER")) * 1000 : 0;
					static uint64_t out_since = 0;
					if (w != 3) out_since = 0;
					else if (!out_since) out_since = SDL_GetTicks();
					if ((w == 1 || (w == 3 && double(SDL_GetTicks() - out_since) >= rematch_after)) && ++tap % 40 < 6) bits |= vf2net::START_BUTTON;
					static const bool winner_idle = getenv("VF2_ROOM2_WINNER_IDLE") != nullptr;
					if (strcmp(rf, "win") == 0 && w != 1 && !(winner_idle && w == 4)) {
						if (hold-- <= 0) {
							rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17;
							uint8_t p = 0;   // (pressed: the port's bits as read_inputs sets them)
							if ((rng & 3) == 0) p |= PL_LEFT; else if ((rng & 3) == 1) p |= PL_RIGHT;
							if (((rng >> 2) & 7) == 0) p |= PL_UP; else if (((rng >> 2) & 7) == 1) p |= PL_DOWN;
							if ((rng >> 5) & 1) p |= PL_PUNCH;
							if (((rng >> 6) & 3) == 0) p |= PL_KICK;
							if (((rng >> 8) & 7) == 0) p |= PL_GUARD;
							held = uint16_t(vf2net::pack(0xff, uint8_t(~p), 0) & ~(vf2net::START_BUTTON | vf2net::COIN_BUTTON));
							hold = 3 + int((rng >> 12) & 7);
						}
						bits |= held;
					}
				}
				if (static uint32_t spam_n = 0; room2_spam && online.in_room2() && ++spam_n % 10 < 3) bits |= vf2net::START_BUTTON;   // (tests: Start pressed over and over)
				if (r2_away) bits = 0;
				online.poll(double(SDL_GetTicksNS()) / 1e6);
				if (hk == hotkey::menu) open_menu();
				const uint64_t te = SDL_GetTicksNS();
				if (!online.step(bits)) {
					step_carry = uint16_t(bits & ONE_SHOT);
					frames_run -= uint64_t(due - i);
					frame_clock = std::min(frame_clock, double(frames_run) + 1.0);
					break;
				}
				step_carry = 0;
				pace.emu += SDL_GetTicksNS() - te;
				if (std::exchange(resimmed, false)) m.smooth_cut();   // (a rollback: the frames before aren't the ones shown)
				// scene sync, as offline (frame_done): the 3D shown as MAME shows it while they fight, two frames late
				// with the backdrop it was set for between, a scene's start held till it's whole. (It wasn't run in a
				// match: the delay stayed as the last frame before it left it, two frames in a fight after the attract's
				// demo, and the 3D shown late, after a rollback the frames taken back's)
				if (m.newest_3d_cut()) pass_cut = true;
				const bool show = sync.show(m);
				if (show && !last_shown) m.smooth_cut();
				last_shown = show;
				draw_into_texture = show;
				held = hold_on = !show;
				m.m_audio_out.clear();
				load.frames++;
				game_frame++;
				if (quit_after >= 0 && int64_t(game_frame) >= quit_after) running = false;   // (tests)
			}
			due = 0;
		}
		// Display > Frame limit: the pictures a second at most. With vsync, one at or over the screen's rate is a picture
		// each refresh (the budget a little over the screen's: by the budget alone a refresh a hair early found it a hair
		// short, and that refresh's picture was lost); the governor's 60 for now. Only the pictures: the frames go by
		// the clock (and online, the session's) whatever it is. Under the game's own 57.5 (30), a frame's picture
		// waits for the budget too (the frame run, its 3D drawn with the next shown, as when the machine's behind)
		if (const bool net = online.playing(); net != net_pace) {   // (an online match: the presents never wait for the screen)
			net_pace = net;
			apply_display_settings();
			int v = 0;
			vsync_now = present_rate.faked() || (SDL_GetRenderVSync(ren, &v) && v != 0) ? 1 : 0;
			if (net) fprintf(stderr, "an online match: presented without waiting for the screen, a picture each frame\n");
			else fprintf(stderr, "the online match over: V-Sync %s again\n", cfg.vsync ? "on" : "off");
		}
		const double screen_rate = screen_hz_now > 0 ? double(screen_hz_now) : 60.0;
		double picture_cap = cfg.frame_limit == 0 ? 1e6 : cfg.frame_limit < 0 ? screen_rate : double(cfg.frame_limit);
		if (vsync_now != 0 && picture_cap >= screen_rate * 0.95) picture_cap = std::max(picture_cap, screen_rate + 1.0);
		if (smooth_limit) picture_cap = std::min(picture_cap, 60.0);
		const bool capped_low = picture_cap < FRAME_HZ * 0.95;
		const bool frame_picture = (!capped_low || smooth_budget >= 1 || stopped) && (rec.dir.empty() || rec.on || pass % 60 == 0);   // (a recording not started yet: a picture only now and then)
		if (online.playing() && !frame_picture) draw_into_texture = false;   // (a match's frames too, by the budget: as VF3's)
		// the frame run during the last present: its picture drawn now, as if it had run here
		const bool took_ahead = ahead.carried;   // (counted as a frame run in this pass, below)
		if (took_ahead) { draw_into_texture = ahead.into; held = ahead.held; ahead.carried = false; }
		for (int i = 0; i < due && running; i++) {
			// Behind (several frames to run at once), only the last is drawn: the others wouldn't be
			// seen. (The 3D of a frame not drawn is drawn with the next, as MAME draws it; with scene
			// sync every frame's 3D is set up, as it may be shown two frames on, and drawn if it is.)
			const bool last = (i == due - 1 && frame_picture) || script.shots.count(game_frame) ||
				(quit_after >= 0 && int64_t(game_frame) + 1 >= quit_after);
			if (audio && !ff && SDL_GetAudioStreamQueued(audio) == 0 && shown) load.starved++, pass_starved++;
			if (!frame_inputs()) { if (i > 0) draw_into_texture = last_shown; break; }
			inputs_ready = false;
			const uint64_t te = SDL_GetTicksNS(), waited = m.render_waited_ns();
			run_one(last);
			pace.emu += SDL_GetTicksNS() - te;
			pace.waited += m.render_waited_ns() - waited;   // (pipelined: the last picture still being drawn)
			if (!frame_done(last, draw_into_texture, held)) break;
		}
		if (audio) { const int q = SDL_GetAudioStreamQueued(audio); pace.qmin = std::min(pace.qmin, q); pace.qmax = std::max(pace.qmax, q); }
		// Auto's check again, a turn at a time (a picture each way) where it can't be seen: at a
		// moment nothing moves on screen (the menu, paused, a scene change held), or in a pass with
		// time to spare (no frame run, and the turn, as long as the last, well within the screen's
		// refresh: a picture between frames still goes up in time). A switch only at a quiet moment.
		for (int64_t at : g3.recheck_at) if (at == pass) { g3.recheck = true; g3.recheck_why = "a test (VF2_AUTO_RECHECK)"; }
		const bool quiet = stopped || held || (hold_on && due == 0 && !took_ahead);
		if (g3.recheck && (g3.mode == R3D_AUTO || (g3.verify && g3.mode == R3D_GPU)) && g3.dev && !g3.failed && (!g3.want_real || m.polygons_drawn(0) >= 400)) {
			const double refresh_ms = 1000.0 / (hidden || !screen_hz_now ? 120.0 : std::min(240.0f, screen_hz_now));
			const double turn = g3.b.active && g3.b.last_turn > 0 ? g3.b.last_turn : std::max(1.0, g3.gpu_ms);
			const bool spare = !stopped && due == 0 && !took_ahead && !async_pending && turn > 0 && double(SDL_GetTicksNS() - pass_t0) / 1e6 + turn < 0.4 * refresh_ms;
			if (quiet || spare || g3.anytime || g3.verify) {   // (SDL_GPU's check of its pictures: whenever, a turn a pass)
				const bool was = g3.on;
				const uint64_t tc = SDL_GetTicksNS();
				// (in bands of about a millisecond of the CPU's, by the last check's time)
				if (!g3.b.active) g3_bench_begin(g3.recheck_why.c_str(), true, stopped ? 1 : int(std::ceil(std::max(g3.cpu_ms, 1.0) / 1.0)));
				if (!g3.b.ready) {
					bool done = g3.b.active && g3_bench_step();
					while (stopped && g3.b.active && !done) done = g3_bench_step();   // (the menu: all of it)
					if (done && g3.b.active) g3.b.ready = true;
					g3.b.last_turn = double(SDL_GetTicksNS() - tc) / 1e6;
					pass_note += quiet ? "auto3d-quiet," : "auto3d-spare,";
					pace.draw += SDL_GetTicksNS() - tc;
				}
				// the choice, at a quiet moment (or at once if it's the same)
				if (g3.b.ready && g3.b.active) {
					const bool gpu_wins = g3.on ? g3.b.best_g <= g3.b.best_c : g3.b.best_g < 0.85 * g3.b.best_c;
					if (quiet || gpu_wins == g3.on || g3.anytime || g3.mode != R3D_AUTO) { g3.want_real = false; g3_bench_done(); pass_note += "auto3d-done,"; }
				}
				if (was != g3.on) {
					if (!g3.on) g3_free();
					load = load_window{ SDL_GetTicksNS() }; gov = gov_window{};
					log_state("Auto's check");
				}
			}
		}
		bool new_shown = false;   // a new picture of the game went up (Show FPS)
		if (async_pending) {   // the last pass's picture, drawn meanwhile
			const uint64_t tu = SDL_GetTicksNS(), waited = m.render_waited_ns();
			if (finish_async(true)) {
				shown_pic = pending_pic;
				const uint64_t w = m.render_waited_ns() - waited;
				pace.draw += uint64_t(m.render_job_ms() * 1e6);
				pace.waited_after += w;
				pace.upload += SDL_GetTicksNS() - tu - w;
				pace.pictures++;
				new_shown = true;
			}
		}
		// smooth motion: this moment's picture, between the last two frames (in place of the newest
		// frame's own), when a frame ran or the budget allows
		bool smooth_now = false;
		float alpha = 1;
		{
			const uint64_t bt = SDL_GetTicksNS();
			// (the frame limit's budget, picture_cap above: with vsync and the screen's rate a picture each refresh,
			// as before at any rate; with vsync off, forced so in a driver's settings, nothing paces the passes to
			// the screen: the limit's number then)
			smooth_budget = std::min(2.0, smooth_budget + double(bt - smooth_budget_t) * picture_cap / 1e9);
			smooth_budget_t = bt;
			const bool unseen = !hidden && (SDL_GetWindowFlags(win) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED));
			// (in a match each frame as it is, when it's run, as VF1's and VF3's: 57.5 pictures a second. A picture
			// between two frames a rollback may yet change showed the change as a ghost, and the in-betweens made Show
			// FPS read the screen's rate, 120 on a 120 Hz screen)
			if (smooth_on() && !online.playing() && !stopped && !ff && last_shown && !held && !unseen && (draw_into_texture || rec.on || (due == 0 && !took_ahead && smooth_budget >= 1))) {
				smooth_now = true;
				smooth_budget = std::max(0.0, smooth_budget - 1);
				alpha = float(std::clamp(frame_clock - double(frames_run), 0.0, 1.0));
				draw_into_texture = true;
			} else if (draw_into_texture && capped_low) smooth_budget = std::max(0.0, smooth_budget - 1);   // (a frame's own picture, within the limit)
		}
		// (tests: the free camera's path, at this picture's time: the hooks' clock, between two frames as far as a smooth
		// picture is; a paused game's, a tick a pass)
		fc_path_clock = double(game_frame + fc_clock_stopped) + (smooth_now ? double(alpha) - 1 : 0.0);
		// the 3D on the GPU (see gpu3d_state), the 2D's parts put together around it (gpu_picture)
		if (draw_into_texture && g3.on && !g3.failed && g3_targets(m.width() * scale, model2a::HEIGHT * scale) && gpu_pic.ready(m.width(), scale)) {
			const uint64_t td = SDL_GetTicksNS();
			const float a = smooth_now ? alpha : -1.0f;
			const int ss = aa_now();
			// (a picture checked: the CPU's 3D too, into memory of the host's. A 4:3 screen in a wide
			// picture, which the GPU leaves to the CPU, is left in the CPU's map: put() sends it up)
			const bool check = g3.check_every && (g3.pictures + 1) % uint64_t(g3.check_every) == 0;
			// (every other checked picture drawn on the GPU alone, as one not checked is, then checked
			// as shown only: drawing the CPU's 3D alongside mustn't be what makes them the same)
			const bool check3d = check && (g3.pictures + 1) / uint64_t(g3.check_every) % 2 == 0;
			u32 *px3d = nullptr; size_t stride3d = 0;
			if (check3d) {
				const size_t W = size_t(m.width()) * m.render_scale();
				g3.check_cpu.assign(W * model2a::HEIGHT * m.render_scale(), 0);
				px3d = g3.check_cpu.data(); stride3d = W;
			}
			const int target = g3.next;
			const model2a::gpu3d_hook hook = [&](model2_video &v, int pic) { return g3_submit(v, pic, target); };
			if (m.render_parts(a, px3d, stride3d, false, gpu.parts, &hook, ss > 1 || check3d, check3d)) {
				if (gpu.parts.gpu3d && check) g3_check_ref(smooth_now, alpha);
				if (gpu.parts.gpu3d) {
					if (gpu.parts.has3d) g3.next = (g3.next + 1) % G3_TARGETS;
					if (check3d && gpu.parts.has3d && g3_finish()) {   // the GPU's against the CPU's (averaged as the GPU does)
						const int w = m.width() * scale, h = model2a::HEIGHT * scale, W = m.width() * m.render_scale();
						g3.check_gpu.assign(size_t(w) * h, 0);
						if (g3.dev->read_target(target, g3.check_gpu.data(), size_t(w))) {
							uint64_t diff = 0;
							for (int y = 0; y < h; y++)
								for (int x = 0; x < w; x++) {
									u32 want;
									if (ss == 1) want = g3.check_cpu[size_t(y) * W + x];
									else {
										u32 r = 0, g = 0, b = 0, n = 0;
										for (int j = 0; j < ss; j++)
											for (int i = 0; i < ss; i++)
												if (const u32 c = g3.check_cpu[size_t(y * ss + j) * W + x * ss + i]) r += (c >> 16) & 255, g += (c >> 8) & 255, b += c & 255, n++;
										const u32 k = u32(ss * ss);
										want = n ? (u32(std::lround(n * 255.0 / k)) << 24) | (r / k) << 16 | (g / k) << 8 | (b / k) : 0;
									}
									const u32 got = g3.check_gpu[size_t(y) * w + x];
									if (got != want) {
										diff++;
										int e = 0;
										for (int sh = 0; sh < 32; sh += 8) e = std::max(e, std::abs(int((got >> sh) & 255) - int((want >> sh) & 255)));
										g3.check_max = std::max(g3.check_max, e);
										if (g3.check_bad < 5 && diff == 1)
											fprintf(stderr, "gpu3d check: picture %llu: at %d,%d the CPU's %08x, the GPU's %08x (scale %d, antialiasing %d, smooth %d)\n", (unsigned long long)g3.pictures, x, y, want, got, scale, ss, int(smooth_now));
									}
								}
							g3.checked++; g3.check_px += uint64_t(w) * h; g3.check_diff += diff; g3.check_bad += diff != 0;
						}
					}
					if (pipelined) {   // put together a pass later (the GPU drawing meanwhile)
						gpu_pic.upload_2d(gpu.parts, ss);   // (now, while the 2D is the board's)
						pending_pic = m.last_picture();
						async_pending = gpu.pending = g3.pending = true;
						g3.pending_t = target; g3.pending_ss = ss;
						draw_into_texture = false;
						pace.draw += SDL_GetTicksNS() - td;
					} else {
						const uint64_t te = SDL_GetTicksNS();
						pace.draw += te - td;
						gpu_pic.upload_2d(gpu.parts, ss);   // (the 2D sent up while the GPU draws the 3D)
						if (g3_settle() && gpu_pic.put(gpu.parts, gpu.parts.has3d ? g3.tex[target] : nullptr, ss)) {
							g3_check_shown();
							gpu.shown = true;
							shown_pic = m.last_picture();
							pace.pictures++;
							new_shown = true;
							draw_into_texture = false;
						}
						pace.upload += SDL_GetTicksNS() - te;
					}
				} else if (ss == 1 && !check3d) {   // (drawn on the CPU: a 4:3 screen in a wide picture)
					const uint64_t te = SDL_GetTicksNS();
					pace.draw += te - td;
					if (gpu_put(gpu.parts)) {
						shown_pic = m.last_picture();
						pace.pictures++;
						new_shown = true;
						draw_into_texture = false;
					}
					pace.upload += SDL_GetTicksNS() - te;
				}
			}
		}
		if (draw_into_texture && gpu.on && aa_now() == 1 && (scale >= 2 || gpu.any_scale) && gpu_pic.ready(m.width(), m.render_scale())) {   // the 2D on the GPU (see gpu_picture)
			const uint64_t td = SDL_GetTicksNS();
			const float a = smooth_now ? alpha : -1.0f;
			u32 *px3d; size_t stride3d;
			gpu_lock(px3d, stride3d, pipelined);
			if (pipelined && m.render_parts(a, px3d, stride3d, true, gpu.parts)) {   // the 3D drawn alongside the next frame
				gpu_pic.upload_2d(gpu.parts);   // (now, while the 2D is the board's)
				pending_pic = m.last_picture();
				async_pending = gpu.pending = true;
				pace.draw += SDL_GetTicksNS() - td;
				draw_into_texture = false;
			} else if (!pipelined && m.render_parts(a, px3d, stride3d, false, gpu.parts)) {
				const uint64_t te = SDL_GetTicksNS();
				pace.draw += te - td;
				if (gpu_put(gpu.parts)) {
					shown_pic = m.last_picture();
					pace.pictures++;
					new_shown = true;
					draw_into_texture = false;
				}
				pace.upload += SDL_GetTicksNS() - te;
			}
			if (draw_into_texture) gpu_unlock();   // (not drawn this way: render test mode)
		}
		if (draw_into_texture && pipelined && aa_now() == 1 && !tex_next) {   // the second texture, as the first
			float tw = 0, th = 0;
			SDL_GetTextureSize(tex, &tw, &th);
			if ((tex_next = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, int(tw), int(th)))) {
				SDL_SetTextureBlendMode(tex_next, SDL_BLENDMODE_NONE);
				SDL_SetTextureScaleMode(tex_next, SDL_SCALEMODE_LINEAR);
			}
		}
		void *next_px = nullptr;
		int next_pitch = 0;
		if (draw_into_texture && pipelined && aa_now() == 1 && tex_next && (!lock_across || !draw_locked)) {   // (into the host's memory: see lock_across, draw_locked)
			const size_t n = size_t(m.width()) * m.render_scale() * model2a::HEIGHT * m.render_scale();
			if (async_buf.size() != n) async_buf.assign(n, 0);
			next_px = async_buf.data(); next_pitch = m.width() * m.render_scale() * 4;
			async_in_buf = true;
		}
		if (draw_into_texture && pipelined && aa_now() == 1 && tex_next && (async_in_buf || SDL_LockTexture(tex_next, nullptr, &next_px, &next_pitch))) {
			const uint64_t td = SDL_GetTicksNS();   // drawn alongside the next frame, straight into the texture
			if (smooth_now) m.render_smooth(alpha, static_cast<uint32_t *>(next_px), size_t(next_pitch) / 4, true);
			else m.render_async(static_cast<uint32_t *>(next_px), size_t(next_pitch) / 4);
			pending_pic = m.last_picture();
			async_pending = true;
			pace.draw += SDL_GetTicksNS() - td;
		} else if (draw_into_texture) {   // (not a copy of a 12 MB picture at 4x: drawn where it goes, where that's the host's memory)
			void *px;
			int pitch;
			const uint64_t tu = SDL_GetTicksNS();
			if (aa_now() == 1 && draw_locked && SDL_LockTexture(tex, nullptr, &px, &pitch)) {
				const uint64_t td = SDL_GetTicksNS();
				if (smooth_now) m.render_smooth(alpha, static_cast<uint32_t *>(px), size_t(pitch) / 4, false);
				else m.render_into(static_cast<uint32_t *>(px), size_t(pitch) / 4, true);
				shown_pic = m.last_picture();
				const uint64_t te = SDL_GetTicksNS();
				SDL_UnlockTexture(tex);
				gpu.shown = false;
				pace.draw += te - td;
				pace.upload += (td - tu) + (SDL_GetTicksNS() - te);
				pace.pictures++;
				new_shown = true;
			} else {
				const uint64_t td = SDL_GetTicksNS();
				show_drawn(smooth_now ? m.render_smooth(alpha) : m.render(true));
				pace.draw += SDL_GetTicksNS() - td;
			}
		}
		if (held && !new_picture) {   // the last picture stays up, unless this one is the game's black curtain
			const bitmap_rgb32 &b = m.render(true);
			if (scene_sync::is_blank(b)) show_drawn(b);
			else pace.pictures++, pace.held++;   // (a picture held on purpose isn't one missed)
		}
		if (freecam && stopped && !menu.is_open() && !suspended && shown_pic) redraw_shown();   // (paused: the free camera still flies, a picture each pass)
		if (new_picture) {
			const uint64_t tu = SDL_GetTicksNS();
			upload_picture(*picture);
			pace.upload += SDL_GetTicksNS() - tu;
			pace.pictures++;
			new_picture = false;
			new_shown = !stopped;
		}
		if (due || took_ahead || smooth_now) {
			if (test_load_ms > 0 && gov_from != UINT64_MAX && SDL_GetTicksNS() < gov_from - 10000000000ull + uint64_t(test_load_s * 1e9))
				for (const uint64_t until = SDL_GetTicksNS() + uint64_t(test_load_ms * 1e6 * std::max(due, 1) * scale * scale / 9); SDL_GetTicksNS() < until;) {}   // VF2_TEST_LOAD
			const uint64_t w = SDL_GetTicksNS() - work_t0;
			load.work += w;
			pass_work = w;
			if (due) load.worst = std::max(load.worst, w / due);
			if (perf_hints_up && due) sysinfo::perf_hints_report(int64_t(w / due));   // (the frame's own work, ADPF)
		}
		// the FPS (Display > Show FPS): new pictures shown, counted over half a second
		// (a picture held on purpose, a scene change held till it's whole or a cut's first frame,
		// counts as shown: the screen kept its pace, and counting it as missed showed a drop to
		// 80-odd at every scene change)
		if (new_shown || (hold_on && !stopped && !menu.is_open())) fps_shown++;
		// (the 3D on the CPU with the setting not CPU: why, on screen once; not over online play: after it, and one up as
		// a match is joined is taken down and said again after)
		if (cpu_cut) {
			cpu_cut = false;
			if (scale > 1 || aa != 1) {
				aa = 1;
				set_scale(1, false);
				fprintf(stderr, "the 3D on the CPU: drawn at 1x without antialiasing for this run (the settings kept)\n");
				if (cpu_why_new) cpu_why_cut = true;   // (said with the notice)
			}
		}
		if (online.phase() != Online::Phase::off && !cpu_why.empty() && menu.toast_showing()) { menu.toast(""); cpu_why_new = true; }
		if (cpu_why_new && online.phase() == Online::Phase::off) {
			cpu_why_new = false;
			menu.toast(cpu_notice().str(), 12);
			fprintf(stderr, "the notice: %s\n", cpu_notice().en().c_str());   // (in the log too: what the player was told)
		}
		if (const uint64_t now = SDL_GetTicksNS(); now - fps_since >= 500000000) {
			menu.set_fps(cfg.show_fps ? std::to_string(int(std::lround(fps_shown * 1e9 / double(now - fps_since)))) + " FPS" : "");
			fps_shown = 0;
			fps_since = now;
		}
		const uint64_t tb = SDL_GetTicksNS();
		SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
		SDL_RenderClear(ren);
		crt_on = cfg.crt_colours || cfg.brightness != 100 || cfg.gamma != 100;
		// (Cheats' random fighters, everyone at the select random: the select they're picked at (a moment) isn't shown,
		// who they got a surprise as the fight comes in)
		const bool select_hidden = m.random_select_hidden();
		if (!select_hidden)
			crt_paint.draw(ren, gpu.shown ? gpu_pic.target() : tex, nullptr, cfg.crt_colours, cfg.brightness, cfg.gamma);   // (CRT colours, brightness, gamma: the picture only)
		if (!select_hidden) draw_hud_flags();
		if (!select_hidden) draw_hitboxes();
		draw_filter();
		if (touch_shown()) touch.draw(ren);
		menu.render(true);   // (the FPS too: set_fps above leaves it empty while Show FPS is off)
		pace.blit += SDL_GetTicksNS() - tb;
		if (!running && gpu_pic.check_every) gpu_pic.report();
		if (!running && g3.check_every)
			fprintf(stderr, "gpu3d check: %llu of %llu GPU pictures checked against the CPU's, %llu with differences, %llu of %llu pixels differ (largest %d)\n",
					(unsigned long long)g3.checked, (unsigned long long)g3.pictures, (unsigned long long)g3.check_bad, (unsigned long long)g3.check_diff, (unsigned long long)g3.check_px, g3.check_max);
		if (static const int sdl_load = getenv("VF2_TEST_GPU_LOAD") ? atoi(getenv("VF2_TEST_GPU_LOAD")) : 0; sdl_load > 0 && gpu.shown) {   // tests: the renderer's GPU work made slow (its frames queue up behind)
			static SDL_Texture *scratch = nullptr;
			if (!scratch) scratch = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 7680, 4320);
			SDL_SetRenderTarget(ren, scratch);
			for (int i = 0; i < sdl_load; i++) SDL_RenderTexture(ren, gpu_pic.target(), nullptr, nullptr);
			SDL_SetRenderTarget(ren, nullptr);
		}
		if (g3.late_wait > 0 && --g3.late_wait == 0) g3_compare(g3.late, g3.late_ref, g3.late_w, g3.late_h, g3.late_smooth, true);
		if (!running && g3.check_every)
			for (int l = 0; l < 2; l++)
				fprintf(stderr, "gpu3d check: %llu pictures as shown%s checked against the CPU's way, %llu differ (over 50 pixels by over 2), %llu of %llu pixels in all (largest %d)\n", (unsigned long long)g3.shown[l].checked,
						l ? " (read some passes later)" : " (read at once)", (unsigned long long)g3.shown[l].bad, (unsigned long long)g3.shown[l].diff, (unsigned long long)g3.shown[l].px, g3.shown[l].most);
		if (!running && quit_after >= 0) {
			picture = shown_pic ? &m.redraw(*shown_pic) : &m.render(true);   // (the picture on show)
			write_png("build/host_last.png", picture->data(), picture->width(), picture->height());
			write_window("build/host_window.png");
		}
		if (window_shot && (due || took_ahead) && game_frame >= window_shot + 3) {   // (a new shape's texture filled by then)
			write_window(("build/host_window_" + std::to_string(window_shot) + ".png").c_str());
			window_shot = 0;
		}
		if (flicker_dir && new_shown && !stopped) {   // VF2_FLICKER: the picture on show against the two before it
			int lw, lh; SDL_RendererLogicalPresentation mode;
			SDL_GetRenderLogicalPresentation(ren, &lw, &lh, &mode);
			SDL_SetRenderLogicalPresentation(ren, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
			if (SDL_Surface *shot = SDL_RenderReadPixels(ren, nullptr)) {
				if (SDL_Surface *x = SDL_ConvertSurface(shot, SDL_PIXELFORMAT_XRGB8888)) {
					const int fw = x->w, fh = x->h;
					std::vector<u32> cur(size_t(fw) * fh);
					for (int y = 0; y < fh; y++) memcpy(&cur[size_t(y) * fw], (uint8_t *)x->pixels + y * x->pitch, size_t(fw) * 4);
					auto d = [](u32 a, u32 b) { return std::abs(int(a >> 16 & 255) - int(b >> 16 & 255)) + std::abs(int(a >> 8 & 255) - int(b >> 8 & 255)) + std::abs(int(a & 255) - int(b & 255)); };
					auto &fl = flicker;
					if (fl.w == fw && fl.h == fh && fl.n >= 2) {
						// a pixel that went somewhere and came back: A, B, A (B far from both)
						uint64_t toggles = 0;
						for (size_t i = 0; i < cur.size(); i++)
							if (d(cur[i], fl.prev2[i]) < 24 && d(cur[i], fl.prev1[i]) > 96 && d(fl.prev1[i], fl.prev2[i]) > 96) toggles++;
						fl.total += toggles; fl.pics++;
						if (toggles > fl.worst) fl.worst = toggles;
						fprintf(fl.log, "%lld %llu %llu\n", (long long)pass, (unsigned long long)game_frame, (unsigned long long)toggles);
						if (toggles >= fl.save_min && fl.saved < 12 && game_frame >= fl.save_from) {
							fl.saved++;
							const std::string b = std::string(flicker_dir) + "/t" + std::to_string(pass);
							write_png((b + "_a.png").c_str(), fl.prev2.data(), fw, fh);
							write_png((b + "_b.png").c_str(), fl.prev1.data(), fw, fh);
							write_png((b + "_c.png").c_str(), cur.data(), fw, fh);
						}
					}
					if (fl.w != fw || fl.h != fh) fl.n = 0;
					fl.w = fw; fl.h = fh;
					fl.prev2.swap(fl.prev1); fl.prev1.swap(cur); fl.n++;
					SDL_DestroySurface(x);
				}
				SDL_DestroySurface(shot);
			}
			SDL_SetRenderLogicalPresentation(ren, lw, lh, mode);
		}
		if (!running && flicker_dir) fprintf(stderr, "flicker: %llu pictures, %llu pixels went and came back (%.1f a picture), the most in one %llu\n",
				(unsigned long long)flicker.pics, (unsigned long long)flicker.total, flicker.pics ? double(flicker.total) / flicker.pics : 0.0, (unsigned long long)flicker.worst);
		for (int64_t at : shots_at)
			if (at == pass) write_window(("build/host_window_at_" + std::to_string(at) + ".png").c_str());
		if (static const int hb_shots = getenv("VF2_TEST_HITBOXES_SHOT") ? atoi(getenv("VF2_TEST_HITBOXES_SHOT")) : 0; hb_shots > 0) {   // (tests: the first n pictures with a fading attack and a struck sphere)
			static int taken = 0;
			if (hb_fades_shown && taken < hb_shots) write_window(("build/host_hitboxes_" + std::to_string(++taken) + ".png").c_str());
		}
		if (!story_shot.empty()) { write_window(("build/" + story_shot + ".png").c_str()); story_shot.clear(); }
		if (static const bool sel_shot = getenv("VF2_ROOM2_SELECT_SHOT") != nullptr; sel_shot) {   // (tests: the window 4 s after each room seat's select ends)
			static int seen = 0;
			static uint64_t due = 0;   // (4 s after it: the fighters on screen, the select's end is a black frame)
			if (online.select_ends() != seen) { seen = online.select_ends(); const int s = atoi(getenv("VF2_ROOM2_SELECT_SHOT")); due = SDL_GetTicks() + uint64_t(s > 1 ? s : 4) * 1000; }   // (the value: its seconds, 4 below 2)
			if (due && SDL_GetTicks() >= due) { due = 0; write_window(("build/select_end_" + std::to_string(seen) + ".png").c_str()); }
		}
		if (room2_shot) { room2_shot = false; write_window("build/host_room2_ready.png"); fprintf(stderr, "(test) the ready check's banner: build/host_room2_ready.png\n"); }
		// the next frame, if it will be due by the next refresh, run on the game's thread while this
		// present waits (see emu_job): not for a frame whose picture the test run writes, nor its last
		bool ran_ahead = false;
		uint64_t ahead_ns = 0, ahead_waited = 0;
		if (emu_threaded && running && shown && smooth_on() && !paused && !menu.is_open() && !ff && !sound_full && !online.playing() && !capped_low &&
			!script.shots.count(game_frame) && !(quit_after >= 0 && int64_t(game_frame) + 1 >= quit_after) &&
			frame_clock + FRAME_HZ / (hidden || screen_hz_now <= 0 ? 120.0 : double(screen_hz_now)) >= double(frames_run + 1) && frame_inputs()) {
			inputs_ready = false;
			if (audio && SDL_GetAudioStreamQueued(audio) == 0) load.starved++, pass_starved++;
			frames_run++;
			ran_ahead = true;
			emu_job.start([&] {
				const uint64_t te = SDL_GetTicksNS(), waited = m.render_waited_ns();
				run_one(true);
				ahead_ns = SDL_GetTicksNS() - te;
				ahead_waited = m.render_waited_ns() - waited;
			});
		}
		if (rec.on && rec.video) {   // VF2_RECORD: the window's whole picture, a picture each pass
			int lw, lh;
			SDL_RendererLogicalPresentation mode;
			SDL_GetRenderLogicalPresentation(ren, &lw, &lh, &mode);
			SDL_SetRenderLogicalPresentation(ren, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
			if (SDL_Surface *sf = SDL_RenderReadPixels(ren, nullptr)) {
				if (SDL_Surface *c = SDL_ConvertSurface(sf, SDL_PIXELFORMAT_ABGR8888)) {
					for (int y = 0; y < rec.h && y < c->h; y++)
						fwrite(static_cast<uint8_t *>(c->pixels) + size_t(y) * c->pitch, 4, size_t(rec.w), rec.video);
					SDL_DestroySurface(c);
				}
				SDL_DestroySurface(sf);
			}
			SDL_SetRenderLogicalPresentation(ren, lw, lh, mode);
			rec.n++;
			if (stopped) {   // (a paused picture: the game's clock stands still, the sound silent for its time, in step)
				rec.stopped_n++;
				if (rec.wav) {
					const uint64_t want = rec.stopped_n * uint64_t(model2a::SOUND_RATE) / uint64_t(rec.hz);
					const std::vector<int16_t> zero(size_t(want - rec.silent) * 2, 0);
					fwrite(zero.data(), sizeof(int16_t), zero.size(), rec.wav);
					rec.wav_bytes += uint32_t(zero.size() * sizeof(int16_t));
					rec.silent = want;
				}
			}
			if (rec.n % (uint64_t(rec.hz) * 10) == 0) fprintf(stderr, "record: %.0f s\n", rec.n / double(rec.hz));
			if (game_frame >= rec.to) running = false;
		}
		const uint64_t tp = SDL_GetTicksNS();
		SDL_RenderPresent(ren);
		present_rate.sleep_after_present();
		pace.present += SDL_GetTicksNS() - tp;
		present_rate.after_present(tp, reported_hz, vsync_now == 1 && !hidden);
		if (reported_hz > 0 && !hidden) screen_hz_now = float(present_rate.rate(reported_hz));
		pace.passes++;
		if (!shown) {
			shown = true;
			if (!hidden) {
				SDL_ShowWindow(win);
				SDL_RaiseWindow(win);
				SDL_RenderPresent(ren);   // (again, now that it's on screen)
			}
			if (pace_log) fprintf(stderr, "first picture %.3f s after launch\n", seconds_since(launch_t));
			gov_from = SDL_GetTicksNS() + 10000000000ull;
			log_state("the start");
		}
		{   // at most a pass every 2 ms: a hidden or minimized window's present may not wait
			static uint64_t last_pass = SDL_GetTicksNS();
			const uint64_t t = SDL_GetTicksNS();
			if (!hidden && t - last_pass < 2000000) SDL_DelayNS(2000000 - (t - last_pass));
			last_pass = SDL_GetTicksNS();
			pace.delay += last_pass - t;
		}
		if (hidden) {   // a hidden window may not wait for the screen: pace the passes as 120 Hz
			static uint64_t next = SDL_GetTicksNS();
			next += 8333333;
			const uint64_t t = SDL_GetTicksNS();
			if (next > t) SDL_DelayNS(next - t); else next = t;
		}
		if (ran_ahead) {   // the frame run meanwhile: what follows it, here (its time counted as the pass's work)
			emu_job.wait();
			pace.emu += ahead_ns;
			pace.waited += ahead_waited;
			load.work += ahead_ns;
			pass_work += ahead_ns;
			load.worst = std::max(load.worst, ahead_ns);
			ten.ahead++;
			ahead.carried = true;
			frame_done(true, ahead.into, ahead.held);
		}
		// Started from a terminal, the window can open behind it or without the keyboard (the keys go
		// to the terminal): it asks for it over about 5 s, and the log says whether it got it.
		if (focus_checks > 0 && !hidden && shown) {
			const bool ours = SDL_GetKeyboardFocus() == win;
			if (--focus_checks % 30 == 0 && !ours) SDL_RaiseWindow(win);
			if (focus_checks == 0 || ours) {
				static bool told = false;
				if (!told) { told = true; fprintf(stderr, "keyboard: %s\n", ours ? "ours" : "not ours (click the window)"); }
				if (ours) focus_checks = 0;
			}
		}
		const model2a::work_stats ws = m.take_stats();
		// The governor's view (gov_window): only ordinary passes count, not a scene change's (a
		// picture held by scene sync, a camera cut in the frames run, a burst of texture uploads, a
		// new texture, frames caught up), nor stopped ones: their one-off work isn't the load
		{
			const bool disturbed = stopped || held || pass_cut || ws.ram_changes > 2000 || due > 2 || !pass_note.empty();
			if (disturbed) gov_quiet = 30;   // (and the half second after it: the scene settling)
			else if (gov_quiet > 0) gov_quiet--;
			else {
				gov.time += SDL_GetTicksNS() - pass_t0;
				gov.work += pass_work;
				gov.frames += uint64_t(due + ran_ahead);
				gov.pictures += new_shown;
				gov.starved += pass_starved;
				pipe_look.work += pass_work;
				pipe_look.frames += uint64_t(due + ran_ahead);
				if (pipe_look.frames >= 30) {
					const double cost = double(pipe_look.work) / 1e6 / double(pipe_look.frames);
					if (govern && pipeline_force < 0 && !pipelined && aa_now() == 1 && shown && cost > 0.85 * 1000.0 / FRAME_HZ) {
						pipelined = true;
						if (cfg.pipelined_at != scale) { cfg.pipelined_at = scale; cfg_dirty = true; }
						gov_note += "gov:pipelined,";
						fprintf(stderr, "a frame's run and draw take %.1f ms of its %.1f (half a second): each picture drawn alongside the next frame from now on\n", cost, 1000.0 / FRAME_HZ);
						log_state("the governor's");
					}
					pipe_look = {};
				}
			}
		}
		// (a pass much longer than the screen's refresh, in play: where its time went, for a report of a hitch no line above
		// has. foops' ring outs (an RTX 5090 at 240 Hz) lost about 225 ms in a few passes that no timer of the pace line's
		// covered. None in the first 5 s)
		if (const uint64_t end = SDL_GetTicksNS(); true) {
			static uint64_t last_end = 0;
			static int told = 0;
			static double usual = 0;   // (this computer's usual pass here, ms: one that's always slow isn't a hitch)
			const double ms = last_end ? double(end - last_end) / 1e6 : 0;
			const double was_usual = usual;
			usual += (std::min(ms, 100.0) - usual) * 0.05;
			static uint64_t ten_s = 0;
			static int told_ten = 0;   // (8 lines in any 10 s at most: a computer slow all through leaves room for what comes later)
			if (end - ten_s > 10000000000ull) { ten_s = end; told_ten = 0; }
			if (ms > 15 && ms > 3 * was_usual && told < 400 && told_ten < 8 && !stopped && !hidden && !paused && !menu.is_open() && !menu_was_open && !ff && shown && SDL_GetTicksNS() - start_ns > 5000000000ull) {
				told++; told_ten++;
				auto d = [&](uint64_t a, uint64_t b) { return double(a - b) / 1e6; };
				fprintf(stderr, "slow pass: %.0f ms at frame %llu (scene %d, round %02x%s): before %.1f, events and menu %.1f, frames run %.1f (%d%s), draw %.1f, upload %.1f, hud and menu drawn %.1f, present %.1f, wait %.1f; %s, 3D %s, %d texture words, sound %d ms queued%s%s\n",
						ms, (unsigned long long)game_frame, m.game_mode(), m.workram()[0x35], prac.out_at ? ", the round over" : "", d(pass_t0, last_end), d(work_t0, pass_t0), d(pace.emu, pace0.emu), due, took_ahead ? " and one ahead" : "",
						d(pace.draw, pace0.draw), d(pace.upload, pace0.upload), d(pace.blit, pace0.blit), d(pace.present, pace0.present), d(pace.delay, pace0.delay),
						held ? "held" : new_shown ? "a new picture" : "the same picture", g3.on ? "GPU" : "CPU", int(ws.ram_changes),
						audio ? int(SDL_GetAudioStreamQueued(audio) * 1000.0 / (frame_bytes * FRAME_HZ)) : -1, pass_note.empty() ? "" : "; ", pass_note.c_str());
			}
			last_end = end;
		}
		if (picture_log) {
			auto d = [&](uint64_t a, uint64_t b) { return double(a - b) / 1e6; };
			const char *kind = new_shown ? (smooth_now ? "smooth" : "new") : held ? "held" : "same";
			fprintf(picture_log, "%lld %llu %d %s %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f %d %d %d %d %d %.3f %s %d\n", (long long)pass, (unsigned long long)game_frame, due, kind,
					smooth_now ? alpha : 1.0f, d(pace.emu, pace0.emu), d(pace.waited, pace0.waited), d(pace.draw, pace0.draw), d(pace.upload, pace0.upload),
					d(pace.blit, pace0.blit), d(pace.present, pace0.present), d(SDL_GetTicksNS(), pass_t0), ws.deferred_ms, ws.deferred_n, ws.ram_changes,
					sync.delay(), int(pipelined), scale, new_shown ? m.moment_3d() : -2.0, pass_note.empty() ? "-" : pass_note.c_str(), m.frame_polygons());
		}
		if (const uint64_t t = SDL_GetTicksNS(); t - load.since >= 2000000000ull) {
			const double busy = double(load.work) / double(t - load.since);
			const double secs = double(t - load.since) / 1e9;
			if (pace_log) {
				float hz = 0;
				if (const SDL_DisplayMode *dm = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win))) hz = dm->refresh_rate;
				fprintf(stderr, "scale %dx: %.2f ms a frame (worst %.2f), busy %.0f%%, sound ran dry %llu times\n", scale,
						load.frames ? load.work / 1e6 / load.frames : 0.0, load.worst / 1e6, busy * 100, (unsigned long long)load.starved);
				fprintf(stderr, "  %.2f frames/s, %.1f passes/s, %.1f pictures/s (screen %.2f Hz); per second: run %.0f ms (waiting for the drawing %.0f, then %.0f after), draw %.0f%s, upload %.0f, blit %.0f, present %.0f, delay %.0f; queued %d-%d bytes; scene sync: 3D %d frames late, %llu held\n",
						load.frames / secs, pace.passes / secs, pace.pictures / secs, hz, pace.emu / 1e6 / secs, pace.waited / 1e6 / secs, pace.waited_after / 1e6 / secs, pace.draw / 1e6 / secs, pipelined ? " (alongside)" : "",
						pace.upload / 1e6 / secs, pace.blit / 1e6 / secs, pace.present / 1e6 / secs, pace.delay / 1e6 / secs, pace.qmin, pace.qmax, sync.delay(), (unsigned long long)pace.held);
			}
			// F9: the timings in the title bar (and the log) every 2 s
			if (timings && !stopped) {
				char t2[220];
				snprintf(t2, sizeof t2, "Virtua Fighter 2  %dx  %.1f frames/s  %.1f shown/s  load %.0f%%  game %.1f ms/frame (worst %.1f)  sound dropouts %llu",
						 scale, load.frames / secs, pace.pictures / secs, busy * 100, load.frames ? load.work / 1e6 / load.frames : 0.0, load.worst / 1e6,
						 (unsigned long long)load.starved);
				SDL_SetWindowTitle(win, t2);
				fprintf(stderr, "%s\n", t2);
			}
			// (the first window has the start: the sound queue filling, the first frames)
			const double fps = load.frames / secs, shown_fps = pace.pictures / secs;
			const bool unseen = !hidden && (SDL_GetWindowFlags(win) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED));
			// short of pictures: under 55 a second, or with smooth motion under 90% of what it aims
			// for (the screen's refresh, 120 at most, or 60 once limited); and only while busy (a dip
			// with time to spare, as when a stage loads, isn't the load)
			double enough = 55;
			float screen_hz = hidden ? 120 : 60;
			if (const SDL_DisplayMode *dm = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win))) if (!hidden && dm->refresh_rate > 0) screen_hz = dm->refresh_rate;
			if (test_screen_hz > 0) screen_hz = test_screen_hz;
			if (!hidden) screen_hz = float(present_rate.said_hz(screen_hz));
			if (screen_hz != reported_hz) { present_rate.reset(); reported_hz = screen_hz; }
			screen_hz = float(present_rate.rate(screen_hz));
			screen_hz_now = screen_hz;
			{   // (the log says when it's on or off)
				int vs = 0;
				const int on = present_rate.faked() || (SDL_GetRenderVSync(ren, &vs) && vs != 0);
				if (on != vsync_now) fprintf(stderr, "vsync: %s\n", on ? "on" : "off (pictures by Display > Frame limit, not one each refresh)");
				vsync_now = on;
			}
			if (smooth_on()) enough = std::max(55.0, std::min<double>(screen_hz, smooth_limit ? 60 : 120) * 0.9);
			enough = std::min(enough, picture_cap * 0.9);   // (Display > Frame limit: no more asked for than it lets through)
			// Judged on the window's ordinary passes only (gov), and only when they're most of it: a
			// window taken up by scene changes says nothing either way (its streaks stay as they were)
			const double gsecs = double(gov.time) / 1e9;
			// A machine that can't draw a picture a frame runs two frames a pass and slips the rest of
			// the clock (pass_note's "slip"): each of those passes counts as a scene change's, so its
			// ordinary passes never filled half a window and nothing was judged (a player at 2x with
			// antialiasing 2x: 28 pictures a second at 97% busy for minutes, the governor untouched).
			// So a whole window, nothing held in it, over 90% busy and short of pictures, is judged
			// too, as vf1-recomp judges its windows: short.
			const bool steady_short = !load.first && !unseen && !stopped && t >= gov_from && pace.held == 0 && busy > 0.9 && shown_fps < enough;
			const bool judged = (!load.first && !unseen && !stopped && gsecs >= secs * 0.5 && t >= gov_from) || steady_short;
			const double gfps = gsecs > 0 ? gov.frames / gsecs : 0, gshown = gsecs > 0 ? gov.pictures / gsecs : 0, gbusy = gsecs > 0 ? double(gov.work) / double(gov.time) : 0;
			const bool slow = steady_short || (judged && (gfps < 56.5 || gshown < enough) && gbusy > 0.6);
			const bool over = judged && (gbusy > 0.9 || (gov.starved > 0 && gbusy > 0.6));
			// Auto: pictures short, the other renderer checked at the next quiet moment (at most every 20 s)
			if (g3.mode == R3D_AUTO && (soft_render || getenv("VF2_AUTO_MEASURE")) && g3.dev && !g3.failed && !g3.recheck && (slow || over) && t - g3.last_check > 20000000000ull) {
				g3.recheck = true; g3.recheck_why = "the pictures short";
			}
			// Pipelining: on when running a frame and drawing its pictures takes over 85% of a frame's
			// time (each picture then goes up a pass later: a frame, or with smooth motion a refresh of
			// the screen), before the governor lowers anything. Like the
			// governor's changes it stays for this run; the player's own change of scale, antialiasing
			// or shape starts it afresh.
			// (the cost of a frame: running it, and drawing its pictures)
			const double frame_cost = gov.frames ? double(gov.work) / 1e6 / gov.frames : 0.0;   // (ordinary passes': their run and draw)
			bool stepped = false;
			// (short of pictures in two windows in a row: one with a stage loading in it can be short)
			const int slow_windows = slow ? load.slow + 1 : 0;
			if (govern && pipeline_force < 0 && !pipelined && judged && aa_now() == 1 &&
				frame_cost > 0.85 * 1000.0 / FRAME_HZ) {
				pipelined = stepped = true;
				if (cfg.pipelined_at != scale) { cfg.pipelined_at = scale; cfg_dirty = true; }
				gov_note += "gov:pipelined,";
				fprintf(stderr, "a frame's run and draw take %.1f ms of its %.1f: each picture drawn alongside the next frame from now on\n", frame_cost, 1000.0 / FRAME_HZ);
				log_state("the governor's");
			}
			// then, before antialiasing and the scale, smooth motion's pictures limited to 60 a second
			// (not on a screen of 60 Hz or less: a picture for each refresh is no more than 60 a second
			// there, and a budget of 60 a second would leave some refreshes without one)
			if (govern_cuts && !stepped && smooth_on() && !smooth_limit && screen_hz > 65 && judged && (slow_windows >= 3 || (over && load.over + 1 >= 3))) {
				smooth_limit = stepped = true;
				if (gov_raised) { gov_calm_need = std::min(30, gov_calm_need * 2); gov_raised = false; }   // (lifted, then short again: the next lift waits longer, never for good)
				gov_note += "gov:smooth60,";
				fprintf(stderr, "%.1f frames a second, %.1f shown, busy %.0f%% of the time: smooth pictures limited to 60 a second\n", fps, shown_fps, busy * 100);
				log_state("the governor's");
			}
			if (judged) load = load_window{ t, 0, 0, 0, 0, over && !stepped ? load.over + 1 : 0, stopped, stepped ? 0 : slow_windows };
			else load = load_window{ t, 0, 0, 0, 0, load.over, stopped, load.slow };   // (not judged: the streaks as they were)
			gov = gov_window{};
			// (six seconds of ordinary play short of pictures, or eight over-busy: a lasting load)
			if (govern_cuts && !stepped && judged && (load.slow >= 3 || load.over >= 4) && (aa_now() > 1 || aa == 0 || scale > 1)) {
				if (aa_now() > 1 || aa == 0) {
					fprintf(stderr, "%.1f frames a second, %.1f shown, busy %.0f%% of the time: antialiasing off\n", fps, shown_fps, busy * 100);
					aa = 1;
					set_scale(scale, false);
				} else {
					fprintf(stderr, "%.1f frames a second, %.1f shown, busy %.0f%% of the time: render scale lowered to %dx\n",
							fps, shown_fps, busy * 100, scale - 1);
					set_scale(scale - 1, false);
				}
				gov_note += "gov:lowered,";
				load.over = load.slow = 0;
				gov_calm = 0;
				if (gov_raised) { gov_calm_need = std::min(30, gov_calm_need * 2); gov_raised = false; }   // (a step back up that didn't hold: the next waits longer)
			}
			// (calm: the frames and pictures all there, busy under 55% of the time)
			const bool calm = judged && !slow && !over && gbusy < 0.55 && gfps >= 56.5 && gshown >= enough;
			gov_calm = !judged ? gov_calm : calm ? gov_calm + 1 : 0;
			// (2026-10-14, vf2-recomp #3: an RTX 5080 at 6x was limited to 60 by a slow first few seconds, then
			// sat at 40% busy for minutes, still at 60: a limit is lifted again once things are calm, the
			// smooth pictures' first, and a limit that comes straight back stays)
			if (govern_cuts && !stepped && gov_calm >= gov_calm_need && smooth_limit && scale == player_scale && aa == player_aa) {
				fprintf(stderr, "%.1f frames a second, %.1f shown, busy %.0f%% of the time: smooth pictures no longer limited to 60\n", fps, shown_fps, busy * 100);
				smooth_limit = false;
				gov_note += "gov:smooth-all,";
				gov_raised = true;
				gov_calm = 0;
				load.over = load.slow = 0;
				log_state("the governor's");
			} else
			if (govern_cuts && !stepped && gov_calm >= gov_calm_need && (scale < std::min(player_scale, scale_most()) || aa != player_aa)) {
				if (scale < std::min(player_scale, scale_most())) {
					fprintf(stderr, "%.1f frames a second, %.1f shown, busy %.0f%% of the time: render scale back up to %dx\n", fps, shown_fps, busy * 100, scale + 1);
					set_scale(scale + 1, false);
				} else {
					fprintf(stderr, "%.1f frames a second, %.1f shown, busy %.0f%% of the time: antialiasing back on\n", fps, shown_fps, busy * 100);
					aa = player_aa;
					set_scale(scale, false);
				}
				gov_note += "gov:raised,";
				gov_raised = true;
				gov_calm = 0;
				load.over = load.slow = 0;
			}
			// a 2 s window short of pictures, in the log with its own timings (where a 10 s line's dip came from)
			if (!stopped && !unseen && shown && pace.pictures / secs < 0.9 * std::min(screen_hz, 120.0f) && pace.pictures > 0) {
				const double pics = double(pace.pictures), passes = std::max<double>(1, pace.passes);
				fprintf(stderr, "short: %.1f frames/s, %.1f pictures/s, busy %.0f%%; a picture: run %.2f ms (waiting for the drawing %.2f), draw %.2f%s, upload %.2f; a pass: present %.2f ms; held %llu; %s\n",
						fps, pics / secs, busy * 100, pace.emu / 1e6 / pics, pace.waited / 1e6 / pics, pace.draw / 1e6 / pics, pipelined ? " (alongside)" : "", pace.upload / 1e6 / pics,
						pace.present / 1e6 / passes, (unsigned long long)pace.held, gov_note.empty() ? "-" : gov_note.c_str());
			}
			if (!stopped) {
				ten.secs += secs; ten.frames += fps * secs; ten.pictures += pace.pictures; ten.work += busy * secs * 1000;
				ten.emu += pace.emu / 1e6; ten.draw += pace.draw / 1e6; ten.upload += pace.upload / 1e6; ten.present += pace.present / 1e6; ten.passes += pace.passes;
			}
			if (ten.secs >= 10) {
				const double pics = std::max(1.0, ten.pictures), passes = std::max(1.0, ten.passes);
				char thr[64] = ", the game's thread off";   // (on: its share of the frames)
				if (emu_threaded) snprintf(thr, sizeof thr, ", %.0f%% of the frames run during the present", 100.0 * ten.ahead / std::max(1.0, ten.frames));
				fprintf(stderr, "pace: %.1f frames/s, %.1f pictures/s (screen %.2f Hz), busy %.0f%%; a picture: run %.2f ms, draw %.2f%s, upload %.2f; a pass: present %.2f ms; %dx%s%s\n",
						ten.frames / ten.secs, ten.pictures / ten.secs, screen_hz, ten.work / (ten.secs * 10), ten.emu / pics, ten.draw / pics, pipelined ? " (alongside)" : "",
						ten.upload / pics, ten.present / passes, scale, !smooth_on() ? ", smooth off" : "", thr);
				if (const std::string where = sysinfo::placement(); !where.empty()) fprintf(stderr, "  %s\n", where.c_str());
				if (const std::string clocks = sysinfo::cpu_frequencies(); !clocks.empty()) fprintf(stderr, "  the cores at: %s\n", clocks.c_str());
				if (const std::string gpu_clock = sysinfo::gpu_frequencies(); !gpu_clock.empty()) fprintf(stderr, "  the GPU at: %s\n", gpu_clock.c_str());
				ten = pace_ten{};
				static uint64_t g3_pics0 = 0, g3_unw0 = 0;
				static double g3_gpu0 = 0, g3_cpu0 = 0;
				if (g3.pictures > g3_pics0) {
					const double n = double(g3.pictures - g3_pics0);
					fprintf(stderr, "the 3D on the GPU: %.0f pictures, a picture %.2f ms on the GPU, %.2f handing it over", n, (g3.sum_gpu - g3_gpu0) / n, (g3.sum_cpu - g3_cpu0) / n);
					if (g3.unwaited > g3_unw0) fprintf(stderr, "; %llu more shown still drawing (not waited for)", (unsigned long long)(g3.unwaited - g3_unw0));
					fprintf(stderr, "\n");
				} else if (g3.unwaited > g3_unw0) fprintf(stderr, "the 3D on the GPU: %llu pictures shown still drawing (not waited for)\n", (unsigned long long)(g3.unwaited - g3_unw0));
				g3_pics0 = g3.pictures; g3_gpu0 = g3.sum_gpu; g3_cpu0 = g3.sum_cpu; g3_unw0 = g3.unwaited;
			}
			pace = pace_window{};
		}
		// the update check's answer (update_check.h), logged: a newer release kept for the main page's line; a check
		// that finds this build up to date forgets an older find. Its note said once, at the start (over the boot or the
		// attract, never a match), else the main page's line is selected the first time it's seen
		if (update_check::result u; updates.take(u)) {
			fprintf(stderr, "updates: %s\n", u.why.c_str());
			if (u.is == update_check::result::what::newer) { cfg.update_tag = u.tag; cfg.update_url = u.url; cfg_dirty = true; }
			else if (u.is == update_check::result::what::none && !cfg.update_tag.empty()) { cfg.update_tag.clear(); cfg.update_url.clear(); cfg_dirty = true; }
		}
		// where the data's kept (data_folder.h), said once at the start (over the boot or the attract, never a match), before
		// the update's note: the user data folder, the program's couldn't be used; or what was brought from it
		if (where.note && !hidden && !menu.is_open() && !menu.toast_showing() && online.phase() == Online::Phase::off) {
			const tr::line said = data_notice(where);
			if (!said.empty()) {
				menu.toast(said.str(), 12);
				fprintf(stderr, "the notice: %s\n", said.en().c_str());
			}
			data_folder::noted(where);
			where.note = false;
		}
		if (cfg.update_seen != cfg.update_tag && SDL_GetTicks() - started_ms < 30000 && !menu.is_open() && !menu.toast_showing() && update_out()) {
			menu.toast(tr::fill(tr::UPD_TOAST, { { "v", update_check::shown(cfg.update_tag) } }), 6);
			fprintf(stderr, "updates: the note said (%s is out)\n", cfg.update_tag.c_str());
			cfg.update_seen = cfg.update_tag;
			cfg_dirty = true;
		}
		if (SDL_GetTicksNS() >= next_save) {
			next_save = SDL_GetTicksNS() + 3000000000ull;
			// a setting changed outside the menu (F5, F6, a pad's View + LB or RB): saved within 3 s,
			// not only at quit (Steam can end the game without one)
			if (cfg_dirty && !menu.is_open() && (quit_after < 0 || test_saves)) { if (save_settings()) cfg_dirty = false; }
			// the backup within a minute of changing (every 3 s before: the arcade's bookkeeping
			// changes it in play, so it was written that often; and at quit as ever)
			static uint64_t next_nvram = SDL_GetTicksNS() + 60000000000ull;
			if (SDL_GetTicksNS() >= next_nvram) { next_nvram = SDL_GetTicksNS() + 60000000000ull; save_nvram(false); }
		}
	}
#if defined(_WIN32) && defined(VF2_KIDS)
	// (Game > Version: the new process may bring its window to the front; Windows lets a process do that only if the one
	// in front allows it, while its window's still there: else no pad input in the new one, vf2-recomp#47, VF3's #17)
	if (restart) AllowSetForegroundWindow(ASFW_ANY);
#endif
	finish_async(false);
	msound.stop();
	online.stop();   // (closed in a match: the other side is told at once, not after a silence)
	Online::flush(1500);   // (and the lobby told: a room closed, a search left)
	rec_stop();
	links::stopped(data);
	if (g_match_board) {   // (this player's own NVRAM, not the host's, saved)
		memcpy(m.backup_ram().data(), own_backup.data(), std::min(own_backup.size(), m.backup_ram().size()));
		memcpy(m.eeprom_cells(), own_eeprom, sizeof own_eeprom);
		g_match_board = false;
	}
	saver.finish();   // (an autosave still being written, done before the last save: the same files)
	save_nvram(true);
	remember_window();
	if (cfg_dirty && (quit_after < 0 || test_saves)) save_settings();
	for (auto &[id, j] : vpads) { if (j) SDL_CloseJoystick(j); SDL_DetachVirtualJoystick(id); }
	if (chime_stream) SDL_DestroyAudioStream(chime_stream);
	crt_paint.release();
	g3_free();
	g3.dev.reset();   // (the GPU's 3D before the renderer whose device it may share)
	marker_done(true);
	SDL_Quit();
#ifdef VF2_KIDS
	if (restart && !relaunch(argc, argv)) {   // (Game > Version: the other game)
		fprintf(stderr, "couldn't start the game again: the player starts it\n");
		message_box(SDL_MESSAGEBOX_INFORMATION, "Virtua Fighter 2", tr::G_START_AGAIN);
	}
#endif
	return 0;
}
