// What the hosts share: VF2's (main.cpp) and Virtua Fighter Kids' (kids.cpp, Game > Version). Moved here from
// main.cpp as they were: the message boxes, the render scales and picture shapes, the program's folder, sticks SDL
// doesn't know and the player's pad mappings, the saves written whole, and settings.ini. Each file that includes it
// has its own copy (an unnamed namespace, as they had in main.cpp). Added with Kids: the game played (settings' game),
// its backdrop setting, a file copied whole, and the game started again in place (relaunch, VF1's and VF3's).
#pragma once
#include "version.h"      // VF2_VERSION, VF2_DATE, VF2_COMMIT (made by the Makefile from git)
#include "online.h"
#include "text.h"
#include "controls.h"
#include "crt_colours.h"
#include "update_check.h"
#include "menu.h"
#include "links.h"         // (relaunch: a link not followed twice)
#include "safe_file.h"
#include "../machine/parallel.h"   // (parallel_rows: the screen filter's glass)
#include <SDL3/SDL.h>
#ifdef _WIN32
#include <io.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>         // (relaunch: CreateProcessW)
#else
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>     // (_NSGetExecutablePath: relaunch)
#include <spawn.h>           // (posix_spawn: relaunch, the app opened again by macOS)
#endif
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

#if !defined(_WIN32)
extern char **environ;
#endif

namespace {

// Every message box goes through here: a test run (VF2_HIDDEN) never shows one (nor a file picker),
// the message goes to stderr (log.txt without a console) instead.
static bool message_box(SDL_MessageBoxFlags flags, const char *title, const std::string &msg)
{
	if (getenv("VF2_HIDDEN")) { fprintf(stderr, "(hidden: no dialog) %s\n", msg.c_str()); return false; }
	return SDL_ShowSimpleMessageBox(flags, title, msg.c_str(), nullptr);
}

constexpr int MAX_SCALE = 6, DEFAULT_MAX_SCALE = 4;
// The picture's shapes, as --aspect names them and F6 steps through them (vf1-recomp's): 0 follows
// the window's shape
const float ASPECTS[] = { 0.0f, 4.0f / 3.0f, 16.0f / 10.0f, 16.0f / 9.0f, 64.0f / 27.0f };
const char *const ASPECT_NAMES[] = { "fit", "4:3", "16:10", "16:9", "21:9" };
constexpr int N_ASPECTS = 5;

// Screen filters: a picture of the monitor's glass multiplied over the game's, at the window's own pixels (made again
// when the picture's size changes). Scanlines darkens between the game's lines (VF2's 384, Kids' 224); CRT adds an
// aperture grille (red, green and blue stripes) and slightly darker corners. (VF2's, moved here from main.cpp as it
// was, the lines a parameter, as VF1 Recomp's screen_glass: so Kids draws the same one.)
struct screen_glass
{
	SDL_Texture *tex = nullptr;
	int w = 0, h = 0, kind = 0;
	float made_for = 0;
	void drop() { if (tex) SDL_DestroyTexture(tex); tex = nullptr; w = h = 0; }
	// over the picture at `pic` (the window's pixels), filter 1 Scanlines or 2 CRT, the game's picture `lines` high
	void draw(SDL_Renderer *ren, const SDL_FRect &pic, int filter, float lines)
	{
		if (!filter) return;
		// on whole pixels, one of the glass's to each (as VF3's, vf3-recomp #7): the picture's edges can fall between
		// them (a borderless fullscreen's 1920 x 1081, 4:3: 1441.33 wide from 239.33), and the glass stretched by a
		// fraction, sampled to the nearest, drew one column twice in the middle (a line down the screen)
		const float x0 = std::round(pic.x), y0 = std::round(pic.y);
		const SDL_FRect r{ x0, y0, std::round(pic.x + pic.w) - x0, std::round(pic.y + pic.h) - y0 };
		const int rw = int(r.w), rh = int(r.h);
		if (rw < 1 || rh < 1) return;
		if (!tex || rw != w || rh != h || filter != kind || lines != made_for) {
			drop();
			tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, rw, rh);
			if (!tex) return;
			w = rw; h = rh; kind = filter; made_for = lines;
			const bool crt = filter == 2;
			// the lines want a couple of pixels each to show: they fade in from 1.5 to 3 per line
			const float per_line = h / lines;
			const float depth = (crt ? 0.45f : 0.6f) * std::clamp((per_line - 1.5f) / 1.5f, 0.0f, 1.0f);
			// The lines are a whole number of screen pixels apart: the picture's lines to the nearest,
			// so every line looks the same. Sampled at a fraction of a line apart (the Steam Deck's
			// 800-pixel screen: 2.08 pixels a line), the pattern beat into uneven bands every dozen
			// lines. At a whole number of pixels a line this is the picture's own lines, as before;
			// two pixels a line: a bright row and a dark one.
			const int period = std::max(1, int(std::lround(per_line)));
			std::vector<float> row(h);
			for (int y = 0; y < h; y++) {
				const float f = period == 2 ? float(y % 2) * 0.5f : (float(y % period) + 0.5f) / float(period);
				row[y] = 1 - depth * (1 - std::sin(f * 3.14159265f));   // 1 mid-line, darker at its edges
			}
			const int gw = w, gh = h;
			auto glass_at = [&](int x, int y, float rgb[3]) {
				rgb[0] = rgb[1] = rgb[2] = row[y];
				if (!crt) return;
				for (int c = 0; c < 3; c++) if (c != x % 3) rgb[c] *= 0.78f;   // the grille: one colour per pixel column
				const float dx = (x + 0.5f) / gw * 2 - 1, dy = (y + 0.5f) / gh * 2 - 1;
				const float d = std::min(1.0f, (dx * dx + dy * dy) / 2);
				for (int c = 0; c < 3; c++) rgb[c] *= 1 - 0.22f * d * d;      // the corners
			};
			// Multiplying only darkens: drawn as twice the product instead (dst * glass * 2), the glass
			// also brightens the middle of each line, so the picture keeps about its brightness.
			const SDL_BlendMode times2 = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_DST_COLOR, SDL_BLENDFACTOR_SRC_COLOR,
				SDL_BLENDOPERATION_ADD, SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD);
			const bool doubled = SDL_SetTextureBlendMode(tex, times2);
			if (!doubled) SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_MOD);   // a renderer without it: darker
			float gain = 1;
			if (doubled) {
				double sum = 0; int n = 0;
				for (int y = 0; y < h; y += 3)
					for (int x = 0; x < w; x += 7) { float v[3]; glass_at(x, y, v); sum += v[0] + v[1] + v[2]; n += 3; }
				gain = std::min(1.4f, float(n / sum));
			}
			const float k = 255 * gain / (doubled ? 2 : 1);
			std::vector<uint32_t> px(size_t(w) * h);
			parallel_rows(h, [&](int ya, int yb) {   // on every core: a 4K window's is ~20 ms on one
				for (int y = ya; y < yb; y++)
					for (int x = 0; x < gw; x++) {
						float v[3];
						glass_at(x, y, v);
						uint32_t c[3];
						for (int i = 0; i < 3; i++) c[i] = uint32_t(std::min(255.0f, v[i] * k + 0.5f));
						px[size_t(y) * gw + x] = 0xff000000u | c[0] << 16 | c[1] << 8 | c[2];
					}
			}, 4);
			SDL_UpdateTexture(tex, nullptr, px.data(), w * 4);
			SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);
		}
		SDL_RenderTexture(ren, tex, nullptr, &r);
	}
};

// The program's folder, with a separator at the end: a Mac app's is the folder the .app is in (SDL's
// base path in an app is its Contents/Resources)
std::string program_folder()
{
	const char *base = SDL_GetBasePath();
	std::string b = base ? base : "";
	const std::string in_app = ".app/Contents/Resources/";
	if (b.size() > in_app.size() && b.compare(b.size() - in_app.size(), in_app.size(), in_app) == 0) {
		b.resize(b.size() - in_app.size());   // (".../Virtua Fighter 2 Recomp")
		b.resize(b.find_last_of('/') + 1);
	}
	return b;
}

// ---- sticks SDL doesn't know ----
// A joystick SDL has no gamepad mapping for (a DirectInput arcade stick: HORI's Virtua Stick, the Astro City Mini's)
// isn't a gamepad to SDL, and the game reads only gamepads. Each is given a fighting stick's layout by its GUID, a
// mapping as SDL's own database has them (buttons 0-7 as A B X Y LB RB LT RT, 8 View and 9 Start, the hat the d-pad,
// axes 0 and 1 the left stick), so it shows up as a pad and the rest (Controls' Pad and Pad buttons, the menu, online)
// is as for any pad. Controls > Player > Set up buttons makes one of its own from what's pressed, kept in settings.ini's
// pad_mapping lines. A gamecontrollerdb.txt in the data folder or beside the program is read first, and the player's own
// mappings after it: both win over the layout given here.
// The GUIDs given the stick's layout here (Any pad takes the pads SDL knows first, then these)
std::set<std::string> g_stick_guids;

std::string joystick_guid(SDL_JoystickID id)
{
	char buf[64];
	SDL_GUIDToString(SDL_GetJoystickGUIDForID(id), buf, sizeof buf);
	return buf;
}

// a name as a mapping holds it (no commas: they part its fields)
std::string mapping_name(const char *n)
{
	std::string s = n && *n ? n : "Joystick";
	for (char &c : s) if (c == ',') c = ' ';
	return s;
}

// A joystick that isn't a gamepad given the stick's layout (true if it was). Not wheels, flight sticks and the like
// (an axis held at one end would hold a direction), nor one without buttons.
bool give_stick_layout(SDL_JoystickID id)
{
	static std::set<SDL_JoystickID> looked;   // (each joystick once: opening a DirectInput one is slow, and open_pads asks often)
	if (SDL_IsGamepad(id) || !looked.insert(id).second) return false;
	switch (SDL_GetJoystickTypeForID(id)) {
	case SDL_JOYSTICK_TYPE_WHEEL: case SDL_JOYSTICK_TYPE_FLIGHT_STICK: case SDL_JOYSTICK_TYPE_THROTTLE:
	case SDL_JOYSTICK_TYPE_GUITAR: case SDL_JOYSTICK_TYPE_DRUM_KIT: return false;
	default: break;
	}
	SDL_Joystick *j = SDL_OpenJoystick(id);
	if (!j) return false;
	const int nb = SDL_GetNumJoystickButtons(j), nh = SDL_GetNumJoystickHats(j), na = SDL_GetNumJoystickAxes(j);
	const std::string name = mapping_name(SDL_GetJoystickName(j)), guid = joystick_guid(id);
	// (axes 0 and 1 the left stick only if both rest in the middle: a slider or a trigger resting at one end would hold
	// a direction)
	bool centred = na >= 2;
	SDL_UpdateJoysticks();   // (a DirectInput device's axes read once: its initial state isn't always known yet)
	for (int a = 0; a < 2 && centred; a++) {
		Sint16 rest = 0;
		if (SDL_GetJoystickAxisInitialState(j, a, &rest) && std::abs(int(rest)) > 8000) centred = false;
		if (std::abs(int(SDL_GetJoystickAxis(j, a))) > 8000) centred = false;
	}
	SDL_CloseJoystick(j);
	// (a fighting stick: buttons, and a hat, six buttons, or four with a stick's two axes; anything less, as the HID
	// device a keyboard's lights or a media key can show up as, isn't made a pad, or it would take a player)
	if (nb <= 0 || (nh == 0 && nb < 6 && !(nb >= 4 && centred))) {
		if (nb > 0 || nh > 0) fprintf(stderr, "a joystick SDL doesn't know: %s (%s): %d buttons, %d hats, %d axes: not a stick, left alone\n", name.c_str(), guid.c_str(), nb, nh, na);
		return false;
	}
	static const char *const BUTTONS[] = { "a", "b", "x", "y", "leftshoulder", "rightshoulder", "lefttrigger", "righttrigger" };
	std::string m = guid + "," + name + ",";
	for (int b = 0; b < std::min(nb, 8); b++) m += std::string(BUTTONS[b]) + ":b" + std::to_string(b) + ",";
	if (nb >= 10) m += "back:b8,start:b9,";   // (most sticks' Select and Start, after their eight)
	else if (nb == 9) m += "start:b8,";
	if (nh > 0) m += "dpup:h0.1,dpright:h0.2,dpdown:h0.4,dpleft:h0.8,";
	if (centred) m += "leftx:a0,lefty:a1,";
	if (SDL_AddGamepadMapping(m.c_str()) < 0) {
		fprintf(stderr, "a joystick SDL doesn't know: %s (%s): couldn't give it a stick's layout: %s\n", name.c_str(), guid.c_str(), SDL_GetError());
		return false;
	}
	g_stick_guids.insert(guid);
	fprintf(stderr, "a joystick SDL doesn't know: %s (%s): given a stick's layout; set its buttons in Controls\n", name.c_str(), guid.c_str());
	return true;
}

void give_unknown_sticks()
{
	int n = 0;
	SDL_JoystickID *ids = SDL_GetJoysticks(&n);
	for (int i = 0; i < n; i++) give_stick_layout(ids[i]);
	SDL_free(ids);
}

// The player's gamecontrollerdb.txt (SDL's community database's format), in the data folder or beside the program,
// then their own mappings (Set up buttons'), before the pads are opened: so both win over a stick's layout.
void load_pad_mappings(const std::string &data, const std::string &program, const std::vector<std::string> &own)
{
	std::set<std::string> seen;
	for (std::string dir : { data, program }) {
		while (!dir.empty() && (dir.back() == '/' || dir.back() == '\\')) dir.pop_back();
		if (dir.empty()) continue;
		const std::string f = dir + "/gamecontrollerdb.txt";   // (as UTF-8, for SDL: not std::filesystem's, Windows' code page)
		if (!seen.insert(f).second) continue;
		SDL_PathInfo info;
		if (!SDL_GetPathInfo(f.c_str(), &info) || info.type != SDL_PATHTYPE_FILE) continue;
		const int n = SDL_AddGamepadMappingsFromFile(f.c_str());
		if (n < 0) fprintf(stderr, "pads: couldn't read %s: %s\n", f.c_str(), SDL_GetError());
		else fprintf(stderr, "pads: %d mappings from %s\n", n, f.c_str());
	}
	for (const std::string &m : own)
		if (SDL_AddGamepadMapping(m.c_str()) < 0) fprintf(stderr, "pads: a pad_mapping in settings.ini wasn't taken (%s): %s\n", SDL_GetError(), m.c_str());
		else {
			const size_t a = m.find(','), b = m.find(',', a + 1);
			fprintf(stderr, "pads: the buttons set up in Controls for %s (%s)\n", m.substr(a + 1, b - a - 1).c_str(), m.substr(0, a).c_str());
		}
}

// A save is used only if it's the right size.
bool load_blob(const std::string &path, void *dst, size_t n)
{
	FILE *f = fopen(path.c_str(), "rb");
	if (!f) return false;
	std::vector<uint8_t> buf(n + 1);
	const size_t got = fread(buf.data(), 1, n + 1, f);
	fclose(f);
	if (got != n) return false;
	memcpy(dst, buf.data(), n);
	return true;
}

// (a file written beside the old one, flushed to the disk, then swapped in: safe_file.h's flush_to_disk, replace_file)

// The GPU's start marker: written in place and flushed (no swap: a rename's not on the disk until the folder is, and
// a crash that takes the machine down in the driver would lose it). (VF2's, moved here from main.cpp as it was, for
// Kids' marker too)
bool write_marker(const std::string &path, const char *text)
{
	FILE *f = fopen(path.c_str(), "wb");
	if (!f) return false;
	const size_t n = strlen(text);
	const bool ok = fwrite(text, 1, n, f) == n && flush_to_disk(f);
	return fclose(f) == 0 && ok;
}

// Written beside the old file, flushed to the disk, then swapped in: a crash mid-save leaves the
// previous one whole.
bool save_blob(const std::string &path, const void *src, size_t n)
{
	const std::string tmp = path + ".tmp";
	FILE *f = fopen(tmp.c_str(), "wb");
	if (!f) return false;
	const bool ok = fwrite(src, 1, n, f) == n && flush_to_disk(f);
	if (fclose(f) != 0 || !ok) { std::error_code ec; std::filesystem::remove(tmp, ec); return false; }
	return replace_file(path, tmp);
}

// The menu's choices and the controls, kept in settings.ini in the NVRAM folder ("key = value").
// scale 0: none chosen yet (the one that fits the window).
struct settings
{
	int scale = 0, aspect = 0, volume = 100, music = 50, effects = 100, aa = 1, filter = 0, ring = 0;
	int crt_colours = 0, brightness = 100, gamma = 100;   // the picture's colours: an arcade monitor's (crt::PRESETS), the player's brightness and gamma (%)
	int pipelined_at = 0;
	// Display's own two rows for the gpu renderer: vsync, and how many frames it may keep in flight
	// (see apply_display_settings, where the second one is explained)
	int vsync = 1;
	bool hud = true;     // Display > HUD: the 2D over a fight (energy bars, timer, names...) drawn; off: the 3D and the backdrop only
	int frame_limit = -1;   // Display > Frame limit: the pictures a second at most, 30 60 120 144; 0 none, -1 the screen's refresh (as before with vsync)
	int on_screen = 1;   // the on-screen controls (a touch screen): 0 off, 1 while the player has no pad, 2 always
	int stage = -1;   // Arcade settings > Stage select: a versus's first stage after Start (1-9 the versus order's, 10 Dural's; 0, its first, the game's own), -1 the game's own
	int secret = 0;   // Cheats > Secret character: the fighter in Akira's place (model2a::set_secret_character), 0 none
	std::string random_player[2];   // Cheats: each player's fighter: "" the select as ever, "*" a random one each game, or a name's (model2a::set_random_player)
	std::string random_named[2];    // (each player's last name typed: Left / Right come back to it)
	bool random_cpu = false;        // Cheats: Random opponents, every computer opponent a random fighter
	// Cheats > Fight switches (model2a::fight_cheats), offline only: never on an online match's board
	int infinite_energy = 0;        // bit 0 player 1, bit 1 player 2
	bool one_hit_ko = false, no_time_limit = false;
	int ring_cheat = 0;             // 0 the game's (Arcade settings' Ring size), 1 tiny (650), 2 huge (5000: no ring outs)
	bool kage_mask = false;         // Cheats: Kage's mask off whenever he's knocked down (the arcade's 20-win flag, work RAM 0x230)
	int kids_ring_cheat = 0;        // VF Kids' own, as ring_cheat (not shared: VF2's Tiny gave Kids a ring out on every knockdown, #45)
	int jacky_bird = 0;             // Jacky's stage's bird: 0 the arcade's code (both players), 1 one player's, 2 always
	int practice_dummy = 2;         // Practice: the dummy (practice::Dummy: 0 stand, 1 crouch, 2 guard, 3 guard crouching, 4 guard at random, 5 the CPU, 6 guard then counter)
	int practice_ring = 0;          // Practice: the ring (0 the game's, 1 tiny, 2 huge), as Cheats' Ring
	int practice_counter = 18;      // Practice: Guard, then counter's move (practice::COUNTERS: 18 d+P)
	int practice_slot = 0;          // Practice: Recording, the one Record dummy makes and Playback plays (0-2), or 3 Random
	int practice_fighter = 0;       // Practice: the dummy's fighter, practice::FIGHTER_ID's 0-10 (10 Dural)
	int practice_inputs = 2;        // Practice: the input display: 0 off, 1 player 1, 2 both
	bool practice_damage = true;    // Practice: each hit's damage shown
	bool practice_counter_hit = false;   // Practice: every hit on the dummy a counter hit (a combo's first, the dummy free: the game's own, as in a standing K's startup: strikes x1.5 and a major counter's float, throws x1.25)
	bool practice_hitboxes = false; // Practice: the fighters' collision spheres drawn over the fight (the attack's red while it can hit), by the host
	std::string practice_random[2]; // Practice: your fighter and the dummy's as Cheats' (random_player's forms: "" Normal, "*" Random, a seed), applied as Practice starts
	std::string practice_named[2];  // (Practice: each one's last seed, typed or seen: Left / Right come back to it)
	int practice_stage = 0;         // Practice: the stage, 0 the game's pick, 1-10 stages 0-9, 11 Dural's (work RAM 0x64: 11; whose: practice::STAGE_FIGHTER)
	bool debug_mode = false;        // Arcade settings: Debug mode, the arcade's own (model2a::set_debug_mode), offline only
	int customize_stage = 0;        // Game > Customize: the stage behind the fighter (the game's count, 0-9, 10 Dural's)
	// settings.ini's version: 2 from v0.1.2 (none before), 3 from the GPU's failures forgotten once
	// (v0.1.15) or the phone's fullscreen, 4 from Rounds to win (vs player) 3 (v0.1.17), 5 the same
	// once more, for everyone (v0.1.18). Its upgrades, once, as it's read:
	//   2: the old default music volume, 20, to the new one, 50 (the music's stereo reverb mended:
	//      at 20 it's now too quiet); a 20 chosen later is kept (the file then says version 2)
	//   3: on a phone, fullscreen = 0 (the old default: the menu couldn't open on Android before
	//      this version, so the player never chose it) to 1, the new default; the GPU's failures
	//      saved by older builds forgotten once
	//   4: Rounds to win (vs player) 2 (the factory's, every player's until now) to 3, VF3's and the tournaments' (in the
	//      game's own settings, as the boot starts: vs_rounds_to_3); a 2 chosen later is kept
	//   5: the same once more, for everyone (2 Nov: online matches always first to 3, the offline setting 3 too): a 2
	//      kept in the NVRAM by an install whose settings.ini was then deleted had never moved. No settings.ini at all
	//      moves it too (the NVRAM may be an old one's); a 2 chosen after the move is kept (the file then says 5)
	static constexpr int VERSION = 5;   // (3: GPU failures saved by older builds forgotten once)
	int version = VERSION;
	bool upgraded = false;   // (an upgrade made as it was read: saved at once)
	bool vs_rounds_to_3 = true;   // (version 5's, for the boot: the game's settings aren't read yet; no settings.ini: on)
	// the 3D's renderer (Display > 3D renderer): 0 the CPU, 1 the GPU, 2 Auto (whichever is faster
	// here); the GPU's quality (0 exact, 1 fast); and Auto's choices so far on this machine, by
	// scale and antialiasing ("3x1:g 2x1:c": a start there starts on that one, then checks it)
	int renderer3d = 2, gpu_quality = 0;
	std::string auto3d;
	int graphics = 0;          // Windows: the GPU's driver, from the next start: 0 Auto (Vulkan first, Direct3D 12 if it won't start or draws no 3D), 1 Direct3D 12
	static constexpr const char *BUILD = VF2_VERSION " " VF2_DATE " " VF2_COMMIT;   // (what gpu3d_failed and auto3d were learnt by)
	std::string gpu3d_failed;   // SDL_GPU's drivers whose 3D failed here ("direct3d12 vulkan"): the next start tries the next
	std::string roms_folder;   // where the player keeps vf2.zip (roms_folder = ...: kept as written)
	int arcade_coin = -2;   // the arcade way's coin setting, kept while the PC way has FREE PLAY in its place (-1: none to give back; -2: none kept yet)   // the render scale this machine needed pipelining at (the governor's, kept: a start there starts pipelined)
	bool log = true;   // log.txt written (Game > Log file: read before the log's opened, so from the next start)
	std::string language = "auto";   // Game > Language: auto (the system's), or a language's code (tr::choice_key)
	OnlineSettings online;   // the Online page's
	// A phone has no window to speak of: start immersive (Display > Fullscreen turns it off, and
	// settings.ini keeps that choice). Elsewhere, a window the player can move and resize.
#if defined(__ANDROID__)
	bool fullscreen = true, timings = false, arcade = false, smooth_bg = false, show_fps = false, smooth = true;
	// SDL's gpu renderer keeps one frame in flight: every picture then waits for the one before it
	// to be drawn, so the GPU's own time for a picture is in the frame's. Cheap on a desktop, and
	// what the smooth pictures (up to 120 a second) can't afford on a phone: 2 lets the drawing get
	// ahead of the GPU again (Display > GPU frames in flight, which is where it's measured).
	int frames_in_flight = 2;
	// Android's performance hints (Display > Performance hints, ADPF): a session over the threads a
	// frame's work runs on, so the phone keeps their clocks up (sysinfo::perf_hints_start). On by
	// default; off to compare a run without it. Nothing elsewhere.
	int perf_hints = 1;
#else
	bool fullscreen = false, timings = false, arcade = false, smooth_bg = false, show_fps = false, smooth = true;
	int frames_in_flight = 1;   // (SDL's renderer's own: the shortest delay to the screen)
	int perf_hints = 0;   // (Android's performance hints: nothing here)
#endif
	int window_scale = 0;   // Display > Window size: the window k times the arcade's 384 lines high (4:3 and Fit 512 x k
	                        // wide, wider shapes theirs), each arcade line k of the screen's; 0 Free (as the player sizes it)
	// The window's place and size as last left in a window (VF3's issue #21), in the window's own units (points on a
	// Mac, as SDL_CreateWindow takes them); window_w 0: none yet. Maximised: the size under it kept, maximised again
	int window_w = 0, window_h = 0, window_x = 0, window_y = 0;
	bool window_max = false;
	// Fullscreen as a borderless window over the screen and a line past it (VF3's issue #7: AMD's driver on Windows
	// froze in its own, exclusive fullscreen): the way on Windows unless fullscreen_exclusive = 1 (Display > Fullscreen
	// mode); elsewhere the system's own fullscreen (a Mac's Spaces, the Deck's gamescope) unless fullscreen_window = 1
	bool fs_window = false, fs_exclusive = false;
	player_controls ctl[2] = { player_controls::defaults(0), player_controls::defaults(1) };
	std::vector<std::string> pad_mappings;   // pad_mapping lines: SDL mappings made in Controls > Set up buttons (one a pad)
	// Game > Check for updates (update_check.h; not on Android): at the start, once a day; update_checked the last time
	// asked (Unix seconds), update_tag and update_url the newer release it found (kept till a check finds this build up
	// to date: the menu's line on the days not asked), update_seen the one its note was shown for (once)
	bool update_check = true;
	int64_t update_checked = 0;
	std::string update_tag, update_url, update_seen;
	// Game > Version: the game the next start plays, "" Virtua Fighter 2, "kids" Virtua Fighter Kids (--game picks one
	// run's). VF2's settings.ini only; written only when it's Kids, so VF2's file is as before otherwise
	std::string game;
	// Virtua Fighter Kids' own rows, in the same settings.ini (Kids shares VF2's, as VF3's Team Battle shares VF3's; VF2
	// keeps them as they are). Everything else is the same setting in both games.
	bool backdrop_turns = true;   // (Kids) Display > Backdrop: the scenery turns with the camera; off, as the arcade
	bool crisp_3d = true;   // (Kids) Display > 3D models: Crisp, from the game's own 3D (perspective-correct,
	                        // sub-pixel); off (Arcade), each polygon as the ST-V's VDP1 drew it. (Smooth motion: smooth_motion)
	bool sharp_texels = true;   // (Kids) Display > Quality > Texels: Smooth, their edges anti-aliased; or Arcade
	bool arcade_shadows = false;   // (Kids) Display > Quality > Shadows, VF1 Recomp's: Smooth (above 1x the fighters' shadows
	                               // halve the floor under them, the fighters left alone); or Arcade (solid, the board's)
	int kids_window_scale = -1;   // (Kids) Display > Window size in Kids' own 448 lines (window_scale is VF2's 384); -1 none yet
	int kids_region = 0;          // (Kids) Game > Region: 0 Auto (Japan with the menus in Japanese), 1 Japan, 2 USA
	int kids_scale = -1;          // (Kids) Display > Render scale, Kids' own (scale is VF2's: a VF2 scale of 6, cheap for VF2's
	                              // 384 lines, made Kids compose 2688 lines a picture); -1 none chosen yet: the window's fit

	void load(const std::string &path)
	{
		FILE *f = fopen(path.c_str(), "r");
		if (!f) return;
		std::map<std::string, std::string> kv;
		char line[1100], key[64], val[1024];
		while (fgets(line, sizeof line, f))
			if (sscanf(line, " %63[a-z0-9_] = %1023[^\r\n]", key, val) == 2) {
				if (!strcmp(key, "pad_mapping")) pad_mappings.push_back(val);   // (several: one a pad)
				else kv[key] = val;
			}
		fclose(f);
		auto num = [&](const char *k, int &v, int lo, int hi) {
			auto it = kv.find(k);
			if (it != kv.end()) v = std::clamp(atoi(it->second.c_str()), lo, hi);
		};
		auto flag = [&](const char *k, bool &v) { int i = v; num(k, i, 0, 1); v = i; };
		num("scale", scale, 0, MAX_SCALE);
		if (auto it = kv.find("online_name"); it != kv.end()) online.name = online_menu::clean_name(it->second);
		if (auto it = kv.find("online_address"); it != kv.end()) online.address = online_menu::clean_address(it->second);
		if (auto it = kv.find("online_lobby"); it != kv.end() && (it->second.rfind("https://", 0) == 0 || it->second.rfind("http://", 0) == 0))
			online.lobby = it->second.substr(0, 200);   // (another lobby than the built-in one: tests, a server of one's own)
		num("online_delay", online.delay, -1, 10);
		num("online_port", online.port, 1024, 65535);
		num("online_connection", online.show_connection, 0, 2);
		flag("online_hide_ip", online.hide_ip);
		num("online_max_ping", online.max_ping, 0, 1000);
		flag("online_chime", online.chime);
		if (auto it = kv.find("online_fighter"); it != kv.end()) { std::string v = it->second; while (!v.empty() && isspace(uint8_t(v.back()))) v.pop_back(); online.fighter = v.substr(0, 16); }
		if (auto it = kv.find("online_room_name"); it != kv.end()) online.room_name = online_menu::clean_room(it->second);
		num("online_room_listed", online.room_who, 0, 2);
		// (online_rooms_show: still written, no longer read: the Rooms list starts on All each run, so a filter left on Playing never hides open rooms)
		flag("online_quick_listed", online.quick_listed);
		if (auto it = kv.find("online_room_rules"); it != kv.end()) {   // (a Rooms 2 room's rules: side dural custom max stage)
			int a = 0, b = 0, c = 0, d = 0, e = 1, f = 0, g = 0, h = -1;   // (a 6th: random fighters; beta 2's first lines had 5; a 7th, change: the winner may change character; an 8th, Max ping, ms: -1 never chosen)
			const int got = sscanf(it->second.c_str(), "%d %d %d %d %d %d %d %d", &a, &b, &c, &d, &e, &f, &g, &h);
			if (got >= 5) {
				online.rule_side = false; (void)a; online.rule_dural = b != 0; online.rule_custom = c != 0; online.rule_max = std::clamp(d, 0, 32); online.rule_stage = e != 0; online.rule_random = f != 0;
				online.rule_change = got >= 7 && g != 0;
				online.rule_ping = got >= 8 ? std::clamp(h, -1, 1000) : -1;
			}
		}
		num("picture_shape", aspect, 0, N_ASPECTS - 1);
		num("volume", volume, 0, 100);
		num("antialiasing", aa, 0, 3);   // 1 off, 0 Low (the 3D's edges smoothed: older builds read 0 as off), 2 and 3 drawn larger
		num("music_volume", music, 0, 100);
		version = 0;
		num("settings_version", version, 0, 1000);
		const int file_version = version;   // (what the file said: the upgrades below look at it)
		if (version < 2 && music == 20) {
			music = 50; upgraded = true;
			fprintf(stderr, "settings: the music volume 20 (the old default) moved to 50, the new one\n");
		}
		vs_rounds_to_3 = version < 5;
		if (vs_rounds_to_3) upgraded = true;
		version = VERSION;
		num("effects_volume", effects, 0, 100);
		num("screen_filter", filter, 0, 2);
		num("crt_colours", crt_colours, 0, crt::N_PRESETS - 1);
		num("brightness", brightness, crt::BRIGHT_MIN, crt::BRIGHT_MAX);
		num("gamma", gamma, crt::GAMMA_MIN, crt::GAMMA_MAX);
		num("ring_size", ring, 0, 1600);
		num("pipelined_at", pipelined_at, 0, MAX_SCALE);
		num("vsync", vsync, 0, 1);
		num("frames_in_flight", frames_in_flight, 1, 3);
		num("perf_hints", perf_hints, 0, 1);
		num("on_screen_controls", on_screen, 0, 2);
		num("renderer_3d", renderer3d, 0, 2);
		num("gpu_quality", gpu_quality, 0, 1);
		num("graphics", graphics, 0, 1);
		if (auto it = kv.find("auto_3d"); it != kv.end()) auto3d = it->second;
		if (auto it = kv.find("gpu_3d_failed"); it != kv.end()) gpu3d_failed = it->second;
		// (older builds saved a driver as failed for any GPU error in play, a suspend or a reset: every
		// later start on the CPU. Forgotten once, each driver tried again from this build on)
		if (file_version < 3 && (!gpu3d_failed.empty() || !auto3d.empty())) {
			if (!gpu3d_failed.empty()) fprintf(stderr, "settings: the GPU drivers saved as failed (%s) tried again (an older build saved one failure in play for good)\n", gpu3d_failed.c_str());
			gpu3d_failed.clear(); auto3d.clear(); upgraded = true;
		}
		// (and what another build learnt (another version or commit): forgotten, so each new build tries the
		// GPU again, a driver updated since or a fix here. Remembered for ever, one bad start or one slow measure kept a
		// Windows player's 3D on the CPU at every start after, its cost growing with the scale: slow above 1x)
		std::string learnt_by;
		if (auto it = kv.find("gpu_learnt_build"); it != kv.end()) learnt_by = it->second;
		if ((!gpu3d_failed.empty() || !auto3d.empty()) && learnt_by != BUILD) {
			fprintf(stderr, "settings: the GPU's failures (%s) and Auto's choices (%s) learnt by %s forgotten: this build tries the GPU again\n",
			        gpu3d_failed.empty() ? "none" : gpu3d_failed.c_str(), auto3d.empty() ? "none" : auto3d.c_str(), learnt_by.empty() ? "an older build" : learnt_by.c_str());
			gpu3d_failed.clear(); auto3d.clear(); upgraded = true;
		}
		if (auto it = kv.find("roms_folder"); it != kv.end()) roms_folder = it->second;
		num("arcade_coins", arcade_coin, -2, 0x18);
		num("secret_character", secret, 0, 12);
		if (secret != 9 && secret != 11 && secret != 12) secret = 0;
		auto trimmed = [](std::string v) { while (!v.empty() && isspace(uint8_t(v.back()))) v.pop_back(); return v; };   // (a value edited by hand: "* ")
		for (int p = 0; p < 2; p++) {
			if (auto it = kv.find(p ? "random_p2" : "random_p1"); it != kv.end()) random_player[p] = trimmed(it->second) == "normal" ? std::string() : trimmed(it->second);
			if (auto it = kv.find(p ? "random_p2_name" : "random_p1_name"); it != kv.end()) random_named[p] = trimmed(it->second);
		}
		if (auto it = kv.find("game"); it != kv.end()) game = trimmed(it->second) == "kids" ? "kids" : "";
		flag("backdrop_turns", backdrop_turns);
		flag("crisp_3d", crisp_3d);
		num("kids_window_scale", kids_window_scale, 0, 16);
		num("kids_scale", kids_scale, 1, 16);
		num("kids_region", kids_region, 0, 2);
		flag("sharp_texels", sharp_texels);
		flag("arcade_shadows", arcade_shadows);
		flag("random_opponents", random_cpu);
		num("infinite_energy", infinite_energy, 0, 3);
		flag("one_hit_ko", one_hit_ko);
		flag("no_time_limit", no_time_limit);
		num("ring_cheat", ring_cheat, 0, 2);
		num("kids_ring_cheat", kids_ring_cheat, 0, 2);
		num("jacky_bird", jacky_bird, 0, 2);
		{ int km = kage_mask; num("kage_mask", km, 0, 1); kage_mask = km; }
		num("practice_dummy", practice_dummy, 0, 6);   // (not Playback: a recording isn't kept)
		if (practice_dummy == 5) practice_dummy = 2;   // (CPU, no longer offered: Guard)
		num("practice_counter", practice_counter, 0, 53);
		num("practice_slot", practice_slot, 0, 3);
		num("practice_ring", practice_ring, 0, 2);
		num("practice_fighter", practice_fighter, 0, 10);
		num("practice_inputs", practice_inputs, 0, 2);
		flag("practice_damage", practice_damage);
		flag("practice_counter_hit", practice_counter_hit);
		flag("practice_hitboxes", practice_hitboxes);
		num("practice_stage", practice_stage, 0, 11);
		for (int p = 0; p < 2; p++) {   // (a seed's letters only, 12 at most, as typed; anything else Normal. One no fighter has: Random at Practice's start)
			auto seed_form = [&](std::string v, bool star) {
				v = trimmed(v);
				if (v == "normal" || v.empty() || v.size() > 12) return std::string();
				if (v == "*") return star ? v : std::string();
				for (char &ch : v) { if (!isalpha(uint8_t(ch))) return std::string(); ch = char(toupper(uint8_t(ch))); }
				return v;
			};
			if (auto it = kv.find(p ? "practice_dummy_fighter" : "practice_your_fighter"); it != kv.end()) practice_random[p] = seed_form(it->second, true);
			if (auto it = kv.find(p ? "practice_dummy_seed" : "practice_your_seed"); it != kv.end()) practice_named[p] = seed_form(it->second, false);
		}
		flag("debug_mode", debug_mode);
		num("customize_stage", customize_stage, 0, vf2net::STAGES);
		num("stage_select", stage, -1, vf2net::STAGES);
		if (stage == 0) stage = -1;   // (the versus order's first: the game's own)
		if (ring && (ring < 1300 || ring % 100)) ring = 0;   // 0: by difficulty
		flag("fullscreen", fullscreen);
		flag("fullscreen_window", fs_window);
		flag("fullscreen_exclusive", fs_exclusive);
#if defined(__ANDROID__)
		// (a phone's screen is the window: a file from before this version has the old default, 0,
		//  which the player couldn't have chosen — the menu opens for the first time in this one.
		//  Display > Fullscreen, and then a file of this version, turn it off for good.)
		if (file_version < 3 && !fullscreen) {
			fullscreen = true; upgraded = true;
			fprintf(stderr, "settings: fullscreen on (a phone's screen is the window)\n");
		}
#endif
		flag("frame_timings", timings);
		flag("log", log);
		flag("update_check", update_check);
		if (auto it = kv.find("update_checked"); it != kv.end()) update_checked = std::max<int64_t>(0, strtoll(it->second.c_str(), nullptr, 10));
		{
			update_check::version v;
			auto tag = kv.find("update_tag"), url = kv.find("update_url"), seen = kv.find("update_seen");
			if (tag != kv.end() && url != kv.end() && update_check::parse(tag->second, v) && update_check::page_ok(url->second, "vf2-recomp"))
				update_tag = tag->second, update_url = url->second;
			if (seen != kv.end() && update_check::parse(seen->second, v)) update_seen = seen->second;
		}
		if (auto it = kv.find("language"); it != kv.end()) {   // (one this build doesn't know: auto)
			tr::choice c;
			language = tr::choice_from(it->second, c) ? it->second : "auto";
		}
		flag("arcade_mode", arcade);
		flag("background_filter", smooth_bg);
		flag("show_fps", show_fps);
		flag("hud", hud);
		num("frame_limit", frame_limit, -1, 1000);
		if (frame_limit != -1 && frame_limit != 0 && frame_limit != 30 && frame_limit != 60 && frame_limit != 120 && frame_limit != 144) frame_limit = -1;
		num("window_scale", window_scale, 0, 16);
		num("window_w", window_w, 0, 65535);
		num("window_h", window_h, 0, 65535);
		num("window_x", window_x, -65535, 65535);
		num("window_y", window_y, -65535, 65535);
		flag("window_maximised", window_max);
		if (window_w < 64 || window_h < 48) window_w = window_h = 0;
		flag("smooth_motion", smooth);
		for (int p = 0; p < 2; p++) ctl[p].load(kv, p);
		// settings from before the Menu button: Arcade mode's View tapped was a coin. It stays one
		// (as Coin, so the menu is L3 + R3, the touchpad, View + Start or Esc), so a cabinet's coin
		// button keeps working after the update
		if (arcade && !kv.count("p1_pad_menu"))
			for (auto &c : ctl)
				if (c.pad[C_COIN] == PAD_NONE && c.pad[C_MENU] == SDL_GAMEPAD_BUTTON_BACK) {
					c.pad[C_COIN] = SDL_GAMEPAD_BUTTON_BACK;
					c.pad[C_MENU] = PAD_NONE;
				}
	}

	// False if it couldn't be written (the caller keeps it to save again; said once in the log)
	// The command line's --scale, --aspect, --fullscreen / --window: for this run only. Saved as settings.ini had them
	// (a save for anything else, the update check's daily one too, never writes them), unless the player changes that
	// setting in the menu meanwhile (then it's theirs, saved)
	struct run_only { bool on = false; int file = 0, given = 0; };
	run_only arg_scale_, arg_aspect_, arg_full_;
	void override_for_run(int scale_arg, int aspect_arg, int full_arg)
	{
		if (scale_arg) { arg_scale_ = { true, scale, scale_arg }; scale = scale_arg; }
		if (aspect_arg >= 0) { arg_aspect_ = { true, aspect, aspect_arg }; aspect = aspect_arg; }
		if (full_arg >= 0) { arg_full_ = { true, int(fullscreen), full_arg }; fullscreen = full_arg != 0; }
	}
	static int saved_as(const run_only &r, int now) { return r.on && now == r.given ? r.file : now; }

	bool save(const std::string &path) const
	{
		const std::string tmp = path + ".tmp";
		std::error_code ec;
		if (const auto dir = std::filesystem::path(path).parent_path(); !dir.empty()) std::filesystem::create_directories(dir, ec);
		FILE *f = fopen(tmp.c_str(), "w");
		static bool said = false;
		if (!f) {
			if (!said) fprintf(stderr, "couldn't save the settings to %s: %s\n", path.c_str(), strerror(errno));
			said = true;
			return false;
		}
		fprintf(f, "# Virtua Fighter 2 settings (the in-game menu writes these)\n");
		fprintf(f, "settings_version = %d\n", version);
		fprintf(f, "scale = %d\npicture_shape = %d\nfullscreen = %d\nframe_timings = %d\nvolume = %d\narcade_mode = %d\n"
				"background_filter = %d\nmusic_volume = %d\neffects_volume = %d\nantialiasing = %d\nshow_fps = %d\nscreen_filter = %d\nring_size = %d\nsmooth_motion = %d\npipelined_at = %d\narcade_coins = %d\nvsync = %d\nframes_in_flight = %d\n", saved_as(arg_scale_, scale), saved_as(arg_aspect_, aspect),
				saved_as(arg_full_, int(fullscreen)), int(timings), volume, int(arcade), int(smooth_bg), music, effects, aa, int(show_fps), filter, ring, int(smooth), pipelined_at, arcade_coin, vsync, frames_in_flight);
		if (!log) fprintf(f, "log = 0\n");
		fprintf(f, "update_check = %d\nupdate_checked = %lld\n", int(update_check), (long long)update_checked);
		if (!update_tag.empty()) fprintf(f, "update_tag = %s\nupdate_url = %s\n", update_tag.c_str(), update_url.c_str());
		if (!update_seen.empty()) fprintf(f, "update_seen = %s\n", update_seen.c_str());
		fprintf(f, "language = %s\n", language.c_str());
		fprintf(f, "window_scale = %d\n", window_scale);
		fprintf(f, "hud = %d\nframe_limit = %d\n", int(hud), frame_limit);
		if (fs_window) fprintf(f, "fullscreen_window = 1\n");
		if (fs_exclusive) fprintf(f, "fullscreen_exclusive = 1\n");
		if (window_w > 0) fprintf(f, "window_w = %d\nwindow_h = %d\nwindow_x = %d\nwindow_y = %d\nwindow_maximised = %d\n", window_w, window_h, window_x, window_y, int(window_max));
		fprintf(f, "renderer_3d = %d\ngpu_quality = %d\nauto_3d = %s\n", renderer3d, gpu_quality, auto3d.c_str());
		fprintf(f, "perf_hints = %d\n", perf_hints);
		fprintf(f, "secret_character = %d\n", secret);
		for (int p = 0; p < 2; p++) {
			// (Normal written as "normal": an empty value isn't read back)
			fprintf(f, "random_p%d = %s\n", p + 1, random_player[p].empty() ? "normal" : random_player[p].c_str());
			if (!random_named[p].empty()) fprintf(f, "random_p%d_name = %s\n", p + 1, random_named[p].c_str());
		}
		if (random_cpu) fprintf(f, "random_opponents = 1\n");
		if (infinite_energy) fprintf(f, "infinite_energy = %d\n", infinite_energy);
		if (one_hit_ko) fprintf(f, "one_hit_ko = 1\n");
		if (no_time_limit) fprintf(f, "no_time_limit = 1\n");
		if (ring_cheat) fprintf(f, "ring_cheat = %d\n", ring_cheat);
		if (kids_ring_cheat) fprintf(f, "kids_ring_cheat = %d\n", kids_ring_cheat);
		if (jacky_bird) fprintf(f, "jacky_bird = %d\n", jacky_bird);
		if (kage_mask) fprintf(f, "kage_mask = 1\n");
		fprintf(f, "practice_dummy = %d\npractice_fighter = %d\npractice_inputs = %d\npractice_damage = %d\npractice_stage = %d\npractice_counter = %d\npractice_ring = %d\npractice_counter_hit = %d\npractice_hitboxes = %d\n", practice_dummy == 7 ? 2 : practice_dummy, practice_fighter, practice_inputs, int(practice_damage), practice_stage, practice_counter, practice_ring, int(practice_counter_hit), int(practice_hitboxes));
		if (practice_slot) fprintf(f, "practice_slot = %d\n", practice_slot);
		for (int p = 0; p < 2; p++) {
			if (!practice_random[p].empty()) fprintf(f, "practice_%s_fighter = %s\n", p ? "dummy" : "your", practice_random[p].c_str());
			if (!practice_named[p].empty()) fprintf(f, "practice_%s_seed = %s\n", p ? "dummy" : "your", practice_named[p].c_str());
		}
		if (debug_mode) fprintf(f, "debug_mode = 1\n");
		if (customize_stage) fprintf(f, "customize_stage = %d\n", customize_stage);
		if (stage >= 0) fprintf(f, "stage_select = %d\n", stage);
		fprintf(f, "crt_colours = %d\nbrightness = %d\ngamma = %d\n", crt_colours, brightness, gamma);
		fprintf(f, "on_screen_controls = %d\n", on_screen);
		if (graphics) fprintf(f, "graphics = %d\n", graphics);
		if (!gpu3d_failed.empty()) fprintf(f, "gpu_3d_failed = %s\n", gpu3d_failed.c_str());
		if (!gpu3d_failed.empty() || !auto3d.empty()) fprintf(f, "gpu_learnt_build = %s\n", BUILD);
		if (!roms_folder.empty()) fprintf(f, "roms_folder = %s\n", roms_folder.c_str());
		if (!game.empty()) fprintf(f, "game = %s\n", game.c_str());
		if (!backdrop_turns) fprintf(f, "backdrop_turns = 0\n");
		if (!crisp_3d) fprintf(f, "crisp_3d = 0\n");
		if (kids_window_scale >= 0) fprintf(f, "kids_window_scale = %d\n", kids_window_scale);
		if (kids_scale > 0) fprintf(f, "kids_scale = %d\n", kids_scale);
		if (kids_region) fprintf(f, "kids_region = %d\n", kids_region);
		if (!sharp_texels) fprintf(f, "sharp_texels = 0\n");
		if (arcade_shadows) fprintf(f, "arcade_shadows = 1\n");
		fprintf(f, "online_name = %s\nonline_delay = %d\nonline_connection = %d\nonline_port = %d\n", online.name.c_str(), online.delay,
				online.show_connection, online.port);
		if (!online.address.empty()) fprintf(f, "online_address = %s\n", online.address.c_str());
		if (!online.lobby.empty()) fprintf(f, "online_lobby = %s\n", online.lobby.c_str());
		fprintf(f, "online_hide_ip = %d\nonline_max_ping = %d\nonline_chime = %d\n", int(online.hide_ip), online.max_ping, int(online.chime));
		if (!online.fighter.empty()) fprintf(f, "online_fighter = %s\n", online.fighter.c_str());
		if (!online.room_name.empty()) fprintf(f, "online_room_name = %s\n", online.room_name.c_str());
		fprintf(f, "online_room_listed = %d\nonline_rooms_show = %d\nonline_quick_listed = %d\n", online.room_who, online.rooms_show, int(online.quick_listed));
		fprintf(f, "online_room_rules = %d %d %d %d %d %d %d %d\n", int(online.rule_side), int(online.rule_dural), int(online.rule_custom), online.rule_max, int(online.rule_stage), int(online.rule_random), int(online.rule_change), online.rule_ping);
		for (int p = 0; p < 2; p++) ctl[p].save(f, p);
		for (const std::string &m : pad_mappings) fprintf(f, "pad_mapping = %s\n", m.c_str());
		const bool flushed = flush_to_disk(f);
		if (fclose(f) == 0 && flushed && replace_file(path, tmp)) return true;
		std::filesystem::remove(tmp, ec);
		if (!said) fprintf(stderr, "couldn't save the settings to %s\n", path.c_str());
		said = true;
		return false;
	}
};

// Set up buttons: each of the game's controls asked for in turn, read from the pad's own joystick (its buttons,
// hats and axes as they are, not through its mapping), and a mapping made of them for its GUID (as SDL's database's):
// the directions the d-pad, Guard Punch Kick X A B (the Pad buttons' defaults, set back to them) and Start, Menu on
// View (the menu's own button, tapped), the buttons left over Y RB LB RT (the combinations' defaults: Guard + Punch,
// Punch + Kick, Guard + Kick, all three) and the rest, a pad's left stick kept where it rests in the middle and
// wasn't pressed for something else. Kept in settings.ini (pad_mapping), so a DirectInput stick's own layout,
// whatever it is, works from then on. Esc stops; Delete skips one (a stick without it); 10 s with nothing pressed
// stops too.
// (VF2's, moved here from main.cpp as it was, for Kids' Controls too: each host makes one over its menu, settings and pads,
// and calls poll() each pass of its loop)
struct pad_setup
{
	static constexpr struct { const char *name, *target; int action; } SETUP_STEPS[] = {
		{ "Up", "dpup", -1 }, { "Down", "dpdown", -1 }, { "Left", "dpleft", -1 }, { "Right", "dpright", -1 },
		{ "Guard", "x", C_GUARD }, { "Punch", "a", C_PUNCH }, { "Kick", "b", C_KICK },
		{ "Start", "start", C_START }, { "Menu (View or Select; Start again if it has none)", "back", -1 } };
	static constexpr int N_SETUP = int(sizeof SETUP_STEPS / sizeof SETUP_STEPS[0]);
	static constexpr int SETUP_START = N_SETUP - 2, SETUP_FIRST_BUTTON = 4;   // (Start's step, Menu after it; Guard's the first button's)
	static_assert(N_SETUP == 9, "SETUP_START, SETUP_FIRST_BUTTON and the Pad buttons' CODE follow SETUP_STEPS");
	game_menu &menu;
	settings &cfg;
	bool &cfg_dirty;
	SDL_Gamepad **pads;   // (the host's two)
	int player = -1;            // the player whose pad's being set up (-1: none)
	SDL_Joystick *joy = nullptr;
	int step = 0;
	bool wait_release = true;   // (the press before, or the button that chose Set up buttons, let go first)
	uint64_t since = 0;         // (SDL_GetTicks: the prompt's, for its time out)
	bool skip = false;          // (Delete: this one skipped)
	std::vector<std::string> got;   // each prompt's input, as a mapping has it ("b3", "h0.1", "-a1"; empty: skipped)
	std::vector<Sint16> rest;   // the axes as they were at the start (a trigger's rest is one end)
	std::string orig;           // the pad's mapping before (what of it isn't pressed for something else is kept)
	void end()
	{
		if (joy) SDL_CloseJoystick(joy);
		joy = nullptr;
		player = -1;
	}
	void prompt()
	{
		const int p = player;
		static const tr::text SETUP_NAMES[] = { tr::CTL_UP, tr::CTL_DOWN, tr::CTL_LEFT, tr::CTL_RIGHT, tr::CTL_GUARD, tr::CTL_PUNCH, tr::CTL_KICK,
			tr::CTL_START, tr::SETUP_MENU_STEP };
		static_assert(sizeof SETUP_NAMES / sizeof SETUP_NAMES[0] == N_SETUP, "a name for each of SETUP_STEPS");
		menu.capture(tr::fill(tr::SETUP_PRESS, { { "button", SETUP_NAMES[step] }, { "player", std::to_string(p + 1) }, { "n", std::to_string(step + 1) }, { "of", std::to_string(N_SETUP) } }),
			[this](const SDL_Event &e) {   // (the pad's own events are swallowed meanwhile: what counts is read below)
				if (e.type == SDL_EVENT_KEY_DOWN && (e.key.scancode == SDL_SCANCODE_DELETE || e.key.scancode == SDL_SCANCODE_BACKSPACE)) skip = true;
				return false;
			},
			[this] { end(); fprintf(stderr, "set up buttons: stopped\n"); });
	}
	void start(int p)
	{
		if (!pads[p]) { menu.toast(tr::SETUP_NO_PAD); return; }
		end();
		joy = SDL_OpenJoystick(SDL_GetGamepadID(pads[p]));   // (a reference of its own: pads are opened again as they come and go)
		if (!joy) { menu.toast(tr::SETUP_UNREADABLE); return; }
		player = p;
		step = 0;
		wait_release = true;
		skip = false;
		since = SDL_GetTicks();
		got.clear();
		rest.clear();
		if (char *om = SDL_GetGamepadMapping(pads[p])) { orig = om; SDL_free(om); } else orig.clear();
		for (int a = 0; a < SDL_GetNumJoystickAxes(joy); a++) rest.push_back(SDL_GetJoystickAxis(joy, a));
		fprintf(stderr, "set up buttons: player %d, %s (%s): %d buttons, %d hats, %d axes\n", p + 1, SDL_GetJoystickName(joy),
		        joystick_guid(SDL_GetJoystickID(joy)).c_str(), SDL_GetNumJoystickButtons(joy), SDL_GetNumJoystickHats(joy),
		        SDL_GetNumJoystickAxes(joy));
		prompt();
	}
	bool forget_mapping(const std::string &guid)   // (settings.ini's pad_mapping for that GUID: true if there was one)
	{
		auto &all = cfg.pad_mappings;
		const size_t was = all.size();
		all.erase(std::remove_if(all.begin(), all.end(), [&](const std::string &o) { return o.compare(0, o.find(','), guid) == 0; }), all.end());
		return all.size() != was;
	}
	void finish()
	{
		SDL_Joystick *j = joy;
		const int p = player;
		const std::string guid = joystick_guid(SDL_GetJoystickID(j));
		std::string m = guid + "," + mapping_name(SDL_GetJoystickName(j)) + ",";
		std::set<std::string> targets, sources;   // (what's mapped, and from what: an axis without its sign)
		auto source = [](std::string v) {   // (an axis's sign and SDL's ~ for one turned round off)
			if (v.size() > 1 && (v[0] == '+' || v[0] == '-')) v.erase(0, 1);
			if (!v.empty() && v.back() == '~') v.pop_back();
			return v;
		};
		auto add = [&](const std::string &t, const std::string &v) { m += t + ":" + v + ","; targets.insert(t); sources.insert(source(v)); };
		for (size_t i = 0; i < got.size(); i++)
			if (!got[i].empty()) add(SETUP_STEPS[i].target, got[i]);
		// the pad's own mapping where it doesn't clash: a pad's triggers, sticks and the rest kept as they were
		for (size_t at = orig.find(',', orig.find(',') + 1); at != std::string::npos && at + 1 < orig.size();) {
			const size_t end = orig.find(',', at + 1);
			const std::string f = orig.substr(at + 1, end == std::string::npos ? std::string::npos : end - at - 1);
			at = end;
			const size_t colon = f.find(':');
			if (colon == std::string::npos || f.compare(0, colon, "platform") == 0 || f.compare(0, colon, "crc") == 0) continue;
			const std::string t = f.substr(0, colon), v = f.substr(colon + 1);
			if (!targets.count(t) && !sources.count(source(v))) add(t, v);
		}
		if (!targets.count("leftx") && !sources.count("a0") && !sources.count("a1") && rest.size() >= 2 &&
		    std::abs(int(rest[0])) < 8000 && std::abs(int(rest[1])) < 8000) {
			add("leftx", "a0");
			add("lefty", "a1");
		}
		// (the buttons left over: the combinations' Pad buttons first, Y RB LB RT as player_controls::defaults has them)
		static const char *const EXTRA[] = { "y", "rightshoulder", "leftshoulder", "righttrigger", "lefttrigger", "misc1", "paddle1", "paddle2", "paddle3", "paddle4" };
		size_t x = 0;
		for (int b = 0; b < SDL_GetNumJoystickButtons(j); b++) {
			if (sources.count("b" + std::to_string(b))) continue;
			while (x < std::size(EXTRA) && targets.count(EXTRA[x])) x++;
			if (x == std::size(EXTRA)) break;
			add(EXTRA[x], "b" + std::to_string(b));
		}
		end();
		menu.end_capture();
		// (a mapping given before ours with more say, as Steam's SDL_GAMECONTROLLERCONFIG, keeps its place: not taken)
		const int added = SDL_AddGamepadMapping(m.c_str());
		char *now = added < 0 ? nullptr : SDL_GetGamepadMappingForGUID(SDL_StringToGUID(guid.c_str()));
		const std::string body = m.substr(guid.size() + 1, m.size() - guid.size() - 2);   // (the name and the fields, no last comma)
		const bool taken = now && std::string(now).find(body) != std::string::npos;
		if (now) SDL_free(now);
		if (!taken) {
			fprintf(stderr, "set up buttons: the mapping wasn't taken (%s): %s\n", added < 0 ? SDL_GetError() : "another, from Steam or SDL_GAMECONTROLLERCONFIG, decides", m.c_str());
			menu.toast(added < 0 ? tr::SETUP_FAILED : tr::SETUP_STEAM);
			return;
		}
		fprintf(stderr, "set up buttons: %s\n", m.c_str());
		g_stick_guids.erase(guid);   // (the player's own now: an Any pad like any other)
		forget_mapping(guid);
		cfg.pad_mappings.push_back(m);
		// the Pad buttons back on what was pressed for them (each code taken from whatever else had it), for this player
		// and the other if theirs is the same kind of pad (a mapping is a GUID's: two identical sticks share it)
		static const int CODE[] = { SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_START };
		for (int q = 0; q < 2; q++) {
			if (q != p && !(pads[q] && joystick_guid(SDL_GetGamepadID(pads[q])) == guid)) continue;
			for (int i = SETUP_FIRST_BUTTON; i <= SETUP_START && i < int(got.size()); i++) {
				if (got[i].empty()) continue;
				const int code = CODE[i - SETUP_FIRST_BUTTON];
				for (int b = C_GUARD; b < C_COUNT; b++) { if (cfg.ctl[q].pad[b] == code) cfg.ctl[q].pad[b] = PAD_NONE; if (cfg.ctl[q].pad2[b] == code) cfg.ctl[q].pad2[b] = PAD_NONE; }
				cfg.ctl[q].pad[SETUP_STEPS[i].action] = code;
			}
		}
		cfg_dirty = true;
		menu.refresh();
		menu.toast(pads[1 - p] && joystick_guid(SDL_GetGamepadID(pads[1 - p])) == guid
		           ? tr::fill(tr::SETUP_DONE_BOTH, { { "player", std::to_string(p + 1) }, { "other", std::to_string(2 - p) } })
		           : tr::fill(tr::SETUP_DONE, { { "player", std::to_string(p + 1) } }));
	}
	// each pass of the loop while it's on: the joystick's state read (SDL updates it as the events are polled)
	void poll()
	{
		if (player < 0) return;
		SDL_Joystick *j = joy;
		if (!menu.capturing() || !SDL_JoystickConnected(j)) {
			const bool gone = menu.capturing();
			end();
			if (gone) { menu.end_capture(); menu.toast(tr::SETUP_DISCONNECTED); }
			return;
		}
		const int nb = SDL_GetNumJoystickButtons(j), nh = SDL_GetNumJoystickHats(j), na = std::min(SDL_GetNumJoystickAxes(j), int(rest.size()));
		std::string in;   // the first input pressed now, as a mapping has it
		bool any = false;
		for (int b = 0; b < nb; b++)
			if (SDL_GetJoystickButton(j, b)) { any = true; if (in.empty()) in = "b" + std::to_string(b); }
		for (int h = 0; h < nh; h++) {
			const Uint8 v = SDL_GetJoystickHat(j, h);
			if (v == SDL_HAT_CENTERED) continue;
			any = true;
			if (in.empty() && (v == SDL_HAT_UP || v == SDL_HAT_RIGHT || v == SDL_HAT_DOWN || v == SDL_HAT_LEFT))   // (not a diagonal)
				in = "h" + std::to_string(h) + "." + std::to_string(v);
		}
		for (int a = 0; a < na; a++) {
			const int v = SDL_GetJoystickAxis(j, a), d = v - rest[a];
			if (std::abs(d) > 8000) any = true;
			if (in.empty() && std::abs(d) > 16000) in = (d < 0 ? "-a" : "+a") + std::to_string(a);
		}
		const uint64_t now = SDL_GetTicks();
		if (wait_release) {
			if (!any) { wait_release = false; since = now; }
			else if (now - since > 10000) {   // (a switch that reads as held, or an axis off its rest: never let go)
				end();
				menu.end_capture();
				menu.toast(tr::SETUP_HELD);
				fprintf(stderr, "set up buttons: something held for 10 s\n");
			}
			return;
		}
		// (Start again on Menu, its last: skipped, for a pad without one and a player without a keyboard)
		const bool start_again = step > SETUP_START && !in.empty() && in == got[SETUP_START];
		if (skip || start_again) { skip = false; in.clear(); }
		else if (in.empty() || std::find(got.begin(), got.end(), in) != got.end()) {   // (nothing new pressed)
			if (now - since > 10000) {
				if (step > SETUP_START) {   // (Start's had: what was pressed kept, Menu left as it was)
					fprintf(stderr, "set up buttons: Menu not pressed for 10 s: kept as it was\n");
					got.push_back("");
					finish();
					return;
				}
				end();
				menu.end_capture();
				menu.toast(tr::SETUP_TIMEOUT);
				fprintf(stderr, "set up buttons: nothing pressed for 10 s\n");
			}
			return;
		}
		fprintf(stderr, "set up buttons: %s is %s\n", SETUP_STEPS[step].name, in.empty() ? "skipped" : in.c_str());
		got.push_back(in);
		wait_release = true;
		since = now;
		if (++step == N_SETUP) finish();
		else prompt();
	}
};

// A file copied whole: to a temporary name, then renamed (std::filesystem::copy_file left an empty
// file in Valve's container on a shared folder, and a cut-short copy mustn't look like a set)
static bool copy_whole(const std::filesystem::path &from, const std::filesystem::path &to, std::string &why)
{
	FILE *in = fopen(from.string().c_str(), "rb");
	if (!in) { why = "can't read " + from.string(); return false; }
	const std::filesystem::path tmp = to.string() + ".tmp";
	FILE *out = fopen(tmp.string().c_str(), "wb");
	if (!out) { fclose(in); why = "can't write " + tmp.string(); return false; }
	std::vector<char> buf(1 << 20);
	bool ok = true;
	for (size_t n; (n = fread(buf.data(), 1, buf.size(), in)) > 0;)
		if (fwrite(buf.data(), 1, n, out) != n) { ok = false; break; }
	ok = ok && !ferror(in);
	fclose(in);
	ok = (fclose(out) == 0) && ok;
	if (ok) ok = replace_file(to.string(), tmp.string());
	else { std::error_code ec; std::filesystem::remove(tmp, ec); }
	if (!ok) why = "couldn't write " + to.string();
	return ok;
}

// The game started again, in place (Game > Version: the other game), after everything's saved and closed: the same
// program and arguments, without --game (the version just chosen in the menu is the one the next start plays). Linux:
// this process becomes the new one (execv); a Mac app: opened again by macOS (open -n); Windows: a new process, then
// this one ends. False if it couldn't (the player is told to start it again). VF1's, from VF3's Team Battle.
[[maybe_unused]] bool relaunch(int argc, char **argv)
{
	std::vector<char *> kept;
	for (int i = 0; i < argc; i++) {
		if (i > 0 && !strcmp(argv[i], "--game")) { i++; continue; }
		if (i > 0 && !strncmp(argv[i], "--game=", 7)) continue;
		if (i > 0 && links::is_link(argv[i])) break;   // (nor a link: followed already, and nothing after one read; VF4's)
		kept.push_back(argv[i]);
	}
	argc = int(kept.size());
	kept.push_back(nullptr);
	argv = kept.data();
	(void)argc; (void)argv;
#ifdef _WIN32
	wchar_t exe[32768];
	const DWORD n = GetModuleFileNameW(nullptr, exe, 32768);
	if (n == 0 || n >= 32768) return false;
	STARTUPINFOW si{};
	si.cb = sizeof si;
	PROCESS_INFORMATION pi{};
	std::wstring cmd = GetCommandLineW();
	for (const wchar_t *g : { L" --game=vf2", L" --game=kids", L" --game vf2", L" --game kids" })
		for (size_t at; (at = cmd.find(g)) != std::wstring::npos && (at + wcslen(g) == cmd.size() || cmd[at + wcslen(g)] == L' ');)
			cmd.erase(at, wcslen(g));
	{   // (nor the link the game was started with, here too: " "vfNrecomp:...", always the last, as Windows was told)
		std::wstring scheme;
		for (const char *c = links::SCHEME; *c; c++) scheme += wchar_t(*c);
		std::wstring low = cmd;   // (any case, as is_link takes it)
		for (wchar_t &c : low) if (c >= L'A' && c <= L'Z') c = wchar_t(c - L'A' + L'a');
		size_t at = low.find(scheme + L":");
		if (at != std::wstring::npos) {
			if (at > 0 && cmd[at - 1] == L'"') at--;
			while (at > 0 && cmd[at - 1] == L' ') at--;
			cmd.erase(at);
		}
	}
	// (the new one may take the foreground: Windows else leaves its window behind, unfocused, and SDL gives pads' input
	// only to the focused window (vf2-recomp#47); it raises its window at its first picture)
	AllowSetForegroundWindow(ASFW_ANY);
	if (!CreateProcessW(exe, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return false;
	CloseHandle(pi.hThread);
	CloseHandle(pi.hProcess);
	return true;
#elif defined(__ANDROID__)
	return false;   // (no second game on a phone)
#else
	std::string exe;
#ifdef __APPLE__
	uint32_t size = 0;
	_NSGetExecutablePath(nullptr, &size);
	exe.resize(size);
	if (_NSGetExecutablePath(exe.data(), &size) != 0) return false;
	exe.resize(strlen(exe.c_str()));
	// The app: opened again by macOS as a new instance (open -n), as the Finder opens it, and this one ends. execv
	// here made a process macOS doesn't take for an app in front (VF3's finding: its task policy refused, and it ran
	// throttled)
	if (const size_t app = exe.find(".app/Contents/MacOS/"); app != std::string::npos) {
		const std::string bundle = exe.substr(0, app + 4);
		std::vector<std::string> args = { "open", "-n", bundle };
		if (argc > 1) { args.push_back("--args"); for (int i = 1; i < argc; i++) args.push_back(argv[i]); }
		std::vector<char *> av;
		for (auto &a : args) av.push_back(a.data());
		av.push_back(nullptr);
		pid_t pid = 0;
		return posix_spawn(&pid, "/usr/bin/open", nullptr, nullptr, av.data(), environ) == 0;
	}
#else
	std::error_code ec;
	exe = std::filesystem::read_symlink("/proc/self/exe", ec).string();
	if (ec) exe = argv[0];
#endif
	fflush(stderr);
	execv(exe.c_str(), argv);   // (returns only if it failed)
	return false;
#endif
}

} // namespace
