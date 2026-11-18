// Game > Customize's preview, its engine side (look_preview.h)
#include "look_preview.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {
using clock_ = std::chrono::steady_clock;
double ms_since(clock_::time_point t) { return std::chrono::duration<double, std::milli>(clock_::now() - t).count(); }
constexpr int PICK_P = 0x01, PICK_K = 0x02, RIGHT = 0x40, LEFT = 0x80;
constexpr int SHOW_FRAMES = 12;   // (a look's frames from READY: its textures and colours are in within 3 to 5)
}

look_preview::look_preview(const std::string &zip)
{
	romset::result roms = romset::load(zip);
	if (!roms.ok) return;
	m_board = std::make_unique<model2a>(std::move(roms));
	m_board->set_sound(false);
}

void look_preview::frame()
{
	model2a &m = *m_board;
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
	for (int i = 0; i < 120 && !m.force_free_play() && !m.free_play(); i++) m.run_frame();
	m.shorten_warning();
	m.set_preview(1, true);
	if (!m.apply_random_fighters() || !m.random_fighters_on()) return false;
	m.random_fighters_decode();   // (every texture a part may take, decoded once: a look then costs a few ms)
	m.reset();
	m.forget_boot();
	for (int i = 0; i < 3000 && !m.past_boot(); i++) frame();
	m.set_hud_hidden(true);
	m.set_smooth(true);
	m_booted = m.past_boot();
	return m_booted;
}

// The select's cursor for a player moved to a fighter's slot and picked (P the first costume, K the second): the
// select's object for the player ([50083c] / [500840], +6 its cursor), the slots' fighters at the table the select's
// first ldib names (0x32140)
bool look_preview::pick(int pl, int fighter, int costume)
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
		if (cursor == want) { press(1 + pl, costume ? PICK_K : PICK_P, 2); frame(); return true; }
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
	if (l.moves == MOVES_OWN) return VF2.record_of(VF2.index_of(base), costume);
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
	if (l.voice == OWN) l.voice = int8_t(base);
	if (l.outfit == OWN && !l.main) l.outfit = int8_t(base);
	return l;
}
}

// From the select's state to READY: player 1 picks the base fighter in the costume (Dural, whom the select hasn't:
// Akira, the look made hers), wearing the look as a match does (set_custom_looks: made on their carrier at the VS
// screen; a look as made, or refused, the fighter as made), player 2 a fighter the look doesn't use (never drawn)
bool look_preview::replay(int base, int costume, const fighter_look::Look &look)
{
	using namespace fighter_look;
	model2a &m = *m_board;
	if (!m.load_state(m_select.data(), m_select.size())) return false;
	m.set_freecam(false);
	m.set_smooth(false);   // (no frame's lists kept on the way: on again at READY, for the free camera's pictures)
	const int p1 = base == 9 ? 0 : base;
	Look looks[11];
	looks[p1] = base == p1 ? look : rebased(look, base);
	m.set_custom_looks(0, looks, 11);
	m.set_custom_looks(1, nullptr, 0);
	const unsigned u = used(base, costume, look);
	m_p2 = -1;
	for (int f : { 10, 0, 1, 2, 3, 4, 5, 6, 7, 8 }) if (f != p1 && !(u >> f & 1)) { m_p2 = f; break; }
	if (m_p2 < 0 || !pick(0, p1, VF2.cast[VF2.index_of(base)].costumes > 1 ? costume : 0) || !pick(1, m_p2, 0)) return false;
	for (int i = 0; i < 3000 && !(m.game_mode() == 9 && m.workram()[0x30] == 7); i++) frame();
	if (m.game_mode() != 9 || m.workram()[0x30] != 7) return false;
	{   // (player 1's fighter: the base picked (its carrier if the look's worn), player 2's the one picked)
		const u32 b1 = m.peek32(0x500804), b2 = m.peek32(0x500808);
		const int f1 = m.read_byte(b1 + 0x1b0), f2 = m.read_byte(b2 + 0x1b0);
		if ((f1 != 11 && f1 % 13 != p1) || f2 % 13 != m_p2) { fprintf(stderr, "look_preview: picked %d and %d, not %d and %d\n", f1, f2, p1, m_p2); return false; }
	}
	for (int i = 0; i < 8; i++) frame();   // (READY a moment in, the countdown held)
	m_base = base;
	m_costume = costume;
	m_stance = stance_of(base, costume, look);
	m.set_smooth(true);
	m.save_state(m_ready);
	// READY's own first pictures (no change), what a look's are told from
	m.set_freecam(true);
	m.freecam_fighters(0);
	m_plain.clear();
	for (int k = 0; k < SHOW_FRAMES; k++) {
		frame();
		const bitmap_rgb32 &b = m.render_smooth(1.0f);
		m_plain.emplace_back(b.data(), b.data() + size_t(b.width()) * size_t(b.height()));
	}
	return true;
}

bool look_preview::start(int base, int costume, const fighter_look::Look &look)
{
	if (!m_board || base < 0 || base > 10) return false;
	if (!m_booted && !boot()) return false;
	model2a &m = *m_board;
	if (m_select.empty()) {   // (from the boot's end, the attract: a versus, both in from Start, its select saved)
		for (int i = 0; i < 60; i++) frame();
		press(0, 0x30, 6);
		for (int i = 0; i < 60; i++) frame();
		press(0, 0x30, 6);
		for (int i = 0; i < 600 && m.game_mode() != 7; i++) frame();
		for (int i = 0; i < 30; i++) frame();
		if (m.game_mode() != 7) return false;
		m.save_state(m_select);
		pilot();
	}
	return show(base, costume, look).ok;
}

look_preview::timing look_preview::watch(std::chrono::steady_clock::time_point t0, timing t)
{
	model2a &m = *m_board;
	for (int k = 0; k < SHOW_FRAMES; k++) {
		frame();
		const bitmap_rgb32 &b = m.render_smooth(1.0f);
		if (t.first_frame < 0 && size_t(k) < m_plain.size() && m_plain[size_t(k)].size() == size_t(b.width()) * size_t(b.height()) &&
		    memcmp(m_plain[size_t(k)].data(), b.data(), m_plain[size_t(k)].size() * 4)) {
			t.first_frame = k + 1;
			t.first_ms = ms_since(t0);
		}
		if (m.look_settled(0)) {
			t.complete_frame = k + 1;
			t.complete_ms = ms_since(t0);
			break;
		}
	}
	return t;
}

look_preview::timing look_preview::show(int base, int costume, const fighter_look::Look &look)
{
	timing t;
	if (!m_board || m_select.empty() || base < 0 || base > 10) return t;
	model2a &m = *m_board;
	const auto t0 = clock_::now();
	if (m_ready.empty() || base != m_base || costume != m_costume || stance_of(base, costume, look) != m_stance) {
		// (another fighter, costume or stance: from the select, worn as a match wears it)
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
	// (the hidden opponent never one whose parts the look wears: the drawing tells the sides apart by their models)
	if (used(base, costume, look) >> m_p2 & 1)
		for (int f : { 10, 0, 1, 2, 3, 4, 5, 6, 7, 8 })
			if (!(used(base, costume, look) >> f & 1)) { m.wear_look_now(1, fighter_look::Look{}, f, 0); break; }
	t.ok = m.wear_look_now(0, look, base, costume);
	t.build_ms = ms_since(t1);
	m.freecam_fighters(0);   // (the camera's: player 1's models, as worn now)
	return watch(t0, t);
}

void look_preview::step()
{
	if (!m_board) return;
	frame();
	m_board->render_smooth(1.0f);
}

const bitmap_rgb32 &look_preview::picture() { return m_board->render_smooth(1.0f); }

void look_preview::camera(float yaw, float distance, float height)
{
	m_yaw = yaw;
	m_distance = std::clamp(distance, 0.6f, 4.2f);
	m_height = std::clamp(height, -1.f, 1.f);
}

// The free camera put round player 1 each picture (model2_video's pilot, in the view it stays put in: u the world's up,
// h0 level ahead and s0 right as it came on, the game's camera at READY looking across the fighters, player 1 on the
// left facing right): VF4's yaw from the fighter's left side (h0's way, beyond them) round to their front (s0's) and
// right (towards the game's camera), the distance from the point looked at (player 1's middle, their models' middle
// place), level, the height moving both
void look_preview::pilot()
{
	m_board->set_freecam_pilot([this](model2_video::freecam_pilot_state &st) {
		if (!st.mid_ok) return;
		const double a = double(m_yaw) * 3.14159265358979323846 / 180, d = double(m_distance);
		double dir[3], at[3];
		for (int r = 0; r < 3; r++) {
			dir[r] = std::cos(a) * st.h0[r] + std::sin(a) * st.s0[r];
			at[r] = st.mid[r] + double(m_height) * st.u[r];
			st.p[r] = at[r] + d * dir[r];
		}
		st.yaw = std::atan2(-std::sin(a), -std::cos(a));
		st.pitch = 0;
	});
}
