// Game > Customize's preview for the screen (VF1's customise_preview.h, VF4's vf4_preview: one family): look_preview's
// hidden board (look_preview.h) run on a thread of its own, its pictures handed over as they're made. It boots when
// opened (a few seconds), then shows each look asked for (the newest only: a sweep across a list loads its last), and
// between changes goes on drawing the showroom (READY held, the fighter in their stance) through its camera. The
// player's own board is never touched.
#pragma once
#include "looks.h"
#include "romset.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace customise_preview {

class Preview
{
public:
	Preview();
	~Preview();
	// Starts the board on its own thread and returns at once: state() booting meanwhile, failed if it can't be had (not
	// the program known). Its ROMs: a copy of the set the game itself was made from (made on that thread), however the
	// player gave it (the first start's data folder, a roms folder beside the program, VF2_ROMS, --roms, settings.ini's
	// roms_folder, portable.txt, the command line's zip, a phone's folder): the set kept by the caller while the preview
	// lives (main's sound_roms). (Not a zip path: the player's own game has none on the command line, and its preview
	// was "No preview" (19 Nov).)
	void open(const romset::result &roms);
	// What to show (the fighter 0-10, costume 0 / 1, the look; side 1: as player 2, look_preview::set_side): returns the
	// request's number
	uint64_t want(int fighter, int costume, const looks::Look &look, int side = 0);
	// The stage behind them (0-9, look_preview::set_stage): a change replays from the select
	uint64_t stage(int number);
	// The camera round the fighter (look_preview::camera: VF4's meaning, from the fighter's own facing), and where the
	// fighter's middle is drawn (look_preview::across: the screen's #picture box's middle)
	void camera(float yaw, float distance, float height);
	void across(float x, float y);
	// The picture's shape (the window's: width / height) and the match's own render settings (Display's: the render
	// scale in use, its antialiasing drawn `average` times larger each way and averaged down, Low's edges, the
	// background filter), so the preview's picture is as sharp as a fight's on the same screen
	void shape(float aspect, int scale, int average = 1, bool edge_aa = false, bool backdrop_filter = false);
	// What a picture takes on its thread at the shape set, of late (ms: its board's frame and its drawing), 0 until
	// several have been made at it: the host draws it smaller when that's well over a frame's time (main.cpp's
	// preview_shape), larger again when it's under
	double step_ms() const;
	// The picture enlarged z times about a point of it (x, y: 0 its left / top, 1 its right / bottom), drawn so by the
	// board at the render scale (model2a::set_view_zoom: sharp, not a picture enlarged); 1 none
	void zoom(float z, float x, float y);
	// The newest picture, if newer than seq (which it updates): 0x??RRGGBB (the top byte whatever the board left there:
	// a texture without alpha's), w x h pixels, drawn to fill a window of the shape given (its pixels a little wide: the
	// arcade's)
	bool picture(std::vector<uint32_t> &px, int &w, int &h, uint64_t &seq);
	// A moves row demonstrated (look_preview::demo's script; "" the showroom again)
	void demo(const std::string &script, bool opponent);
	// Paced: the showroom's frames one a tick() (a recording's: a picture each pass, at its own clock), not the arcade's 57.5
	// a second; and a tick, given n frames' time
	void paced(bool on);
	void tick(int frames = 1);
	// Held, it stops between pictures (the screen not shown)
	void hold(bool on);
	enum class State { off, booting, loading, showing, failed };
	State state() const { return state_.load(); }
	// (tests: the last change's, from want to its picture complete, and whether it was replayed from the select)
	double last_change_ms() const;
	int last_change_frames() const;
	bool last_change_replayed() const;
	uint64_t shown() const;   // (the newest request shown)

private:
	struct Impl;
	std::unique_ptr<Impl> d;
	std::atomic<State> state_{ State::off };
	void run();
};

} // namespace customise_preview
