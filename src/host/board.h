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
	// One frame, with these inputs (the bits above), then its picture handed to the picture side and its sound to
	// on_sound
	virtual void run_frame(const uint8_t pressed[3]) = 0;
	virtual uint64_t frames() const = 0;         // frames run since it was switched on
	virtual void set_options(const board_options &o) = 0;
	virtual std::vector<uint8_t> nvram() const = 0;
	// The master CPU in the BIOS's code at the last frame: its boot screen, or its test menu (the host's pad then works it)
	virtual bool in_bios() const = 0;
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
	// The GPU's start-up check: want_gpu_check keeps the frames drawn from then on; gpu_check, once 5 are kept, puts them
	// together again on a fresh GPU renderer and on the CPU's at 1x with the arcade's own drawing and compares them:
	// 1 the same (or close), 0 wrong (report says how), -1 nothing to check (not on the GPU, not asked, not 5 yet).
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
};

// The ST-V board running Virtua Fighter Kids (stv_board.cpp), from the player's stvbios.zip and vfkids.zip in
// `folder`, drawing on the SDL_GPU device given (an SDL "gpu" renderer's). Null and why if the files or the GPU aren't
// right.
std::unique_ptr<board> make_vf_kids(const std::string &folder, void *sdl_gpu_device, const picture_options &pic, std::string &why);
// Whether `folder` has Virtua Fighter Kids' files (empty) or what's wrong with them, in plain English
std::string check_vf_kids(const std::string &folder);
// The files' names, as the player is asked for them
inline const char *const KIDS_ZIPS[] = { "stvbios.zip", "vfkids.zip" };

} // namespace host
