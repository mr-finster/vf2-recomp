// The board a host runs, behind one small interface: step a frame, the inputs, the picture, the settings that change
// what it draws or runs, and what it keeps when switched off (its NVRAM). VF2's own Model 2 board is driven by main.cpp
// as it always was; the ST-V board (Virtua Fighter Kids, Game > Version) comes through here, so the host for it
// (kids.cpp) holds nothing of the board's own. VF1 Recomp's host takes the same interface for Virtua Fighter Remix.
//
// Threads: the machine side (power_on, run_frame, reset, save_nvram, set_options) on one thread, the machine's; the
// picture side (draw, draw_smooth, picture, set_picture) on the window's thread, which owns the GPU. run_frame hands
// its frame to the picture side; draw takes what has come.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace host {

// VF2's input bits, active high, as the host reads them (main.cpp's, the same as VF1's): [0] the cabinet (coins,
// test, service, starts), [1] and [2] the players
enum : uint8_t {
	IN_COIN1 = 0x01, IN_COIN2 = 0x02, IN_TEST = 0x04, IN_SERVICE = 0x08, IN_START1 = 0x10, IN_START2 = 0x20,
	IN_PUNCH = 0x01, IN_KICK = 0x02, IN_GUARD = 0x04, IN_DOWN = 0x10, IN_UP = 0x20, IN_RIGHT = 0x40, IN_LEFT = 0x80,
};

// What changes the game's own running: the code patches put in at each frame. Both sides of a future online match
// would need the same.
struct board_options
{
	double aspect = 4.0 / 3.0;   // the picture's shape (wider than 4:3: the game patched to keep what lands at the sides)
	bool backdrop_turns = true;  // the scenery turns with the camera (machine/parallax.h); off, as the arcade
	bool fix_bugs = true;        // the game's own bugs fixed (machine/fixes.h: none for VF Kids yet)
	bool attract_sound = true;   // sound effects in attract too (machine/attract_sound.h: VF Remix's; none for VF Kids)
	// Cheats > Fight switches (machine/cheats.h), written into the fight's work RAM at each frame update, in a round
	// being fought only; offline only
	int infinite = 0;            // Infinite energy: bit 0 player 1, bit 1 player 2
	bool one_hit = false;        // One-hit KO
	bool no_time = false;        // No time limit
	int ring = 0;                // Ring: 0 the game's, 1 Tiny, 2 Huge
	// Play style PC's free play, VF2's way: the game's FREE PLAY notices blanked (machine/arcade_settings.h's
	// free_play_notices: VF Kids' in a fight and its large one in attract; PRESS START BUTTON stays)
	bool hide_free_play = false;
};

// The arcade settings (machine/arcade_settings.h: the test menu's GAME ASSIGNMENTS and the BIOS's Advertise Sound and
// free play, kept in the EEPROM), VF Kids' in the ST-V repo's order: value indexes as its test menu lists them
enum kids_setting {
	KS_COM_LIFE,     // 120, 160, 200, 240 (default 160)
	KS_VS_LIFE,      // 120, 160, 200, 240 (200)
	KS_ROUNDS_CPU,   // 1-5 (2)
	KS_ROUNDS_VS,    // 1-5 (2)
	KS_RING,         // STAGE WIDTH 8, 12, 18, 22 (18)
	KS_DIFFICULTY,   // Easy, Normal, Hard (Normal)
	KS_TIME,         // 10, 20, 30, 60 s (30)
	KS_RANKING,      // Off, On (Off)
	KS_DEMO_SOUND,   // Off, On (On)
	KS_FREE_PLAY,    // Off, On (Off)
	KS_COUNT
};

// What changes only the picture
struct picture_options
{
	int scale = 2;               // the render scale: N times the arcade's pixels each way
	double aspect = 4.0 / 3.0;   // as board_options' (both are set together)
	bool hardware = true;        // as the hardware draws (false: as MAME 0.289, its graphics bugs included)
	// (on the GPU only; the CPU draws as the hardware does, a picture each frame)
	bool use_3d = true;          // the 3D models from their own 3D where the game's projection gives it: unrounded corners,
	                             // perspective-correct textures, sub-pixel edges (off: each polygon as the board's VDP1 drew it)
	bool smooth = true;          // smooth motion: a picture each refresh of the screen, the 3D blended between the game's
	                             // updates, one update behind (off: each frame's own picture)
	bool sharp = true;           // the floor's and the 3D's texels with their edges anti-aliased (off: each as the hardware's)
	bool edge_aa = true;         // the 3D's outer edges smoothed after drawing (VF2's Antialiasing "Low"; off: as drawn)
	bool backdrop_filter = false;   // VF2's Background filter "Smooth": the stage backdrops' dots smoothed and enlarged
	                                // with straight lines between them (off: every dot as the hardware's)
	bool arcade_shadows = false;    // VF1's Shadows: Arcade, the fighters' shadows solid black as the board draws them (off,
	                                // VF1's default, Smooth: above 1x they halve the floor under them once, the fighters left alone)
};

class board
{
public:
	virtual ~board() = default;
	virtual const char *name() const = 0;        // for the log
	virtual double frame_hz() const = 0;         // the game's frames a second
	virtual int sound_rate() const = 0;          // the sound's samples a second (stereo, float)

	// ---- the machine's thread ----
	// Switched on with this NVRAM (empty or not the board's: its defaults). False and why if it can't start.
	virtual bool power_on(const std::vector<uint8_t> &nvram, std::string &why) = 0;
	// Off and on again, its NVRAM kept: the game from its boot
	virtual void power_cycle() = 0;
	// The BIOS's region, which the game's own text goes by (VF Kids: Japanese in Japan, else English): whether the
	// player's zips have both, and the one from the next power-on or power cycle on (the machine's thread)
	virtual bool has_regions() const = 0;
	virtual void set_japan(bool on) = 0;
	// One frame, with these inputs (the bits above), then its picture handed to the picture side and its sound to
	// on_sound
	virtual void run_frame(const uint8_t pressed[3]) = 0;
	virtual uint64_t frames() const = 0;         // frames run since it was switched on
	virtual void set_options(const board_options &o) = 0;
	virtual std::vector<uint8_t> nvram() const = 0;
	// The master CPU in the BIOS's code at the last frame: its boot screen, or its test menu (the host's pad then works it)
	virtual bool in_bios() const = 0;
	// The arcade settings (kids_setting order) as the board last read them from its EEPROM (after each power-on, then
	// each second: the test menu can change them); empty before the BIOS has set the EEPROM up. Any thread.
	virtual std::vector<int> arcade_values() const = 0;
	// Written into the EEPROM at the next power_on or power_cycle, before the game reads them (-1 keeps one). Any thread.
	virtual void set_arcade(const std::vector<int> &values) = 0;
	// Free play (Play style PC, VF2's way): on, the BIOS's FREE PLAY written at each power-on, the coin setting it
	// replaces kept (coins_kept: -1 none); off (Arcade), a kept coin setting written back over FREE PLAY (FREE PLAY the
	// player chose in the test menu, none kept, stays). `kept`: settings.ini's, as the host last had it. Any thread.
	virtual void set_free_play(bool on, int32_t kept) = 0;
	virtual int32_t coins_kept() const = 0;
	// Sound > Music and Effects, as VF2's model2a::set_volumes: 0..1 each, 1 and 1 the arcade's mix (the board's own
	// sound, sample for sample). Taken at the next frame; kept through power_cycle. Any thread.
	virtual void set_volumes(float music, float effects) = 0;
	// The sound of each frame as it's made: n stereo pairs, interleaved
	std::function<void(const float *lr, int n)> on_sound;

	// ---- the window's thread ----
	// The frames run since the last call drawn, the newest composed (compose false: none, a player behind); true if
	// there's a new picture. With smooth motion's in-between pictures on show, none composed: draw_smooth does that.
	virtual bool draw(bool compose = true) = 0;
	// Smooth motion: whether it's on (picture_options::smooth, on the GPU), and the picture for the moment `show_at`
	// (seconds on std::chrono::steady_clock: when the next refresh shows it) composed from the frames drawn, the game's
	// time kept locked to when they were run. True if there's a new picture. `note`: what it drew, for a test's log.
	virtual bool smooth() const = 0;
	virtual bool draw_smooth(double show_at, std::string *note = nullptr) = 0;
	// VF2_RECORD's (kids.cpp): smooth motion's clock by the game's frames, not the wall clock: frame f taken as come at
	// f / 60 s, so draw_smooth(g / 60) is the picture for game time g (a recording's pictures by the game's clock). Set
	// before power_on.
	virtual void clock_by_frames(bool on) = 0;
	// The GPU's check on the game's own pictures: want_gpu_check keeps the frames drawn from then on; gpu_check, once 5
	// are kept, has the ST-V renderer's self-check (gpu_renderer::self_check: its test scene, then these frames, on a
	// fresh GPU renderer and the CPU's at 1x, compared pixel for pixel): 1 the same, 0 wrong (report says why), -1
	// nothing to check (not on the GPU, not asked, not 5 yet).
	// use_cpu: the picture on the CPU from then on (the check wrong, Auto's choice).
	virtual void want_gpu_check() = 0;
	virtual int gpu_check(std::string &report) = 0;
	virtual void use_cpu() = 0;
	virtual void set_picture(const picture_options &o) = 0;
	// The newest picture: an SDL_GPUTexture * on the window renderer's device (RGBA8), its size, and a number that
	// changes when the textures are made again (wrapped textures then go)
	virtual void *picture(int &w, int &h, uint64_t &generation) const = 0;
	// Drawn on the CPU instead (no GPU for it): the newest picture's pixels, 0x00RRGGBB (null when on the GPU)
	virtual const std::vector<uint32_t> *cpu_picture(int &w, int &h) const = 0;
	// The last picture composed, as shown (smooth motion's in-between one when on), read back: 0x00RRGGBB, for screenshots
	// and tests
	virtual std::vector<uint32_t> read_picture(int &w, int &h) = 0;
	virtual size_t frames_waiting() const = 0;   // run but not drawn yet
	// The newest picture drawn is "TRY NEXT STAGE" (its wall of riveted plates, recognised by its map): in a wide
	// picture the host carries the wall on into the sides (kids.cpp's wall_sides, as VF2's model2a::wall_sides)
	// rather than show what the game's layer has past the 4:3 edges. The window's thread.
	virtual bool wall_screen() const = 0;
	// The newest picture drawn is the title (the yellow one, its rows of bolts): in a wide picture the host carries the
	// bottom row of bolts on into the left side (kids.cpp's title_sides) rather than the wings' streak of its edge
	virtual bool title_screen() const = 0;
};

// The ST-V board running Virtua Fighter Kids (stv_board.cpp), from the player's stvbios.zip and vfkids.zip in
// `folder`, drawing on the SDL_GPU device given (an SDL "gpu" renderer's). Null and why if the files or the GPU aren't
// right.
std::unique_ptr<board> make_vf_kids(const std::string &folder, void *sdl_gpu_device, const picture_options &pic, std::string &why, bool interp = false);
// The ST-V renderer's start-up self-check (VF2's Auto renderer's): its made-up test scene, no game data, drawn by a fresh
// GPU renderer on the device and by the CPU's at the scale given, compared pixel for pixel. False and why on a
// difference, an error or no GPU: the picture on the CPU for the run.
bool self_check_vf_kids(void *sdl_gpu_device, const picture_options &pic, std::string &why);
// Whether `folder` has Virtua Fighter Kids' files (empty) or what's wrong with them, in plain English
std::string check_vf_kids(const std::string &folder);
// The files' names, as the player is asked for them
inline const char *const KIDS_ZIPS[] = { "stvbios.zip", "vfkids.zip" };

} // namespace host
