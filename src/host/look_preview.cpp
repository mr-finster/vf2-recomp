// Game > Customize's preview, its engine side (look_preview.h)
#include "look_preview.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {
using clock_ = std::chrono::steady_clock;
double ms_since(clock_::time_point t) { return std::chrono::duration<double, std::milli>(clock_::now() - t).count(); }
constexpr int PICK_P = 0x01, RIGHT = 0x40, LEFT = 0x80;
constexpr int SHOW_FRAMES = 12;   // (a look's frames from READY: its textures and colours are in within 3 to 5)
}

look_preview::look_preview(const std::string &zip) : look_preview(romset::load(zip)) {}

look_preview::look_preview(romset::result roms)
{
	if (!roms.ok) return;
	m_board = std::make_unique<model2a>(std::move(roms));
	m_board->set_sound(false);
	// (each frame's 3D set up, drawn only when its picture is: the host's own way with its board (main.cpp's defer_3d).
	// Without it every picture's 3D was drawn twice, at the frame's end and again for the picture through the camera,
	// and the boot's and a replay's unseen frames each drew theirs. The same pixels)
	m_board->defer_3d(true);
}

void look_preview::frame()
{
	model2a &m = *m_board;
	// (asked to stop (the screen gone, the game quitting): no more frames, so a boot's or a replay's thousands of them
	// end at once, and what started them says it didn't finish)
	if (!m_stopped && m_stop && (m_frames & 31) == 0 && m_stop()) m_stopped = true;
	if (m_stopped) return;
	m.m_in0 = uint8_t(~m_held[0]); m.m_in1 = uint8_t(~m_held[1]); m.m_in2 = uint8_t(~m_held[2]); m.m_sw = 0xff;
	m.run_frame();
	m_frames++;
}

void look_preview::press(int port, uint8_t mask, int frames)
{
	m_held[port] |= mask;
	for (int i = 0; i < frames; i++) frame();
	m_held[port] &= uint8_t(~mask);
}

// The boot, as the game's own (free play, the warning shortened, the FREE PLAY notices hidden), with the preview's
// switches: random fighters' path on with nothing else, player 2 not drawn, READY held
bool look_preview::boot()
{
	model2a &m = *m_board;
	m.hide_free_play_text();
	m.reset();
	auto stop_now = [this] { if (!m_stopped && m_stop && m_stop()) m_stopped = true; return m_stopped; };
	for (int i = 0; i < 120 && !m.force_free_play() && !m.free_play(); i++) { if (i % 32 == 0 && stop_now()) return false; m.run_frame(); }
	m.shorten_warning();
	m.set_preview(1 - m_side, true);
	if (stop_now() || !m.apply_random_fighters() || !m.random_fighters_on()) return false;
	if (stop_now()) return false;
	m.random_fighters_decode();   // (every texture a part may take, decoded once: a look then costs a few ms)
	m.reset();
	m.forget_boot();
	for (int i = 0; i < 3000 && !m.past_boot() && !m_stopped; i++) frame();
	m.set_hud_hidden(true);
	m.set_smooth(true);
	m_booted = m.past_boot() && !m_stopped;
	return m_booted;
}

// The select's cursor for a player moved to a fighter's slot and picked (P: the costume's the select's own choice,
// whichever button, set_side): the select's object for the player ([50083c] / [500840], +6 its cursor), the slots'
// fighters at the table the select's first ldib names (0x32140)
bool look_preview::pick(int pl, int fighter)
{
	model2a &m = *m_board;
	const u32 table = m.peek32(0x32140);
	for (int k = 0; k < 600; k++) {
		const u32 o = m.peek32(pl ? 0x500840 : 0x50083c);
		if (m.game_mode() != 7 || !o) { frame(); continue; }
		const int cursor = m.read_byte(o + 6);
		int want = -1;
		for (int s = 0; s < 10; s++) if (m.read_byte(table + u32(s)) == fighter) want = s;
		if (want < 0) return false;
		if (cursor == want) { press(1 + pl, PICK_P, 2); frame(); return true; }
		press(1 + pl, want > cursor ? RIGHT : LEFT, 2);
		frame();
		frame();
	}
	return false;
}

// The record whose basic moves (+14: the stance the fighter comes in with) a look has: resolve's
int look_preview::stance_of(int base, int costume, const fighter_look::Look &l)
{
	using namespace fighter_look;
	if (l.stance != OWN) return l.stance;
	if (l.moves == MOVES_OWN || l.moves == MOVES_ROWS) return VF2.record_of(VF2.index_of(base), costume);
	return l.three[0] == OWN ? base : l.three[0];
}

unsigned look_preview::used(int base, int costume, const fighter_look::Look &l)
{
	using namespace fighter_look;
	unsigned u = 1u << base;
	for (int8_t p : l.part) u |= 1u << ((p == OWN ? base : p) % VF2.per_costume);
	return u;
}

namespace {
// A look on Dural (the select hasn't her) as one on Akira: every place and choice that was her own made hers
fighter_look::Look rebased(const fighter_look::Look &in, int base)
{
	using namespace fighter_look;
	Look l = in;
	for (int8_t &p : l.part) if (p == OWN) p = int8_t(base);
	if (l.moves == MOVES_OWN) { l.moves = MOVES_ONE; l.three[0] = int8_t(base); }
	if (l.moves == MOVES_ROWS) {   // (her rows: each of her own hers, and her stance)
		for (int8_t &r : l.row) if (r == OWN) r = int8_t(base);
		if (l.stance == OWN) l.stance = int8_t(base);
	}
	if (l.voice == OWN) l.voice = int8_t(base);
	if (l.outfit == OWN && !l.main) l.outfit = int8_t(base);
	return l;
}
}

// From the select's state to READY: the side shown picks the base fighter (Dural, whom the select hasn't: Akira, the
// look made hers), wearing the look as a match does (set_custom_looks: made on their carrier as the select ends, so they
// come in with its stance; a look as made, or refused, the fighter as made), the other side a fighter the look doesn't
// use (never drawn); at READY, the look made again in the costume asked for (the select's is its own: set_side), as
// made if refused
bool look_preview::replay(int base, int costume, const fighter_look::Look &look)
{
	using namespace fighter_look;
	model2a &m = *m_board;
	m.set_freecam(false);
	m.set_smooth(false);   // (no frame's lists kept on the way: on again at READY, for the free camera's pictures)
	if (m_select_stage != m_stage && !to_select()) return false;
	if (!m.load_state(m_select.data(), m_select.size())) return false;
	const int p1 = base == 9 ? 0 : base;
	Look looks[11];
	looks[p1] = base == p1 ? look : rebased(look, base);
	m.set_custom_looks(m_side, looks, 11);
	m.set_custom_looks(1 - m_side, nullptr, 0);
	m.set_preview(1 - m_side, true);
	const unsigned u = used(base, costume, look);
	m_p2 = -1;
	for (int f : { 10, 0, 1, 2, 3, 4, 5, 6, 7, 8 }) if (f != p1 && !(u >> f & 1)) { m_p2 = f; break; }
	if (m_p2 < 0 || !pick(m_side, p1) || !pick(1 - m_side, m_p2)) return false;
	int picked = -1;   // (the fighter number the select gave the side shown, its costume with it: the last before the carrier's)
	for (int i = 0; i < 3000 && !(m.game_mode() == 9 && m.workram()[0x30] == 7); i++) {
		if (m.game_mode() == 7)
			if (const u32 b = m.peek32(0x500804 + 4 * u32(m_side)); b >= 0x500000)
				if (const int f = m.read_byte(b + 0x1b0); f < 26 && f % 13 < 11) picked = f;
		frame();
	}
	if (m.game_mode() != 9 || m.workram()[0x30] != 7) return false;
	{   // (player 1's fighter: the base picked (its carrier if the look's worn), player 2's the one picked)
		const u32 b1 = m.peek32(0x500804 + 4 * u32(m_side)), b2 = m.peek32(0x500808 - 4 * u32(m_side));
		const int f1 = m.read_byte(b1 + 0x1b0), f2 = m.read_byte(b2 + 0x1b0);
		if ((f1 != 11 + m_side && f1 % 13 != p1) || f2 % 13 != m_p2) { fprintf(stderr, "look_preview: picked %d and %d, not %d and %d\n", f1, f2, p1, m_p2); return false; }
	}
	// (the select's costume not the one asked for: the look made again in it, and settled)
	if (picked >= 0 && VF2.cast[VF2.index_of(base)].costumes > 1 && (picked >= 13) != (costume != 0)) {
		if (!m.wear_look_now(m_side, look, base, costume)) m.wear_look_now(m_side, Look{}, base, costume);
		for (int i = 0; i < SHOW_FRAMES && !m.look_settled(m_side); i++) frame();
	}
	for (int i = 0; i < 8; i++) frame();   // (READY a moment in, the countdown held)
	m_base = base;
	m_costume = costume;
	m_stance = stance_of(base, costume, look);
	m_ready_stage = m_stage;
	m.set_smooth(true);
	m.save_state(m_ready);
	// READY's own first pictures (no change), what a look's are told from
	m.set_freecam(true);
	m.freecam_fighters();
	m_plain.clear();
	for (int k = 0; k < SHOW_FRAMES; k++) {
		frame();
		const bitmap_rgb32 &b = m.render_smooth(1.0f);
		m_last = &b;
		m_plain.emplace_back(b.data(), b.data() + size_t(b.width()) * size_t(b.height()));
	}
	return true;
}

// The select on the stage shown: from the attract, both players in from Start, the versus's count of fights and the
// stage put on the first frame before the select (mode 6), as Arcade settings > Stage select does (the game loads the
// stage's textures from the count from there; a count put later, at the select, leaves some of them the first
// stage's, and has the game skip the VS screen, where a look is made, on some stages), then a moment into the select,
// saved
bool look_preview::to_select()
{
	model2a &m = *m_board;
	if (m_before.empty() || !m.load_state(m_before.data(), m_before.size())) return false;
	bool put = false;
	auto step = [&] {
		if (!put && m.game_mode() == 6) {
			auto &ram = const_cast<std::vector<u8> &>(m.workram());
			ram[0x5b] = ram[0x64] = u8(m_stage);
			put = true;
		}
		frame();
	};
	m_held[0] |= 0x30;
	for (int i = 0; i < 6; i++) step();
	m_held[0] &= uint8_t(~0x30);
	for (int i = 0; i < 600 && m.game_mode() != 7; i++) step();
	for (int i = 0; i < 30; i++) frame();
	if (!put || m.game_mode() != 7) return false;
	m.save_state(m_select);
	m_select_stage = m_stage;
	return true;
}

bool look_preview::start(int base, int costume, const fighter_look::Look &look)
{
	if (!m_board || base < 0 || base > 10) return false;
	if (!m_booted && !boot()) return false;
	model2a &m = *m_board;
	if (m_before.empty()) {   // (from the boot's end, the attract a second in: saved, each stage's select made from it)
		for (int i = 0; i < 60; i++) frame();
		m.save_state(m_before);
		if (!to_select()) return false;
		pilot();
	}
	return show(base, costume, look).ok;
}

look_preview::timing look_preview::watch(std::chrono::steady_clock::time_point t0, timing t)
{
	model2a &m = *m_board;
	bool settled_before = false;
	for (int k = 0; k < SHOW_FRAMES; k++) {
		frame();
		const bitmap_rgb32 &b = m.render_smooth(1.0f);
		m_last = &b;
		if (t.first_frame < 0 && size_t(k) < m_plain.size() && m_plain[size_t(k)].size() == size_t(b.width()) * size_t(b.height()) &&
		    memcmp(m_plain[size_t(k)].data(), b.data(), m_plain[size_t(k)].size() * 4)) {
			t.first_frame = k + 1;
			t.first_ms = ms_since(t0);
		}
		// (complete: settled two frames running; the game puts the colours in on the frame the request's count reaches 0
		// or the next, by the stage: 7 and 9 the next)
		const bool now_settled = m.look_settled(m_side);
		if (now_settled && settled_before) {
			t.complete_frame = k + 1;
			t.complete_ms = ms_since(t0);
			break;
		}
		settled_before = now_settled;
	}
	return t;
}

look_preview::timing look_preview::show(int base, int costume, const fighter_look::Look &look)
{
	timing t;
	if (!m_board || m_before.empty() || base < 0 || base > 10) return t;
	model2a &m = *m_board;
	const auto t0 = clock_::now();
	m_still = false;   // (the camera's place taken again from this look's READY)
	if (!m_demo.empty()) { m.set_preview(1 - m_side, true); m_demo_saved = false; m_held[0] = m_held[1] = m_held[2] = 0; }   // (a demonstration on: again from this look's READY)
	// (another fighter, costume or stance: from the select, worn as a match wears it; so too a look that wears the hidden
	// opponent's parts: the drawing tells the sides apart by their fighters' models, and the opponent changed on READY's
	// state (once worn here) was drawn while the parts the two shared were hidden on the side shown: a fresh opponent
	// picked at the select instead, as replay does)
	if (m_ready.empty() || base != m_base || costume != m_costume || stance_of(base, costume, look) != m_stance || m_stage != m_ready_stage ||
	    (used(base, costume, look) >> m_p2 & 1)) {
		const int was = m_frames;
		t.replayed = true;
		t.ok = replay(base, costume, look) && !m.check_look(look, base, costume).refused();
		t.first_frame = t.complete_frame = m_frames - was;
		t.first_ms = t.complete_ms = ms_since(t0);
		return t;
	}
	if (!m.load_state(m_ready.data(), m_ready.size())) return t;
	t.load_ms = ms_since(t0);
	const auto t1 = clock_::now();
	t.ok = m.wear_look_now(m_side, look, base, costume);
	t.build_ms = ms_since(t1);
	m.freecam_fighters();   // (the camera's: each side's models, as worn now)
	return watch(t0, t);
}

const bitmap_rgb32 &look_preview::step()
{
	if (!m_demo.empty()) demo_frame();
	else frame();
	m_last = &m_board->render_smooth(1.0f);
	return *m_last;
}

void look_preview::step(uint32_t *out, size_t stride)
{
	if (!m_demo.empty()) demo_frame();
	else frame();
	m_last = nullptr;   // (not in the board's own picture: picture() draws it there if asked)
	m_board->render_smooth(1.0f, out, stride, false);
}

// The demonstration (demo): a script's steps parsed; started from READY with the look as it's worn now
void look_preview::demo(const std::string &script, bool opponent)
{
	if (script == m_demo_script && opponent == m_demo_opponent) return;
	model2a &m = *m_board;
	if (!m_demo.empty() && m_demo_saved) {   // (the last one's: READY again, held, the other hidden)
		m.load_state(m_demo_state.data(), m_demo_state.size());
		m.set_preview(1 - m_side, true);
		m_held[0] = m_held[1] = m_held[2] = 0;
	}
	m_demo.clear();
	m_still = false;
	m_demo_script = script;
	m_demo_opponent = opponent;
	m_demo_saved = false;
	size_t a = 0;
	while (a < script.size()) {
		size_t e = script.find(' ', a);
		if (e == std::string::npos) e = script.size();
		const std::string t = script.substr(a, e - a);
		a = e + 1;
		if (t.empty()) continue;
		demo_step st;
		std::string body = t;
		if (body.rfind("o:", 0) == 0) { st.who = 1; body = body.substr(2); }
		if (body.rfind("walk:", 0) == 0) { st.walk = true; st.mask = "f"; st.frames = atoi(body.c_str() + 5); }
		else if (body.rfind("w:", 0) == 0) { st.mask = "-"; st.frames = atoi(body.c_str() + 2); }
		else {
			const size_t c = body.rfind(':');
			if (c == std::string::npos) continue;
			st.mask = body.substr(0, c);
			st.frames = atoi(body.c_str() + c + 1);
		}
		if (st.frames > 0) m_demo.push_back(st);
		// (a walk in, then let go 20 frames, as vf2moves' probe stood when it found the rows' moves: a throw pressed from the
		// walk (forward never let go) came out as the base's own →P instead)
		if (st.walk) m_demo.push_back(demo_step{ st.who, "-", 20, false });
	}
}

void look_preview::demo_begin()
{
	model2a &m = *m_board;
	if (!m_demo_saved) { m.save_state(m_demo_state); m_demo_saved = true; m_demo_reach = 0; }
	else m.load_state(m_demo_state.data(), m_demo_state.size());
	m.set_preview(m_demo_opponent ? -1 : 1 - m_side, false);
	m_demo_at = 0;
	m_demo_left = m_demo.empty() ? 0 : m_demo.front().frames;
	m_demo_tail = 50;
	m_demo_frozen = false;
	m_held[0] = m_held[1] = m_held[2] = 0;
}

void look_preview::demo_frame()
{
	model2a &m = *m_board;
	if (!m_demo_saved || (m_demo_at >= m_demo.size() && m_demo_tail <= 0)) demo_begin();
	auto x_of = [&](int pl) { const u32 b = m.peek32(0x500804 + 4 * u32(pl)); const u32 v = b ? m.peek32(b + 0x18) : 0; float f; memcpy(&f, &v, 4); return f; };
	auto mask = [&](const std::string &s, int pl) {
		const bool right = x_of(pl) < x_of(1 - pl);   // (forward: toward the other)
		uint8_t b = 0;
		for (char c : s) {
			if (c == 'f') b |= right ? 0x40 : 0x80;
			if (c == 'b') b |= right ? 0x80 : 0x40;
			if (c == 'd') b |= 0x10;
			if (c == 'u') b |= 0x20;
			if (c == 'P') b |= 0x01;
			if (c == 'K') b |= 0x02;
			if (c == 'G') b |= 0x04;
		}
		return b;
	};
	// (a walk in stops as close as vf2moves' probe stood to find the rows' moves: a throw's range is that close)
	constexpr float CLOSE = 0.95f;
	m_held[1] = m_held[2] = 0;
	if (m_demo_at < m_demo.size()) {
		const demo_step &st = m_demo[m_demo_at];
		const int pl = st.who ? 1 - m_side : m_side;
		const u32 b = m.peek32(0x500804 + 4 * u32(m_side));
		float dist = 9;
		if (b) { const u32 v = m.peek32(b + 0x5f4); memcpy(&dist, &v, 4); }
		if (!(st.walk && dist < CLOSE)) m_held[1 + pl] = mask(st.mask, pl);
		if (--m_demo_left <= 0 || (st.walk && dist < CLOSE)) {
			m_demo_at++;
			m_demo_left = m_demo_at < m_demo.size() ? m_demo[m_demo_at].frames : 0;
		}
	}
	else m_demo_tail--;
	frame();
}

const bitmap_rgb32 &look_preview::picture() { return m_last ? *m_last : *(m_last = &m_board->render_smooth(1.0f)); }

void look_preview::camera(float yaw, float distance, float height)
{
	m_yaw = yaw;
	m_distance = std::clamp(distance, 0.6f, 4.2f);
	m_height = std::clamp(height, -1.f, 1.f);
}

void look_preview::across(float x, float y)
{
	m_across[0] = std::clamp(x, -0.95f, 0.95f);
	m_across[1] = std::clamp(y, -0.95f, 0.95f);
}

// The free camera put round the side shown each picture (model2_video's pilot, in the view it stays put in: u the
// world's up, h0 level ahead and s0 right as it came on). The fighter's own facing: level, toward the other (their
// models' middles); their left up crossed with it (the board's world is left-handed). VF4's yaw from their left side
// (0) round to their front (90) and right side (180): VF2's fighters stand with their chest turned 5 to 45 degrees to
// their right of the line to the other (their shoulders: VF2_PILOT_LOG), so 135, front-right, shows the face
// three-quarter and the chest nearly square on, as VF4's does. The point looked at: their middle in their stance,
// LOOK_UP above their lowest model (their ankles) and LOOK_AHEAD before their models' middle (a stance leans forward:
// the fists, the lead foot); the distance VF4's, scaled by the two views' heights (VF4's 45 degrees, VF2's from the
// game's focal length: 384 lines at 600, 35.5); the camera level, then moved along its own right and up so the
// fighter's middle is drawn where across() says
void look_preview::pilot()
{
	m_board->set_freecam_pilot([this](model2_video::freecam_pilot_state &st) {
		const int me = m_side, him = 1 - m_side;
		if (!st.side_ok[me]) return;
		constexpr double LOOK_UP = 0.58, LOOK_AHEAD = 0.15, VF4_HALF = 0.41421356;   // (tan 22.5 degrees: VF4's half view)
		constexpr double STILL_REACH = 0.3;   // (the fighter further than this from where the camera's kept: taken again)
		auto dot = [](const double *a, const double *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
		double f[3];
		for (int r = 0; r < 3; r++) f[r] = st.side_ok[him] ? st.side[him][r] - st.side[me][r] : st.s0[r];
		const double fu = dot(f, st.u);
		for (int r = 0; r < 3; r++) f[r] -= fu * st.u[r];
		double n = std::sqrt(dot(f, f));
		if (n < 1e-6) { for (int r = 0; r < 3; r++) f[r] = st.s0[r]; n = 1; }
		for (double &x : f) x /= n;
		double left[3] = { st.u[1] * f[2] - st.u[2] * f[1], st.u[2] * f[0] - st.u[0] * f[2], st.u[0] * f[1] - st.u[1] * f[0] };   // (up x forward: the board's world is left-handed)
		// (a demonstration: the camera's way as it began, so a throw's turn or a dash doesn't swing it; looking at the
		// fighter, or at both when the other's drawn; pulled back to keep what they've reached so far, a throw's from the
		// fighter's left and a little above)
		const bool demo_on = !m_demo.empty() && m_demo_saved, both = demo_on && m_demo_opponent && st.side_ok[him];
		// (the showroom: the fighter's place, their lowest model and the way they face as their stance first showed, kept:
		// their models' middles sway with the stance's breathing, and the camera went with them, the stage behind moving
		// to and fro (the owner); VF4's looks at the fighter's own place, which stands still. Taken again if they move off it)
		if (!demo_on) {
			// (the raft, stage 2: the world the free camera stays put in is the stage's pieces that sat still, and there the
			// raft's and the river's take turns at being the most, the river's a frame in four: on those the raft, the
			// fighter and the game's camera all go 0.037 down the river in it, and the place kept was left behind: the
			// raft and the fighter crossed the picture in steps, then back at once when taken again 0.3 away, every 40
			// frames. A frame the game's camera goes so far in (never at READY but so: it holds still on the floor), the
			// place goes with it, less the camera's own drift over the raft, a frame's as in the last frame it wasn't so)
			constexpr double CARRIED = 0.01;
			double went[3];
			for (int r = 0; r < 3; r++) went[r] = st.gp[r] - m_still_cam[r];
			if (!m_still) m_still_sway[0] = m_still_sway[1] = m_still_sway[2] = 0;
			else if (dot(went, went) > CARRIED * CARRIED) for (int r = 0; r < 3; r++) m_still_at[r] += went[r] - m_still_sway[r];
			else memcpy(m_still_sway, went, sizeof went);
			memcpy(m_still_cam, st.gp, sizeof m_still_cam);
			double off[3];
			for (int r = 0; r < 3; r++) off[r] = st.side[me][r] - m_still_at[r];
			const double ou = dot(off, st.u);
			for (int r = 0; r < 3; r++) off[r] -= ou * st.u[r];
			if (!m_still || dot(off, off) > STILL_REACH * STILL_REACH) {
				memcpy(m_still_at, st.side[me], sizeof m_still_at); memcpy(m_still_f, f, sizeof f); memcpy(m_still_left, left, sizeof left);
				m_still_low = st.low[me];
				m_still = true;
			}
			memcpy(f, m_still_f, sizeof f); memcpy(left, m_still_left, sizeof left);
		}
		const double *mine = demo_on ? st.side[me] : m_still_at;
		const double low = demo_on ? st.low[me] : m_still_low;
		if (demo_on) {
			if (!m_demo_frozen) { memcpy(m_demo_f, f, sizeof f); memcpy(m_demo_left_dir, left, sizeof left); m_demo_frozen = true; }
			memcpy(f, m_demo_f, sizeof f); memcpy(left, m_demo_left_dir, sizeof left);
		}
		const double half = st.focal[1] > 0 ? 192.0 / st.focal[1] : VF4_HALF;   // (the view's half height at a distance of 1)
		double centre[3];
		for (int r = 0; r < 3; r++) centre[r] = both ? (mine[r] + st.side[him][r]) / 2 : mine[r];
		if (demo_on) {   // (how far from the middle they've been: a kick's foot, a dash's travel, both of a throw)
			for (int pl : { me, him }) {
				if (!st.side_ok[pl] || (pl == him && !both)) continue;
				double v[3];
				for (int r = 0; r < 3; r++) v[r] = st.side[pl][r] - centre[r];
				m_demo_reach = std::max(m_demo_reach, std::sqrt(dot(v, v)));
			}
		}
		const double yaw_deg = both ? 0.0 : double(m_yaw);
		const double a = yaw_deg * 3.14159265358979323846 / 180;
		const double want = demo_on ? std::max(double(m_distance), (both ? 3.5 : 2.9) + 1.3 * m_demo_reach) : double(m_distance);
		const double d = want * VF4_HALF / half;
		const double base = dot(centre, st.u);
		double dir[3], at[3], look[3];
		for (int r = 0; r < 3; r++) {
			dir[r] = std::cos(a) * left[r] + std::sin(a) * f[r] + (both ? 0.21 * st.u[r] : 0);
			at[r] = centre[r] + (low + LOOK_UP + double(m_height) - base) * st.u[r] + (both ? 0 : LOOK_AHEAD) * f[r];
		}
		{ const double dn = std::sqrt(dot(dir, dir)); for (double &x : dir) x /= dn; }
		for (int r = 0; r < 3; r++) look[r] = -dir[r];
		// (the camera's right, level: up crossed with the way it looks; the fighter drawn across x and up y of the half
		// width and height: the camera moved the other way)
		const double right[3] = { st.u[1] * look[2] - st.u[2] * look[1], st.u[2] * look[0] - st.u[0] * look[2], st.u[0] * look[1] - st.u[1] * look[0] };
		const double hh = d * half, hw = hh * double(m_board->aspect()) / (4.0 / 3.0) * (4.0 / 3.0);
		for (int r = 0; r < 3; r++) st.p[r] = at[r] + d * dir[r] - double(m_across[0]) * hw * right[r] - double(m_across[1]) * hh * st.u[r];
		st.yaw = std::atan2(dot(look, st.s0), dot(look, st.h0));
		st.pitch = std::asin(std::clamp(dot(look, st.u), -1.0, 1.0));
		if (getenv("VF2_PILOT_LOG")) {   // TESTONLY
			double chest = 0;
			if (st.arms_ok[me]) {
				double sv[3];
				for (int r = 0; r < 3; r++) sv[r] = st.arm[me][1][r] - st.arm[me][0][r];
				const double nv[3] = { st.u[1] * sv[2] - st.u[2] * sv[1], st.u[2] * sv[0] - st.u[0] * sv[2], st.u[0] * sv[1] - st.u[1] * sv[0] };
				chest = std::atan2(dot(nv, left), dot(nv, f)) * 180 / 3.14159265;
			}
			fprintf(stderr, "pilot: side %d focal %.0f, yaw %.1f, distance %.2f, arms %d, u x (arm6 - arm3) at %.1f degrees from the line to the other (+ their left, - their right)\n", me, st.focal[1], st.yaw * 180 / 3.14159265, d, st.arms_ok[me], chest);
		}
	});
}
