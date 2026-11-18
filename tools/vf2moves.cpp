// vf2moves: Game > Customize's Moves rows, headless (src/machine/random_fighter.cpp's rows). ROM-derived: its output
// stays out of git.
//   vf2moves <vf2.zip> probe FIGHTER [OUT [LOOK]]   FIGHTER (0-10) as player 1 against an idle Lion (LOOK: player 1 wearing
//                                            "rows=P,K,L,T,S,J,G,D;stance=REC" for them): every input of a list
//                                            (directions x buttons, motions x buttons) from each situation (standing
//                                            close, crouching, in a jump, dashing in, dashing back, the opponent down,
//                                            standing far): the move each starts (the block's +19c low half) and what
//                                            happened to the opponent (its moves, health): a line each
#include "../src/machine/model2a.h"
#include "../src/host/looks.h"
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace {

constexpr uint8_t P = 1, K = 2, G = 4, D = 0x10, U = 0x20, R = 0x40, L = 0x80;

struct runner {
	model2a &m;
	uint8_t held[3] = {};
	int fno = 0;
	explicit runner(model2a &b) : m(b) {}
	void step()
	{
		m.m_in0 = uint8_t(~held[0]); m.m_in1 = uint8_t(~held[1]); m.m_in2 = uint8_t(~held[2]); m.m_sw = 0xff;
		m.run_frame();
		fno++;
	}
	void frames(int n) { for (int i = 0; i < n; i++) step(); }
	void press(int port, uint8_t b, int n) { held[port] |= b; frames(n); held[port] &= uint8_t(~b); }
	u32 block(int pl) { return m.peek32(0x500804 + 4 * u32(pl)); }
	u32 w(int pl, u32 o) { return m.peek32(block(pl) + o); }
	float f(int pl, u32 o) { const u32 v = w(pl, o); float x; memcpy(&x, &v, 4); return x; }
	int health(int pl) { return int(int16_t(w(pl, 0x1ac))); }
	void pick(int pl, int fighter)
	{
		const u32 table = m.peek32(0x32140);
		for (int k = 0; k < 400; k++) {
			const u32 o = m.peek32(pl ? 0x500840 : 0x50083c);
			if (m.game_mode() != 7 || !o) { step(); continue; }
			const int cursor = m.read_byte(o + 6);
			int want = -1;
			for (int s = 0; s < 10; s++) if (m.read_byte(table + u32(s)) == fighter) want = s;
			if (want < 0) return;
			if (cursor == want) { press(1 + pl, 0x01, 4); frames(4); return; }
			press(1 + pl, want > cursor ? 0x40 : 0x80, 4);
			frames(8);
		}
	}
};

// An input: steps of (held directions and buttons, frames), forward/back relative ('f' 'b'), made absolute by side
struct input { std::string name; std::vector<std::pair<std::string, int>> steps; };

std::vector<input> inputs()
{
	std::vector<input> v;
	const char *dirs[] = { "", "f", "b", "d", "u", "df", "db", "uf", "ub" };
	const char *buttons[] = { "P", "K", "PK", "PG", "KG", "PKG" };
	for (const char *bt : buttons)
		for (const char *d : dirs) {
			input i;
			i.name = std::string(*d ? d : "") + (*d ? "+" : "") + bt;
			if (*d) i.steps.push_back({ d, 2 });
			i.steps.push_back({ std::string(d) + "|" + bt, 4 });
			v.push_back(i);
		}
	// motions (chronological), the button with the last direction
	const char *motions[] = { "f,f", "b,b", "d,d", "f,b", "b,f", "d,f", "d,b", "f,d", "b,d", "d,df,f", "d,db,b", "f,d,df", "b,d,db",
	                          "b,db,d,df,f", "f,df,d,db,b", "b,f,f", "f,f,f", "b,b,f", "d,d,f", "db,f", "df,b", "u,f", "f,b,f", "b,f,b", "d,u" };
	for (const char *bt : buttons)
		for (const char *mo : motions) {
			input i;
			i.name = std::string(mo) + "+" + bt;
			std::string s = mo, last;
			size_t a = 0;
			std::vector<std::string> parts;
			while (a <= s.size()) { const size_t c = s.find(',', a); parts.push_back(s.substr(a, c == std::string::npos ? std::string::npos : c - a)); if (c == std::string::npos) break; a = c + 1; }
			for (size_t k = 0; k + 1 < parts.size(); k++) { i.steps.push_back({ parts[k], 2 }); i.steps.push_back({ "", 1 }); }
			i.steps.push_back({ parts.back() + "|" + bt, 4 });
			v.push_back(i);
		}
	return v;
}

uint8_t mask(const std::string &s, bool right)
{
	uint8_t b = 0;
	const size_t bar = s.find('|');
	const std::string d = s.substr(0, bar), bt = bar == std::string::npos ? std::string() : s.substr(bar + 1);
	for (char c : d) {
		if (c == 'f') b |= right ? R : L;
		if (c == 'b') b |= right ? L : R;
		if (c == 'd') b |= D;
		if (c == 'u') b |= U;
	}
	for (char c : bt) { if (c == 'P') b |= P; if (c == 'K') b |= K; if (c == 'G') b |= G; }
	return b;
}

// A look from "rows=P,K,L,T,S,J,G,D;stance=REC" (each row's fighter number, -1 own; the stance a record)
bool look_spec(const std::string &spec, fighter_look::Look &l)
{
	using namespace fighter_look;
	l = Look{};
	if (spec.empty() || spec == "-") return true;
	size_t a = 0;
	while (a < spec.size()) {
		size_t e = spec.find(';', a);
		if (e == std::string::npos) e = spec.size();
		const std::string kv = spec.substr(a, e - a);
		a = e + 1;
		const size_t q = kv.find('=');
		if (q == std::string::npos) return false;
		const std::string k = kv.substr(0, q), v = kv.substr(q + 1);
		if (k == "rows") {
			int x[ROWS];
			if (sscanf(v.c_str(), "%d,%d,%d,%d,%d,%d,%d,%d", &x[0], &x[1], &x[2], &x[3], &x[4], &x[5], &x[6], &x[7]) != ROWS) return false;
			for (int i = 0; i < ROWS; i++) l.row[i] = int8_t(x[i]);
			l.moves = MOVES_ROWS;
		}
		else if (k == "stance") l.stance = int8_t(atoi(v.c_str()));
		else return false;
	}
	return true;
}

int probe(model2a &m, int fighter, const char *out, const std::string &spec = "")
{
	runner r(m);
	m.set_draw_3d(false);   // (no pictures: the game's own as ever)
	FILE *o = out ? fopen(out, "w") : stdout;
	if (!o) return 1;
	fighter_look::Look look;
	if (!look_spec(spec, look)) { fprintf(stderr, "vf2moves: %s?\n", spec.c_str()); return 2; }
	m.reset();
	for (int i = 0; i < 120 && !m.force_free_play() && !m.free_play(); i++) m.run_frame();
	m.shorten_warning();
	if (!look.made()) {   // (player 1's look for the fighter: Customize's path on, as the game's restart does)
		fighter_look::Look looks[11];
		looks[fighter] = look;
		m.set_custom_looks(0, looks, 11);
		const bool ok = m.apply_random_fighters();
		fprintf(o, "# look %s: %s\n", spec.c_str(), ok && m.random_fighters_on() ? "on" : "NOT ON");
	}
	m.reset();
	m.forget_boot();
	while (!m.past_boot() && r.fno < 3000) r.step();
	r.frames(200);
	r.press(0, 0x01, 4); r.frames(20);
	r.press(0, 0x10, 6); r.frames(30);
	r.press(0, 0x20, 6); r.frames(60);
	r.pick(0, fighter);
	r.pick(1, 10);
	for (int k = 0; k < 3000 && !(m.workram()[0x2b] == 9 && m.workram()[0x30] == 9); k++) r.step();
	r.frames(60);
	auto right = [&] { return r.f(0, 0x18) < r.f(1, 0x18); };
	std::map<std::string, std::vector<uint8_t>> sit;
	m.save_state(sit["far"]);
	// close: walked in to throw range
	for (int k = 0; k < 400 && r.f(0, 0x5f4) > 0.95f; k++) { r.held[1] = right() ? R : L; r.step(); }
	r.held[1] = 0;
	r.frames(20);
	fprintf(o, "# fighter %d close at %.3f\n", fighter, r.f(0, 0x5f4));
	m.save_state(sit["stand"]);
	// crouching (down held 16 frames)
	r.held[1] = D; r.frames(16); m.save_state(sit["crouch"]); r.held[1] = 0;
	// in a jump (from close)
	m.load_state(sit["stand"].data(), sit["stand"].size());
	r.press(1, U, 3); r.frames(8); m.save_state(sit["jump"]);
	// dashing in (from far)
	m.load_state(sit["far"].data(), sit["far"].size());
	{ const bool rt = right(); r.press(1, rt ? R : L, 2); r.frames(2); r.press(1, rt ? R : L, 2); r.frames(3); }
	m.save_state(sit["dash"]);
	// dashing back (from close)
	m.load_state(sit["stand"].data(), sit["stand"].size());
	{ const bool rt = right(); r.press(1, rt ? L : R, 2); r.frames(2); r.press(1, rt ? L : R, 2); r.frames(3); }
	m.save_state(sit["backdash"]);
	// the opponent down: player 1's P+G from close (a throw for most), then until player 1 stands and the opponent lies
	m.load_state(sit["stand"].data(), sit["stand"].size());
	r.press(1, P | G, 4);
	int down_at = -1;
	for (int k = 0; k < 240; k++) {
		r.step();
		const u32 s1 = r.w(0, 0x19c), s2 = r.w(1, 0x19c);
		if (k > 20 && (s1 & 0xffff) == 0 && (s1 >> 24) == 1 && (s2 >> 24) != 1 && (s2 >> 24) != 2) { down_at = k; break; }
	}
	fprintf(o, "# oppdown at %d: p2 19c %08x 1a4 %08x dist %.3f\n", down_at, r.w(1, 0x19c), r.w(1, 0x1a4), r.f(0, 0x5f4));
	if (down_at >= 0) m.save_state(sit["oppdown"]);
	// player 1 down (Lion's P+G from close: a throw), for the moves from the ground: until player 1 lies
	m.load_state(sit["stand"].data(), sit["stand"].size());
	r.press(2, P | G, 4);
	int lying_at = -1;
	for (int k = 0; k < 240; k++) {
		r.step();
		const u32 s1 = r.w(0, 0x19c);
		if (k > 20 && (s1 >> 24) == 0x0d) { lying_at = k; break; }
	}
	fprintf(o, "# lying at %d: p1 19c %08x\n", lying_at, r.w(0, 0x19c));
	if (lying_at >= 0) m.save_state(sit["lying"]);
	const std::vector<input> in = inputs();
	for (const auto &[sname, st] : sit) {
		for (const input &i : in) {
			if (sname != "stand" && sname != "far" && i.name.find(',') != std::string::npos) continue;   // (motions standing alone)
			if (sname == "dash" || sname == "backdash" || sname == "far") continue;   // (dashes' moves are motions: f,f / b,b)
			m.load_state(st.data(), st.size());
			const bool rt = right();
			const u32 was1 = r.w(0, 0x19c) & 0xffff, was2 = r.w(1, 0x19c) & 0xffff;
			const int h2 = r.health(1);
			std::vector<u32> mv1, mv2;
			auto watch = [&] {
				const u32 a = r.w(0, 0x19c) & 0xffff, b = r.w(1, 0x19c) & 0xffff;
				if (a && a != was1 && (mv1.empty() || mv1.back() != a)) mv1.push_back(a);
				if (b && b != was2 && (mv2.empty() || mv2.back() != b)) mv2.push_back(b);
			};
			for (const auto &[s, n] : i.steps) { r.held[1] = mask(s, rt); for (int k = 0; k < n; k++) { r.step(); watch(); } }
			r.held[1] = 0;
			for (int k = 0; k < 30; k++) { r.step(); watch(); if (mv1.size() >= 2) break; }
			fprintf(o, "%s\t%s\t", sname.c_str(), i.name.c_str());
			for (size_t k = 0; k < mv1.size(); k++) fprintf(o, "%s%u", k ? "," : "", mv1[k]);
			fprintf(o, "\t");
			for (size_t k = 0; k < mv2.size() && k < 4; k++) fprintf(o, "%s%u", k ? "," : "", mv2[k]);
			fprintf(o, "\t%d\n", h2 - r.health(1));
			fflush(o);
		}
	}
	if (out) fclose(o);
	return 0;
}

} // namespace

int main(int argc, char **argv)
{
	if (argc < 4) { fprintf(stderr, "usage: vf2moves <vf2.zip> probe FIGHTER [OUT]\n"); return 2; }
	romset::result roms = romset::load(argv[1]);
	if (!roms.ok) { fprintf(stderr, "vf2moves: %s\n", roms.error.c_str()); return 1; }
	auto pm = std::make_unique<model2a>(std::move(roms));
	const std::string mode = argv[2];
	if (mode == "probe") return probe(*pm, atoi(argv[3]), argc > 4 ? argv[4] : nullptr, argc > 5 ? argv[5] : "");
	fprintf(stderr, "vf2moves: %s?\n", mode.c_str());
	return 2;
}
