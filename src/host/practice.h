// Practice mode (Main menu > Practice): a versus against a dummy that never ends (both energies kept full, the
// clock held, no ring outs), with each hit's damage and both players' inputs on screen. The game's own pieces do the
// fight (Cheats > Fight switches, the select); this is what practice adds: the dummy's inputs, the damage read off the
// energies before they're refilled, and the inputs' history. No board here: the host feeds it each frame.
#pragma once
#include <random>
#include <cstdio>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace practice {

// The players' inputs as the host has them (pressed = 1; board.h's IN_*)
constexpr uint8_t P = 0x01, K = 0x02, G = 0x04, DOWN = 0x10, UP = 0x20, RIGHT = 0x40, LEFT = 0x80;
inline uint8_t mirror(uint8_t v) { return uint8_t((v & ~(RIGHT | LEFT)) | ((v & RIGHT) ? LEFT : 0) | ((v & LEFT) ? RIGHT : 0)); }   // (left and right swapped)

// The dummy's fighter (Practice's setting 0-10): the select's ten, as the game numbers them (random_fighter.cpp's NAME),
// then Dural (9: not on the select, put in player 2's record at the VS screen as the CPU's fighter is)
constexpr int N_FIGHTERS = 11, DURAL = 9;
constexpr int FIGHTER_ID[N_FIGHTERS] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 10, DURAL };
constexpr const char *FIGHTER_NAME[N_FIGHTERS] = { "Akira", "Jacky", "Sarah", "Kage", "Lau", "Jeffry", "Pai", "Wolf", "Shun", "Lion", "Dural" };
// Practice > Stage's 1-11 (work RAM 0x64 0-9, 11): whose stage each is, the arcade's order of opponents (1P, each fought
// on its own stage: 0x64 0 Lau, 1 Sarah, ... 9 Akira; Dural's 11, as 10 in the arcade's run)
constexpr const char *STAGE_FIGHTER[11] = { "Lau", "Sarah", "Shun", "Pai", "Lion", "Jeffry", "Kage", "Jacky", "Wolf", "Akira", "Dural" };

// The dummy: what player 2 does. Guard is VF's own button: standing it guards highs and mids, crouching (Down) lows
enum Dummy { STAND, CROUCH, GUARD, GUARD_CROUCH, GUARD_RANDOM, CPU, COUNTER, PLAYBACK, N_DUMMY };   // (COUNTER: guards, then counters; PLAYBACK: a recording, on a loop)

// COUNTER's moves (Practice's Counter): the buttons, and a direction as the dummy faces (f toward the other fighter)
enum Dir { NONE, FWD, BACK, DOWN_, DOWN_FWD, DOWN_BACK, UP_, UP_FWD, UP_BACK };
struct CounterMove { const char *name; Dir dir; uint8_t buttons; };
constexpr CounterMove COUNTERS[] = {   // (every direction with every button; 18: d+P, the default)
	{ "P", NONE, 0x01 }, { "K", NONE, 0x02 }, { "P+K", NONE, 0x03 }, { "P+G", NONE, 0x05 }, { "K+G", NONE, 0x06 }, { "P+K+G", NONE, 0x07 },
	{ "f+P", FWD, 0x01 }, { "f+K", FWD, 0x02 }, { "f+P+K", FWD, 0x03 }, { "f+P+G", FWD, 0x05 }, { "f+K+G", FWD, 0x06 }, { "f+P+K+G", FWD, 0x07 },
	{ "b+P", BACK, 0x01 }, { "b+K", BACK, 0x02 }, { "b+P+K", BACK, 0x03 }, { "b+P+G", BACK, 0x05 }, { "b+K+G", BACK, 0x06 }, { "b+P+K+G", BACK, 0x07 },
	{ "d+P", DOWN_, 0x01 }, { "d+K", DOWN_, 0x02 }, { "d+P+K", DOWN_, 0x03 }, { "d+P+G", DOWN_, 0x05 }, { "d+K+G", DOWN_, 0x06 }, { "d+P+K+G", DOWN_, 0x07 },
	{ "df+P", DOWN_FWD, 0x01 }, { "df+K", DOWN_FWD, 0x02 }, { "df+P+K", DOWN_FWD, 0x03 }, { "df+P+G", DOWN_FWD, 0x05 }, { "df+K+G", DOWN_FWD, 0x06 }, { "df+P+K+G", DOWN_FWD, 0x07 },
	{ "db+P", DOWN_BACK, 0x01 }, { "db+K", DOWN_BACK, 0x02 }, { "db+P+K", DOWN_BACK, 0x03 }, { "db+P+G", DOWN_BACK, 0x05 }, { "db+K+G", DOWN_BACK, 0x06 }, { "db+P+K+G", DOWN_BACK, 0x07 },
	{ "u+P", UP_, 0x01 }, { "u+K", UP_, 0x02 }, { "u+P+K", UP_, 0x03 }, { "u+P+G", UP_, 0x05 }, { "u+K+G", UP_, 0x06 }, { "u+P+K+G", UP_, 0x07 },
	{ "uf+P", UP_FWD, 0x01 }, { "uf+K", UP_FWD, 0x02 }, { "uf+P+K", UP_FWD, 0x03 }, { "uf+P+G", UP_FWD, 0x05 }, { "uf+K+G", UP_FWD, 0x06 }, { "uf+P+K+G", UP_FWD, 0x07 },
	{ "ub+P", UP_BACK, 0x01 }, { "ub+K", UP_BACK, 0x02 }, { "ub+P+K", UP_BACK, 0x03 }, { "ub+P+G", UP_BACK, 0x05 }, { "ub+K+G", UP_BACK, 0x06 }, { "ub+P+K+G", UP_BACK, 0x07 },
};
constexpr int N_COUNTERS = int(sizeof COUNTERS / sizeof COUNTERS[0]);
constexpr size_t RECORD_MAX = 600;   // (a recording's frames: 10 s)
constexpr int N_SLOTS = 3, SLOT_RANDOM = N_SLOTS;   // (recordings kept; Practice > Recording's choices: one of them, or Random)

struct DummyInput {
	int kind = GUARD;
	uint32_t rng = 0x9e3779b9u;
	bool low = false;           // (GUARD_RANDOM: crouching now)
	std::vector<uint8_t> recs[N_SLOTS];   // (PLAYBACK: the inputs recorded, a frame each; none: it stands)
	uint64_t made[N_SLOTS] = {};   // (each recording's order made, 0 none: Random records over the oldest once all are made)
	uint64_t n_made = 0;
	int slot = 0;               // (PLAYBACK: the recording played, or SLOT_RANDOM: a recorded one picked at random each time round)
	int playing = -1;           // (the recording playing now, -1 none yet)
	size_t at = 0;
	int hold = 0;               // (GUARD_RANDOM: frames left before it may switch)
	int counter = 3;            // (COUNTER: its move, COUNTERS')
	bool guarded = false, hit = false;   // (COUNTER: a strike guarded and not answered yet; hit or thrown, not over it yet)
	int rest = 0;               // (COUNTER: frames left with nothing held after its move)
	int fire = 0;               // (COUNTER: frames left of the move held)
	int last = 0, since = 0;    // (COUNTER: the frame before's stun; frames since the impact, its countdown set by the third)
	// The dummy's input for the next frame (pressed = 1); CPU: none (the game plays it). COUNTER's, from the game: stun,
	// the dummy's stun now (its record's +0x1a4: 0 free, 3 the impact, then 4 and 2 a guard's, 1 and 5 a hit's); hurt, it
	// lost energy this frame; facing_right, which way it faces; attacked, player 1's strike is on its way; left,
	// its stun's own countdown, in frames (a move's taken from 11 on)
	uint8_t next(int stun = 0, bool hurt = false, bool facing_right = false, bool attacked = false, int left = 0)
	{
		switch (kind) {
		case COUNTER: {
			// (the game takes a move before the guard's stun is over and starts it the first frame it can: pressed once, as the
			// stun's own countdown runs out. It waited till the dummy was free, too late to punish much (Gazuaaa's report).
			// While player 1's next strike is coming (a string) it guards on; hit or thrown, guard on)
			if (stun == 3 && last != 3 && !hit) { guarded = true; since = fire = rest = 0; }   // (an impact on it: a guard's or a hit's)
			else since++;
			last = stun;
			if (hurt) { hit = true; guarded = false; fire = rest = 0; }   // (energy lost: a hit, a throw)
			if (hit && stun == 0) hit = false;   // (over it)
			if (rest > 0) { rest--; return 0; }   // (after the move: no guard till it's over, else G cancels it)
			if (guarded && !attacked && since >= 3 && left <= 8) { fire = 4; guarded = false; }
			if (fire > 0) {   // (the move, held a few frames)
				if (--fire == 0) rest = 40;
				const CounterMove &c = COUNTERS[counter];
				const uint8_t f = facing_right ? RIGHT : LEFT, b = facing_right ? LEFT : RIGHT;
				const uint8_t v = c.dir == DOWN_ || c.dir == DOWN_FWD || c.dir == DOWN_BACK ? DOWN : c.dir == UP_ || c.dir == UP_FWD || c.dir == UP_BACK ? UP : 0;
				const uint8_t h = c.dir == FWD || c.dir == DOWN_FWD || c.dir == UP_FWD ? f : c.dir == BACK || c.dir == DOWN_BACK || c.dir == UP_BACK ? b : 0;
				return uint8_t(c.buttons | v | h);
			}
			return G;
		}
		case CROUCH: return DOWN;
		case GUARD: return G;
		case GUARD_CROUCH: return uint8_t(DOWN | G);
		case GUARD_RANDOM:
			if (--hold <= 0) {   // (a new stance every 0.3 to 1.3 s, either at random)
				rng = rng * 1664525u + 1013904223u;
				low = (rng >> 16) & 1;
				hold = 20 + int((rng >> 8) % 60);
			}
			return uint8_t(G | (low ? DOWN : 0));
		case PLAYBACK: {   // (kept as if facing left: turned round when it faces right, so forward stays forward after a switch of sides)
			if (playing < 0 || at >= recs[playing].size()) { playing = pick(); at = 0; }   // (each time round: Random's pick again)
			if (playing < 0) return 0;
			const uint8_t v = recs[playing][at++];
			return facing_right ? mirror(v) : v;
		}
		default: return 0;
		}
	}
	void restart() { at = 0; playing = -1; }   // (Playback from a recording's top, Random's pick made again)
	// The recording Playback plays next: the one chosen, or Random's pick of those made (-1 none)
	int pick()
	{
		if (slot < N_SLOTS) return recs[slot].empty() ? -1 : slot;
		int have[N_SLOTS], n = 0;
		for (int i = 0; i < N_SLOTS; i++) if (!recs[i].empty()) have[n++] = i;
		if (n == 0) return -1;
		rng = rng * 1664525u + 1013904223u;
		return have[(rng >> 16) % unsigned(n)];
	}
	// The recording Record dummy makes: the one chosen; on Random the first not made yet, or else the oldest
	int record_slot() const
	{
		if (slot < N_SLOTS) return slot;
		int old = 0;
		for (int i = 0; i < N_SLOTS; i++) {
			if (recs[i].empty()) return i;
			if (made[i] < made[old]) old = i;
		}
		return old;
	}
	void keep_recordings(DummyInput &from)   // (the recordings carried over to a new practice_state)
	{
		for (int i = 0; i < N_SLOTS; i++) { recs[i] = std::move(from.recs[i]); made[i] = from.made[i]; }
		n_made = from.n_made;
	}
	bool any() const { for (const auto &r : recs) if (!r.empty()) return true; return false; }
};

// Practice's Random stage: 1 to n, never the last one's again (the game's own first stage came every time: its counter
// starts over with each Start)
inline int random_stage(int n)
{
	static int last = 0;
	static std::mt19937 rng{ std::random_device{}() };
	int s = std::uniform_int_distribution<int>(1, last ? n - 1 : n)(rng);
	if (last && s >= last) s++;
	return last = s;
}

// Each hit's damage and a combo's total, read off a fighter's energy each frame before it's refilled. A hit carries
// the combo on only while the fighter has been in a hit's stun, in the air or in a throw every frame since the one
// before. Its record's +0x1a5, the game's state: 0 in a hit's stun (+0x1a4 3, 1, 5; then 4, its recovery, guardable), 0x40 knocked off its feet
// (+0x1a4 bit 4 while in the air, bit 6 while thrown; neither once it's landed), 0x80 lying down, 0x88 getting up
// from it, 8 crouching or getting up, 2 standing free, 16 moving or attacking, 32 guarding. Landed, down, free,
// guarding or acting ends it: a hit on a fighter on the ground or getting up starts a new one. Kept too: the damage
// taken since practice started, and the best combo's
struct Damage {
	static constexpr int COMBO_GAP = 24, SHOW = 150;   // (frames: a combo's hits apart at most when the state isn't known; shown 2.5 s after the last)
	// The bar put back early (before it's hidden, SHOW after the last hit) only once the fighter's been able to act this
	// long: it filled at once as it could, and a late hit after a knee combo found it full (foops' and Gazuaaa's report)
	static constexpr int REFILL_WAIT = 60;   // (frames, about a second)
	int last = -1;              // (the energy last frame; -1 not known yet)
	int free_for = 0;           // (frames since it was)
	int hit = 0, hits = 0, total = 0, all = 0, best = 0;
	uint64_t at = 0;            // (the frame of the last hit)
	bool any = false;
	bool free = true;           // (the fighter's been out of a hit's stun or the air since the last hit: the next starts a combo)
	// a state (+0x1a5, and +0x1a4 in bits 8-15) that keeps a combo going: in a hit's stun, in the air, in a throw. The
	// stun's last step, +0x1a4 4, is its recovery: a fighter holding Guard blocks a jab landing in it (from its first
	// frame), so a hit then isn't a true combo; 3, 1, 5 before it can't be guarded
	// On the floor after a knockdown, lying or not yet up (+0x1a4 0x21 with +0x1a5's 0x40 or 0x80; logged: 4021 lying,
	// 14221, 18021 and 18821 till it stands, 8825 then): a hit there (a pounce, a slide, a low kick on the bounce) is
	// the combo's, as VF3's
	static bool helpless(int state) { return ((state & 0xff) == 0 && (state >> 8) != 4) || ((state & 0xc0) == 0x40 && (state & 0x5000)) || ((state & 0xc0) && ((state >> 8) & 0x7d) == 0x21); }   // (0x23 a frame as it changes)
	// a frame's energy: a fall is a hit. state: the fighter's record's +0x1a5 | +0x1a4 << 8 (-1 not known: hits COMBO_GAP apart at most)
	void frame(int energy, uint64_t now, int state = -1)
	{
		if (last >= 0 && energy < last) {
			const int d = last - energy;
			const bool on = state >= 0 ? !free : now - at <= uint64_t(COMBO_GAP);   // (free: as the frame before had it)
			if (any && on) { hits++; total += d; }
			else { hits = 1; total = d; }
			hit = d; at = now; any = true; all += d; free = false;
			if (total > best) best = total;
			free_for = 0;
		} else if (state >= 0 && !helpless(state)) free = true;
		if (free) free_for++;
		last = energy;
	}
	void refilled(int energy) { last = energy; }   // (Infinite energy put it back: not a hit)
	// What the energy's to be this frame, of `full` (the note at its use)
	int bar(int e, int full, uint64_t now) const
	{
		const int low = (full * 2 + 4) / 5;
		if (any && !free) return e < low ? low : e;
		return e <= low || (e * 3 < full * 2 && free_for >= REFILL_WAIT) || !shown(now) ? full : e;
	}
	void reset() { *this = Damage(); }
	bool shown(uint64_t now) const { return any && now - at <= uint64_t(SHOW); }
	std::string text() const
	{
		if (!any) return "";
		if (hits > 1) return std::to_string(hits) + " hits " + std::to_string(total);
		return std::to_string(hit);
	}
	// The overlay's, as slanted ribbons (overlay.rml's .rb): the combo's hits (over 1), its damage, and a line of the
	// totals under them. Labels: the menu language's "Hit Combo", "Damage", "Total Damage", "Max Combo Damage" (escaped)
	std::string rml(bool combo_on, const std::string &l_combo, const std::string &l_damage, const std::string &l_total, const std::string &l_best) const
	{
		// Rows like the input list's, the number first: the last combo's damage always on top, its hits under it (over 1),
		// then the best combo's damage
		(void)combo_on; (void)l_total;
		std::string out;
		auto row = [&](int n, const std::string &label) { out += "<div class=\"dr\"><span class=\"dv\">" + std::to_string(n) + "</span><span class=\"dl\">" + label + "</span></div>"; };
		row(total, l_damage);
		if (hits > 1) row(hits, l_combo);
		(void)l_best;   // (Max Combo Damage: left out for now)
		return out;
	}
};

// A player's inputs as lines: one a change, its frames held counted on it, the newest first
struct InputLog {
	static constexpr size_t LINES = 13;   // (above the damage's block at the bottom)
	struct line { uint8_t bits; int frames; };
	std::deque<line> lines;
	void frame(uint8_t bits)
	{
		bits &= uint8_t(P | K | G | DOWN | UP | RIGHT | LEFT);
		if (!lines.empty() && lines.front().bits == bits) { if (lines.front().frames < 999) lines.front().frames++; return; }
		// (buttons pressed together by hand land a frame or two apart: P then P+K within 2 frames is one P+K line, as
		// fighting games' input displays show it; the direction the same, only buttons added)
		constexpr uint8_t BTN = P | K | G;
		if (!lines.empty() && lines.front().frames <= 2 && (bits & ~BTN) == (lines.front().bits & ~BTN) &&
		    (bits & BTN) != (lines.front().bits & BTN) && (bits & lines.front().bits & BTN) == (lines.front().bits & BTN) && (lines.front().bits & BTN)) {
			lines.front().bits = bits; lines.front().frames++; return;
		}
		lines.push_front({ bits, 1 });
		while (lines.size() > LINES) lines.pop_back();
	}
	void reset() { lines.clear(); }
	// a line's direction as an arrow ("" neutral)
	static std::string arrow(uint8_t b)
	{
		const bool u = b & UP, d = b & DOWN, l = b & LEFT, r = b & RIGHT;
		if (u && l) return "\xe2\x86\x96";   // ↖
		if (u && r) return "\xe2\x86\x97";   // ↗
		if (d && l) return "\xe2\x86\x99";   // ↙
		if (d && r) return "\xe2\x86\x98";   // ↘
		if (u) return "\xe2\x86\x91";
		if (d) return "\xe2\x86\x93";
		if (l) return "\xe2\x86\x90";
		if (r) return "\xe2\x86\x92";
		return "";
	}
	// the lines as RML, each: the direction's arrow (neutral: none), the buttons pressed as badges, its frames
	std::string rml() const
	{
		std::string out;
		bool any = false;
		for (const line &l : lines) any |= l.bits != 0;
		if (!any) return out;   // (nothing pressed in it: no lone count of frames)
		for (const line &l : lines) {
			out += "<div class=\"l\"><span class=\"n\">" + std::to_string(l.frames) + "</span><span class=\"a\">" + arrow(l.bits) + "</span><span class=\"pad\">";
			// (the pressed buttons only, as VF's own badges: P blue, K red, G green)
			if (l.bits & P) out += "<span class=\"sp\"></span><span class=\"d p\">P</span>";
			if (l.bits & K) out += "<span class=\"sp\"></span><span class=\"d k\">K</span>";
			if (l.bits & G) out += "<span class=\"sp\"></span><span class=\"d g\">G</span>";
			out += "</span></div>";
		}
		return out;
	}
};

} // namespace practice
