// Practice mode (Main menu > Practice): a versus against a dummy that never ends (both energies kept full, the
// clock held, no ring outs), with each hit's damage and both players' inputs on screen. The game's own pieces do the
// fight (Cheats > Fight switches, the select); this is what practice adds: the dummy's inputs, the damage read off the
// energies before they're refilled, and the inputs' history. No board here: the host feeds it each frame.
#pragma once
#include <cstdio>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace practice {

// The players' inputs as the host has them (pressed = 1; board.h's IN_*)
constexpr uint8_t P = 0x01, K = 0x02, G = 0x04, DOWN = 0x10, UP = 0x20, RIGHT = 0x40, LEFT = 0x80;

// The dummy's fighter (Practice's setting 0-9): the select's ten, as the game numbers them (random_fighter.cpp's NAME;
// Dural, 9, isn't on the select)
constexpr int N_FIGHTERS = 10;
constexpr int FIGHTER_ID[N_FIGHTERS] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 10 };
constexpr const char *FIGHTER_NAME[N_FIGHTERS] = { "Akira", "Jacky", "Sarah", "Kage", "Lau", "Jeffry", "Pai", "Wolf", "Shun", "Lion" };

// The dummy: what player 2 does. Guard is VF's own button: standing it guards highs and mids, crouching (Down) lows
enum Dummy { STAND, CROUCH, GUARD, GUARD_CROUCH, GUARD_RANDOM, CPU, PLAYBACK, N_DUMMY };   // (PLAYBACK: a recording, on a loop)
constexpr size_t RECORD_MAX = 600;   // (a recording's frames: 10 s)

struct DummyInput {
	int kind = GUARD;
	uint32_t rng = 0x9e3779b9u;
	bool low = false;           // (GUARD_RANDOM: crouching now)
	std::vector<uint8_t> rec;   // (PLAYBACK: the inputs recorded, a frame each; none: it stands)
	size_t at = 0;
	int hold = 0;               // (GUARD_RANDOM: frames left before it may switch)
	// The dummy's input for the next frame (pressed = 1); CPU: none (the game plays it)
	uint8_t next()
	{
		switch (kind) {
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
		case PLAYBACK:
			if (rec.empty()) return 0;
			if (at >= rec.size()) at = 0;
			return rec[at++];
		default: return 0;
		}
	}
};

// Each hit's damage and a combo's total, read off a fighter's energy each frame before it's refilled. Hits on one
// fighter less than COMBO_GAP frames apart are one combo. Kept too: the damage taken since practice started, and the
// best combo's
struct Damage {
	static constexpr int COMBO_GAP = 24, SHOW = 150;   // (frames: 0.4 s between a combo's hits (a jab every 0.5 s is two hits, not a combo); shown 2.5 s after the last)
	int last = -1;              // (the energy last frame; -1 not known yet)
	int hit = 0, hits = 0, total = 0, all = 0, best = 0;
	uint64_t at = 0;            // (the frame of the last hit)
	bool any = false;
	// a frame's energy: a fall is a hit
	void frame(int energy, uint64_t now)
	{
		if (last >= 0 && energy < last) {
			const int d = last - energy;
			if (any && now - at <= uint64_t(COMBO_GAP)) { hits++; total += d; }
			else { hits = 1; total = d; }
			hit = d; at = now; any = true; all += d;
			if (total > best) best = total;
		}
		last = energy;
	}
	void refilled(int energy) { last = energy; }   // (Infinite energy put it back: not a hit)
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
		// Each ribbon's slanted right edge (a quarter of its height) carries on from the one above, so the edges make one
		// line: a row sits further left by the slant of the rows above it and their 3dp gaps
		std::string out;
		float shift = 0;
		auto row = [&](const char *cls, int h, const std::string &body) {
			char st[48];
			snprintf(st, sizeof st, "margin-right:%.2fdp", shift);
			out += std::string("<div class=\"") + cls + "\" style=\"" + st + "\">" + body + "</div>";
			shift += (h + 3) / 4.0f;
		};
		if (combo_on) {
			if (hits > 1) row("rb", 40, "<span class=\"hn\">" + std::to_string(hits) + "</span> " + l_combo);
			row("rb", 40, "<span class=\"dn\">" + std::to_string(total) + "</span> " + l_damage);
		}
		row("rb sm", 24, l_total + " " + std::to_string(all) + "  \xc2\xb7  " + l_best + " " + std::to_string(best));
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
