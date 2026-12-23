// Virtua Fighter Kids' host (kids.h): a window, its menu, the controls, the sound and the saves, around the ST-V board
// behind board.h. It's VF1 Recomp's host for Virtua Fighter Remix (remix.cpp there), on VF2's pieces (host_common.h:
// settings.ini, the saves, pads SDL doesn't know); what VF2's host does for the Model 2 board alone isn't here.
//
// Threads, as the ST-V repo's test player: the machine runs on a thread of its own, paced by the sound (about 3 frames
// queued ahead of the speakers, or the clock without a sound device), each frame's inputs taken as it starts. The
// window's thread reads the controls, draws the frames run since its last pass (the newest composed, on the GPU, into
// a texture of SDL's "gpu" renderer) and shows the menu. The menu stops the machine and its sound.
//
// Coins, VF2's way: Play style PC (the default) is free play, the BIOS's FREE PLAY written into the EEPROM at each
// power-on and Start just starting; the arcade's coin setting it replaces is kept (kids/arcade_coins) and given back
// for Play style Arcade, which has the cabinet's coins and credits (Coin, 5 and 6). The board's coin lockout is kept.
//
// Testing: VF2_HIDDEN, VF2_QUIT_AFTER=n (game frames), VF2_SCRIPT (main.cpp's input scripts: input_script.h, its
// frames the ST-V's, its shots to build/kids_<name>.png), VF2_MENU_KEYS (keys pressed 6 passes apart from pass 30, as
// VF2's), VF2_KIDS_SHOT_AT=f:file.png,... (the picture at frame f), VF2_WINDOW_SHOT_AT=pass:file.png,... (the window at
// that pass of the loop, menu and all; fN:file.png at game frame N), VF2_TEST_WAV=file (the sound, as heard, to a
// .wav), VF2_TEST_PAD="a@f,start@f,..." (a virtual pad's button by SDL's name, a b x y start dpright..., held 8
// frames from frame f; "a@pN": 4 passes of the loop from pass N, for the menu, which stops the frames), VF2_KIDS_FPS=1 (the frame rate to the log every second), VF2_TEST_INPUTS=1 (the inputs to the
// log as they change), VF2_TEST_FAST=1 (flat out, the sound only to VF2_TEST_WAV), VF2_INTERP=1 (as --interp: the SH-2s on the interpreter), VF2_TEST_RESET_AT=f (F3 at frame
// f), VF2_TEST_KEYS="x@f,..." (keys held 8 frames from frame f: the players' controls, not the hotkeys), VF2_WINDOW=WxH
// (the window's size), VF2_TEST_SAVES=1 (a test run saves its settings and NVRAM), VF2_TEST_ADD_KIDS (main.cpp's:
// Add Virtua Fighter Kids' picker), VF2_KIDS_3D, VF2_KIDS_SMOOTH, VF2_KIDS_AA, VF2_KIDS_SHARP, VF2_KIDS_ARCADE_SHADOWS
// (=0 or 1: 3D models, smooth motion, antialiasing, texels, shadows Arcade for the run), VF2_KIDS_TRACE=file (a line a pass: what was drawn for when),
// VF2_PERF=1 (F9's timings on from the start), VF2_3D=cpu|gpu|auto (3D renderer for the run), VF2_KIDS_CHECK_WRONG=1
// (the GPU's self-check taken as wrong). VF2's names work too: VF2_RESET_AT for VF2_TEST_RESET_AT, VF2_PACE_LOG for
// VF2_KIDS_FPS.
//   VF2_RECORD=dir (VF2's, main.cpp's): a recording (a trailer's footage): from game frame VF2_RECORD_FROM (default 0;
// before it as fast as it goes, its pictures not drawn) to VF2_RECORD_TO, 60 pictures a second by the game's clock, not
// the real one (smooth motion's in-betweens), the window's whole picture to dir/video.mp4 (by ffmpeg) and the sound, as
// heard, to dir/sound.wav, in step (through a pause too: a picture each pass, silence for its time). Use with VF2_HIDDEN
// and VF2_WINDOW; the machine's frames by the recording's clock meanwhile. VF2_RECORD_HZ=n: n pictures a second instead
#include "pad_seats.h"
#include "../stv/machine/romset.h"
#include "kids.h"
#include "board.h"
#include "host_common.h"
#include "input_script.h"
#include "menu.h"
#include "png.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>
#ifdef __APPLE__
#include <pthread.h>
#endif

namespace kids {
namespace fs = std::filesystem;
using namespace host;

std::vector<std::string> rom_folders(const start &s)
{
	std::vector<std::string> v;
	auto add = [&](const std::string &f) { if (!f.empty() && std::find(v.begin(), v.end(), f) == v.end()) v.push_back(f); };
	const std::string own = (fs::path(s.data) / "roms").string();
	add(s.roms.empty() ? own : s.roms);
	add(own);                                                    // (as VF2's: the ROM folder's, else the data folder's)
	add(s.old_roms);                                             // (then an earlier install's, read in place: VF2's `also`)
	return v;
}

std::string find_files(const start &s, std::string *why)
{
	std::error_code ec;
	for (const std::string &f : rom_folders(s))
		if (const fs::path g = fs::path(f) / KIDS_ZIPS[1]; fs::is_regular_file(g, ec) &&
			(fs::is_regular_file(fs::path(f) / KIDS_ZIPS[0], ec) || stv::romset::has_bios(g.string()))) return f;   // (the BIOS in the game's own zip: Add took it, the loader does)
	if (why) *why = "no stvbios.zip and vfkids.zip in " + rom_folders(s)[0];
	return {};
}

std::string copy_to(const start &s) { return s.roms.empty() ? (fs::path(s.data) / "roms").string() : s.roms; }

std::string add_files(const start &s, const std::vector<std::string> &picked)
{
	// which is which by what's inside (the ROMs' CRCs), whatever the files are called ("stvbios (1).zip", a set
	// named after the game); the name only for a file that holds neither, so the reason names the right zip
	using stv::romset::holds;
	auto what = [](const std::string &f) { return stv::romset::identify(f, stv::romset::game::vfkids); };
	std::string bios, game, other;
	std::error_code ec;
	for (const std::string &f : picked) {
		const holds h = what(f);
		if (h == holds::cart && game.empty()) game = f;
		else if (h == holds::bios && bios.empty()) bios = f;
		else if (h == holds::neither && other.empty()) other = f;
	}
	// the other one beside a chosen one, by its MAME name
	if (game.empty() && !bios.empty()) { const fs::path g = fs::path(bios).parent_path() / KIDS_ZIPS[1]; if (fs::is_regular_file(g, ec) && what(g.string()) == holds::cart) game = g.string(); }
	if (bios.empty() && !game.empty()) { const fs::path b = fs::path(game).parent_path() / KIDS_ZIPS[0]; if (fs::is_regular_file(b, ec) && what(b.string()) == holds::bios) bios = b.string(); }
	if (game.empty() && bios.empty())
		return tr::fill(tr::G_ADD_NOT_KIDS, { { "why", other.empty() ? std::string("no zip chosen")
			: fs::path(other).filename().string() + " is neither Virtua Fighter Kids (MAME's vfkids.zip) nor the ST-V BIOS (stvbios.zip)" } });
	const fs::path dest = copy_to(s);
	fs::create_directories(dest, ec);
	// copied in under MAME's names; one there already kept when it's the right one (a file of the player's own is
	// never copied over), replaced when it isn't (it could never start the game)
	const std::pair<std::string, const char *> both[] = { { bios, KIDS_ZIPS[0] }, { game, KIDS_ZIPS[1] } };
	const holds want[] = { holds::bios, holds::cart };
	for (int k = 0; k < 2; k++) {
		const auto &[from, name] = both[k];
		if (from.empty()) continue;
		const fs::path to = dest / name;
		if (fs::exists(to, ec)) {
			if (fs::equivalent(from, to, ec) || what(to.string()) == want[k]) continue;
			fs::remove(to, ec);
		}
		std::string why;
		if (!copy_whole(from, to, why)) return tr::fill(tr::G_ADD_NO_COPY, { { "why", why } });
	}
	// one chosen and the other not there yet: the one chosen is kept (it's checked), and the next Add needs only the other
	const bool have_game = fs::exists(dest / KIDS_ZIPS[1], ec) && what((dest / KIDS_ZIPS[1]).string()) == holds::cart;
	if (!have_game) return tr::fill(tr::G_ADD_NOT_KIDS, { { "why", "stvbios.zip is in; now add vfkids.zip (Virtua Fighter Kids, MAME's set)" } });
	const std::string why = check_vf_kids(dest.string());
	if (!why.empty()) {
		const bool no_bios = !fs::exists(dest / KIDS_ZIPS[0], ec) || what((dest / KIDS_ZIPS[0]).string()) != holds::bios;
		return tr::fill(tr::G_ADD_NOT_KIDS, { { "why", no_bios ? std::string("vfkids.zip is in; now add stvbios.zip (the ST-V BIOS, MAME's set)") : why } });
	}
	return {};
}

namespace {

// the picture shapes are VF2's (host_common.h's ASPECTS: F6, View + RB): 0 follows the window's; the rest are fixed
constexpr double MAX_ASPECT = 64.0 / 27.0;
constexpr float KIDS_LEVEL = 16.0f;   // the sound raised 24 dB at volume 100, before VF2's limiter (on_sound, below)   // (Fit: the window's shape within 4:3 to 21:9, the ST-V renderer's widest)

// the host's bits for each control (main.cpp's read_inputs)
const uint8_t BITS[C_COUNT] = {
	IN_UP, IN_DOWN, IN_LEFT, IN_RIGHT, IN_GUARD, IN_PUNCH, IN_KICK,
	IN_GUARD | IN_PUNCH, IN_PUNCH | IN_KICK, IN_GUARD | IN_KICK, IN_GUARD | IN_PUNCH | IN_KICK, 0, 0, 0 };

// The cabinet's buttons as short presses, counted in the game's frames on the machine's thread: what the window's
// thread saw (taps) becomes a coin and a start a few frames long
struct cabinet
{
	std::atomic<uint8_t> held[3] = {};          // [0]: the keys 5, 6, F2, 9 held; [1] and [2]: the players' bits
	std::atomic<int> start_taps[2] = {}, coin_taps[2] = {}, test_taps{ 0 };
	std::atomic<bool> pc_mode{ true };
	std::atomic<bool> free_play{ false };   // (the BIOS's FREE PLAY in the EEPROM now: Play style PC's Start just starts)
	int coin_frames[2] = {}, start_delay[2] = { -1, -1 }, start_frames[2] = {}, test_frames = 0;
	// The ST-V's test menu with a pad, as VF2's with its own: while it's up, Down is the service button (moves) and
	// Start the test button (selects). It counts as up once the test button was pressed in the last 10 s and the
	// master SH-2 has run the BIOS (the test menu's code) for half a second; down again after half a second out of it.
	bool in_test = false, down_was = false;
	int test_ago = 1 << 20, bios_frames = 0, game_frames = 0, service_frames = 0;
	void frame(uint8_t in[3], bool in_bios)
	{
		for (int i = 0; i < 3; i++) in[i] = held[i].load();
		bios_frames = in_bios ? bios_frames + 1 : 0;
		game_frames = in_bios ? 0 : game_frames + 1;
		if (!in_test && test_ago < 600 && bios_frames >= 30) { in_test = true; fprintf(stderr, "Kids: the ST-V's test menu is up: Down and Start work it\n"); }
		if (in_test && game_frames >= 30) { in_test = false; fprintf(stderr, "Kids: the ST-V's test menu is gone\n"); }
		if (in_test) {
			for (auto &t : start_taps) if (t.exchange(0)) test_frames = 6;
			const bool down = (in[1] | in[2]) & IN_DOWN;
			if (down && !down_was) service_frames = 6;
			down_was = down;
		}
		if (service_frames > 0) { in[0] |= IN_SERVICE; service_frames--; }
		for (int p = 0; p < 2; p++) {
			// PC: free play, Start just starts (FREE PLAY not in the EEPROM yet, a credit put in first: a coin, then
			// the start ten frames on); Arcade: Start is the cabinet's, needing a credit, and Coin puts one in
			if (start_taps[p].exchange(0)) {
				if (pc_mode && !free_play) { coin_frames[p] = 6; start_delay[p] = 10; }
				else start_delay[p] = 0;
			}
			if (coin_taps[p].exchange(0) && !pc_mode) coin_frames[p] = 6;
			if (coin_frames[p] > 0) { in[0] |= p ? IN_COIN2 : IN_COIN1; coin_frames[p]--; }
			if (start_delay[p] >= 0 && start_delay[p]-- == 0) start_frames[p] = 6;
			if (start_frames[p] > 0) { in[0] |= p ? IN_START2 : IN_START1; start_frames[p]--; }
		}
		if (test_taps.exchange(0)) test_frames = 10;   // (Game > Service menu)
		if (test_frames > 0) { in[0] |= IN_TEST; test_frames--; }
		test_ago = (in[0] & IN_TEST) ? 0 : test_ago + 1;
	}
};

struct pad_state
{
	bool back_was = false, back_combo = false, start_was = false, menu_was = false, touch_was = false, sticks_was = false, coin_was = false;
	bool key_start_was = false, key_coin_was = false, key_menu_was = false;
};
enum class hotkey { none, menu, scale, aspect };

void use_language(const std::string &key)
{
	tr::choice c;
	tr::choice_from(key, c);
	tr::set(tr::resolve(c));
}

void write_wav_header(FILE *f, uint32_t data_bytes)
{
	const uint32_t rate = 44100, br = rate * 8, sz = 36 + data_bytes, sixteen = 16;
	const uint16_t fmt = 3, ch = 2, align = 8, bits = 32;   // (float)
	fseek(f, 0, SEEK_SET);
	fwrite("RIFF", 1, 4, f); fwrite(&sz, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&sixteen, 4, 1, f);
	fwrite(&fmt, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&rate, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f);
	fwrite("data", 1, 4, f); fwrite(&data_bytes, 4, 1, f);
	fseek(f, 0, SEEK_END);
}

double now_s() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

} // namespace

int run(const start &s)
{
	std::error_code ec;
	const double t_launch = now_s();   // (the boot's and the first picture's times, from here)
	const bool hidden = getenv("VF2_HIDDEN") != nullptr;
	const std::string kdir = (fs::path(s.data) / "kids").string();   // Kids' own saves (its NVRAM, its arcade coins)
	const std::string settings_path = s.data + "/settings.ini", &vf2_settings = settings_path;
	const std::string nv_path = kdir + "/nvram.sav";
	fprintf(stderr, "Game > Version: Virtua Fighter Kids (the ST-V board); its saves in %s, its settings Virtua Fighter 2's %s\n", kdir.c_str(), settings_path.c_str());

	// ---- its settings: VF2's settings.ini, shared, as VF3's Team Battle shares VF3's: the controls, the window, the
	// language, the sound, the display. What is Kids' own: its rows VF2 hasn't (3D models, Texels, Backdrop) and its
	// Window size (kids_window_scale: in its own 448 lines), in the same file; its arcade settings in its NVRAM and the
	// arcade's coin setting beside it (kids/arcade_coins), as each Team Battle's own are in its folder. ----
	settings cfg;
	bool cfg_dirty = false;
	if (getenv("SteamDeck")) { cfg.fullscreen = true; cfg.aspect = 2; cfg.scale = 2; }
	const bool had_settings = fs::is_regular_file(settings_path, ec);
	cfg.load(settings_path);
	// (builds before this one kept Kids' settings in kids/settings.ini: no longer read, left as it is)
	if (fs::is_regular_file(kdir + "/settings.ini", ec)) fprintf(stderr, "Kids: %s/settings.ini, an older build's, isn't read: Kids shares Virtua Fighter 2's\n", kdir.c_str());
	// Window size: VF2's counts its 384 lines, Kids' its 448. Kids' own (kids_window_scale); none yet, VF2's made the
	// nearest that isn't taller (3x's 1152 lines Kids' 2x, 896). VF2's own kept as it is.
	const int vf2_window_scale = cfg.window_scale;
	if (cfg.kids_window_scale >= 0) cfg.window_scale = cfg.kids_window_scale;
	else if (cfg.window_scale > 0) {
		cfg.window_scale = std::max(1, 384 * vf2_window_scale / 448);
		fprintf(stderr, "Kids: Window size %dx of VF2's 384 lines is %dx of Kids' 448\n", vf2_window_scale, cfg.window_scale);
	}
	// Render scale: Kids' own (kids_scale), not VF2's. VF2's is in its 384 lines and cheap there (its 3D); taken here it
	// was in Kids' 448 lines on VDP2's compositing, a dot at a time: VF2's Auto 6x made 2688 lines a picture, 17.5 ms
	// of an M4 Max's GPU at 16:9 (a 1152-line window showing a fifth of them), and smooth motion at 120 Hz fell to 80
	// pictures a second (reports of VF Kids running slowly). None chosen yet: the window's fit (below), or on a Steam Deck
	// its 2x, as VF2's (the fit, docked, would be 3x or 4x). VF2's kept
	const int vf2_scale = cfg.scale;
	cfg.scale = cfg.kids_scale > 0 ? cfg.kids_scale : getenv("SteamDeck") ? 2 : 0;
	if (s.arg_scale) cfg.scale = std::clamp(s.arg_scale, 1, MAX_SCALE);
	if (s.arg_aspect >= 0) cfg.aspect = s.arg_aspect;
	if (s.arg_full >= 0) cfg.fullscreen = s.arg_full;
	if (s.arg_arcade) cfg.arcade = true;   // (--arcade, as VF2's: kept)
	if (s.arg_volume >= 0) cfg.volume = s.arg_volume;
	if (s.arg_music >= 0) cfg.music = s.arg_music;
	if (s.arg_effects >= 0) cfg.effects = s.arg_effects;
	const bool scale_chosen = cfg.scale > 0;   // (0: none chosen yet, the one that fits the window: below)
	int scale_fit = 0;                         // (that one: saved as none chosen, unless the player picks another)
	cfg.scale = std::clamp(cfg.scale, 1, MAX_SCALE);
	cfg.aspect = std::clamp(cfg.aspect, 0, N_ASPECTS - 1);
	use_language(cfg.language);
	// (tests: VF2_SCRIPT, VF2's input scripts: the inputs on the ST-V's frames, its shots to build/kids_<name>.png)
	input_script script;
	if (const char *sc = getenv("VF2_SCRIPT")) {
		std::string err;
		if (!script.load(sc, err)) { fprintf(stderr, "Kids: %s\n", err.c_str()); return FAILED; }
		fprintf(stderr, "Kids: script %s, %zu events to frame %llu\n", sc, script.events.size(), (unsigned long long)script.end);
	}
	// VF2_RECORD: the recording (see the top; VF2's, main.cpp's). The machine's thread runs frames up to rec_target (the
	// window's thread sets it, a picture at a time), the sound from frame `from` on to dir/sound.wav (rec_sound)
	struct {
		std::string dir;
		uint64_t from = 0, to = UINT64_MAX, n = 0, stopped_n = 0;   // game frames; n: the pictures recorded (stopped_n of them while the game stood still)
		bool on = false;
		FILE *video = nullptr, *wav = nullptr;
		uint32_t wav_bytes = 0;
		uint64_t silent = 0;
		int w = 0, h = 0, hz = 60;
	} rec;
	if (const char *d = getenv("VF2_RECORD")) {
		rec.dir = d;
		fs::create_directories(rec.dir, ec);
		if (const char *f = getenv("VF2_RECORD_FROM")) rec.from = strtoull(f, nullptr, 10);
		if (const char *f = getenv("VF2_RECORD_TO")) rec.to = strtoull(f, nullptr, 10);
		if (const char *f = getenv("VF2_RECORD_HZ")) rec.hz = std::clamp(atoi(f), 1, 240);
	}
	const bool recording = !rec.dir.empty();
	std::atomic<uint64_t> rec_target{ rec.from };   // (the frames the machine may run to)
	std::atomic<bool> rec_sound{ false };           // (the frames' sound to the recording's file)

	// The shared settings.ini written: Kids' Window size and Render scale as its own, VF2's left as they were; a render
	// scale that's only the fit one as none chosen. With no settings.ini before, it says version 4, so VF2's own once-only move of Rounds to
	// win (vs) to 3 (settings_version 5, made in VF2's own NVRAM as VF2 boots) still happens at VF2's next start.
	auto save_cfg = [&] {
		settings c = cfg;
		c.kids_window_scale = cfg.window_scale;
		c.window_scale = vf2_window_scale;
		c.kids_scale = !scale_chosen && cfg.scale == scale_fit ? -1 : cfg.scale;
		c.scale = vf2_scale;
		if (!had_settings) c.version = std::min(c.version, 4);
		return c.save(settings_path);
	};
	// VF2 next time (its files gone, or Version switched back): VF2's settings.ini's game
	auto vf2_next = [&] {
		settings v;
		v.load(vf2_settings);
		if (v.game.empty()) return;
		v.game.clear();
		if (!v.save(vf2_settings)) fprintf(stderr, "Kids: couldn't save %s\n", vf2_settings.c_str());
	};

	// ---- the player's files ----
	std::string why;
	const std::string folder = find_files(s, &why);
	if (folder.empty()) {
		fprintf(stderr, "Kids: %s: Virtua Fighter 2 instead\n", why.c_str());
		message_box(SDL_MESSAGEBOX_INFORMATION, "Virtua Fighter 2", tr::fill(tr::KD_FILES_GONE, { { "folder", copy_to(s) } }));
		vf2_next();
		return PLAY_VF2;
	}

	// ---- the window, the renderer, the board ----
	auto fail = [&](const std::string &what) {
		fprintf(stderr, "Kids: %s\n", what.c_str());
		message_box(SDL_MESSAGEBOX_ERROR, "Virtua Fighter Kids", tr::fill(tr::KD_FAIL, { { "why", what } }));
	};
	if (!SDL_Init(SDL_INIT_VIDEO)) { fail(std::string("couldn't start the video: ") + SDL_GetError()); return FAILED; }
	if (getenv("VF2_TEST_PAD")) SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");   // (tests: a hidden window never has the focus)
	if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) fprintf(stderr, "no gamepads: %s\n", SDL_GetError());
	load_pad_mappings(s.data, program_folder(), cfg.pad_mappings);
	give_unknown_sticks();
	if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) fprintf(stderr, "no sound: %s\n", SDL_GetError());
	int win_w = 1366, win_h = 768, win_x = 0, win_y = 0;
	bool win_placed = false;
	const bool fixed_window = getenv("VF2_WINDOW") && sscanf(getenv("VF2_WINDOW"), "%dx%d", &win_w, &win_h) == 2;
	if (!fixed_window) {
		SDL_Rect usable;
		if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable) && usable.w > 0 && usable.h > 0) {
			const float k = std::min({ 1.0f, usable.w * 0.9f / win_w, usable.h * 0.9f / win_h });
			win_w = int(win_w * k); win_h = int(win_h * k);
		}
		// as last left, if that's still all on a screen
		if (cfg.window_w > 0) {
			int n = 0;
			SDL_DisplayID *ds = SDL_GetDisplays(&n);
			for (int i = 0; ds && i < n; i++) {
				SDL_Rect u;
				if (SDL_GetDisplayUsableBounds(ds[i], &u) && cfg.window_x >= u.x && cfg.window_y >= u.y &&
					cfg.window_x + cfg.window_w <= u.x + u.w && cfg.window_y + cfg.window_h <= u.y + u.h) {
					win_w = cfg.window_w; win_h = cfg.window_h; win_x = cfg.window_x; win_y = cfg.window_y; win_placed = true;
					break;
				}
			}
			SDL_free(ds);
		}
	}
#ifdef _WIN32
	static constexpr bool FS_BORDERLESS_DEFAULT = true;
#else
	static constexpr bool FS_BORDERLESS_DEFAULT = false;
#endif
	auto fs_borderless = [&] { return !cfg.fs_exclusive && (FS_BORDERLESS_DEFAULT || cfg.fs_window); };
	SDL_PropertiesID wp = SDL_CreateProperties();
	SDL_SetStringProperty(wp, SDL_PROP_WINDOW_CREATE_TITLE_STRING, "Virtua Fighter Kids");
	SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, win_w);
	SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, win_h);
	if (win_placed) {
		SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_X_NUMBER, win_x);
		SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_Y_NUMBER, win_y);
	}
	SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY |
		(cfg.fullscreen && !fs_borderless() ? SDL_WINDOW_FULLSCREEN : 0) | (win_placed && cfg.window_max ? SDL_WINDOW_MAXIMIZED : 0) |
		SDL_WINDOW_HIDDEN);   // (shown with the first picture, as VF2's: the boot unseen, not a black window)
	SDL_Window *win = SDL_CreateWindowWithProperties(wp);
	SDL_DestroyProperties(wp);
	if (!win) { fail(std::string("couldn't open the window: ") + SDL_GetError()); SDL_Quit(); return FAILED; }
	SDL_HideCursor();
	bool window_shown = hidden;   // (tests: never)
	// Display > Quality > 3D renderer, VF2's (for the ST-V, the whole picture): Auto (the default) the GPU unless its
	// start closed the game last time or its start-up check (below) finds it wrong here; GPU the GPU whatever the check
	// says; CPU SDL's usual renderer and the picture on the CPU (2x at most). Chosen in the menu: from the next start.
	// (VF2_3D=cpu|gpu|auto: tests, for the run)
	enum { R3D_CPU, R3D_GPU, R3D_AUTO };
	const char *e3d = getenv("VF2_3D");
	const int r3d = e3d ? (!strcmp(e3d, "gpu") ? R3D_GPU : !strcmp(e3d, "auto") ? R3D_AUTO : R3D_CPU) : std::clamp(cfg.renderer3d, 0, 2);
	// Why the picture is on the CPU when the setting isn't CPU: said on screen (VF2's notice), not only in the log
	std::string cpu_why;
	tr::line cpu_why_line, cpu_todo;
	bool cpu_why_new = false;
#ifdef __APPLE__
	static const tr::text UPDATE = tr::CPU_TODO_UPDATE_MAC;
#else
	static const tr::text UPDATE = tr::CPU_TODO_UPDATE;
#endif
	auto on_cpu_because = [&](tr::text why, tr::text what_to_do) {
		if (cpu_why.empty() && !getenv("SDL_RENDER_DRIVER")) { cpu_why_line = why; cpu_todo = what_to_do; cpu_why = cpu_why_line.en(); cpu_why_new = true; }
	};
	auto cpu_notice = [&] { return tr::line(tr::CPU_NOTICE, { { "why", cpu_why_line }, { "todo", cpu_todo } }); };
	// The GPU's start marker (VF2's gpu-start.crashed, Kids' own in its folder): written before the GPU starts, holding
	// the build; taken away 15 s into play (VF3's: a driver that closes the game in its first pictures caught too) or
	// on quitting. There at the next start with the same build: it closed the game then, so the CPU, said so; another
	// build tries again, and so does a press on 3D renderer.
	const std::string marker = kdir + "/gpu-start.crashed";
	std::string marker_live;
	uint64_t marker_until = 0;   // (SDL_GetTicks: set with the first picture)
	auto marker_done = [&](bool now) {
		if (marker_live.empty() || (!now && (!marker_until || SDL_GetTicks() < marker_until))) return;
		SDL_RemovePath(marker_live.c_str());
		marker_live.clear();
	};
	bool gpu_crashed = false;   // (the menu's row says so until a press there)
	bool gpu_retry = false;     // (pressed after a crash: the GPU tried from the next start)
	bool want_gpu = r3d != R3D_CPU && !getenv("SDL_RENDER_DRIVER") && !getenv("VF2_NO_GPU_RENDERER");
	{
		std::string marker_build;
		bool marker_there = false;
		if (SDL_GetPathInfo(marker.c_str(), nullptr)) {
			marker_there = true;
			size_t n = 0;
			if (void *d = SDL_LoadFile(marker.c_str(), &n)) { marker_build.assign(static_cast<const char *>(d), n); SDL_free(d); }
				// (its second line: the copy that left it. That one still running: its start is only slow (a graphics driver
			// building the shaders the first time, a minute or more on some), not a crash (foops' report: the switch to
			// Kids "closed and never restarted", a second start then said the GPU had crashed, and the first came up after))
			if (const size_t nl = marker_build.find('\n'); nl != std::string::npos) {
				const long pid = atol(marker_build.c_str() + nl + 1);
				marker_build.resize(nl);
				if (links::copy_alive(pid)) {
					fprintf(stderr, "Kids: another copy (process %ld) is still starting on the GPU: not a crash\n", pid);
					marker_there = false;
				}
			}
		}
		if (want_gpu && marker_there && marker_build == settings::BUILD) {
			fprintf(stderr, "Kids: SDL's gpu renderer: the last start closed while starting it (%s): SDL's usual renderer, the picture on the CPU (a new build tries it again)\n", marker.c_str());
			gpu_crashed = true;
			on_cpu_because(tr::CPU_WHY_CLOSED, tr::CPU_TODO_RETRY);
			want_gpu = false;
		} else if (want_gpu && marker_there)
			fprintf(stderr, "Kids: SDL's gpu renderer: %s closed while starting it: this build tries it again\n", marker_build.empty() ? "an older build" : marker_build.c_str());
		if (want_gpu) {
			fs::create_directories(kdir, ec);
			if (write_marker(marker, (std::string(settings::BUILD) + "\n" + std::to_string(links::this_pid())).c_str())) marker_live = marker;   // (flushed to the disk: a crash that takes the machine down keeps it)
		}
	}
	// SDL's "gpu" renderer, whose SDL_GPU device the board's GPU renderer draws on, straight into textures the window
	// shows (Metal, Vulkan or Direct3D 12); SDL's usual renderer and the picture on the CPU if it won't start
	SDL_Renderer *ren = nullptr;
	if (want_gpu) {
#ifdef _WIN32
		// (Windows: Vulkan first whatever VF2's Graphics driver says: the board's shaders are SPIR-V and MSL, no DXIL
		// for Direct3D 12 yet, so on Direct3D 12 the picture would be on the CPU)
		if (!getenv("SDL_GPU_DRIVER")) {
			SDL_SetHint(SDL_HINT_GPU_DRIVER, "vulkan");
			ren = SDL_CreateRenderer(win, "gpu");
			fprintf(stderr, "Kids: SDL's gpu renderer on Vulkan: %s\n", ren ? "started" : SDL_GetError());
			SDL_ResetHint(SDL_HINT_GPU_DRIVER);
		}
		if (!ren)
#endif
		ren = SDL_CreateRenderer(win, "gpu");
		if (!ren) { fprintf(stderr, "Kids: SDL's gpu renderer: %s (SDL's usual renderer, the picture on the CPU)\n", SDL_GetError()); on_cpu_because(tr::CPU_WHY_RENDERER, UPDATE); }
	}
	if (!ren) ren = SDL_CreateRenderer(win, nullptr);
	if (!ren) { fail(std::string("couldn't start the graphics: ") + SDL_GetError()); SDL_DestroyWindow(win); SDL_Quit(); return FAILED; }
	if (!SDL_SetRenderVSync(ren, cfg.vsync ? 1 : 0)) fprintf(stderr, "vsync %s: not taken (%s)\n", cfg.vsync ? "on" : "off", SDL_GetError());
	SDL_SetRenderLogicalPresentation(ren, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
	void *gpu_dev = SDL_GetPointerProperty(SDL_GetRendererProperties(ren), SDL_PROP_RENDERER_GPU_DEVICE_POINTER, nullptr);
	int aspect_i = cfg.aspect;
	auto aspect_now = [&] {
		double a = ASPECTS[aspect_i];
		if (a <= 0) {
			int w = 0, h = 0;
			SDL_GetWindowSizeInPixels(win, &w, &h);
			a = h > 0 ? std::clamp(double(w) / double(h), 4.0 / 3.0, MAX_ASPECT) : 16.0 / 9.0;
		}
		return a;
	};
	if (!scale_chosen) {   // (none chosen yet, as VF2's: the scale whose picture is at least as tall as the window's, 4 at most)
		int w = 0, h = 0;
		SDL_GetWindowSizeInPixels(win, &w, &h);
		cfg.scale = scale_fit = std::clamp((h + 447) / 448, 1, DEFAULT_MAX_SCALE);   // (VF Kids' 448 lines at 1x)
	}
	picture_options pic;
	pic.scale = cfg.scale;
	pic.aspect = aspect_now();
	if (const char *v = getenv("VF2_KIDS_3D")) cfg.crisp_3d = atoi(v) != 0;           // (tests: for the run)
	if (const char *v = getenv("VF2_KIDS_SMOOTH")) cfg.smooth = atoi(v) != 0;
	if (const char *v = getenv("VF2_KIDS_AA")) cfg.aa = atoi(v) != 0 ? 0 : 1;
	if (const char *v = getenv("VF2_KIDS_SHARP")) cfg.sharp_texels = atoi(v) != 0;
	if (const char *v = getenv("VF2_KIDS_ARCADE_SHADOWS")) cfg.arcade_shadows = atoi(v) != 0;
	pic.use_3d = cfg.crisp_3d;
	pic.smooth = cfg.smooth;
	pic.edge_aa = cfg.aa == 0;   // (VF2's Antialiasing: Low, 0, the edges smoothed; its 2x and 3x, drawn larger, are the render scale here: off)
	pic.sharp = cfg.sharp_texels;
	pic.backdrop_filter = cfg.smooth_bg;   // (Display > Quality > Background filter, VF2's setting)
	pic.arcade_shadows = cfg.arcade_shadows;   // (Display > Quality > Shadows, VF1's setting: Smooth by default)
	// The ST-V renderer's start-up self-check, VF2's Auto renderer's (its made-up test scene, no game data, on a fresh
	// GPU renderer and the CPU's, compared): a difference, an error or no GPU, the picture on the CPU for the run (Auto
	// or GPU: as VF2's, the setting kept, the row saying so). The crash marker is down already, so a driver that closes
	// the game here is caught too. (VF2_KIDS_CHECK_WRONG=1: tests, taken as wrong)
	bool gpu_failed = false;
	// (the first GPU start of a build here: the window shown now, black, saying what it's doing. The driver may take long to
	// build the shaders, kept by it after that, and a hidden window looked like a game that had closed for good)
	const std::string gpu_known = kdir + "/gpu-started.txt";
	bool known = false;
	if (size_t n = 0; void *d = SDL_LoadFile(gpu_known.c_str(), &n)) { known = std::string(static_cast<const char *>(d), n) == settings::BUILD; SDL_free(d); }
	if (gpu_dev && want_gpu && !known && !window_shown) {
		SDL_SetWindowTitle(win, "Virtua Fighter Kids ...");
		SDL_ShowWindow(win);
		SDL_RaiseWindow(win);
		SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
		for (int i = 0; i < 2; i++) { SDL_PumpEvents(); SDL_RenderClear(ren); SDL_RenderPresent(ren); }
		fprintf(stderr, "Kids: this build's first start on the GPU here: the window shown while its shaders are made\n");
	}
	if (gpu_dev && want_gpu) {
		std::string sc_why;
		const double t_sc = now_s();
		bool ok = self_check_vf_kids(gpu_dev, pic, sc_why);
		if (ok && getenv("VF2_KIDS_CHECK_WRONG")) { ok = false; sc_why = "VF2_KIDS_CHECK_WRONG: taken as wrong"; }
		fprintf(stderr, "Kids: the GPU's start-up self-check at %dx: %s (%.0f ms)%s\n", pic.scale, ok ? "the same as the CPU's" : sc_why.c_str(),
		        (now_s() - t_sc) * 1e3, ok ? "" : ": the picture on the CPU for this run");
		if (!ok) {
			gpu_failed = true;
			on_cpu_because(tr::CPU_WHY_WRONG, UPDATE);
			gpu_dev = nullptr;
		}
	}
	std::unique_ptr<board> b = make_vf_kids(folder, gpu_dev, pic, why, s.interp);
	if (!b) {
		fail(why);
		SDL_DestroyRenderer(ren); SDL_DestroyWindow(win); SDL_Quit();
		vf2_next();
		return PLAY_VF2;
	}
	if (want_gpu && gpu_dev && !gpu_failed) {
		int cw = 0, ch = 0;
		if (b->cpu_picture(cw, ch)) on_cpu_because(tr::CPU_WHY_NO_RENDERER, UPDATE);   // (the board's GPU renderer wouldn't start)
	}
	board_options opt;
	opt.aspect = pic.aspect;
	opt.backdrop_turns = cfg.backdrop_turns;
	opt.fix_bugs = true;
	opt.infinite = cfg.infinite_energy; opt.one_hit = cfg.one_hit_ko; opt.no_time = cfg.no_time_limit; opt.ring = cfg.kids_ring_cheat;
	opt.hide_free_play = !cfg.arcade;   // (Play style PC: free play, its notices blanked, VF2's way)
	b->set_options(opt);
	b->set_volumes(cfg.music / 100.0f, cfg.effects / 100.0f);   // (Sound > Music and Effects, VF2's: the board's own mix)
	b->clock_by_frames(recording);   // (VF2_RECORD: smooth motion's pictures by the game's clock)
	std::mutex opt_mu;
	std::atomic<bool> opt_changed{ false };
	auto set_options = [&](const board_options &o) { std::lock_guard<std::mutex> l(opt_mu); opt = o; opt_changed = true; };

	// ---- the sound ----
	SDL_AudioSpec spec{ SDL_AUDIO_F32, 2, b->sound_rate() };
	SDL_AudioStream *audio = s.sound ? SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr) : nullptr;   // (--no-sound: none)
	if (audio) { SDL_SetAudioStreamGain(audio, hidden ? 0.0f : 1.0f); SDL_ResumeAudioStreamDevice(audio); }   // (the volume's in the level, before the limiter)
	else fprintf(stderr, "no audio: %s\n", SDL_GetError());
	FILE *wav = getenv("VF2_TEST_WAV") ? fopen(getenv("VF2_TEST_WAV"), "wb") : nullptr;
	uint32_t wav_bytes = 0;
	if (wav) write_wav_header(wav, 0);
	std::atomic<bool> ff{ false };            // (Tab held: flat out, the sound dropped)
	// Play style PC, as VF2's: no boot to sit through. The ST-V's BIOS boot runs unseen and unheard at full speed, from
	// switching on (and a reset) until the game's own code has run for half a second (1,200 frames at most); Arcade,
	// --show-boot and VF2_SCRIPT show it
	const bool boot_unseen = !cfg.arcade && !s.show_boot && !getenv("VF2_SCRIPT");
	std::atomic<bool> booting{ boot_unseen };
	// VF Kids' own output is quiet: about -48 dBFS at its select and in a fight, as MAME 0.289's (the game's own
	// programming: DISDL 3 and TL 0x30-0x48 on its slots, against VF Remix's 6 and about 0x10), so the host raises it by
	// KIDS_LEVEL times the volume, then VF2's peak limiter (model2a::take_audio's: a ceiling of -1 dBFS, down at once,
	// back over about 0.1 s). VF2_TEST_WAV: the sound as heard.
	std::vector<float> heard;
	std::atomic<float> level{ KIDS_LEVEL * cfg.volume / 100.0f };
	float limit = 1.0f;
	b->on_sound = [&](const float *lr, int n) {
		constexpr float CEILING = 0.891f;
		const float release = 1.0f / (0.1f * float(b->sound_rate())), g = level;
		heard.resize(size_t(n) * 2);
		for (int i = 0; i < n; i++) {
			const float l = lr[2 * i] * g, r = lr[2 * i + 1] * g;
			const float peak = std::max(std::fabs(l), std::fabs(r));
			const float want = peak > CEILING ? CEILING / peak : 1.0f;
			limit = want < limit ? want : limit + (want - limit) * release;
			heard[2 * i] = l * limit;
			heard[2 * i + 1] = r * limit;
		}
		if (wav) { fwrite(heard.data(), sizeof(float), size_t(n) * 2, wav); wav_bytes += uint32_t(n * 8); }
		if (rec.wav && rec_sound) { fwrite(heard.data(), sizeof(float), size_t(n) * 2, rec.wav); rec.wav_bytes += uint32_t(n * 8); }   // (a recording's: to its file)
		if (audio && !ff && !booting && !recording) SDL_PutAudioStreamData(audio, heard.data(), n * 8);
	};

	// ---- the machine's thread ----
	cabinet cab;
	cab.pc_mode = !cfg.arcade;
	std::atomic<bool> quit{ false }, stopped{ false }, cycle{ false };
	std::atomic<int> region_next{ -1 };   // (Region changed: 1 Japan, 0 not, told to the board as it's cycled)
	std::atomic<double> emu_fps{ 0 };
	std::atomic<uint64_t> frames_done{ 0 };
	const int64_t quit_after = getenv("VF2_QUIT_AFTER") ? atoll(getenv("VF2_QUIT_AFTER")) : -1;
	static const bool input_log = getenv("VF2_TEST_INPUTS") != nullptr;
	static const bool test_fast = getenv("VF2_TEST_FAST") != nullptr;   // (tests: flat out, as Tab held)
	std::mutex nv_mu;
	std::vector<uint8_t> nv_out;              // (the NVRAM handed to the window's thread to save: the autosave, and at the end)
	bool nv_new = false;
	std::vector<uint8_t> nv_in;
	{
		std::vector<uint8_t> d(0x8000 + 128 + 1);
		if (FILE *f = fopen(nv_path.c_str(), "rb")) { d.resize(fread(d.data(), 1, d.size(), f)); fclose(f); nv_in = d; }
	}
	// (the arcade's coin setting while free play has its place: the BIOS's 4 coin bytes, -1 none; a file of its own, as
	// VF2's earlier builds kept theirs: settings.ini's arcade_coins is VF2's Model 2 one)
	const std::string coins_path = kdir + "/arcade_coins";
	int32_t coins_kept = -1;
	if (FILE *f = fopen(coins_path.c_str(), "r")) { long v = -1; if (fscanf(f, "%ld", &v) == 1 && v >= -1 && v <= 0x7fffffff) coins_kept = int32_t(v); fclose(f); }
	auto save_coins = [&] {
		const int32_t now = b->coins_kept();
		if (now == coins_kept || quit_after >= 0) return;
		const std::string t = std::to_string(now) + "\n";
		fs::create_directories(kdir, ec);
		if (save_blob(coins_path, t.data(), t.size())) coins_kept = now;
	};
	b->set_free_play(!cfg.arcade, coins_kept);
	// (Game > Region: the BIOS's, which the game's own text goes by. Auto: Japan with the menus in Japanese, else USA)
	auto region_japan = [&] { return cfg.kids_region == 1 || (cfg.kids_region == 0 && tr::current() == tr::lang::ja); };
	bool japan_now = region_japan();
	b->set_japan(japan_now);
	// F9's timings, VF2's (the machine's thread counts, the window's shows them every 2 s): the frames' time in the
	// game, the worst, and the frames run with the sound's queue empty (a dropout heard)
	struct { std::atomic<uint64_t> work{ 0 }, frames{ 0 }, worst{ 0 }, starved{ 0 }; } perf;
	if (getenv("VF2_PERF")) cfg.timings = true;   // (VF2_PERF=1: F9's on from the start, as VF1's VF_PERF)
	std::thread machine([&] {
#ifdef __APPLE__
		pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);   // (not the efficiency cores)
#endif
		std::string w;
		b->power_on(nv_in, w);
		std::vector<uint8_t> last_saved = b->nvram();
		// Pacing, VF2's (main.cpp's frame clock): the game's frames by a clock, evenly, so each is shown. The sound card's
		// clock is the one that counts: the frame clock is nudged (1% at most) to keep about QUEUED frames of sound queued
		// on average, and a queue running low gets its frames at once. Up to 8 frames late are caught up; later, the clock
		// starts again from now. After a long wait, at most two frames at once unless the sound needs more; over 300 ms
		// queued, the game waits for the sound; a gap over 2 s (asleep, dragged) starts the pacing again. (Running a frame
		// whenever the queue dropped under 3 frames followed the device's pulls: VF2 found frames came in pairs and a
		// quarter of them were never shown.) Without sound, or hidden (tests), the clock alone.
		constexpr double QUEUED = 3.5;
		double t0 = now_s();
		uint64_t f0 = 0;
		int game_run = 0;
		double frame_clock = 0, clock_t = now_s(), queue_avg = 0;
		int q_lo = INT32_MAX, q_hi = 0;               // (the pace line's: the sound queued, its range over 10 s)
		double pace_t = now_s();
		uint64_t pace_f = 0;
		auto restart_clock = [&] { clock_t = now_s(); frame_clock = double(b->frames()); };
		restart_clock();
		auto run_one = [&] {
			uint8_t in[3];
			cab.frame(in, b->in_bios());
			if (!script.events.empty() || !script.shots.empty()) {   // (tests: VF2_SCRIPT's inputs for this frame, active low)
				uint8_t ports[input_script::N_PORTS] = { 0xff, 0xff, 0xff, 0xff };
				script.apply(b->frames(), ports);
				for (int i = 0; i < 3; i++) in[i] |= uint8_t(~ports[i]);
			}
			if (input_log) {   // (tests: the inputs as they change)
				static uint32_t was = 0;
				const uint32_t now = in[0] | in[1] << 8 | in[2] << 16;
				if (now != was) fprintf(stderr, "test: frame %llu: cabinet %02x, player 1 %02x, player 2 %02x\n", (unsigned long long)b->frames(), in[0], in[1], in[2]);
				was = now;
			}
			if (audio && !booting && SDL_GetAudioStreamQueued(audio) == 0) perf.starved++;
			const uint64_t tw = SDL_GetTicksNS();
			b->run_frame(in);
			const uint64_t dw = SDL_GetTicksNS() - tw;
			perf.work += dw;
			perf.frames++;
			for (uint64_t w = perf.worst; dw > w && !perf.worst.compare_exchange_weak(w, dw);) {}
			frames_done = b->frames();
			if (b->frames() % 60 == 30) { const std::vector<int> v = b->arcade_values(); cab.free_play = v.size() == size_t(KS_COUNT) && v[KS_FREE_PLAY] == 1; }
			if (b->frames() % 600 == 0) {   // (the backup saved within ten seconds of changing: a crash keeps it)
				std::vector<uint8_t> nv = b->nvram();
				if (nv != last_saved) { std::lock_guard<std::mutex> l(nv_mu); nv_out = nv; nv_new = true; last_saved = std::move(nv); }
			}
			if (quit_after >= 0 && int64_t(b->frames()) >= quit_after) { SDL_Event q{}; q.type = SDL_EVENT_QUIT; SDL_PushEvent(&q); stopped = true; }
		};
		while (!quit) {
			if (cycle.exchange(false)) {
				fprintf(stderr, "Kids: off and on again at frame %llu\n", (unsigned long long)b->frames());
				if (const int r = region_next.exchange(-1); r >= 0) b->set_japan(r == 1);
				b->power_cycle(); f0 = 0; t0 = now_s(); if (audio) SDL_ClearAudioStream(audio);
				booting = boot_unseen && !cfg.arcade;
				game_run = 0;   // (the boot's count of the game's frames from the start again: else it ended at once)
				restart_clock();
			}
			if (opt_changed.exchange(false)) { std::lock_guard<std::mutex> l(opt_mu); b->set_options(opt); }
			if (stopped) { std::this_thread::sleep_for(std::chrono::milliseconds(2)); restart_clock(); continue; }
			if (booting && (game_run >= 30 || b->frames() >= 1200)) {
				booting = false;
				fprintf(stderr, "Kids: boot: %llu frames in %.1f s, unseen\n", (unsigned long long)b->frames(), now_s() - t_launch);
				if (audio) SDL_ClearAudioStream(audio);
				restart_clock();
			}
			const bool fast = ff || booting;
			if (b->frames_waiting() > 6) { std::this_thread::sleep_for(std::chrono::microseconds(500)); continue; }   // (the picture's behind)
			if (recording) {   // VF2_RECORD: the frames the recording's clock has asked for, as fast as they go
				if (b->frames() >= rec_target) { std::this_thread::sleep_for(std::chrono::microseconds(200)); continue; }
				rec_sound = b->frames() >= rec.from;
				run_one();
				game_run = b->in_bios() ? 0 : game_run + 1;
				continue;
			}
			const double hz = b->frame_hz();
			const int frame_bytes = int(b->sound_rate() / hz) * 8;   // (a frame's sound: stereo float)
			const double now = now_s(), dt = now - clock_t;
			clock_t = now;
			if (dt > 2.0) {   // (asleep, dragged, stopped in a debugger: the pacing from now, the sound's backlog dropped)
				fprintf(stderr, "Kids: %.1f s without a frame: the pacing starts again\n", dt);
				if (audio) SDL_ClearAudioStream(audio);
				restart_clock();
				continue;
			}
			double rate = hz;
			int low = 0;   // frames the sound queue needs at once
			bool sound_full = false;
			if (audio && !hidden && !fast) {
				const int q = SDL_GetAudioStreamQueued(audio);
				q_lo = std::min(q_lo, q); q_hi = std::max(q_hi, q);
				if (q > frame_bytes * int(hz * 0.3)) {
					static int told = 0;
					if (told++ == 0) fprintf(stderr, "sound: %d ms queued (the device is slow or stalled): the game waits for it\n", int(q * 1000.0 / (frame_bytes * hz)));
					sound_full = true;
				}
				if (queue_avg <= 0) queue_avg = QUEUED * frame_bytes;
				queue_avg += (q - queue_avg) * std::min(1.0, dt / 0.5);
				rate *= 1 - std::clamp((queue_avg / frame_bytes - QUEUED) * 0.005, -0.01, 0.01);
				if (q < frame_bytes * 3 / 2) low = int(std::ceil(QUEUED - double(q) / frame_bytes));
			}
			frame_clock += dt * rate;
			const int64_t ran = int64_t(b->frames());
			int due = int(int64_t(std::floor(frame_clock)) - ran);
			if (due > 8) due = 1, frame_clock = double(ran + 1);   // fell behind: don't race
			due = std::max(due, low);
			if (due > 0) frame_clock = std::max(frame_clock, double(ran + due));
			due = std::max(due, 0);
			if (!fast && due > 2 && due > low) { const int keep = std::max(2, low); frame_clock -= due - keep; due = keep; }
			if (fast) { due = 1; frame_clock = double(ran + 1); }
			else if (sound_full) { due = 0; frame_clock = std::min(frame_clock, double(ran) + 1); }
			if (due == 0) {   // (until the next frame is due, 2 ms at most at a time)
				const double wait = (std::floor(frame_clock) + 1 - frame_clock) / rate;
				std::this_thread::sleep_for(std::chrono::duration<double>(std::clamp(wait, 0.0002, 0.002)));
				continue;
			}
			for (int k = 0; k < due && !quit && !stopped; k++) {
				run_one();
				game_run = b->in_bios() ? 0 : game_run + 1;   // (the game's code for half a second: a moment outside the BIOS's isn't it)
			}
			const double t = now_s();
			if (t - t0 >= 1.0) { emu_fps = double(b->frames() - f0) / (t - t0); t0 = t; f0 = b->frames(); }
			if (t - pace_t >= 10.0) {   // (VF2's pace line, every 10 s)
				fprintf(stderr, "Kids pace: %.1f frames/s, sound queued %d-%d ms\n", double(b->frames() - pace_f) / (t - pace_t),
				        q_lo == INT32_MAX ? 0 : int(q_lo * 1000.0 / (frame_bytes * hz)), int(q_hi * 1000.0 / (frame_bytes * hz)));
				pace_t = t; pace_f = b->frames(); q_lo = INT32_MAX; q_hi = 0;
			}
		}
		std::lock_guard<std::mutex> l(nv_mu);
		nv_out = b->nvram();
		nv_new = true;
	});
	auto save_nvram = [&](bool now) {
		std::vector<uint8_t> d;
		{ std::lock_guard<std::mutex> l(nv_mu); if (!nv_new) return; d.swap(nv_out); nv_new = false; }
		fs::create_directories(kdir, ec);
		if (!save_blob(nv_path, d.data(), d.size())) fprintf(stderr, "Kids: couldn't save %s\n", nv_path.c_str());
		(void)now;
	};

	// ---- the pads ----
	SDL_Gamepad *pads[2] = { nullptr, nullptr };
	bool pads_swapped = false;           // two pads that look alike (same GUID): swapped by hand (Controls > Swap pads, VF2's)
	SDL_Joystick *test_pad = nullptr;   // (VF2_TEST_PAD's, below)
	auto guid_of = [](SDL_JoystickID id) { char g[64]; SDL_GUIDToString(SDL_GetGamepadGUIDForID(id), g, sizeof g); return std::string(g); };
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
		for (int i = 0; i < n; i++) if (!test_pad || SDL_GetJoystickFromID(ids[i]) == test_pad) there.push_back({ ids[i], guid_of(ids[i]), g_stick_guids.count(guid_of(ids[i])) != 0 });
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
	};
	// testing: VF2_TEST_PAD="a@600,start@400,...": a virtual pad, each button held 8 frames from that game frame
	// testing: VF2_TEST_KEYS="1@600,x@700,...": keys held 8 frames from that game frame, as if pressed (SDL's names)
	struct key_press { SDL_Scancode k; uint64_t at; };
	std::vector<key_press> key_presses;
	if (const char *tk = getenv("VF2_TEST_KEYS"))
		for (std::string all = std::string(tk) + ","; !all.empty(); all.erase(0, all.find(',') + 1)) {
			const std::string t = all.substr(0, all.find(','));
			const size_t at = t.find('@');
			if (at == std::string::npos) continue;
			const SDL_Scancode k = SDL_GetScancodeFromName(t.substr(0, at).c_str());
			if (k != SDL_SCANCODE_UNKNOWN) key_presses.push_back({ k, strtoull(t.c_str() + at + 1, nullptr, 10) });
		}
	struct pad_press { SDL_GamepadButton b; uint64_t at; bool pass; };   // (pass: at the loop's pass, not the game's frame: "a@p300", for the menu)
	std::vector<pad_press> pad_presses;
	if (const char *tp = getenv("VF2_TEST_PAD")) {
		SDL_VirtualJoystickDesc d;
		SDL_INIT_INTERFACE(&d);
		d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
		d.naxes = SDL_GAMEPAD_AXIS_COUNT;
		d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
		d.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
		d.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
		d.name = "VF Kids Test Pad";
		const SDL_JoystickID id = SDL_AttachVirtualJoystick(&d);
		test_pad = id ? SDL_OpenJoystick(id) : nullptr;
		fprintf(stderr, "test: a virtual pad: %s\n", test_pad ? (SDL_IsGamepad(id) ? "a gamepad to SDL" : "not a gamepad to SDL") : SDL_GetError());
		for (std::string all = std::string(tp) + ","; !all.empty(); all.erase(0, all.find(',') + 1)) {
			const std::string t = all.substr(0, all.find(','));
			const size_t at = t.find('@');
			if (at == std::string::npos) continue;
			const SDL_GamepadButton bt = SDL_GetGamepadButtonFromString(t.substr(0, at).c_str());
			const bool by_pass = at + 1 < t.size() && t[at + 1] == 'p';
			if (bt != SDL_GAMEPAD_BUTTON_INVALID) pad_presses.push_back({ bt, strtoull(t.c_str() + at + 1 + by_pass, nullptr, 10), by_pass });
		}
	}
	open_pads();

	// ---- the controls, read each pass of the window's thread (main.cpp's read_inputs, the board's bits) ----
	pad_state pst[2];
	auto read_controls = [&]() -> hotkey {
		uint8_t held[3] = { 0, 0, 0 };
		const bool *ks = SDL_GetKeyboardState(nullptr);
		if (!key_presses.empty()) {   // (tests: VF2_TEST_KEYS' keys held as well, each 8 frames)
			static bool test_ks[SDL_SCANCODE_COUNT];
			int n = 0;
			const bool *real = SDL_GetKeyboardState(&n);
			std::copy(real, real + std::min(n, int(SDL_SCANCODE_COUNT)), test_ks);
			const uint64_t f = frames_done;
			for (const key_press &t : key_presses) if (f >= t.at && f < t.at + 8) test_ks[t.k] = true;
			ks = test_ks;
		}
		// the cabinet's own keys: 5 and 6 coins (Arcade), F2 test, 9 service
		if (ks[SDL_SCANCODE_F2]) held[0] |= IN_TEST;
		if (ks[SDL_SCANCODE_9]) held[0] |= IN_SERVICE;
		if (!cab.pc_mode) { if (ks[SDL_SCANCODE_5]) held[0] |= IN_COIN1; if (ks[SDL_SCANCODE_6]) held[0] |= IN_COIN2; }
		auto key = [&](SDL_Scancode k) { return k != SDL_SCANCODE_UNKNOWN && ks[k]; };
		hotkey hk = hotkey::none;
		for (int p = 0; p < 2; p++) {
			const player_controls &c = cfg.ctl[p];
			pad_state &st = pst[p];
			auto keys = [&](int a) { return key(c.key[a]) || key(c.key2[a]); };
			const bool kmenu = keys(C_MENU);
			if (kmenu && !st.key_menu_was) hk = hotkey::menu;
			st.key_menu_was = kmenu;
			for (int a = 0; a < C_START; a++) if (keys(a)) held[1 + p] |= BITS[a];
			const bool kstart = keys(C_START);
			if (kstart && !st.key_start_was) cab.start_taps[p]++;
			st.key_start_was = kstart;
			const bool kcoin = keys(C_COIN);
			if (kcoin && !st.key_coin_was) cab.coin_taps[p]++;
			st.key_coin_was = kcoin;
			if (SDL_Gamepad *g = pads[p]) {
				uint8_t &bits = held[1 + p];
				auto btn = [&](SDL_GamepadButton x) { return SDL_GetGamepadButton(g, x); };
				const int lx = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX), ly = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY), dead = 12000;
				const bool back = btn(SDL_GAMEPAD_BUTTON_BACK);
				const bool start = c.pad_either(g, C_START);
				const int coin_code = c.pad[C_COIN], menu_code = c.pad[C_MENU];
				const bool pcoin = (coin_code != SDL_GAMEPAD_BUTTON_BACK && player_controls::pad_down(g, coin_code)) || player_controls::pad_down(g, c.pad2[C_COIN]);
				if (pcoin && !st.coin_was) cab.coin_taps[p]++;
				st.coin_was = pcoin;
				const bool pmenu = (menu_code != SDL_GAMEPAD_BUTTON_BACK && player_controls::pad_down(g, menu_code)) || player_controls::pad_down(g, c.pad2[C_MENU]);
				if (pmenu && !st.menu_was && !back) hk = hotkey::menu;
				st.menu_was = pmenu;
				const bool sticks = btn(SDL_GAMEPAD_BUTTON_LEFT_STICK) && btn(SDL_GAMEPAD_BUTTON_RIGHT_STICK);
				if (sticks && !st.sticks_was) hk = hotkey::menu;
				st.sticks_was = sticks;
				bool touch_bound = false;
				for (int a = C_GUARD; a < C_COUNT; a++) touch_bound |= c.pad[a] == SDL_GAMEPAD_BUTTON_TOUCHPAD || c.pad2[a] == SDL_GAMEPAD_BUTTON_TOUCHPAD;
				const bool touch = !touch_bound && btn(SDL_GAMEPAD_BUTTON_TOUCHPAD);
				if (touch && !st.touch_was) hk = hotkey::menu;
				st.touch_was = touch;
				if (btn(SDL_GAMEPAD_BUTTON_DPAD_UP) || ly < -dead) bits |= IN_UP;
				if (btn(SDL_GAMEPAD_BUTTON_DPAD_DOWN) || ly > dead) bits |= IN_DOWN;
				if (btn(SDL_GAMEPAD_BUTTON_DPAD_LEFT) || lx < -dead) bits |= IN_LEFT;
				if (btn(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || lx > dead) bits |= IN_RIGHT;
				if (back) {   // View held: hotkeys on Start, LB and RB, not moves
					const bool pstart = btn(SDL_GAMEPAD_BUTTON_START);
					static bool lb_was[2], rb_was[2];
					const bool lb = btn(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER), rb = btn(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
					if (pstart && !st.start_was) { hk = hotkey::menu; st.back_combo = true; }
					if (lb && !lb_was[p]) { hk = hotkey::scale; st.back_combo = true; }
					if (rb && !rb_was[p]) { hk = hotkey::aspect; st.back_combo = true; }
					lb_was[p] = lb; rb_was[p] = rb;
				} else {
					for (int a = C_GUARD; a < C_START; a++) if (c.pad_either(g, a)) bits |= BITS[a];
					if (start && !st.start_was) cab.start_taps[p]++;
				}
				if (!back && st.back_was && !st.back_combo) {   // View tapped on its own: whichever of Menu and Coin it's set as
					if (menu_code == SDL_GAMEPAD_BUTTON_BACK) hk = hotkey::menu;
					else if (coin_code == SDL_GAMEPAD_BUTTON_BACK) cab.coin_taps[p]++;
				}
				if (!back) st.back_combo = false;
				st.back_was = back;
				st.start_was = back ? btn(SDL_GAMEPAD_BUTTON_START) : start;
			}
		}
		for (int i = 0; i < 3; i++) cab.held[i] = held[i];
		return hk;
	};
	auto clear_controls = [&] {   // (the menu open: nothing held; the button that closed it isn't a move)
		for (auto &h : cab.held) h = 0;
		for (pad_state &st : pst) { st = pad_state{}; st.back_was = st.back_combo = st.start_was = st.menu_was = st.touch_was = st.sticks_was = st.coin_was = true; st.key_start_was = st.key_coin_was = st.key_menu_was = true; }
	};

	// ---- the picture on screen ----
	std::vector<std::pair<void *, SDL_Texture *>> wrapped;   // the board's GPU textures as the renderer's
	uint64_t wrapped_gen = 0;
	SDL_Texture *cpu_tex = nullptr;                          // (the picture drawn on the CPU)
	int cpu_w = 0, cpu_h = 0;
	SDL_Texture *shown = nullptr;
	// CRT colours, brightness and gamma (crt_colours.h) and the screen filter's glass (host_common.h), as VF2's: the
	// game's picture drawn through the colours as it goes to the window, the glass over it, the menu over both
	crt::Colours crt_paint;
	bool crt_on = false;   // (any of the colours set: the menu says when this renderer can't)
	screen_glass glass;
	// "TRY NEXT STAGE" in a wide picture (board::wall_screen): its wall of riveted plates carried on into the sides, as
	// VF2's model2a::wall_sides carries on its own: each side column takes the picture's column of the plate in the
	// wall's top row (its first, plain: 4:3 x 0-135 of the screen's 704 x 448) at its place in the row's run of plates,
	// every row's lines from the top row's same lines; the rows 112 lines high, the second offset by half a plate, as
	// the middle has them. What the game's
	// layer has past the 4:3 edges (other tiles of its map) isn't shown. The copy is made on the renderer from the
	// picture as drawn, so fades and the colours' changes carry on with it.
	SDL_Texture *wall_tex = nullptr;
	int wall_w = 0, wall_h = 0;
	auto wall_sides = [&](SDL_Texture *src) -> SDL_Texture * {
		constexpr int NATIVE_W = 704, NATIVE_H = 448, PLATE = 136, ROW = 112, PLATE_X = 0;
		float fw = 0, fh = 0;
		if (!SDL_GetTextureSize(src, &fw, &fh)) return src;
		const int w = int(fw), h = int(fh), s = h / NATIVE_H;
		if (s < 1 || h != NATIVE_H * s || w % s) return src;
		const int extra = w / s - NATIVE_W, ml = extra / 2, mr = extra - ml;   // (the sides, as vdp2_draw splits them)
		if (ml <= 0) return src;
		if (!wall_tex || wall_w != w || wall_h != h) {
			if (wall_tex) SDL_DestroyTexture(wall_tex);
			wall_tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, w, h);
			if (!wall_tex) return src;
			SDL_SetTextureScaleMode(wall_tex, SDL_SCALEMODE_LINEAR);
			SDL_SetTextureBlendMode(wall_tex, SDL_BLENDMODE_NONE);
			wall_w = w; wall_h = h;
		}
		SDL_Texture *was = SDL_GetRenderTarget(ren);
		SDL_SetRenderTarget(ren, wall_tex);
		SDL_RenderTexture(ren, src, nullptr, nullptr);
		for (int r = 0; r * ROW < NATIVE_H; r++) {
			const int start = r == 1 ? PLATE / 2 : 0;
			for (int side = 0; side < 2; side++) {
				const int a = side ? NATIVE_W : -ml, b = side ? NATIVE_W + mr : 0;   // (x from the 4:3's left edge)
				for (int x = a; x < b;) {
					const int ph = ((x - PLATE_X - start) % PLATE + PLATE) % PLATE, len = std::min(PLATE - ph, b - x);
					const SDL_FRect from{ float((ml + PLATE_X + ph) * s), 0.0f, float(len * s), float(ROW * s) };
					const SDL_FRect to{ float((ml + x) * s), float(r * ROW * s), float(len * s), float(ROW * s) };
					SDL_RenderTexture(ren, src, &from, &to);
					x += len;
				}
			}
		}
		SDL_SetRenderTarget(ren, was);
		return wall_tex;
	};
	// The title in a wide picture (board::title_screen): both sides are made one plain yellow (below). Its bottom row of bolts starts at the 4:3 left edge, and the
	// wings continue the row's lines from the colours at that edge (the first bolt's), a smeared bar. The row isn't
	// carried on (the owner: no bolts in the sides either): the left side's lines of the row (4:3 y 384-411 of 448) take
	// the side's own line a few above them, the title's plain yellow as the wings make it, so the side is as above and
	// below the row. The top row ends inside the 4:3 picture and its side is plain: left alone.
	auto title_sides = [&](SDL_Texture *src) -> SDL_Texture * {
		constexpr int NATIVE_W = 704, NATIVE_H = 448, ROW_Y = 384, ROW_H = 28;
		float fw = 0, fh = 0;
		if (!SDL_GetTextureSize(src, &fw, &fh)) return src;
		const int w = int(fw), h = int(fh), s = h / NATIVE_H;
		if (s < 1 || h != NATIVE_H * s || w % s) return src;
		const int ml = (w / s - NATIVE_W) / 2;   // (the left side, as vdp2_draw splits them)
		if (ml <= 0) return src;
		if (!wall_tex || wall_w != w || wall_h != h) {
			if (wall_tex) SDL_DestroyTexture(wall_tex);
			wall_tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, w, h);
			if (!wall_tex) return src;
			SDL_SetTextureScaleMode(wall_tex, SDL_SCALEMODE_LINEAR);
			SDL_SetTextureBlendMode(wall_tex, SDL_BLENDMODE_NONE);
			wall_w = w; wall_h = h;
		}
		SDL_Texture *was = SDL_GetRenderTarget(ren);
		SDL_SetRenderTarget(ren, wall_tex);
		SDL_RenderTexture(ren, src, nullptr, nullptr);
		// Both sides solid, top to bottom (the owner: streaks to the right of the top row of bolts, a faint one mid-left):
		// one dot of the left side's plain yellow, a few lines above the bottom row, stretched over each side.
		(void)ROW_H;
		const SDL_FRect from{ float(ml * s / 2), float((ROW_Y - 4) * s), 1.0f, 1.0f };
		const int mr = w / s - NATIVE_W - ml;
		const SDL_FRect left{ 0.0f, 0.0f, float(ml * s), float(h) };
		const SDL_FRect right{ float((ml + NATIVE_W) * s), 0.0f, float(mr * s), float(h) };
		SDL_SetTextureScaleMode(src, SDL_SCALEMODE_NEAREST);
		SDL_RenderTexture(ren, src, &from, &left);
		if (mr > 0) SDL_RenderTexture(ren, src, &from, &right);
		SDL_SetTextureScaleMode(src, SDL_SCALEMODE_LINEAR);
		SDL_SetRenderTarget(ren, was);
		return wall_tex;
	};
	auto drop_textures = [&] {
		if (wall_tex) { SDL_DestroyTexture(wall_tex); wall_tex = nullptr; }
		for (auto &w : wrapped) SDL_DestroyTexture(w.second);
		wrapped.clear();
		if (cpu_tex) { SDL_DestroyTexture(cpu_tex); cpu_tex = nullptr; }
		shown = nullptr;
		glass.drop();
	};
	auto take_picture = [&] {
		int w = 0, h = 0;
		uint64_t gen = 0;
		if (void *t = b->picture(w, h, gen)) {
			if (gen != wrapped_gen) { for (auto &x : wrapped) SDL_DestroyTexture(x.second); wrapped.clear(); wrapped_gen = gen; }
			SDL_Texture *tex = nullptr;
			for (auto &x : wrapped) if (x.first == t) tex = x.second;
			if (!tex) {
				SDL_PropertiesID pr = SDL_CreateProperties();
				SDL_SetNumberProperty(pr, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, SDL_PIXELFORMAT_ABGR8888);   // (RGBA8 in memory)
				SDL_SetNumberProperty(pr, SDL_PROP_TEXTURE_CREATE_ACCESS_NUMBER, SDL_TEXTUREACCESS_STATIC);
				SDL_SetNumberProperty(pr, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, w);
				SDL_SetNumberProperty(pr, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, h);
				SDL_SetPointerProperty(pr, SDL_PROP_TEXTURE_CREATE_GPU_TEXTURE_POINTER, t);
				tex = SDL_CreateTextureWithProperties(ren, pr);
				SDL_DestroyProperties(pr);
				if (!tex) { fprintf(stderr, "Kids: the GPU's picture as a texture: %s\n", SDL_GetError()); return; }
				SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR);
				SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_NONE);
				wrapped.push_back({ t, tex });
			}
			shown = tex;
		} else if (const std::vector<uint32_t> *px = b->cpu_picture(w, h); px && w > 0 && h > 0) {
			if (!cpu_tex || cpu_w != w || cpu_h != h) {
				if (cpu_tex) SDL_DestroyTexture(cpu_tex);
				cpu_tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
				if (cpu_tex) { SDL_SetTextureScaleMode(cpu_tex, SDL_SCALEMODE_LINEAR); SDL_SetTextureBlendMode(cpu_tex, SDL_BLENDMODE_NONE); }
				cpu_w = w; cpu_h = h;
			}
			if (cpu_tex) SDL_UpdateTexture(cpu_tex, nullptr, px->data(), w * 4);
			shown = cpu_tex;
		}
		if (shown && pic.aspect > 4.0 / 3.0 + 1e-3 && b->wall_screen()) shown = wall_sides(shown);
		else if (shown && pic.aspect > 4.0 / 3.0 + 1e-3 && b->title_screen()) shown = title_sides(shown);
	};

	// ---- the window's state ----
	bool fs_win_on = false, fs_win_max = false;
	SDL_Rect fs_win_was{ 0, 0, 0, 0 };
	auto is_fullscreen = [&] { return fs_win_on || (SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN) != 0; };
	std::function<void()> apply_window_scale;   // (Window size: below)
	auto set_fullscreen = [&](bool on) {   // (main.cpp's: a borderless window over the screen, or the system's own)
		cfg.fullscreen = on; cfg_dirty = true;
		SDL_Rect r;
		if (on && !fs_win_on && fs_borderless() && SDL_GetDisplayBounds(SDL_GetDisplayForWindow(win), &r)) {
			if (SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN) { SDL_SetWindowFullscreen(win, false); SDL_SyncWindow(win); }
			fs_win_max = (SDL_GetWindowFlags(win) & SDL_WINDOW_MAXIMIZED) != 0;
			if (fs_win_max) { SDL_RestoreWindow(win); SDL_SyncWindow(win); }
			SDL_GetWindowPosition(win, &fs_win_was.x, &fs_win_was.y);
			SDL_GetWindowSize(win, &fs_win_was.w, &fs_win_was.h);
			SDL_SetWindowBordered(win, false);
			SDL_SetWindowPosition(win, r.x, r.y);
			SDL_SetWindowSize(win, r.w, r.h + 1);
			fs_win_on = true;
		} else if (!on && fs_win_on) {
			SDL_SetWindowBordered(win, true);
			if (fs_win_was.w > 0) { SDL_SetWindowSize(win, fs_win_was.w, fs_win_was.h); SDL_SetWindowPosition(win, fs_win_was.x, fs_win_was.y); }
			if (fs_win_max) SDL_MaximizeWindow(win);
			fs_win_on = false;
		} else if (!fs_win_on) SDL_SetWindowFullscreen(win, on);
		SDL_SyncWindow(win);
		if (!on && apply_window_scale) apply_window_scale();
	};
	if (cfg.fullscreen && fs_borderless()) { const bool d = cfg_dirty; set_fullscreen(true); cfg_dirty = d; }
	// Fullscreen: F11, Alt+Enter, or F (F only while no player has it as a control), VF2's
	auto fullscreen_key = [&](const SDL_KeyboardEvent &k) {
		if (k.scancode == SDL_SCANCODE_RETURN && (k.mod & SDL_KMOD_ALT)) return true;
		if (k.scancode != SDL_SCANCODE_F || (k.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI))) return false;
		for (const auto &c : cfg.ctl)
			for (int a = 0; a < C_COUNT; a++) if (c.key[a] == SDL_SCANCODE_F || c.key2[a] == SDL_SCANCODE_F) return false;   // (first or second)
		return true;
	};
	auto remember_window = [&] {
		if (fixed_window || is_fullscreen()) return;
		const SDL_WindowFlags fl = SDL_GetWindowFlags(win);
		if (fl & SDL_WINDOW_MINIMIZED) return;
		const bool mx = (fl & SDL_WINDOW_MAXIMIZED) != 0;
		int w = cfg.window_w, h = cfg.window_h, x = cfg.window_x, y = cfg.window_y;
		if (!mx || w <= 0) { SDL_GetWindowSize(win, &w, &h); SDL_GetWindowPosition(win, &x, &y); }
		if (w <= 0 || h <= 0) return;
		if (w == cfg.window_w && h == cfg.window_h && x == cfg.window_x && y == cfg.window_y && mx == cfg.window_max) return;
		cfg.window_w = w; cfg.window_h = h; cfg.window_x = x; cfg.window_y = y; cfg.window_max = mx;
		cfg_dirty = true;
	};
	// The window's title, VF2's: the game, the scale and the shape ("Virtua Fighter Kids  2x  16:9", or Fit's
	// "fit (1.78:1)"); F9's timings over it while on
	char title_base[96] = "Virtua Fighter Kids";
	auto retitle = [&] {
		if (aspect_i) snprintf(title_base, sizeof title_base, "Virtua Fighter Kids  %dx  %s", cfg.scale, ASPECT_NAMES[aspect_i]);
		else snprintf(title_base, sizeof title_base, "Virtua Fighter Kids  %dx  fit (%.2f:1)", cfg.scale, pic.aspect);
		if (!cfg.timings) SDL_SetWindowTitle(win, title_base);
	};
	// a new shape: the picture's (the board's picture side, here) and the game's patches (the machine's)
	auto apply_aspect = [&] {
		const double a = aspect_now();
		if (std::fabs(a - pic.aspect) < 1e-4) return;
		pic.aspect = a;
		retitle();
		b->set_picture(pic);
		board_options o;
		{ std::lock_guard<std::mutex> l(opt_mu); o = opt; }
		o.aspect = a;
		set_options(o);
	};
	// Window size (VF2's): the window a whole multiple of the game's 448 lines high (VF Kids draws 704 x 448; its shape's
	// width, Fit's 4:3's), in its own pixels, as large as the screen's usable area holds. In fullscreen it waits for the
	// window. Resized by hand: Free again.
	constexpr int LINES = 448;
	int win_expect_w = 0, win_expect_h = 0;   // (the window's pixels as Window size made them)
	int win_set_w = 0, win_set_h = 0;         // (and its points)
	bool window_rescale = false;              // (made again after this pass's events)
	auto window_target = [&](int k, int &w, int &h) {
		h = LINES * k;
		// (an even width a step: a Mac's 2x density can't make an odd one)
		w = 2 * int(std::lround(LINES * (ASPECTS[aspect_i] <= 0 ? 4.0 / 3.0 : ASPECTS[aspect_i]) / 2)) * k;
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
	auto set_window_scale = [&](int k) { cfg.window_scale = std::max(k, 0); cfg_dirty = true; apply_window_scale(); };
	apply_window_scale = [&] {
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
		if (ASPECTS[aspect_i] <= 0) apply_aspect();   // (Fit: the picture's shape the window's new one)
	};
	apply_window_scale();   // (the saved Window size from the start; VF2_WINDOW's tests: the size they ask)
	// the log's "render state (why)" line, VF2's: at the start and at each change of what's drawn
	auto log_state = [&](const char *why) {
		int vsync = 0, pw = 0, ph = 0, cw = 0, ch = 0;
		SDL_GetRenderVSync(ren, &vsync);
		SDL_GetWindowSizeInPixels(win, &pw, &ph);
		float hz = 0;
		if (const SDL_DisplayMode *dm = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win))) hz = dm->refresh_rate;
		const bool on_gpu = b->cpu_picture(cw, ch) == nullptr;
		fprintf(stderr, "render state (%s): %dx%s, %s %.2f:1, the picture on the %s, 3D models %s, antialiasing %s, texels %s, smooth motion %s, backdrop %s, "
		        "background filter %s, shadows %s, frame limit %d, screen filter %d, vsync %d, screen %.2f Hz, window %d x %d\n", why, cfg.scale, on_gpu ? "" : " (the CPU's: 2x at most)",
		        aspect_i ? ASPECT_NAMES[aspect_i] : "fit", pic.aspect, on_gpu ? "GPU" : "CPU", pic.use_3d ? "crisp" : "arcade", pic.edge_aa ? "low" : "off",
		        pic.sharp ? "smooth" : "arcade", on_gpu && pic.smooth ? "on" : "off", cfg.backdrop_turns ? "turns" : "arcade", pic.backdrop_filter ? "smooth" : "off", pic.arcade_shadows ? "arcade" : "smooth", cfg.frame_limit, cfg.filter, vsync, hz, pw, ph);
	};
	auto set_scale = [&](int v) { cfg.scale = std::clamp(v, 1, MAX_SCALE); cfg_dirty = true; pic.scale = cfg.scale; b->set_picture(pic); retitle(); log_state("the render scale"); };
	retitle();
	auto set_crisp = [&](bool on) { cfg.crisp_3d = pic.use_3d = on; cfg_dirty = true; b->set_picture(pic); log_state("3D models"); };
	auto set_edge_aa = [&](bool on) { cfg.aa = on ? 0 : 1; pic.edge_aa = on; cfg_dirty = true; b->set_picture(pic); log_state("antialiasing"); };
	auto set_sharp = [&](bool on) { cfg.sharp_texels = pic.sharp = on; cfg_dirty = true; b->set_picture(pic); log_state("texels"); };
	auto set_bg_filter = [&](bool on) { cfg.smooth_bg = pic.backdrop_filter = on; cfg_dirty = true; b->set_picture(pic); log_state("background filter"); };
	auto set_arcade_shadows = [&](bool on) { cfg.arcade_shadows = pic.arcade_shadows = on; cfg_dirty = true; b->set_picture(pic); log_state("shadows"); };
	auto set_smooth = [&](bool on) { cfg.smooth = pic.smooth = on; cfg_dirty = true; b->set_picture(pic); log_state("smooth motion"); };
	auto set_shape = [&](int v) {
		aspect_i = cfg.aspect = (v % N_ASPECTS + N_ASPECTS) % N_ASPECTS; cfg_dirty = true;
		apply_window_scale();   // (Window size: the new shape's width)
		apply_aspect();
		retitle();
		log_state("the picture's shape");
	};
	auto set_backdrop = [&](bool on) {
		cfg.backdrop_turns = on; cfg_dirty = true;
		board_options o;
		{ std::lock_guard<std::mutex> l(opt_mu); o = opt; }
		o.backdrop_turns = on;
		set_options(o);
	};

	// ---- the menu ----
	game_menu menu;
	if (!menu.init(win, ren, s.assets)) fprintf(stderr, "menu: couldn't load assets/ui (the game runs without it)\n");
	menu.set_footer(std::string("Virtua Fighter 2 Recomp ") + VF2_VERSION + (*VF2_DATE ? std::string(" · ") + VF2_DATE : "") + " · Virtua Fighter Kids");
	bool running = true, paused = false, to_vf2 = false;
	auto on_off = [](bool v) { return std::string(v ? tr::ON : tr::OFF); };
	auto wrap = [](int v, int n) { return (v % n + n) % n; };
	auto back_item = [&] { return menu_item{ tr::BACK, tr::BACK_HELP, {}, {}, [&] { menu.pop(); } }; };
	auto listed = [](std::initializer_list<std::string> parts) {
		std::string out;
		for (const std::string &x : parts) if (!x.empty()) out = out.empty() ? x : tr::fill(tr::LIST_PAIR, { { "a", out }, { "b", x } });
		return out;
	};
	auto power_cycle = [&] { menu.close(); paused = false; cycle = true; };
	// (Arcade settings as their page opened, and as changed there: written as the game restarts when the menu closes)
	std::optional<std::vector<int>> arcade_before;
	std::vector<int> arcade_edit;
	bool arcade_style_was = cfg.arcade;   // (Play style as the game started: a change restarts it)
	std::function<void()> menus_relabelled;
	auto language_choice = [&] { tr::choice c; tr::choice_from(cfg.language, c); return c; };
	auto set_language = [&](tr::choice c) {
		cfg.language = tr::choice_key(c);
		cfg_dirty = true;
		tr::set(tr::resolve(c));
		menu.set_language();
		if (menus_relabelled) menus_relabelled();
	};
	// Display, as VF2's: Picture (its shape, the window's size, fullscreen, the frame rate), Quality (the render scale,
	// the 3D models, smooth motion, the backdrop, V-Sync, the frame limit) and Screen filter and colours, each a page of
	// its own with a summary as its value. (Not here: VF2's HUD, 3D renderer, background filter and free camera.)
	auto picture_page = [&] {
		menu_page p{ tr::D_PICTURE, "", {} };
		p.items.push_back({ tr::D_SHAPE, tr::D_SHAPE_HELP,
			[&] { return std::string(aspect_i ? ASPECT_NAMES[aspect_i] : tr::D_SHAPE_FIT.c_str()); },
			[&](int d) { set_shape(aspect_i + d); } });
		p.items.push_back({ tr::D_WINDOW_SIZE, tr::KD_WINDOW_SIZE_HELP,
			[&] {
				if (cfg.window_scale <= 0) return std::string(tr::D_FREE);
				int w, h;
				window_target(cfg.window_scale, w, h);
				return tr::fill(is_fullscreen() ? tr::D_WINDOW_N_IN_WINDOW : tr::D_WINDOW_N, { { "n", std::to_string(cfg.window_scale) }, { "w", std::to_string(w) }, { "h", std::to_string(h) } });
			},
			[&](int d) { set_window_scale(wrap(cfg.window_scale + d, window_scale_most() + 1)); } });
		p.items.push_back({ tr::D_FULLSCREEN, tr::D_FULLSCREEN_HELP,
			[&] { return on_off(is_fullscreen()); }, [&](int) { set_fullscreen(!is_fullscreen()); } });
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
		p.items.push_back({ tr::D_SHOW_FPS, tr::D_SHOW_FPS_HELP,
			[&] { return on_off(cfg.show_fps); }, [&](int) { cfg.show_fps = !cfg.show_fps; cfg_dirty = true; if (!cfg.show_fps) menu.set_fps(""); } });
		p.items.push_back(back_item());
		return p;
	};
	// (the GPU's only: drawn on the CPU, each polygon as VDP1 drew it, a picture each frame)
	auto gpu_picture = [&] { int w = 0, h = 0; return b->cpu_picture(w, h) == nullptr; };
	auto quality_page = [&] {
		menu_page p{ tr::D_QUALITY, "", {} };
		p.items.push_back({ tr::D_SCALE, tr::D_SCALE_HELP,
			[&] { return tr::fill(tr::N_X, { { "n", std::to_string(cfg.scale) } }); },
			[&](int d) { set_scale(std::clamp(cfg.scale + d, 1, MAX_SCALE)); } });
		p.items.push_back({ tr::KD_3D, tr::KD_3D_HELP,
			[&] { return gpu_picture() ? std::string(cfg.crisp_3d ? tr::KD_3D_CRISP : tr::D_BACKDROP_ARCADE) : std::string(tr::D_NOT_WITH_RENDERER); },
			[&](int) { set_crisp(!cfg.crisp_3d); } });
		p.items.push_back({ tr::D_AA, tr::KD_AA_HELP,
			[&] { return gpu_picture() ? std::string(cfg.aa == 0 ? tr::D_AA_LOW : tr::OFF) : std::string(tr::D_NOT_WITH_RENDERER); },
			[&](int) { set_edge_aa(cfg.aa != 0); } });
		p.items.push_back({ tr::D_RENDERER, tr::D_RENDERER_HELP,
			[&] {
				const tr::text names[] = { tr::R3D_CPU, tr::R3D_GPU, tr::AUTO };
				if (gpu_crashed) return std::string(tr::D_R3D_CRASHED);
				if (gpu_retry || cfg.renderer3d != r3d) return tr::fill(tr::D_R3D_NEXT_START, { { "what", names[std::clamp(cfg.renderer3d, 0, 2)] } });
				if (r3d == R3D_AUTO) return tr::fill(tr::AUTO_IS, { { "what", gpu_picture() ? tr::R3D_GPU : tr::R3D_CPU } });
				if (r3d == R3D_GPU && !gpu_picture()) return std::string(gpu_failed ? tr::D_R3D_FAILED : tr::D_R3D_NO_GPU);
				return std::string(names[r3d]);
			},
			[&](int d) {
				// (after a crashed start the first press only tries the GPU again, the setting kept, as VF2's)
				if (!gpu_crashed) {
					static const int ORDER[] = { R3D_AUTO, R3D_CPU, R3D_GPU };
					int i = 0;
					while (i < 2 && ORDER[i] != cfg.renderer3d) i++;
					cfg.renderer3d = ORDER[wrap(i + d, 3)];
				} else gpu_retry = true;
				cfg_dirty = true;
				SDL_RemovePath(marker.c_str());   // (the player's choice: the GPU tried again from the next start)
				gpu_crashed = false;
				menu.toast("");   // (its advice followed: the notice taken down)
				fprintf(stderr, "Display > 3D renderer: %s from the next start\n", cfg.renderer3d == R3D_CPU ? "CPU" : cfg.renderer3d == R3D_GPU ? "GPU" : "Auto");
			} });
		p.items.push_back({ tr::KD_TEXELS, tr::KD_TEXELS_HELP,
			[&] { return gpu_picture() ? std::string(cfg.sharp_texels ? tr::D_SMOOTH : tr::D_BACKDROP_ARCADE) : std::string(tr::D_NOT_WITH_RENDERER); },
			[&](int) { set_sharp(!cfg.sharp_texels); } });
		p.items.push_back({ tr::D_BG_FILTER, tr::D_BG_FILTER_HELP,   // (VF2's row, its place: before Smooth motion)
			[&] { return gpu_picture() ? std::string(cfg.smooth_bg ? tr::D_SMOOTH : tr::OFF) : std::string(tr::D_NOT_WITH_RENDERER); },
			[&](int) { set_bg_filter(!cfg.smooth_bg); } });
		p.items.push_back({ tr::D_SHADOWS, tr::D_SHADOWS_HELP,   // (VF1's row and place: after the background filter)
			[&] { return gpu_picture() ? std::string(cfg.arcade_shadows ? tr::D_SHADOWS_ARCADE : tr::D_SMOOTH) : std::string(tr::D_NOT_WITH_RENDERER); },
			[&](int) { set_arcade_shadows(!cfg.arcade_shadows); } });
		p.items.push_back({ tr::D_SMOOTH_MOTION, tr::KD_SMOOTH_HELP,
			[&] { return gpu_picture() ? on_off(cfg.smooth) : std::string(tr::D_NOT_WITH_RENDERER); },
			[&](int) { set_smooth(!cfg.smooth); } });
		p.items.push_back({ tr::D_BACKDROP, tr::D_BACKDROP_HELP,
			[&] { return std::string(cfg.backdrop_turns ? tr::D_BACKDROP_CAMERA : tr::D_BACKDROP_ARCADE); },
			[&](int) { set_backdrop(!cfg.backdrop_turns); } });
		p.items.push_back({ tr::D_VSYNC, tr::D_VSYNC_HELP,
			[&] { return on_off(cfg.vsync); },
			[&](int) { cfg.vsync = !cfg.vsync; cfg_dirty = true; SDL_SetRenderVSync(ren, cfg.vsync ? 1 : 0); } });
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
		p.items.push_back(back_item());
		return p;
	};
	auto screen_page = [&] {   // (VF2's)
		menu_page p{ tr::D_SCREEN, "", {} };
		p.items.push_back({ tr::D_SCREEN_FILTER, tr::D_SCREEN_FILTER_HELP,
			[&] { const tr::text names[] = { tr::OFF, tr::D_SCANLINES, tr::D_CRT }; return std::string(names[cfg.filter]); },
			[&](int d) { cfg.filter = wrap(cfg.filter + d, 3); cfg_dirty = true; } });
		p.items.push_back({ tr::D_CRT_COLOURS, tr::D_CRT_COLOURS_HELP,
			[&] {
				const tr::text names[] = { tr::OFF, tr::CRT_SEGA, tr::CRT_SONY, tr::CRT_NTSC_JP, tr::CRT_NTSC_US, tr::CRT_PAL };
				static_assert(sizeof names / sizeof names[0] == crt::N_PRESETS, "a name for each of crt::PRESETS");
				return std::string(names[cfg.crt_colours]);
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
	auto display_page = [&] {
		menu_page p{ tr::P_DISPLAY, "", {} };
		p.items.push_back({ tr::D_PICTURE,
			listed({ tr::D_SHAPE, tr::D_WINDOW_SIZE, tr::D_FULLSCREEN,
#ifdef _WIN32
				tr::D_FS_MODE,
#endif
				tr::D_SHOW_FPS }),
			[&] {
				return listed({ std::string(aspect_i ? ASPECT_NAMES[aspect_i] : tr::D_SUM_FIT.c_str()),
				                is_fullscreen() ? std::string(tr::D_FULLSCREEN)
				                : cfg.window_scale > 0 ? tr::fill(tr::D_SUM_WINDOW_N, { { "n", std::to_string(cfg.window_scale) } }) : std::string(tr::D_SUM_WINDOW) });
			},
			{}, [&] { menu.push(picture_page()); } });
		p.items.push_back({ tr::D_QUALITY, listed({ tr::D_SCALE, tr::KD_3D, tr::D_AA, tr::D_RENDERER, tr::KD_TEXELS, tr::D_BG_FILTER, tr::D_SHADOWS, tr::D_SMOOTH_MOTION, tr::D_BACKDROP, tr::D_VSYNC, tr::D_FRAME_LIMIT }),
			[&] {
				return listed({ tr::fill(tr::N_X, { { "n", std::to_string(cfg.scale) } }), gpu_picture() && cfg.crisp_3d ? std::string(tr::KD_3D_CRISP) : std::string(),
				                gpu_picture() && cfg.aa == 0 ? tr::fill(tr::D_SUM_AA, { { "n", std::string(tr::D_AA_LOW) } }) : std::string(),
				                gpu_picture() && cfg.smooth ? std::string(tr::D_SMOOTH_MOTION) : std::string(),
				                std::string(gpu_picture() ? tr::R3D_GPU : tr::R3D_CPU) });
			}, {}, [&] { menu.push(quality_page()); } });
		// Screen filter and colours: the filter, and the CRT colours if on ("Scanlines", "Off, CRT colours")
		p.items.push_back({ tr::D_SCREEN, listed({ tr::D_SCREEN_FILTER, tr::D_CRT_COLOURS, tr::D_BRIGHTNESS, tr::D_GAMMA }),
			[&] {
				const tr::text names[] = { tr::OFF, tr::D_SCANLINES, tr::D_CRT };
				return listed({ std::string(names[cfg.filter]), cfg.crt_colours ? std::string(tr::D_CRT_COLOURS) : std::string() });
			}, {}, [&] { menu.push(screen_page()); } });
		p.items.push_back(back_item());
		return p;
	};
	auto sound_page = [&] {
		menu_page p{ tr::P_SOUND, "", {} };
		p.items.push_back({ tr::S_VOLUME, tr::S_VOLUME_HELP,
			[&] { return tr::fill(tr::N_PERCENT, { { "n", std::to_string(cfg.volume) } }); },
			[&](int d) {
				cfg.volume = std::clamp(cfg.volume + 10 * d, 0, 100); cfg_dirty = true;
				level = KIDS_LEVEL * cfg.volume / 100.0f;
			} });
		// Music and Effects, VF2's rows: each voice tagged as the sound program starts it and scaled by its group in the
		// board's SCSP, VF2's effects leveller with them (stv::board::set_volumes); the overall level and limiter after
		p.items.push_back({ tr::S_MUSIC, tr::S_MUSIC_HELP,
			[&] { return tr::fill(tr::N_PERCENT, { { "n", std::to_string(cfg.music) } }); },
			[&](int d) {
				cfg.music = std::clamp(cfg.music + 10 * d, 0, 100); cfg_dirty = true;
				b->set_volumes(cfg.music / 100.0f, cfg.effects / 100.0f);
			} });
		p.items.push_back({ tr::S_EFFECTS, tr::S_EFFECTS_HELP,
			[&] { return tr::fill(tr::N_PERCENT, { { "n", std::to_string(cfg.effects) } }); },
			[&](int d) {
				cfg.effects = std::clamp(cfg.effects + 10 * d, 0, 100); cfg_dirty = true;
				b->set_volumes(cfg.music / 100.0f, cfg.effects / 100.0f);
			} });
		p.items.push_back(back_item());
		return p;
	};
	// Arcade settings, as VF2's page: the ST-V's own test menu (on a pad, Down moves and Start selects while it's up)
	// Arcade settings, as VF2's page: the game's own (the test menu's GAME ASSIGNMENTS) and the BIOS's demo sound, read
	// from the board as the page opens and written into the EEPROM as the game restarts when the menu closes (the game
	// reads them at its start); then the ST-V's own test menu (on a pad, Down moves and Start selects while it's up)
	auto arcade_page = [&] {
		if (!arcade_before) { arcade_before = b->arcade_values(); arcade_edit = *arcade_before; }
		menu_page p{ tr::P_ARCADE, "", {} };
		auto choice = [&](tr::text label, tr::text help, int k, int n, std::function<std::string(int)> name) {
			p.items.push_back({ label, help,
				[&, k, name] { return arcade_edit.size() == size_t(KS_COUNT) ? name(arcade_edit[k]) : std::string("-"); },
				[&, k, n](int d) { if (arcade_edit.size() == size_t(KS_COUNT)) arcade_edit[k] = std::clamp(arcade_edit[k] + d, 0, n - 1); } });
		};
		static const tr::text DIFFICULTY[] = { tr::A_EASY, tr::A_NORMAL, tr::A_HARD };
		static const tr::text RING[] = { tr::A_RING_SMALL, tr::A_RING_MEDIUM, tr::A_RING_LARGE, tr::A_RING_XL };
		static const char *const LIFE[] = { "120", "160", "200", "240" };
		static const char *const TIME[] = { "10", "20", "30", "60" };
		choice(tr::A_DIFFICULTY, tr::KD_DIFFICULTY_HELP, KS_DIFFICULTY, 3, [](int v) { return std::string(DIFFICULTY[v]); });
		choice(tr::A_RING, tr::KD_RING_HELP, KS_RING, 4, [](int v) { return std::string(RING[v]); });
		choice(tr::A_ROUNDS_CPU, tr::A_ROUNDS_CPU_HELP, KS_ROUNDS_CPU, 5, [](int v) { return std::to_string(v + 1); });
		choice(tr::A_ROUNDS_VS, tr::KD_ROUNDS_VS_HELP, KS_ROUNDS_VS, 5, [](int v) { return std::to_string(v + 1); });
		choice(tr::KD_LIFE_CPU, tr::KD_LIFE_HELP, KS_COM_LIFE, 4, [](int v) { return std::string(LIFE[v]); });
		choice(tr::KD_LIFE_VS, tr::KD_LIFE_HELP, KS_VS_LIFE, 4, [](int v) { return std::string(LIFE[v]); });
		choice(tr::KD_TIME, tr::KD_TIME_HELP, KS_TIME, 4, [](int v) { return std::string(TIME[v]); });
		choice(tr::KD_RANKING, tr::KD_RANKING_HELP, KS_RANKING, 2, [&](int v) { return on_off(v); });
		choice(tr::A_DEMO_SOUND, tr::A_DEMO_SOUND_HELP, KS_DEMO_SOUND, 2, [&](int v) { return on_off(v); });
		p.items.push_back({ tr::A_SERVICE, tr::A_SERVICE_HELP, {}, {}, [&] { menu.close(); cab.test_taps++; } });
		p.items.push_back(back_item());
		return p;
	};
	// Cheats, as VF2's: Fight switches, a page of its own (Infinite energy, One-hit KO, No time limit, Ring), each written
	// into the fight's work RAM at each frame (machine/cheats.h), none restarting the game. (No secret characters: none
	// was found on the arcade game, docs/cheats.md in the ST-V repo.)
	auto fight_options = [&] {
		board_options o;
		{ std::lock_guard<std::mutex> l(opt_mu); o = opt; }
		o.infinite = cfg.infinite_energy;
		o.one_hit = cfg.one_hit_ko;
		o.no_time = cfg.no_time_limit;
		o.ring = cfg.kids_ring_cheat;
		set_options(o);
	};
	auto fight_page = [&] {
		menu_page p{ tr::C_FIGHT_SWITCHES, "", {} };
		static const tr::text WHO[] = { tr::OFF, tr::P_PLAYER_1, tr::P_PLAYER_2, tr::C_BOTH };
		p.items.push_back({ tr::C_INFINITE, tr::C_INFINITE_HELP,
			[&] { return std::string(WHO[cfg.infinite_energy & 3]); },
			[&](int d) { cfg.infinite_energy = wrap(cfg.infinite_energy + d, 4); cfg_dirty = true; fight_options(); } });
		p.items.push_back({ tr::C_ONE_HIT, tr::C_ONE_HIT_HELP,
			[&] { return on_off(cfg.one_hit_ko); },
			[&](int) { cfg.one_hit_ko = !cfg.one_hit_ko; cfg_dirty = true; fight_options(); } });
		p.items.push_back({ tr::C_NO_TIME, tr::C_NO_TIME_HELP,
			[&] { return on_off(cfg.no_time_limit); },
			[&](int) { cfg.no_time_limit = !cfg.no_time_limit; cfg_dirty = true; fight_options(); } });
		static const tr::text RING[] = { tr::C_RING_NORMAL, tr::C_RING_TINY, tr::C_RING_HUGE };
		p.items.push_back({ tr::C_RING, tr::C_RING_HELP,
			[&] { return std::string(RING[std::clamp(cfg.kids_ring_cheat, 0, 2)]); },
			[&](int d) { cfg.kids_ring_cheat = wrap(cfg.kids_ring_cheat + d, 3); cfg_dirty = true; fight_options(); } });
		p.items.push_back(back_item());
		return p;
	};
	auto cheats_page = [&] {
		menu_page p{ tr::P_CHEATS, "", {} };
		menu_item h{ tr::C_FIGHT_HEAD, "", {}, {}, {}, true };
		h.heading = true;
		p.items.push_back(h);
		p.items.push_back({ tr::C_FIGHT_SWITCHES, listed({ tr::C_INFINITE, tr::C_ONE_HIT, tr::C_NO_TIME, tr::C_RING }),
			[&] { return on_off(cfg.infinite_energy || cfg.one_hit_ko || cfg.no_time_limit || cfg.kids_ring_cheat); },
			{}, [&] { menu.push(fight_page()); } });
		p.items.push_back(back_item());
		return p;
	};
	auto game_page = [&] {
		menu_page p{ tr::P_GAME, "", {} };
		p.items.push_back({ tr::G_LANGUAGE, tr::G_LANGUAGE_HELP,
			[&] {
				const tr::choice c = language_choice();
				return c.automatic() ? tr::fill(tr::LANG_AUTO_IS, { { "lang", tr::info(tr::system()).name } }) : tr::choice_name(c);
			},
			[&](int d) { set_language(tr::step(language_choice(), d)); } });
		p.items.push_back({ tr::G_PLAY_STYLE, tr::G_PLAY_STYLE_HELP,
			[&] { return std::string(cfg.arcade ? tr::G_ARCADE : tr::G_PC); },
			[&](int) { cfg.arcade = !cfg.arcade; cfg_dirty = true; } });   // (as the menu closes: the game restarts in it)
		if (b->has_regions())   // (both regions' BIOSes in the player's zips; applied as the menu closes: the game restarts)
			p.items.push_back({ tr::G_REGION, tr::G_REGION_HELP,
				[&] {
					const tr::text at = region_japan() ? tr::REGION_JAPAN : tr::REGION_USA;
					return cfg.kids_region == 0 ? tr::fill(tr::AUTO_IS, { { "what", std::string(at) } }) : std::string(at);
				},
				[&](int d) { cfg.kids_region = (cfg.kids_region + d + 3) % 3; cfg_dirty = true; } });
		p.items.push_back({ tr::G_RESET, tr::G_RESET_HELP, {}, {}, power_cycle });
		// (log.txt is the program's, read before either game starts: VF2's settings.ini holds it)
		auto toggle_log = [&] { cfg.log = !cfg.log; cfg_dirty = true; };   // (saved as the menu closes, as every row)
		p.items.push_back({ tr::G_LOG, tr::G_LOG_HELP, [&] { return on_off(cfg.log); }, [toggle_log](int) { toggle_log(); } });
		// Version: back to Virtua Fighter 2, asked first (the program starts again), as VF2's own row
		auto ask = [&] {
			menu_page q{ tr::fill(tr::G_SWITCH_Q, { { "game", "Virtua Fighter 2" } }), "", {} };
			q.items.push_back({ tr::G_SWITCH_RESTART, tr::fill(tr::G_SWITCH_RESTART_HELP, { { "game", "Virtua Fighter 2" } }), {}, {},
				[&] { fprintf(stderr, "Game > Version: Virtua Fighter 2, the game starts again\n"); to_vf2 = true; running = false; } });
			q.items.push_back({ tr::CANCEL, tr::fill(tr::G_STAY_IN, { { "game", "Virtua Fighter Kids" } }), {}, {}, [&] { menu.pop(); } });
			q.start = 1;   // (Cancel: a press too many changes nothing)
			menu.push(q);
		};
		p.items.push_back({ tr::G_VERSION, tr::G_VERSION_HELP, [] { return std::string("Virtua Fighter Kids"); }, [ask](int) { ask(); }, ask });
		p.items.push_back(back_item());
		return p;
	};
	// ---- Controls: each player's pad, keys (two of each, and the button combinations), pad buttons (two of each), Set up
	// buttons and Swap pads, as VF2's ----
	auto key_name = [](SDL_Scancode k) { return std::string(k ? SDL_GetScancodeName(k) : "-"); };
	auto control_name = [](int a) -> std::string {
		static const tr::text names[C_COUNT] = { tr::CTL_UP, tr::CTL_DOWN, tr::CTL_LEFT, tr::CTL_RIGHT, tr::CTL_GUARD, tr::CTL_PUNCH, tr::CTL_KICK,
			tr::CTL_GUARD_PUNCH, tr::CTL_PUNCH_KICK, tr::CTL_GUARD_KICK, tr::CTL_ALL_THREE, tr::CTL_START, tr::CTL_COIN, tr::CTL_MENU };
		return a >= 0 && a < C_COUNT ? std::string(names[a]) : std::string();
	};
	auto pad_label = [](int code) -> std::string {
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
	auto pad_name = [&](int p) {
		const std::string &c = cfg.ctl[p].pad_choice;
		const char *nm = pads[p] ? SDL_GetGamepadName(pads[p]) : nullptr;
		std::string now = pads[p] ? (nm && *nm ? nm : tr::CTL_GAMEPAD.c_str()) : "";
		if (c == "none") return std::string(tr::CTL_NONE);
		if (c == "auto") return now.empty() ? std::string(tr::CTL_ANY_PAD_NONE) : tr::fill(tr::CTL_ANY_PAD, { { "pad", now } });
		return now.empty() ? std::string(tr::CTL_CHOSEN_PAD_GONE) : now;
	};
	auto cycle_pad = [&](int p, int d) {
		std::vector<std::string> opts = { "auto" };
		int n = 0;
		SDL_JoystickID *ids = SDL_GetGamepads(&n);
		for (int i = 0; i < n; i++) opts.push_back(guid_of(ids[i]));
		SDL_free(ids);
		opts.push_back("none");
		auto it = std::find(opts.begin(), opts.end(), cfg.ctl[p].pad_choice);
		const int i = it == opts.end() ? 0 : int(it - opts.begin());
		cfg.ctl[p].pad_choice = opts[wrap(i + d, int(opts.size()))];
		if (cfg.ctl[p].pad_choice != "auto" && cfg.ctl[p].pad_choice != "none" && cfg.ctl[1 - p].pad_choice == cfg.ctl[p].pad_choice)
			cfg.ctl[1 - p].pad_choice = "auto";
		cfg_dirty = true;
		open_pads();
	};
	auto key_of = [&](int p, int slot, int a) -> SDL_Scancode & { return slot ? cfg.ctl[p].key2[a] : cfg.ctl[p].key[a]; };
	auto pad_of = [&](int p, int slot, int a) -> int & { return slot ? cfg.ctl[p].pad2[a] : cfg.ctl[p].pad[a]; };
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
							static const SDL_Scancode RESERVED[] = { SDL_SCANCODE_P, SDL_SCANCODE_TAB, SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_F5,
								SDL_SCANCODE_F6, SDL_SCANCODE_F9, SDL_SCANCODE_F11, SDL_SCANCODE_F12, SDL_SCANCODE_5, SDL_SCANCODE_6, SDL_SCANCODE_9 };
							for (SDL_Scancode r : RESERVED) if (k == r) return false;
							if (k) for (auto &c : cfg.ctl) { for (auto &x : c.key) if (x == k) x = SDL_SCANCODE_UNKNOWN; for (auto &x : c.key2) if (x == k) x = SDL_SCANCODE_UNKNOWN; }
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
								if (e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK && (a < C_COIN || slot)) return true;   // (View is the menu's)
								code = e.gbutton.button;
							} else if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && e.gaxis.value > 16000 &&
									   (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER))
								code = e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? PAD_LT : PAD_RT;
							else return false;
							for (int k = C_GUARD; k < C_COUNT; k++) { if (cfg.ctl[p].pad[k] == code) cfg.ctl[p].pad[k] = PAD_NONE; if (cfg.ctl[p].pad2[k] == code) cfg.ctl[p].pad2[k] = PAD_NONE; }
							pad_of(p, slot, a) = code;
							cfg_dirty = true;
							return true;
						});
				}, false, [&, p, slot, a] { pad_of(p, slot, a) = PAD_NONE; cfg_dirty = true; } });
		pg.items.push_back(back_item());
		return pg;
	};
	// Set up buttons (host_common.h's pad_setup, VF2's): each of the game's controls asked for in turn, a mapping made of
	// them for the pad's GUID, kept in Kids' settings.ini
	pad_setup setup{ menu, cfg, cfg_dirty, pads };
	auto player_page = [&](int p) {   // (VF2's rows, in its order)
		menu_page pg{ p ? tr::P_PLAYER_2 : tr::P_PLAYER_1, "", {} };
		pg.items.push_back({ tr::CTL_PAD, tr::CTL_PAD_HELP, [&, p] { return pad_name(p); }, [&, p](int d) { cycle_pad(p, d); } });
		pg.items.push_back({ tr::CTL_KEYBOARD, tr::CTL_KEYBOARD_HELP, {}, {}, [&, p] { menu.push(keys_page(p, 0, false)); } });
		pg.items.push_back({ tr::CTL_KEYBOARD2, tr::CTL_KEYBOARD2_HELP, {}, {}, [&, p] { menu.push(keys_page(p, 1, false)); } });
		pg.items.push_back({ tr::CTL_PAD_BUTTONS, tr::CTL_PAD_BUTTONS_HELP, {}, {}, [&, p] { menu.push(pad_buttons_page(p, 0)); } });
		pg.items.push_back({ tr::CTL_PAD_BUTTONS2, tr::CTL_PAD_BUTTONS2_HELP, {}, {}, [&, p] { menu.push(pad_buttons_page(p, 1)); } });
		pg.items.push_back({ tr::CTL_SETUP, tr::CTL_SETUP_HELP, {}, {}, [&, p] { setup.start(p); } });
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
		pg.items.push_back({ tr::P_PLAYER_1, tr::CTL_P1_HELP, [&] { return pad_name(0); }, {}, [&] { menu.push(player_page(0)); } });
		pg.items.push_back({ tr::P_PLAYER_2, tr::CTL_P2_HELP, [&] { return pad_name(1); }, {}, [&] { menu.push(player_page(1)); } });
		pg.items.push_back({ tr::CTL_SWAP, tr::CTL_SWAP_HELP, {}, {},
			[&] {
				auto choice = [&](int q) { return pads[q] ? guid_of(SDL_GetGamepadID(pads[q])) : std::string("none"); };
				std::string a = choice(0), c = choice(1);
				if (a == c) {          // alike (same model, Steam Input): swap who holds which
					pads_swapped = !pads_swapped;
					std::swap(pads[0], pads[1]); seats.swap();
					return;
				}
				cfg.ctl[0].pad_choice = c;
				cfg.ctl[1].pad_choice = a;
				cfg_dirty = true;
				open_pads();
			} });
		pg.items.push_back(back_item());
		return pg;
	};
	auto main_page = [&] {
		menu_page p{ "", "", {} };
		p.items.push_back({ tr::M_RESUME, tr::M_RESUME_HELP, {}, {}, [&] { menu.close(); } });
		p.items.push_back({ tr::P_DISPLAY, tr::KD_DISPLAY_HELP, {}, {}, [&] { menu.push(display_page()); } });
		p.items.push_back({ tr::P_SOUND, tr::M_SOUND_HELP, {}, {}, [&] { menu.push(sound_page()); } });
		p.items.push_back({ tr::P_GAME, tr::M_GAME_HELP, {}, {}, [&] { menu.push(game_page()); } });
		p.items.push_back({ tr::M_ARCADE, tr::KD_ARCADE_HELP, {}, {}, [&] { menu.push(arcade_page()); } });
		p.items.push_back({ tr::P_CONTROLS, tr::M_CONTROLS_HELP, {}, {}, [&] { menu.push(controls_page()); } });
		p.items.push_back({ tr::P_CHEATS, tr::KD_CHEATS_HELP, {}, {}, [&] { menu.push(cheats_page()); } });
		p.items.push_back({ tr::M_QUIT, tr::M_QUIT_HELP, {}, {}, [&] {   // (asked first, Back selected: the menu wraps, so one Up from Resume is Quit)
			menu.push(menu_page{ tr::M_QUIT, "", { back_item(), { tr::M_QUIT, tr::M_QUIT_HELP, {}, {}, [&] { fprintf(stderr, "%s: quit from the menu\n", "Kids"); running = false; } } } });
		} });
		return p;
	};
	menus_relabelled = [&] {   // (Game > Language: the menus made again in it, Language selected)
		const int row = menu.selected();
		menu.set_title(tr::TITLE_PAUSED);
		menu.open(main_page());
		menu.select_row(3);
		menu.push(game_page());
		menu.select_row(row);
	};
	auto open_menu = [&] { menu.set_title(tr::TITLE_PAUSED); if (menu.ready() && !menu.is_open()) menu.open(main_page()); };

	// ---- testing ----
	std::vector<std::string> test_keys;
	if (const char *k = getenv("VF2_MENU_KEYS"))
		for (std::string t, all = std::string(k) + ","; !all.empty(); all.erase(0, all.find(',') + 1))
			if (!(t = all.substr(0, all.find(','))).empty()) test_keys.push_back(t);
	std::vector<std::pair<uint64_t, std::string>> shots;   // (VF2_KIDS_SHOT_AT=f:file.png,f:file.png...)
	if (const char *sa = getenv("VF2_KIDS_SHOT_AT"))
		for (std::string all = std::string(sa) + ","; !all.empty(); all.erase(0, all.find(',') + 1)) {
			const std::string t = all.substr(0, all.find(','));
			if (const size_t c = t.find(':'); c != std::string::npos) shots.push_back({ strtoull(t.c_str(), nullptr, 10), t.substr(c + 1) });
		}
	for (const auto &[f, name] : script.shots) shots.push_back({ f, "build/kids_" + name + ".png" });   // (VF2_SCRIPT's shots)
	std::stable_sort(shots.begin(), shots.end(), [](const auto &x, const auto &y) { return x.first < y.first; });
	std::vector<std::pair<int64_t, std::string>> window_shots;   // (VF2_WINDOW_SHOT_AT=pass:file.png,...: the window, menu and all)
	if (const char *sa = getenv("VF2_WINDOW_SHOT_AT"))
		for (std::string all = std::string(sa) + ","; !all.empty(); all.erase(0, all.find(',') + 1)) {
			const std::string t = all.substr(0, all.find(','));
			if (const size_t c = t.find(':'); c != std::string::npos)   // ("fN:file.png": at game frame N instead, kept as -N)
				window_shots.push_back({ t[0] == 'f' ? -strtoll(t.c_str() + 1, nullptr, 10) : strtoll(t.c_str(), nullptr, 10), t.substr(c + 1) });
		}
	static const bool fps_log = getenv("VF2_KIDS_FPS") != nullptr || getenv("VF2_PACE_LOG") != nullptr;   // (VF2's name too)
	FILE *trace = getenv("VF2_KIDS_TRACE") ? fopen(getenv("VF2_KIDS_TRACE"), "w") : nullptr;
	if (trace) fprintf(trace, "# pass present_ms show_at_ms frames_run kind note\n");
	// smooth motion: the moment the next picture is shown, the next refresh of the screen after this present (the
	// refreshes' own times, a refresh apart, not when the loop got round to them: as the ST-V repo's player)
	double refresh = 1.0 / 60, refresh_t = 0, show_at = now_s();
	bool check_asked = false, check_done = false;   // (the GPU's start-up check: below)
	double cap = 60, budget = 1;                     // (Display > Frame limit's: below)
	uint64_t budget_t = SDL_GetTicksNS(), vsync_t = 0;
	bool vsync_on = cfg.vsync;
	const double trace_t0 = now_s();

	// ---- the loop ----
	int dummy_w = 0, dummy_h = 0;
	fprintf(stderr, "Kids: %dx, %s, renderer %s, backdrop %s, 3D models %s, smooth motion %s, antialiasing %s, texels %s\n", cfg.scale, aspect_i ? ASPECT_NAMES[aspect_i] : "fit",
	        SDL_GetRendererName(ren), cfg.backdrop_turns ? "turns with the camera" : "as the arcade",
	        cfg.crisp_3d ? "crisp (their own 3D)" : "as the arcade's VDP1", cfg.smooth && b->cpu_picture(dummy_w, dummy_h) == nullptr ? "on (a picture each refresh)" : "off",
	        cfg.aa == 0 ? "low (edges smoothed after drawing)" : "off", cfg.sharp_texels ? "smooth edges" : "as the arcade's");
	log_state("the start");
	int64_t pass = 0;
	uint64_t pictures = 0, pictures0 = 0;
	double fps_t = now_s(), title_t = now_s();
	uint64_t title_pictures = 0;
	bool window_moved = false;
	uint64_t next_save = SDL_GetTicksNS() + 60000000000ull;
	while (running) {
		pass++;
		if (pass >= 30 && (pass - 30) % 6 == 0 && size_t((pass - 30) / 6) < test_keys.size()) {
			static const std::map<std::string, SDL_Scancode> names = {
				{ "esc", SDL_SCANCODE_ESCAPE }, { "up", SDL_SCANCODE_UP }, { "down", SDL_SCANCODE_DOWN },
				{ "left", SDL_SCANCODE_LEFT }, { "right", SDL_SCANCODE_RIGHT }, { "enter", SDL_SCANCODE_RETURN } };
			const std::string &name = test_keys[(pass - 30) / 6];
			auto it = names.find(name);
			const SDL_Scancode sc = it != names.end() ? it->second : SDL_GetScancodeFromName(name.c_str());
			if (sc != SDL_SCANCODE_UNKNOWN) {
				SDL_Event k{};
				k.type = SDL_EVENT_KEY_DOWN;
				k.key.scancode = sc;
				k.key.key = SDL_GetKeyFromScancode(sc, SDL_KMOD_NONE, true);
				k.key.down = true;
				SDL_PushEvent(&k);
			}
		}
		if (test_pad) {
			bool down[SDL_GAMEPAD_BUTTON_COUNT] = {};
			const uint64_t f = frames_done;
			for (const pad_press &t : pad_presses) down[t.b] |= t.pass ? uint64_t(pass) >= t.at && uint64_t(pass) < t.at + 4 : f >= t.at && f < t.at + 8;
			for (int k = 0; k < SDL_GAMEPAD_BUTTON_COUNT; k++) SDL_SetJoystickVirtualButton(test_pad, k, down[k]);
		}
		if (window_moved) { window_moved = false; remember_window(); }
		if (window_rescale) { window_rescale = false; apply_window_scale(); menu.refresh(); }   // (the last pass's events asked)
		const bool menu_was_open = menu.is_open();
		SDL_Event e;
		while (SDL_PollEvent(&e)) {
			if (e.type == SDL_EVENT_QUIT) { fprintf(stderr, "Kids: the window was closed (quit event)\n"); running = false; }
			if (e.type == SDL_EVENT_WINDOW_MOVED || e.type == SDL_EVENT_WINDOW_RESIZED || e.type == SDL_EVENT_WINDOW_MAXIMIZED || e.type == SDL_EVENT_WINDOW_RESTORED)
				window_moved = true;
			if ((e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN || e.type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN) && !fs_win_on &&
				cfg.fullscreen != (e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN)) { cfg.fullscreen = e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN; cfg_dirty = true; }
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
			seat_pressed(e);
			if (e.type == SDL_EVENT_JOYSTICK_ADDED) give_unknown_sticks();
			else if (e.type == SDL_EVENT_RENDER_DEVICE_RESET) { drop_textures(); crt_paint.lost(); }   // (made again as they're shown)   // (made again as they're shown)
			else if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && menu.is_open() && !menu.capturing()
					 && (e.key.scancode == SDL_SCANCODE_F11 || (e.key.scancode == SDL_SCANCODE_RETURN && (e.key.mod & SDL_KMOD_ALT))))
				set_fullscreen(!is_fullscreen());
			else if (menu.handle_event(e)) continue;
			else if (e.type == SDL_EVENT_GAMEPAD_ADDED || e.type == SDL_EVENT_GAMEPAD_REMOVED) open_pads(false);
			else if (e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED && ASPECTS[aspect_i] <= 0) apply_aspect();
			else if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
				const SDL_Scancode k = e.key.scancode;
				if (k == SDL_SCANCODE_ESCAPE) open_menu();
				else if (k == SDL_SCANCODE_P) paused = !paused;
				else if (k == SDL_SCANCODE_F3) power_cycle();
				else if (k == SDL_SCANCODE_F5) set_scale(cfg.scale % MAX_SCALE + 1);
				else if (k == SDL_SCANCODE_F6) set_shape(aspect_i + 1);
				else if (k == SDL_SCANCODE_F9) { cfg.timings = !cfg.timings; cfg_dirty = true; if (!cfg.timings) retitle(); }   // (F9: the timings, VF2's)
				else if (k == SDL_SCANCODE_F11 || fullscreen_key(e.key)) set_fullscreen(!is_fullscreen());
				else if (k == SDL_SCANCODE_F12) {   // the picture as drawn, into Screenshots in the data folder (numbered)
					int w = 0, h = 0;
					const std::vector<uint32_t> px = b->read_picture(w, h);
					const std::string shots = s.data + "/Screenshots";
					fs::create_directories(shots, ec);
					static int shot = 0;
					char name[64];
					do snprintf(name, sizeof name, "/vfkids_%04d.png", ++shot);   // (past 9999: five digits, vfkids_10000.png)
					while (fs::exists(shots + name, ec) && shot < 99999);
					if (fs::exists(shots + name, ec)) {   // (no name free: none taken, none written over)
						shot = 0;
						fprintf(stderr, "screenshot: not taken: no free name left in %s (vfkids_0001.png to vfkids_99999.png there)\n", shots.c_str());
					} else if (w > 0 && write_png((shots + name).c_str(), px.data(), w, h)) fprintf(stderr, "saved %s%s (%dx%d)\n", shots.c_str(), name, w, h);
				}
			}
		}
		setup.poll();   // (Controls > Set up buttons, while it's on: the pad's own joystick read)
		// the menu (and P) stop the game and its sound
		const bool stop = menu.is_open() || paused;
		if (stop != stopped) {
			stopped = stop;
			if (audio) { if (stop) SDL_PauseAudioStreamDevice(audio); else SDL_ResumeAudioStreamDevice(audio); }
		}
		if (menu.is_open() != menu_was_open && !menu.is_open()) {
			clear_controls();
			if (cfg_dirty && quit_after < 0 && save_cfg()) cfg_dirty = false;   // (settings saved as the menu closes)
			// (the arcade settings are read as the game starts, and so is free play: a change restarts it, as VF2's)
			bool restart = false;
			if (arcade_before) {
				if (arcade_edit != *arcade_before) { b->set_arcade(arcade_edit); restart = true; }
				arcade_before.reset();
			}
			if (cfg.arcade != arcade_style_was) {
				arcade_style_was = cfg.arcade;
				cab.pc_mode = !cfg.arcade;
				b->set_free_play(!cfg.arcade, b->coins_kept());
				board_options o;
				{ std::lock_guard<std::mutex> l(opt_mu); o = opt; }
				o.hide_free_play = !cfg.arcade;
				set_options(o);   // (the notices blanked or not from the restarted game's frames on)
				restart = true;
			}
			if (b->has_regions() && region_japan() != japan_now) {
				japan_now = region_japan();
				region_next = japan_now ? 1 : 0;   // (told to the board on its own thread, as it's cycled)
				restart = true;
			}
			if (restart) { fprintf(stderr, "Kids: the arcade settings, the region or Play style changed: the game restarts\n"); power_cycle(); }
			save_coins();
		}
		if (!menu.is_open()) {
			switch (read_controls()) {
			case hotkey::menu: open_menu(); clear_controls(); break;
			case hotkey::scale: set_scale(cfg.scale % MAX_SCALE + 1); break;   // (as F5: 1x to 6x, as VF2's)
			case hotkey::aspect: set_shape(aspect_i + 1); break;
			case hotkey::none: break;
			}
			ff = SDL_GetKeyboardState(nullptr)[SDL_SCANCODE_TAB] || test_fast;
		} else for (auto &h : cab.held) h = 0;

		// the frames run since the last pass: drawn, the newest shown; with smooth motion, the picture for the moment
		// this pass's present will show
		const bool unseen = booting;   // (the boot: its frames drawn, none shown)
		// VF2_RECORD: started at its frame (the window's size then); from there each pass's picture the next by the game's
		// clock, the frames it needs run first
		double rec_show = 0;
		if (recording && !stopped) {
			if (!rec.on && frames_done >= rec.from) {
				rec.on = true;
				int ww = 0, wh = 0;
				SDL_GetCurrentRenderOutputSize(ren, &ww, &wh);
				rec.w = ww & ~1; rec.h = wh & ~1;
				const std::string cmd = "ffmpeg -loglevel error -y -f rawvideo -pix_fmt rgba -s " + std::to_string(rec.w) + "x" + std::to_string(rec.h) +
				                        " -r " + std::to_string(rec.hz) + " -i - -c:v libx264 -preset slow -crf 12 -pix_fmt yuv420p '" + rec.dir + "/video.mp4'";
				rec.video = popen(cmd.c_str(), "w");
				rec.wav = fopen((rec.dir + "/sound.wav").c_str(), "wb");
				if (rec.wav) write_wav_header(rec.wav, 0);
				fprintf(stderr, "record: from frame %llu, %dx%d\n", (unsigned long long)rec.from, rec.w, rec.h);
			}
			if (rec.on) {
				const double g = double(rec.from) + double(rec.n - rec.stopped_n) * b->frame_hz() / double(rec.hz);
				rec_target = uint64_t(std::floor(g)) + 2;   // (smooth motion's blend: the update after g there too)
				while (frames_done < rec_target && running) SDL_DelayNS(100000);
				rec_show = g / 60.0;   // (clock_by_frames: draw_smooth's moment for game time g)
			}
		}
		// Display > Frame limit, VF2's (and VF Remix's): the pictures a second at most by a budget, the screen's refresh
		// (the default) or more with V-Sync on: a picture every refresh; under the game's own rate a new frame's picture
		// waits for the budget too. None drawn while the window is minimised or covered (only the frames' VDP1 work, kept up).
		{ const uint64_t bt = SDL_GetTicksNS();
		  if (bt - vsync_t > 1000000000ull) { vsync_t = bt; int v = 0; vsync_on = SDL_GetRenderVSync(ren, &v) && v != 0; }
		  const double screen_hz = 1.0 / refresh;
		  cap = cfg.frame_limit == 0 ? 1e6 : cfg.frame_limit < 0 ? screen_hz : double(cfg.frame_limit);
		  budget = std::min(2.0, budget + double(bt - budget_t) * cap / 1e9);
		  budget_t = bt; }
		const bool every_refresh = !hidden && vsync_on && cap >= (1.0 / refresh) * 0.95;
		const bool capped_low = cap < b->frame_hz() * 0.95;
		const bool picture_now = every_refresh || budget >= 1 || rec.on;
		const bool out_of_sight = window_shown && !hidden && (SDL_GetWindowFlags(win) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED));
		const bool may_show = !unseen && !out_of_sight && (!recording || rec.on || pass % 60 == 0);   // (a recording not started yet: a picture only now and then)
		// (a frame's own picture by the budget under the game's rate, smooth motion on or off: on, a scene with no 3D to
		// blend between, the title's, has the frames' own pictures, and they'd have gone past the limit)
		bool fresh = b->draw(may_show && (!capped_low || budget >= 1));
		std::string note;
		if (b->smooth() && may_show && picture_now) fresh = b->draw_smooth(rec.on ? rec_show : show_at, trace ? &note : nullptr) || fresh;
		if (fresh) budget = std::max(0.0, budget - 1);
		if (fresh) { pictures++; take_picture(); }
		if (!window_shown && shown && !unseen) {   // (the first picture: the window shown, as VF2's)
			SDL_ShowWindow(win);
			SDL_RaiseWindow(win);
			window_shown = true;
			fprintf(stderr, "Kids: first picture %.1f s after launch\n", now_s() - t_launch);
			SDL_SetWindowTitle(win, "Virtua Fighter Kids");
			if (gpu_dev && want_gpu && !gpu_failed && !known) write_marker(gpu_known, settings::BUILD);
		}
		if (shown && !unseen && !marker_until) marker_until = SDL_GetTicks() + 15000;   // (the GPU's marker: 15 s of play from here)
		marker_done(false);
		// The GPU's check on the game's own pictures, the self-check again with them (from frame 900: the title's, 704 x 448,
		// VDP1's drawing and VDP2's; just past the boot a blank 352 x 224, and at 700 a 2D screen of VDP2's alone): wrong,
		// the picture on the CPU for the run, said why. (VF2_KIDS_CHECK_WRONG=1: tests, taken as wrong at the start)
		if (!check_asked && !booting && frames_done >= 900 && !b->in_bios() && gpu_picture()) { b->want_gpu_check(); check_asked = true; }
		if (check_asked && !check_done) {
			std::string rep;
			int r = b->gpu_check(rep);
			if (r >= 0) {
				check_done = true;
				fprintf(stderr, "Kids: the GPU's check on the game's pictures: %s: %s\n", rep.c_str(), r ? "kept on the GPU" : "the picture on the CPU for this run");
				if (!r) {
					gpu_failed = true;
					b->use_cpu();
					on_cpu_because(tr::CPU_WHY_WRONG, UPDATE);
				}
			}
		}
		if (cpu_why_new && window_shown && menu.ready()) {
			cpu_why_new = false;
			menu.toast(cpu_notice().str(), 12);
			fprintf(stderr, "the notice: %s\n", cpu_notice().en().c_str());   // (in the log too: what the player was told)
		}
		else if (!shown && !unseen) take_picture();
		if (static uint64_t reset_at = getenv("VF2_TEST_RESET_AT") ? strtoull(getenv("VF2_TEST_RESET_AT"), nullptr, 10) : getenv("VF2_RESET_AT") ? strtoull(getenv("VF2_RESET_AT"), nullptr, 10) : 0; reset_at && frames_done >= reset_at) {
			fprintf(stderr, "test: frame %llu: reset (F3)\n", (unsigned long long)frames_done.load());
			reset_at = 0;
			power_cycle();
		}
		if (!shots.empty() && frames_done >= shots.front().first) {
			int w = 0, h = 0;
			const std::vector<uint32_t> px = b->read_picture(w, h);
			if (w > 0 && write_png(shots.front().second.c_str(), px.data(), w, h)) fprintf(stderr, "test: frame %llu's picture to %s (%dx%d)\n", (unsigned long long)frames_done.load(), shots.front().second.c_str(), w, h);
			shots.erase(shots.begin());
		}
		if (out_of_sight) { SDL_DelayNS(uint64_t(refresh * 1e9)); show_at = now_s() + refresh; continue; }   // (nothing to see: a refresh's sleep)
		// (V-Sync off or under a limit: no new picture and no menu over it, nothing to present; until the budget's next)
		if (!fresh && !vsync_on && !menu.is_open() && shown && !rec.on) { SDL_DelayNS(uint64_t(std::clamp((1 - budget) / cap, 0.0002, 0.002) * 1e9)); continue; }
		SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
		SDL_RenderClear(ren);
		if (shown) {
			int ww = 0, wh = 0;
			SDL_GetCurrentRenderOutputSize(ren, &ww, &wh);
			// the arcade monitor's shape (wider with widescreen), whatever the pixel counts
			float w = float(ww), h = w / float(pic.aspect);
			if (h > wh) { h = float(wh); w = h * float(pic.aspect); }
			const SDL_FRect dst{ std::round((ww - w) / 2), std::round((wh - h) / 2), std::round(w), std::round(h) };
			crt_paint.draw(ren, shown, &dst, cfg.crt_colours, cfg.brightness, cfg.gamma);   // (CRT colours, brightness, gamma: the picture only)
			crt_on = cfg.crt_colours || cfg.brightness != 100 || cfg.gamma != 100;
			glass.draw(ren, dst, cfg.filter, float(LINES));   // (Screen filter: over the game's 448 lines)
		}
		const double t = now_s();
		if (t - fps_t >= 1.0) {
			const double shown_fps = double(pictures - pictures0) / (t - fps_t);
			char f[64];
			snprintf(f, sizeof f, "%.0f FPS", shown_fps);
			menu.set_fps(cfg.show_fps ? std::string(f) : std::string());
			if (fps_log) fprintf(stderr, "Kids: %.1f frames a second run, %.1f pictures shown, %dx, %s\n", emu_fps.load(), shown_fps, cfg.scale, aspect_i ? ASPECT_NAMES[aspect_i] : "fit");
			fps_t = t; pictures0 = pictures;
		}
		if (t - title_t >= 2.0) {   // F9: the timings in the title bar (and the log) every 2 s, VF2's line
			const double secs = t - title_t;
			const uint64_t work = perf.work.exchange(0), n = perf.frames.exchange(0), worst = perf.worst.exchange(0), starved = perf.starved.exchange(0);
			if (cfg.timings && !stopped) {
				char t2[220];
				snprintf(t2, sizeof t2, "Virtua Fighter Kids  %dx  %.1f frames/s  %.1f shown/s  load %.0f%%  game %.1f ms/frame (worst %.1f)  sound dropouts %llu",
				         cfg.scale, n / secs, double(pictures - title_pictures) / secs, work / 1e9 / secs * 100, n ? work / 1e6 / n : 0.0, worst / 1e6,
				         (unsigned long long)starved);
				SDL_SetWindowTitle(win, t2);
				fprintf(stderr, "%s\n", t2);
			}
			title_t = t; title_pictures = pictures;
		}
		menu.render(true);
		if (!window_shots.empty() && (window_shots.front().first >= 0 ? pass >= window_shots.front().first
		                                                              : int64_t(frames_done.load()) >= -window_shots.front().first)) {   // (tests: the window, menu and all)
			if (SDL_Surface *shot = SDL_RenderReadPixels(ren, nullptr)) {
				if (SDL_Surface *x = SDL_ConvertSurface(shot, SDL_PIXELFORMAT_XRGB8888)) {
					std::vector<uint32_t> px(size_t(x->w) * x->h);
					for (int y = 0; y < x->h; y++) memcpy(&px[size_t(y) * x->w], (uint8_t *)x->pixels + y * x->pitch, size_t(x->w) * 4);
					if (write_png(window_shots.front().second.c_str(), px.data(), x->w, x->h))
						fprintf(stderr, "test: pass %lld's window to %s (%dx%d)\n", (long long)pass, window_shots.front().second.c_str(), x->w, x->h);
					SDL_DestroySurface(x);
				}
				SDL_DestroySurface(shot);
			}
			window_shots.erase(window_shots.begin());
		}
		if (rec.on && rec.video) {   // VF2_RECORD: the window's whole picture, a picture each pass
			if (SDL_Surface *sf = SDL_RenderReadPixels(ren, nullptr)) {
				if (SDL_Surface *c = SDL_ConvertSurface(sf, SDL_PIXELFORMAT_ABGR8888)) {
					for (int y = 0; y < rec.h && y < c->h; y++)
						fwrite(static_cast<uint8_t *>(c->pixels) + size_t(y) * c->pitch, 4, size_t(rec.w), rec.video);
					SDL_DestroySurface(c);
				}
				SDL_DestroySurface(sf);
			}
			rec.n++;
			if (stopped) {   // (a paused picture: the game's clock stands still, the sound silent for its time, in step)
				rec.stopped_n++;
				if (rec.wav) {
					const uint64_t want = rec.stopped_n * uint64_t(b->sound_rate()) / uint64_t(rec.hz);
					const std::vector<float> zero(size_t(want - rec.silent) * 2, 0.0f);
					fwrite(zero.data(), sizeof(float), zero.size(), rec.wav);
					rec.wav_bytes += uint32_t(zero.size() * sizeof(float));
					rec.silent = want;
				}
			}
			if (rec.n % (uint64_t(rec.hz) * 10) == 0) fprintf(stderr, "record: %.0f s\n", rec.n / double(rec.hz));
			if (frames_done >= rec.to) running = false;
		}
		SDL_RenderPresent(ren);
		const double presented = now_s();
		if (trace) fprintf(trace, "%lld %.3f %.3f %llu %c %s\n", (long long)pass, (presented - trace_t0) * 1e3, (show_at - trace_t0) * 1e3,
		                   (unsigned long long)frames_done.load(), fresh ? 'N' : '-', note.c_str());
		if (presented - refresh_t > 1.0) {   // (the screen's rate, looked at each second: the window may have moved)
			refresh_t = presented;
			if (const SDL_DisplayMode *dm = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win)))
				if (dm->refresh_rate > 20) refresh = 1.0 / dm->refresh_rate;
		}
		{   // (evenly spaced: a refresh on from the last one's moment while the passes keep to the refreshes)
			const double want = presented + refresh;
			show_at = std::fabs(show_at + refresh - want) < refresh / 2 ? show_at + refresh : want;
		}
		if (hidden) SDL_DelayNS(4000000);   // (tests: a hidden window doesn't wait for the screen)
		if (SDL_GetTicksNS() >= next_save) { next_save = SDL_GetTicksNS() + 60000000000ull; if (quit_after < 0) save_nvram(false); }
	}

	// ---- the end: the machine stopped, its NVRAM and the settings saved ----
	quit = true;
	machine.join();
	fprintf(stderr, "Kids: stopped at frame %llu (%.1f frames a second at the end)\n", (unsigned long long)b->frames(), emu_fps.load());
	if (wav) { write_wav_header(wav, wav_bytes); fclose(wav); }
	if (rec.video) pclose(rec.video);   // (VF2_RECORD's files finished)
	if (rec.wav) { write_wav_header(rec.wav, rec.wav_bytes); fclose(rec.wav); }
	if (rec.on) fprintf(stderr, "record: %llu pictures, %.2f s, to %s\n", (unsigned long long)rec.n, rec.n / double(rec.hz), rec.dir.c_str());
	if (trace) fclose(trace);
	remember_window();
	const bool save = quit_after < 0 || getenv("VF2_TEST_SAVES");   // (test runs leave the saves and settings alone, as VF2's)
	if (save) {
		save_nvram(true);
		save_coins();
		if (cfg_dirty || !fs::is_regular_file(settings_path, ec)) { cfg.aspect = aspect_i; save_cfg(); }
	}
#ifdef _WIN32
	if (to_vf2) AllowSetForegroundWindow(ASFW_ANY);   // (VF2's window may come to the front: main.cpp's, vf2-recomp#47)
#endif
	drop_textures();
	crt_paint.release();
	marker_done(true);   // (quit: the GPU didn't close the game)
	b.reset();                           // (its GPU renderer before the renderer's device goes)
	if (test_pad) SDL_CloseJoystick(test_pad);
	for (auto &pd : pads) if (pd) SDL_CloseGamepad(pd);
	if (audio) SDL_DestroyAudioStream(audio);
	SDL_DestroyRenderer(ren);
	SDL_DestroyWindow(win);
	SDL_Quit();
	if (to_vf2) {
		vf2_next();
		if (!relaunch(s.argc, s.argv)) message_box(SDL_MESSAGEBOX_INFORMATION, "Virtua Fighter 2", tr::G_START_AGAIN);
	}
	return QUIT;
}

} // namespace kids
