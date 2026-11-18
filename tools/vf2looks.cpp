// vf2looks: Game > Customize's looks headless (src/machine/random_fighter.cpp, src/machine/fighter_look.h,
// src/host/looks.h). ROM-derived: its pictures and dumps stay out of git.
//   vf2looks <vf2.zip> --book [OUT]      every book name's fighter made on four fighter numbers (player 1's and 2's
//                                        carriers, two of the computer's), a digest of every byte each made (records,
//                                        tables, colours, textures' plan): one line each, the same before and after a
//                                        change to how fighters are made (record it before, diff after)
//   vf2looks <vf2.zip> --fits [N]        every head x upper body x lower body look of the cast (both costumes), and N
//                                        looks of every place from anyone: how many each refusal (check_look) finds
//   vf2looks <vf2.zip> SCRIPT OUTDIR     a script (below): pictures, hashes and timings into OUTDIR
// Script lines (# comments):
//   look P BASE SPEC     player P's (1, 2) look for fighter BASE (0-10): "-" as made, else key=value;... (lookspec)
//   code P CODE          player P's look from a share code (looks.h), worn by the code's fighter
//   apply                the looks set (set_custom_looks), random fighters' path on if any, the board reset and booted
//                        to the title on free play, the warning shortened (as the game's own boot)
//   wait N | press BUTTONS [N] | hold BUTTONS | release BUTTONS|all | seq B:N B:N ... ("-" none)
//   pick P FIGHTER [COSTUME]  at the select, player P's cursor moved to FIGHTER's slot and picked (COSTUME 1: Kick)
//   waitmode M [MAX] | waitfight [MAX]   (game mode M; the fight on: mode 9, round stage 9)
//   shot NAME | every NAME N K | hash | hashes FILE | ssave NAME | sload NAME | sfile NAME FILE | sloadfile FILE
//   time LABEL | fighters | health LABEL | dump ADDR N FILE | peek ADDR
//   smooth on|off | cam on|off | camfly F R U YAW PITCH | camreset | hud on|off
//   bot N SEED           both players random play for N frames
//   watchpic N NAME      up to N frames, a shot each: the first whose picture differs from now's
//   ko P                 player P knocked out now
//   preview BASE COSTUME SPEC | preview_look SPEC | preview_base BASE COSTUME SPEC | preview_shot NAME
//   preview_cam YAW DIST HEIGHT | preview_step N | preview_hide SIDE   (look_preview)
// lookspec keys: head torso arms (upper arms and forearms) uarms farms hands hips legs (thighs and shins) thighs shins
//   feet upper (torso, arms, hands) lower (hips, legs, feet) body (all but the head): a record (fighter number, +13 the
//   second costume); moves=N (one's) or moves=A,B,C:GGGGGGGG (mixed: the three, each group's owner of them); stance
//   (record) voice pose (fighter numbers) size (record) fit=1; outfit (record) skin main (RRGGBB) detail hair (hue 0-127)
#include "../src/machine/model2a.h"
#include "../src/host/png.h"
#include "../src/host/looks.h"
#if __has_include("../src/host/look_preview.h")
#include "../src/host/look_preview.h"
#define LOOK_PREVIEW 1
#endif
#include "../src/net/session.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <random>
#include <sstream>
#include <string>

namespace {
struct button { const char *name; int port; uint8_t mask; };
const button BUTTONS[] = {
	{ "coin1", 0, 0x01 }, { "coin2", 0, 0x02 }, { "start1", 0, 0x10 }, { "start2", 0, 0x20 },
	{ "p1punch", 1, 0x01 }, { "p1kick", 1, 0x02 }, { "p1guard", 1, 0x04 }, { "p1down", 1, 0x10 }, { "p1up", 1, 0x20 }, { "p1right", 1, 0x40 }, { "p1left", 1, 0x80 },
	{ "p2punch", 2, 0x01 }, { "p2kick", 2, 0x02 }, { "p2guard", 2, 0x04 }, { "p2down", 2, 0x10 }, { "p2up", 2, 0x20 }, { "p2right", 2, 0x40 }, { "p2left", 2, 0x80 },
};
bool parse(const std::string &s, uint8_t held[3])
{
	held[0] = held[1] = held[2] = 0;
	if (s == "-") return true;
	std::stringstream ss(s);
	std::string item;
	while (std::getline(ss, item, '+')) {
		bool found = false;
		for (const button &b : BUTTONS) if (item == b.name) { held[b.port] |= b.mask; found = true; }
		if (!found) { fprintf(stderr, "vf2looks: no button %s\n", item.c_str()); return false; }
	}
	return true;
}

// A look from "key=value;..." (the header's lookspec)
bool lookspec(const std::string &spec, fighter_look::Look &l)
{
	using namespace fighter_look;
	l = Look{};
	if (spec == "-" || spec.empty()) return true;
	std::stringstream ss(spec);
	std::string kv;
	while (std::getline(ss, kv, ';')) {
		const size_t eq = kv.find('=');
		if (eq == std::string::npos) return false;
		const std::string k = kv.substr(0, eq), v = kv.substr(eq + 1);
		const int x = atoi(v.c_str());
		auto set = [&](std::initializer_list<int> ps) { for (int p : ps) l.part[p] = int8_t(x); };
		if (k == "head") set({ HEAD });
		else if (k == "torso") set({ TORSO });
		else if (k == "arms") set({ UPPER_ARMS, FOREARMS });
		else if (k == "uarms") set({ UPPER_ARMS });
		else if (k == "farms") set({ FOREARMS });
		else if (k == "hands") set({ HANDS });
		else if (k == "hips") set({ HIPS });
		else if (k == "legs") set({ THIGHS, SHINS });
		else if (k == "thighs") set({ THIGHS });
		else if (k == "shins") set({ SHINS });
		else if (k == "feet") set({ FEET });
		else if (k == "upper") set({ TORSO, UPPER_ARMS, FOREARMS, HANDS });
		else if (k == "lower") set({ HIPS, THIGHS, SHINS, FEET });
		else if (k == "body") set({ TORSO, UPPER_ARMS, FOREARMS, HANDS, HIPS, THIGHS, SHINS, FEET });
		else if (k == "moves") {
			const size_t c = v.find(':');
			if (c == std::string::npos) { l.moves = MOVES_ONE; l.three[0] = int8_t(x); continue; }
			l.moves = MOVES_MIXED;
			int t[3] = { OWN, OWN, OWN };
			if (sscanf(v.c_str(), "%d,%d,%d", &t[0], &t[1], &t[2]) < 2) return false;
			for (int i = 0; i < 3; i++) l.three[i] = int8_t(t[i]);
			const std::string g = v.substr(c + 1);
			for (size_t i = 0; i < g.size() && i < MOVE_GROUPS; i++) l.group[i] = uint8_t(g[i] - '0');
		}
		else if (k == "stance") l.stance = int8_t(x);
		else if (k == "voice") l.voice = int8_t(x);
		else if (k == "pose") l.pose = int8_t(x);
		else if (k == "size") l.size = int8_t(x);
		else if (k == "fit") l.fit = x != 0;
		else if (k == "outfit") l.outfit = int8_t(x);
		else if (k == "skin") l.skin = rgb15(uint32_t(strtoul(v.c_str(), nullptr, 16)));
		else if (k == "main") l.main = rgb15(uint32_t(strtoul(v.c_str(), nullptr, 16)));
		else if (k == "detail") l.detail = int16_t(x);
		else if (k == "hair") l.hair = int16_t(x);
		else return false;
	}
	return true;
}

int book(model2a &m, const char *path)
{
	FILE *out = path ? fopen(path, "w") : stdout;
	if (!out) { fprintf(stderr, "vf2looks: can't write %s\n", path); return 1; }
	const auto &names = m.random_fighter_names();
	if (names.empty()) { fprintf(stderr, "vf2looks: not the program known\n"); return 1; }
	std::vector<std::string> by_place(names.size() + 1);
	for (const auto &[n, place] : names) if (place < by_place.size()) by_place[place] = n;
	static const int F[4][2] = { { 11, 0 }, { 12, 1 }, { 4, 1 }, { 18, 0 } };   // (fighter number, side)
	for (uint32_t place = 1; place < by_place.size(); place++) {
		fprintf(out, "%u %s", place, by_place[place].c_str());
		for (const auto &fs : F) fprintf(out, " %016llx", (unsigned long long)m.random_book_digest(fs[0], place, fs[1]));
		fprintf(out, "\n");
	}
	if (out != stdout) fclose(out);
	fprintf(stderr, "vf2looks: %zu names, 4 fighters each\n", names.size());
	return 0;
}
} // namespace

int main(int argc, char **argv)
{
	if (argc < 3) {
		fprintf(stderr, "usage: vf2looks <vf2.zip> --book [OUT] | --fits [N] | SCRIPT OUTDIR\n");
		return 2;
	}
	const std::string zip = argv[1], mode = argv[2];
	romset::result roms = romset::load(zip);
	if (!roms.ok) { fprintf(stderr, "vf2looks: %s\n", roms.error.c_str()); return 1; }
	auto pm = std::make_unique<model2a>(std::move(roms));
	model2a &m = *pm;
	if (mode == "--book") return book(m, argc > 3 ? argv[3] : nullptr);
	if (mode == "--fits") {
		using namespace fighter_look;
		const int n = argc > 3 ? atoi(argv[3]) : 3000;
		const auto t0 = std::chrono::steady_clock::now();
		long looks = 0, arms = 0, lost = 0, unmatched = 0, refused = 0;
		auto one = [&](const Look &l, int base, int costume) {
			const model2a::look_fit f = m.check_look(l, base, costume);
			looks++; arms += f.arms != 0; lost += f.lost != 0; unmatched += f.unmatched != 0; refused += f.refused();
			if (getenv("VF2_FITS_SHOW") && (f.lost || f.unmatched)) {   // TESTONLY: the looks with no room or rows unmatched
				printf("  base %d/%d lost %d unmatched %d arms %d:", base, costume, f.lost, f.unmatched, f.arms);
				for (int8_t p : l.part) printf(" %d", p);
				printf("\n");
			}
		};
		// (head x upper body x lower body, each one of the cast's eleven, its costume drawn; on Akira)
		std::mt19937 rnd(7);
		auto rec = [&](int c) { return c == 9 ? 9 : c + 13 * int(rnd() % 2); };
		for (int a = 0; a < 11; a++)
			for (int b = 0; b < 11; b++)
				for (int c = 0; c < 11; c++) {
					Look l;
					l.part[HEAD] = int8_t(rec(a));
					const int8_t up = int8_t(rec(b)), lo = int8_t(rec(c));
					for (int p : { TORSO, UPPER_ARMS, FOREARMS, HANDS }) l.part[p] = up;
					for (int p : { HIPS, THIGHS, SHINS, FEET }) l.part[p] = lo;
					one(l, 0, 0);
				}
		printf("head/upper/lower (1331): %ld looks, arms %ld, textures with no room %ld, rows unmatched %ld, refused %ld\n", looks, arms, lost, unmatched, refused);
		looks = arms = lost = unmatched = refused = 0;
		for (int i = 0; i < n; i++) {
			Look l;
			for (int8_t &p : l.part) p = int8_t(rec(int(rnd() % 11)));
			one(l, int(rnd() % 11), int(rnd() % 2));
		}
		const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
		printf("every place from anyone (%d): arms %ld, textures with no room %ld, rows unmatched %ld, refused %ld; %.2f ms a check\n", n, arms, lost, unmatched, refused, ms / double(1331 + n));
		return 0;
	}
	if (argc < 4) { fprintf(stderr, "vf2looks: SCRIPT OUTDIR\n"); return 2; }
	const std::string out = argv[3];
	std::filesystem::create_directories(out);
	if (const char *sc = getenv("VF_SCALE")) m.set_render_scale(atoi(sc));
	m.hide_free_play_text();
	fighter_look::Look looks[2][11];
	uint8_t held[3] = {};
	int fno = 0;
	FILE *hashes = nullptr;
	std::vector<uint8_t> st;
	std::map<std::string, std::vector<uint8_t>> saved, snaps;
	auto hash_now = [&] { m.save_state(st); return vfnet::hash64(st.data() + model2a::STATE_HEADER, st.size() - model2a::STATE_HEADER); };
	auto step = [&] {
		m.m_in0 = uint8_t(~held[0]); m.m_in1 = uint8_t(~held[1]); m.m_in2 = uint8_t(~held[2]); m.m_sw = 0xff;
		m.run_frame();
		fno++;
		if (hashes) fprintf(hashes, "%d %016llx\n", fno, (unsigned long long)hash_now());
	};
	auto frames = [&](int n) { for (int i = 0; i < n; i++) step(); };
	bool smooth = false;
	auto pic = [&]() -> const bitmap_rgb32 & { if (smooth) return m.render_smooth(1.0f); return m.render(true); };
	auto shot = [&](const std::string &name) {
		const bitmap_rgb32 &b = pic();
		write_png((out + "/" + name + ".png").c_str(), b.data(), b.width(), b.height());
	};
	auto block = [&](int pl) { return m.peek32(0x500804 + 4 * u32(pl)); };
#ifdef LOOK_PREVIEW
	std::unique_ptr<look_preview> pv;
#endif
	auto t0 = std::chrono::steady_clock::now();
	std::ifstream in(argv[2]);
	if (!in) { fprintf(stderr, "vf2looks: no script %s\n", argv[2]); return 1; }
	std::string line;
	while (std::getline(in, line)) {
		if (const size_t h = line.find('#'); h != std::string::npos) line.resize(h);
		std::istringstream ss(line);
		std::string cmd;
		ss >> cmd;
		if (cmd.empty()) continue;
		if (cmd == "look") {
			int p, b; std::string spec; ss >> p >> b >> spec;
			if (p < 1 || p > 2 || b < 0 || b > 10 || !lookspec(spec, looks[p - 1][b])) { fprintf(stderr, "vf2looks: %s?\n", line.c_str()); return 2; }
			const model2a::look_fit f = m.check_look(looks[p - 1][b], b, 0);
			printf("look p%d %d: %s, arms %d lost %d unmatched %d, code %s\n", p, b, spec.c_str(), f.arms, f.lost, f.unmatched, looks::share_code(b, looks[p - 1][b]).c_str());
		}
		else if (cmd == "code") {
			int p; std::string c; ss >> p >> c;
			int b; fighter_look::Look l;
			if (p < 1 || p > 2 || !looks::read_code(c, b, l)) { fprintf(stderr, "vf2looks: %s: not a code\n", line.c_str()); return 2; }
			looks[p - 1][b] = l;
			printf("code p%d %s: fighter %d\n", p, c.c_str(), b);
		}
		else if (cmd == "apply") {
			for (int p = 0; p < 2; p++) m.set_custom_looks(p, looks[p], 11);
			m.reset();
			for (int i = 0; i < 120 && !m.force_free_play() && !m.free_play(); i++) m.run_frame();
			m.shorten_warning();
			const bool ok = m.apply_random_fighters();
			printf("apply: %d (random fighters %s)\n", ok, m.random_fighters_on() ? "on" : "off");
			m.reset();
			m.forget_boot();
			fno = 0;
			while (!m.past_boot() && fno < 3000) step();
			printf("booted at frame %d\n", fno);
		}
		else if (cmd == "wait") { int n; ss >> n; frames(n); }
		else if (cmd == "press") { std::string b; int n = 6; ss >> b >> n; uint8_t h[3]; if (parse(b, h)) { for (int k = 0; k < 3; k++) held[k] |= h[k]; frames(n); for (int k = 0; k < 3; k++) held[k] &= uint8_t(~h[k]); } }
		else if (cmd == "hold") { std::string b; ss >> b; uint8_t h[3]; if (parse(b, h)) for (int k = 0; k < 3; k++) held[k] |= h[k]; }
		else if (cmd == "release") { std::string b; ss >> b; if (b == "all") held[0] = held[1] = held[2] = 0; else { uint8_t h[3]; if (parse(b, h)) for (int k = 0; k < 3; k++) held[k] &= uint8_t(~h[k]); } }
		else if (cmd == "seq") {
			std::string t;
			while (ss >> t) {
				const size_t c = t.rfind(':');
				uint8_t h[3];
				if (c == std::string::npos || !parse(t.substr(0, c), h)) continue;
				const uint8_t was[3] = { held[0], held[1], held[2] };
				for (int k = 0; k < 3; k++) held[k] |= h[k];
				frames(atoi(t.c_str() + c + 1));
				for (int k = 0; k < 3; k++) held[k] = was[k];
			}
		}
		else if (cmd == "pick") {
			// (the select's object for the player: [50083c] / [500840], +6 its cursor's slot; the slots' fighters at the
			// table the select's first ldib names, 0x32140)
			int p, fighter, costume = 0; ss >> p >> fighter >> costume;
			const int pl = p - 1;
			const u32 table = m.peek32(0x32140);
			int moves = 0;
			for (int k = 0; k < 400; k++) {
				const u32 o = m.peek32(pl ? 0x500840 : 0x50083c);
				if (m.game_mode() != 7 || !o) { step(); continue; }
				const int cursor = m.read_byte(o + 6);
				int want = -1;
				for (int s = 0; s < 10; s++) if (m.read_byte(table + u32(s)) == fighter) want = s;
				if (want < 0) { fprintf(stderr, "vf2looks: fighter %d has no slot\n", fighter); break; }
				if (cursor == want) {
					const uint8_t b = costume ? 0x02 : 0x01;
					held[1 + pl] |= b; frames(4); held[1 + pl] &= uint8_t(~b); frames(4);
					printf("pick p%d %d (slot %d, %d moves) at frame %d\n", p, fighter, want, moves, fno);
					break;
				}
				const uint8_t d = want > cursor ? 0x40 : 0x80;
				held[1 + pl] |= d; frames(4); held[1 + pl] &= uint8_t(~d); frames(8);
				moves++;
			}
		}
		else if (cmd == "waitmode") { int md, most = 3000; ss >> md >> most; int k = 0; while (m.game_mode() != md && k++ < most) step(); printf("mode %d at frame %d\n", m.game_mode(), fno); }
		else if (cmd == "waitfight") { int most = 3000; ss >> most; int k = 0; while (!(m.workram()[0x2b] == 9 && m.workram()[0x30] == 9) && k++ < most) step(); printf("fight at frame %d\n", fno); }
		else if (cmd == "shot") { std::string n; ss >> n; shot(n); }
		else if (cmd == "every") { std::string n; int e, k; ss >> n >> e >> k; for (int i = 1; i <= k; i++) { step(); if (i % e == 0) { char b[32]; snprintf(b, sizeof b, "_%06d", fno); shot(n + b); } } }
		else if (cmd == "health") {
			std::string t; ss >> t;
			const u32 b1 = block(0), b2 = block(1);
			printf("health %s frame %d: p1 %d p2 %d\n", t.c_str(), fno, b1 ? int(int16_t(m.peek32(b1 + 0x1ac))) : -1, b2 ? int(int16_t(m.peek32(b2 + 0x1ac))) : -1);
		}
		else if (cmd == "fighters") {
			for (int pl = 0; pl < 2; pl++) {
				const u32 b = block(pl);
				if (!b) continue;
				printf("p%d block %06x fighter %u/%u side %u colour %u record %08x names [%s]\n", pl + 1, b, m.read_byte(b + 0x1b0), m.read_byte(b + 0x1b1), m.read_byte(b + 4),
					m.read_byte(b + 0x1b4), m.peek32(0x200620c + 4 * u32(m.read_byte(b + 0x1b0))), m.random_fighter_name(pl).c_str());
			}
		}
		else if (cmd == "hash") printf("frame %d hash %016llx\n", fno, (unsigned long long)hash_now());
		else if (cmd == "hashes") { std::string f; ss >> f; if (hashes) fclose(hashes); hashes = f == "-" ? nullptr : fopen(f.c_str(), "w"); }
		else if (cmd == "ssave") { std::string n; ss >> n; const auto a = std::chrono::steady_clock::now(); m.save_state(saved[n]); printf("saved %s at frame %d: %zu bytes, %.2f ms\n", n.c_str(), fno, saved[n].size(), std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count()); }
		else if (cmd == "sload") { std::string n; ss >> n; const auto a = std::chrono::steady_clock::now(); const bool ok = m.load_state(saved[n].data(), saved[n].size()); printf("loaded %s: %d, %.2f ms\n", n.c_str(), ok, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count()); }
		else if (cmd == "sloadfile") {   // sloadfile FILE: a state from a file (another run's), the script's frames counted from it
			std::string f; ss >> f;
			std::vector<uint8_t> b;
			if (FILE *i = fopen(f.c_str(), "rb")) { uint8_t buf[65536]; size_t n; while ((n = fread(buf, 1, sizeof buf, i)) > 0) b.insert(b.end(), buf, buf + n); fclose(i); }
			const bool ok = !b.empty() && m.load_state(b.data(), b.size());
			printf("loaded %s: %d (%zu bytes)\n", f.c_str(), ok, b.size());
			fno = 0;
		}
		else if (cmd == "sfile") { std::string n, f; ss >> n >> f; FILE *o = fopen(f.c_str(), "wb"); if (o) { fwrite(saved[n].data(), 1, saved[n].size(), o); fclose(o); } }
		else if (cmd == "time") { std::string t; ss >> t; const auto now = std::chrono::steady_clock::now(); printf("time %s: %.1f ms (frame %d)\n", t.c_str(), std::chrono::duration<double, std::milli>(now - t0).count(), fno); t0 = now; }
		else if (cmd == "smooth") { std::string w; ss >> w; smooth = w == "on"; m.set_smooth(smooth); }
		else if (cmd == "hud") { std::string w; ss >> w; m.set_hud_hidden(w == "off"); }
		else if (cmd == "cam") { std::string w; ss >> w; m.set_freecam(w == "on"); }
		else if (cmd == "camfly") { float f, r, u, y, p; ss >> f >> r >> u >> y >> p; const float k = m.freecam_unit(); m.freecam_fly(f * k, r * k, u * k, y, p); }
		else if (cmd == "camreset") m.freecam_reset();
		else if (cmd == "ko") {
			int p; ss >> p;
			const u32 b = block(p - 1);
			m.write_word(b + 0x1ac, 0);
			m.write_dword(b, m.peek32(b) | 0x20);
		}
		else if (cmd == "dump") {   // dump ADDR N FILE: the board's bytes (ROM-derived: scratch only)
			unsigned a, n; std::string f; ss >> std::hex >> a >> n >> std::dec >> f;
			std::vector<uint8_t> b(n);
			for (unsigned k = 0; k < n; k += 4) { const u32 v = m.peek32(a + k); memcpy(&b[k], &v, std::min(4u, n - k)); }
			if (FILE *o = fopen(f.c_str(), "wb")) { fwrite(b.data(), 1, b.size(), o); fclose(o); }
		}
		else if (cmd == "trace8") {   // trace8 ADDR N [SHOTEVERY]: a byte's runs over N frames (and a shot every SHOTEVERY)
			unsigned a; int n, every = 0; ss >> std::hex >> a >> std::dec >> n >> every;
			int last = -1, from = fno;
			for (int i = 0; i < n; i++) {
				step();
				const int v = m.read_byte(a);
				if (v != last) { if (last >= 0) printf("trace %06x: %02x frames %d-%d\n", a, last, from, fno - 1); last = v; from = fno; }
				if (every && i % every == 0) { char b[32]; snprintf(b, sizeof b, "t_%06d", fno); shot(b); }
			}
			printf("trace %06x: %02x frames %d-%d\n", a, last, from, fno);
		}
		else if (cmd == "ramsnap") { std::string n; ss >> n; snaps[n] = m.workram(); }
		else if (cmd == "ramcount") {   // ramcount A B C: the 16-bit words of work RAM's first 64 KB that went A to B to C by the same step
			std::string a, b, c; ss >> a >> b >> c;
			const auto &x = snaps[a], &y = snaps[b], &z = snaps[c];
			int shown = 0;
			for (size_t k = 0; k + 2 <= 0x10000 && shown < 60; k += 2) {
				const int va = int16_t(x[k] | x[k + 1] << 8), vb = int16_t(y[k] | y[k + 1] << 8), vc = int16_t(z[k] | z[k + 1] << 8);
				if (vb != va && vc - vb == vb - va) { printf("count %06zx: %d %d %d\n", 0x500000 + k, va, vb, vc); shown++; }
			}
		}
		else if (cmd == "peek") { unsigned a; ss >> std::hex >> a; printf("peek %08x: %08x\n", a, m.peek32(a)); }
		else if (cmd == "watchpic") {
			int n; std::string name; ss >> n >> name;
			const bitmap_rgb32 &b0 = pic();
			std::vector<uint32_t> ref(b0.data(), b0.data() + size_t(b0.width()) * b0.height());
			int first = -1;
			for (int i = 1; i <= n; i++) {
				step();
				const bitmap_rgb32 &b = pic();
				size_t diff = 0;
				for (size_t k = 0; k < ref.size(); k++) diff += b.data()[k] != ref[k];
				if (diff && first < 0) first = i;
			}
			printf("watchpic %s: first change at +%d\n", name.c_str(), first);
		}
		else if (cmd == "bot") {   // (VF1 Recomp's vfscript bot: both players, random plays)
			int n; unsigned seed; ss >> n >> seed;
			uint32_t rng = seed * 2654435761u + 7;
			auto rnd = [&](int k) { rng = rng * 1103515245 + 12345; return int((rng >> 16) % unsigned(k)); };
			enum : uint8_t { P = 0x01, K = 0x02, G = 0x04, D = 0x10, U = 0x20, F = 0x40, B = 0x80 };
			struct step_t { uint8_t m; int frames; };
			static const std::vector<std::vector<step_t>> PLAYS = {
				{ { F, 14 } }, { { F, 2 }, { 0, 2 }, { F, 6 } },
				{ { P, 3 }, { 0, 4 }, { P, 3 }, { 0, 4 }, { P, 3 }, { 0, 4 }, { K, 3 }, { 0, 10 } },
				{ { P, 3 }, { 0, 4 }, { P, 3 }, { 0, 4 }, { P, 3 }, { 0, 8 } },
				{ { P, 3 }, { 0, 4 }, { K, 3 }, { 0, 10 } },
				{ { F | P, 3 }, { 0, 6 }, { F | K, 3 }, { 0, 10 } }, { { F | P, 3 }, { 0, 10 } },
				{ { P | G, 4 }, { 0, 20 } }, { { F, 6 }, { P | G, 4 }, { 0, 20 } },
				{ { D | K, 3 }, { 0, 12 } }, { { D | B | K, 3 }, { 0, 16 } },
				{ { U | F, 3 }, { 0, 10 }, { K, 3 }, { 0, 24 } }, { { F | K, 3 }, { 0, 12 } },
				{ { K, 3 }, { 0, 4 }, { K, 3 }, { 0, 10 } }, { { G, 18 } }, { { D | G, 14 } }, { { B, 10 } },
			};
			static const int WEIGHTS[] = { 5, 3, 7, 3, 5, 5, 3, 3, 3, 3, 2, 2, 3, 2, 5, 3, 2 };
			int total = 0;
			for (int w : WEIGHTS) total += w;
			struct bot { const std::vector<step_t> *play = nullptr; size_t i = 0; int left = 0; uint8_t cur = 0; } bots[2];
			for (int f = 0; f < n; f++) {
				for (int p = 0; p < 2; p++) {
					bot &b = bots[p];
					if (b.left <= 0) {
						if (b.play && ++b.i < b.play->size()) { b.cur = (*b.play)[b.i].m; b.left = (*b.play)[b.i].frames; }
						else if (b.play) { b.play = nullptr; b.cur = 0; b.left = 2 + rnd(7); }
						else {
							int r = rnd(total), k = 0;
							while (r >= WEIGHTS[k]) r -= WEIGHTS[k++];
							b.play = &PLAYS[size_t(k)]; b.i = 0; b.cur = PLAYS[size_t(k)][0].m; b.left = PLAYS[size_t(k)][0].frames + (k == 0 || k >= 14 ? rnd(12) : 0);
						}
					}
					b.left--;
					uint8_t i8 = b.cur & 0x37;
					if (b.cur & F) i8 |= p ? 0x80 : 0x40;   // (forward and back by the side the player starts on)
					if (b.cur & B) i8 |= p ? 0x40 : 0x80;
					held[1 + p] = i8;
				}
				step();
			}
			held[1] = held[2] = 0;
		}
#ifdef LOOK_PREVIEW
		else if (cmd == "preview") {
			int b, c; std::string spec; ss >> b >> c >> spec;
			fighter_look::Look l;
			if (!lookspec(spec, l)) { fprintf(stderr, "vf2looks: %s?\n", line.c_str()); return 2; }
			const auto a = std::chrono::steady_clock::now();
			if (!pv) pv = std::make_unique<look_preview>(zip);
			const bool ok = pv->start(b, c, l);
			printf("preview start %d: %.0f ms (boot and the way to Ready, %d frames)\n", ok, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count(), pv->frames_run());
		}
		else if (cmd == "preview_base") {   // preview_base BASE COSTUME SPEC: another fighter's look
			int b, c; std::string spec; ss >> b >> c >> spec;
			fighter_look::Look l;
			if (!pv || !lookspec(spec, l)) { fprintf(stderr, "vf2looks: %s?\n", line.c_str()); return 2; }
			const look_preview::timing t = pv->show(b, c, l);
			printf("preview_base %d %d %s: %s%s, %d frames, %.1f ms\n", b, c, spec.c_str(), t.ok ? "ok" : "refused", t.replayed ? " (replayed from the select)" : "", t.complete_frame, t.complete_ms);
		}
		else if (cmd == "preview_look") {
			std::string spec; ss >> spec;
			fighter_look::Look l;
			if (!pv || !lookspec(spec, l)) { fprintf(stderr, "vf2looks: %s?\n", line.c_str()); return 2; }
			const look_preview::timing t = pv->show(l);
			printf("preview_look %s: %s%s, load %.2f ms, build %.2f ms, first change +%d frames (%.1f ms), complete +%d (%.1f ms)\n", spec.c_str(), t.ok ? "ok" : "refused",
				t.replayed ? " (replayed from the select)" : "", t.load_ms, t.build_ms, t.first_frame, t.first_ms, t.complete_frame, t.complete_ms);
		}
		else if (cmd == "preview_cam") { float y, d, h; ss >> y >> d >> h; if (pv) pv->camera(y, d, h); }
		else if (cmd == "preview_new") {   // preview_new ASPECT SIDE SCALE: a preview board of this shape, side and scale (before preview)
			float a; int sd, sc; ss >> a >> sd >> sc;
			pv = std::make_unique<look_preview>(zip);
			pv->board().set_aspect(a);
			pv->board().set_render_scale(sc);
			pv->set_side(sd);
		}
		else if (cmd == "preview_across") { float x, y; ss >> x >> y; if (pv) pv->across(x, y); }
		else if (cmd == "preview_stage") { int n; ss >> n; if (pv) pv->set_stage(n); }
		else if (cmd == "preview_hide") { int h; ss >> h; if (pv) pv->board().set_preview(h, true); }   // (test: -1 player 2 drawn)
		else if (cmd == "preview_step") { int n; ss >> n; if (pv) for (int i = 0; i < n; i++) pv->step(); }
		else if (cmd == "preview_shot") {
			std::string n; ss >> n;
			if (!pv) continue;
			const bitmap_rgb32 &b = pv->picture();
			write_png((out + "/" + n + ".png").c_str(), b.data(), b.width(), b.height());
		}
#endif
		else fprintf(stderr, "vf2looks: %s?\n", line.c_str());
		fflush(stdout);
	}
	if (hashes) fclose(hashes);
	printf("done at script frame %d\n", fno);
	return 0;
}
