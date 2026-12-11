// Game > Customize's preview, its engine side (VF4 Recomp's vf4_preview in one family: docs/CUSTOMIZE-FAMILY.md in the
// private repo): a hidden board of its own (its own ROMs, never the match's, no sound), driven to the first round's
// READY of a versus with player 1 the look's base fighter, READY held (the countdown kept), player 2 not drawn, the HUD
// off, the free camera on player 1 (VF4's: yaw 0 from the fighter's left side, 90 from in front, 135 by default; the
// distance showing them whole). A look is shown through the match's own path: worn at the VS screen from a saved select
// (a new fighter, costume or stance), else worn on READY's saved state (model2a::wear_look_now: the carrier made from it,
// the block given it), so its first pictures are always the same moment.
// The screen runs it on a thread of its own (nothing here is shared with the game's board) and shows picture().
#pragma once
#include "../machine/model2a.h"

#include <chrono>
#include <memory>
#include <functional>
#include <string>
#include <vector>

class look_preview
{
public:
	explicit look_preview(const std::string &zip);   // (the ROMs loaded: the board boots at the first start)
	explicit look_preview(romset::result roms);      // (the game's own ROMs, however the player gave them: the same)
	bool ok() const { return m_board != nullptr; }
	// The showroom: booted once (about 1.5 s headless: the boot, every texture a part may take decoded), a versus's
	// select saved, then the look shown for a base fighter (0-10) in a costume (0, 1). False: not the program known
	bool start(int base, int costume, const fighter_look::Look &look);
	// A look shown, and what it took. The same base fighter, costume and stance (basic moves) as READY's: READY's state
	// loaded and the look worn now (model2a::wear_look_now); another: replayed from the select, the look worn at the VS
	// screen as a match wears it (custom looks), to READY (a fighter's stance is the one they came in with). A look
	// refused (check_look) is shown as it was, ok false. Frames run until its textures and colours are in (12 at most).
	// The timings: the state's load and the build, the first frame (and the ms from the call) whose picture differs from
	// what READY's own run shows then, and the frame (and ms) it's complete
	struct timing
	{
		bool ok = false, replayed = false;
		double load_ms = 0, build_ms = 0;
		int first_frame = -1, complete_frame = -1;
		double first_ms = 0, complete_ms = 0;
	};
	timing show(int base, int costume, const fighter_look::Look &look);
	timing show(const fighter_look::Look &look) { return show(m_base, m_costume, look); }
	// One more frame of the showroom (the fighter in their stance, READY held), its picture drawn; and the last picture
	// drawn (none yet: drawn now)
	const bitmap_rgb32 &step();
	// The same, its picture drawn straight into `out` (rows `stride` pixels apart; board().width() * board().render_scale()
	// by model2a::HEIGHT * board().render_scale() pixels): the screen's, handed over without a copy
	void step(uint32_t *out, size_t stride);
	const bitmap_rgb32 &picture();
	// The camera, VF4's meaning: yaw in degrees round the fighter from their own facing (forward is toward player 2: 0
	// from their left side, 90 from in front, 135 the face and chest three-quarter from the front), distance as VF4's
	// (2.8 shows them whole; VF2's view is 35.5 degrees tall to VF4's 45, so it's scaled to look the same; 0.6-4.2),
	// height (-1 to 1: the point looked at moved up or down; VF4's host pans an enlarged picture instead, and passes 0);
	// kept for the next pictures. The point looked at: the fighter's middle (0.58 above their lowest model), level
	void camera(float yaw, float distance, float height);
	// Where in the picture the fighter's middle is drawn: x -1 the left edge to 1 the right, y -1 the bottom to 1 the
	// top (the screen's #picture box's middle, the camera moved sideways and down along its own axes)
	void across(float x, float y);
	// The stage behind the fighter (VF2's stages by the game's count, 0-9, 10 Dural's: work RAM 0x5b and 0x64 the frame
	// before the versus's first select, as Arcade settings > Stage select and online's random stages, so the select's
	// first frame loads its textures and the VS screen comes as ever): a change replays from there
	void set_stage(int stage) { m_stage = stage < 0 || stage > 10 ? 0 : stage; }
	int stage() const { return m_stage; }
	// The player shown (0 player 1, on the left as a round starts; 1 player 2, on the right), the other never drawn: set
	// before start (tests: either side the same picture). Either side in either costume: VF2's select gives the costumes
	// itself, whatever's pressed (player 1 the first, player 2 the second, the other for a pair it holds too alike: Akira
	// and Lion), so the fighter's made in the one asked for at READY (model2a::wear_look_now). Changed after the start: the
	// next show replays from the select (Customize: player 2's profile previewed as player 2, Lion in his own record)
	void set_side(int side) { if ((side & 1) != m_side) m_ready.clear(); m_side = side & 1; }
	// A moves row demonstrated (Customize's Moves): from READY, the round let go, the shown look given the script's inputs,
	// then a rest, then again (READY's state with the look worn, saved as it's demonstrated first). The script: steps
	// separated by spaces, each MASK:FRAMES (held by the fighter shown: f b d u forward, back, down, up as they face the
	// other; P K G; '-' nothing), o:MASK:FRAMES (by the other), w:FRAMES (nothing), walk:FRAMES (forward until close in).
	// opponent: the other fighter drawn (throws, the floor's moves); the camera then keeps both. "" the showroom again
	void demo(const std::string &script, bool opponent);
	bool demoing() const { return !m_demo.empty(); }
	static constexpr float YAW = 135, DISTANCE = 2.8f, HEIGHT = 0;
	int frames_run() const { return m_frames; }
	// Asked between frames whether to stop (the screen closed, the game quitting): once it says so, no more frames are
	// run and a boot, a start or a replay then under way gives up (stopped() true)
	void stop_if(std::function<bool()> f) { m_stop = std::move(f); }
	bool stopped() const { return m_stopped; }
	int base() const { return m_base; }
	int costume() const { return m_costume; }
	model2a &board() { return *m_board; }
	void advance() { if (!m_demo.empty()) demo_frame(); else frame(); }   // (a frame, no picture: tests' checks)

private:
	std::unique_ptr<model2a> m_board;
	const bitmap_rgb32 *m_last = nullptr;
	bool m_booted = false;
	int m_base = -1, m_costume = 0, m_stance = -1, m_frames = 0;
	std::function<bool()> m_stop;
	bool m_stopped = false;
	int m_p2 = -1;                                // (the hidden opponent's fighter now: one the look shown doesn't use)
	std::vector<uint8_t> m_before, m_select, m_ready;   // (the frame before the select; the select, on m_select_stage; READY)
	std::vector<std::vector<uint32_t>> m_plain;   // (READY's own first pictures, no change: what a change is told from)
	float m_yaw = YAW, m_distance = DISTANCE, m_height = HEIGHT, m_across[2] = { 0, 0 };
	int m_stage = 0, m_ready_stage = -1, m_select_stage = -1, m_side = 0;
	uint8_t m_held[3] = {};
	// (the demonstration: its script's steps, where it is, READY's state with the look worn, the camera's way kept from
	// its start, and the box its fighters filled so far: the camera pulled back to keep it)
	struct demo_step { int who = 0; std::string mask; int frames = 0; bool walk = false; };
	std::vector<demo_step> m_demo;
	std::string m_demo_script;
	bool m_demo_opponent = false, m_demo_saved = false, m_demo_frozen = false;
	std::vector<uint8_t> m_demo_state;
	size_t m_demo_at = 0;
	int m_demo_left = 0, m_demo_tail = 0;
	double m_demo_f[3] = {}, m_demo_left_dir[3] = {}, m_demo_reach = 0;
	// (the showroom's camera: the fighter's place, lowest model, forward and left as their stance first showed, kept)
	bool m_still = false;
	double m_still_at[3] = {}, m_still_low = 0, m_still_f[3] = {}, m_still_left[3] = {};
	double m_still_cam[3] = {}, m_still_sway[3] = {};   // (the game's camera's place the picture before, and how far it went then: pilot)
	void demo_begin();                            // (the look worn at READY: saved, the round let go)
	void demo_frame();                            // (a frame of it: the step's buttons held)
	void frame();                                 // (a frame with the buttons held)
	void press(int port, uint8_t mask, int frames);
	bool boot();
	bool pick(int pl, int fighter);
	bool to_select();                             // (m_select on m_stage, from m_before)
	bool replay(int base, int costume, const fighter_look::Look &look);   // (from the select to READY, the look worn)
	void pilot();                                 // (the free camera's place each picture, round player 1)
	timing watch(std::chrono::steady_clock::time_point t0, timing t);   // (the frames until it's in)
	static int stance_of(int base, int costume, const fighter_look::Look &l);   // (the record whose basic moves it has)
	static unsigned used(int base, int costume, const fighter_look::Look &l);   // (the fighters, a bit each, whose parts it wears)
};
