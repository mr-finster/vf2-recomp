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
//   stage N              the next versus on stage N (0-9, 10 Dural's: its count of fights and stage, the frame before
//                        its select, as Arcade settings > Stage select)
//   pick P FIGHTER [COSTUME]  at the select, player P's cursor moved to FIGHTER's slot and picked (COSTUME 1: Kick)
//   waitmode M [MAX] | waitfight [MAX]   (game mode M; the fight on: mode 9, round stage 9)
//   shot NAME | every NAME N K | hash | hashes FILE | ssave NAME | sload NAME | sfile NAME FILE | sloadfile FILE
//   time LABEL | fighters | health LABEL | dump ADDR N FILE | peek ADDR
//   smooth on|off | cam on|off | camfly F R U YAW PITCH | camreset | hud on|off
//   pilot SIDE YAW DIST X Y  the free camera flown round a side's fighter as the preview's (look_preview's camera)
//   use on|off|clear     what the stage uses gathered (its polygons' texture tiles, colours, luma tables: the objects not
//                        the fighters'); ramsave NAME | ramcmp NAME LABEL  the video's RAMs kept, and compared: what a
//                        look changed, and of that what the stage uses (none, for a look to leave every stage as made)
//   bot N SEED           both players random play for N frames
//   watchpic N NAME      up to N frames, a shot each: the first whose picture differs from now's
//   ko P                 player P knocked out now
//   preview BASE COSTUME SPEC | preview_look SPEC | preview_base BASE COSTUME SPEC | preview_shot NAME
//   preview_cam YAW DIST HEIGHT | preview_step N | preview_hide SIDE   (look_preview)
// lookspec keys: head torso arms (upper arms and forearms) uarms farms hands hips legs (thighs and shins) thighs shins
//   feet upper (torso, arms, hands) lower (hips, legs, feet) body (all but the head): a record (fighter number, +13 the
//   second costume); moves=N (one's) or moves=A,B,C:GGGGGGGG (mixed: the three, each group's owner of them); rows=P,K,L,T,S,J,G,D
//   (each row's fighter, -1 own: punches, kicks, low, throws, specials, in the air, getting up, on a fighter down); stance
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
		else if (k == "rows") {   // rows=P,K,L,T,S,J,G,D: each row's fighter (-1 own), punches, kicks, low, throws, specials, air, getting up, down
			int r[ROWS];
			if (sscanf(v.c_str(), "%d,%d,%d,%d,%d,%d,%d,%d", &r[0], &r[1], &r[2], &r[3], &r[4], &r[5], &r[6], &r[7]) != ROWS) return false;
			for (int i = 0; i < ROWS; i++) l.row[i] = int8_t(r[i]);
			l.moves = MOVES_ROWS;
		}
		else if (k == "slots") {   // slots=S:F,S:F...: slot S (fighter_slots.inc's number) given fighter F's move(s)
			for (size_t at = 0; at < v.size();) {
				size_t e = v.find(',', at);
				if (e == std::string::npos) e = v.size();
				int sl = -1, f = -1;
				if (sscanf(v.substr(at, e - at).c_str(), "%d:%d", &sl, &f) != 2 || sl < 0 || sl >= SLOTS) return false;
				l.slot[sl] = int8_t(f);
				at = e + 1;
			}
			if (l.moves == MOVES_OWN) l.moves = MOVES_ROWS;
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
	if (const char *as = getenv("VF_ASPECT")) m.set_aspect(float(atof(as)));   // (the picture's shape: 1.7778 widescreen, as the game's)
	m.hide_free_play_text();
	fighter_look::Look looks[2][11];
	uint8_t held[3] = {};
	int fno = 0;
	FILE *hashes = nullptr;
	std::vector<uint8_t> st;
	std::map<std::string, std::vector<uint8_t>> saved, snaps;
	auto hash_now = [&] { m.save_state(st); return vfnet::hash64(st.data() + model2a::STATE_HEADER, st.size() - model2a::STATE_HEADER); };
	struct video_rams { std::vector<u32> t[2]; std::vector<u16> pal, xlat; std::vector<u8> luma; };
	std::map<std::string, video_rams> rams;
	model2_video::test_use use;
	std::set<u32> own_tiles, own_xlat, own_pal, own_luma;   // (what the game's own fighters change, ramown: theirs to change)
	int stage_due = -1;   // (stage N: the versus's count of fights and stage, put the frame before its select, mode 6)
	bool stage_at7 = false;   // (stage7 N: at the select's first frame instead, as online's random stages)
	int trace_mask = 0;   // TESTONLY (trace P|both|off)
	auto step = [&] {
		if (stage_due >= 0 && m.game_mode() == (stage_at7 ? 7 : 6)) {
			auto &ram = const_cast<std::vector<u8> &>(m.workram());
			ram[0x5b] = ram[0x64] = u8(stage_due);
			stage_due = -1;
		}
		m.m_in0 = uint8_t(~held[0]); m.m_in1 = uint8_t(~held[1]); m.m_in2 = uint8_t(~held[2]); m.m_sw = 0xff;
		m.run_frame();
		fno++;
		if (hashes) fprintf(hashes, "%d %016llx\n", fno, (unsigned long long)hash_now());
		if (trace_mask) {   // TESTONLY: the players' move and state words as they change (the Moves rows' study)
			static std::string was[2];
			for (int pl = 0; pl < 2; pl++) {
				if (!(trace_mask & (1 << pl))) continue;
				const u32 bk = m.peek32(0x500804 + 4 * u32(pl));
				char t[200];
				snprintf(t, sizeof t, "move %08x 5b8 %08x st0 %08x 1a4 %08x 19c %08x 1208 %08x", m.peek32(bk + 0x194), m.peek32(bk + 0x5b8), m.peek32(bk), m.peek32(bk + 0x1a4), m.peek32(bk + 0x19c), m.peek32(bk + 0x1208));
				if (was[pl] != t) { printf("f%d p%d %s\n", fno, pl + 1, t); was[pl] = t; }
			}
		}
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
		else if (cmd == "stage" || cmd == "stage7") { ss >> stage_due; stage_at7 = cmd == "stage7"; }
		else if (cmd == "use") {   // use on|off|clear: the stage's use gathered (the polygons not the fighters')
			std::string w; ss >> w;
			if (w == "on") {
				use.fighters.clear();
				for (int pl = 0; pl < 2; pl++)
					for (u32 oba : m.test_fighter_obas(m.read_byte(block(pl) + 0x1b0))) use.fighters.insert(oba);
				m.test_use(&use);
			}
			else if (w == "off") m.test_use(nullptr);
			else { m.test_use(nullptr); use = model2_video::test_use{}; }
			if (w == "off") {
				size_t inside = 0;
				std::string list;
				for (u32 t : use.tiles) if ((t & 0xff) < 24 && ((t >> 8) & 0xff) < 32) { inside++; char b[24]; snprintf(b, sizeof b, " %u:%u,%u", t >> 16, (t >> 8) & 0xff, t & 0xff); list += b; }
				printf("use: %zu tiles (%zu in the fighters' part%s), %zu colours, %zu luma tables\n", use.tiles.size(), inside, list.c_str(), use.colours.size(), use.lumas.size());
			}
		}
		else if (cmd == "ramsave") { std::string n; ss >> n; video_rams &v = rams[n]; m.test_video_rams(v.t[0], v.t[1], v.pal, v.luma, v.xlat); }
		else if (cmd == "ramown") {   // ramown NAME: what changed against NAME (another as-made pair of fighters) is the fighters'
			std::string n; ss >> n;
			const auto it = rams.find(n);
			if (it == rams.end()) { fprintf(stderr, "vf2looks: no ramsave %s\n", n.c_str()); return 2; }
			video_rams now;
			m.test_video_rams(now.t[0], now.t[1], now.pal, now.luma, now.xlat);
			for (u32 sh = 0; sh < 2; sh++)
				for (size_t d = 0; d < now.t[sh].size(); d++)
					if (now.t[sh][d] != it->second.t[sh][d]) own_tiles.insert(sh << 16 | u32(d / 512 * 2 / 32) << 8 | u32(d % 512 * 2 / 32));
			for (size_t i = 0; i < now.xlat.size(); i++) if (now.xlat[i] != it->second.xlat[i]) own_xlat.insert(u32(i));
			for (size_t i = 0; i < now.pal.size(); i++) if (now.pal[i] != it->second.pal[i]) own_pal.insert(u32(i));
			for (size_t i = 0; i < now.luma.size(); i++) if (now.luma[i] != it->second.luma[i]) own_luma.insert(u32(i));
			printf("ramown: the game's fighters change %zu tiles, %zu colour table entries, %zu palette, %zu luma\n", own_tiles.size(), own_xlat.size(), own_pal.size(), own_luma.size());
		}
		else if (cmd == "ramcmp") {   // ramcmp NAME LABEL: the video's RAMs now against NAME's: what changed, and what of it the stage uses
			std::string n, label; ss >> n >> label;
			const auto it = rams.find(n);
			if (it == rams.end()) { fprintf(stderr, "vf2looks: no ramsave %s\n", n.c_str()); return 2; }
			video_rams now;
			m.test_video_rams(now.t[0], now.t[1], now.pal, now.luma, now.xlat);
			std::set<u32> tiles;
			size_t mip = 0;
			for (u32 sh = 0; sh < 2; sh++)
				for (size_t d = 0; d < now.t[sh].size() && d < it->second.t[sh].size(); d++)
					if (now.t[sh][d] != it->second.t[sh][d]) {
						const u32 x = u32(d % 512) * 2, y = u32(d / 512) * 2;
						if (y >= 1024) { mip++; continue; }
						tiles.insert(sh << 16 | (y / 32) << 8 | (x / 32));
					}
			size_t tile_hits = 0, fighters_part = 0;
			std::string hits;
			for (u32 t : tiles) {
				if ((t & 0xff) < 24 && ((t >> 8) & 0xff) < 32) fighters_part++;
				if (use.tiles.count(t)) { tile_hits++; char b[32]; snprintf(b, sizeof b, " %u:%u,%u", t >> 16, (t >> 8) & 0xff, t & 0xff); hits += b; }
			}
			size_t tiles_foreign = 0, xlat_foreign = 0, pal_foreign = 0, luma_foreign = 0;   // (changed where no fighter of the game's own changes)
			for (u32 t : tiles) if (!own_tiles.count(t)) tiles_foreign++;
			size_t pal = 0, pal_hits = 0, luma = 0, luma_hits = 0, xlat = 0;
			for (size_t i = 0; i < now.pal.size(); i++)
				if (now.pal[i] != it->second.pal[i]) { pal++; if (i >= 0x1000 && use.colours.count(u32(i - 0x1000))) pal_hits++; if (!own_pal.count(u32(i))) pal_foreign++; }
			for (size_t i = 0; i < now.luma.size(); i++)
				if (now.luma[i] != it->second.luma[i]) { luma++; if (use.lumas.count(u32(i >> 7))) luma_hits++; if (!own_luma.count(u32(i))) luma_foreign++; }
			// (the colour tables: three (red, green, blue) of 32 rows of 256, a polygon's rows its palette colour's levels)
			std::set<u32> rows;
			for (u32 cb : use.colours) {
				const u32 c = it->second.pal[0x1000 + cb] & 0x7fff;
				rows.insert(0u << 8 | (c & 0x1f)); rows.insert(1u << 8 | ((c >> 5) & 0x1f)); rows.insert(2u << 8 | ((c >> 10) & 0x1f));
			}
			size_t xlat_hits = 0;
			std::set<u32> changed_rows;
			for (size_t i = 0; i < now.xlat.size(); i++)
				if (now.xlat[i] != it->second.xlat[i]) {
					xlat++;
					const u32 row = u32(i / 0x2000) << 8 | u32((i % 0x2000) >> 8);
					changed_rows.insert(row);
					if (rows.count(row)) xlat_hits++;
					if (!own_xlat.count(u32(i))) {
						xlat_foreign++;
						if (getenv("VF2_FOREIGN")) printf("  colour table %c row %u entry %u: %04x, was %04x%s\n", "rgb"[i / 0x2000], u32((i % 0x2000) >> 8), u32(i & 0xff), now.xlat[i], it->second.xlat[i], rows.count(row) ? " (a row the stage uses)" : "");
					}
				}
			std::string crow;
			for (u32 r : changed_rows) { char b[16]; snprintf(b, sizeof b, " %c%u", "rgb"[r >> 8], r & 0xff); crow += b; }
			printf("ramcmp %s %s: texture tiles changed %zu (%zu in the fighters' part, 24 x 32 a sheet; mipmap units %zu), of them the stage's %zu%s; palette %zu changed, the stage's %zu; luma %zu, the stage's %zu; colour tables %zu changed (rows%s), in the stage's rows %zu (of %zu rows it uses); NOT the game's own fighters' places: tiles %zu, colour tables %zu, palette %zu, luma %zu\n",
			       n.c_str(), label.c_str(), tiles.size(), fighters_part, mip, tile_hits, hits.c_str(), pal, pal_hits, luma, luma_hits, xlat, crow.c_str(), xlat_hits, rows.size(), tiles_foreign, xlat_foreign, pal_foreign, luma_foreign);
		}
		else if (cmd == "readyhold") { int h; ss >> h; m.set_preview(-1, h != 0); }   // (the preview's READY hold, its intro cut short, on this board)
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
		else if (cmd == "pilot") {   // pilot SIDE YAW DIST X Y: the free camera flown as the preview's (look_preview::pilot) round a side's fighter, any board
			int side; float yaw, dist, ax, ay; ss >> side >> yaw >> dist >> ax >> ay;
			m.freecam_fighters();
			m.set_freecam_pilot([&m, side, yaw, dist, ax, ay](model2_video::freecam_pilot_state &st) {
				const int me = side & 1, him = 1 - me;
				if (!st.side_ok[me]) return;
				auto dot = [](const double *p, const double *q) { return p[0] * q[0] + p[1] * q[1] + p[2] * q[2]; };
				double f[3];
				for (int r = 0; r < 3; r++) f[r] = st.side_ok[him] ? st.side[him][r] - st.side[me][r] : st.s0[r];
				const double fu = dot(f, st.u);
				for (int r = 0; r < 3; r++) f[r] -= fu * st.u[r];
				const double n = std::sqrt(dot(f, f));
				for (double &x : f) x /= n;
				const double left[3] = { f[1] * st.u[2] - f[2] * st.u[1], f[2] * st.u[0] - f[0] * st.u[2], f[0] * st.u[1] - f[1] * st.u[0] };
				const double half = st.focal[1] > 0 ? 192.0 / st.focal[1] : 0.41421356, a = double(yaw) * 3.14159265358979 / 180, d = double(dist) * 0.41421356 / half;
				const double base = dot(st.side[me], st.u);
				double dir[3], at[3], look[3];
				for (int r = 0; r < 3; r++) {
					dir[r] = std::cos(a) * left[r] + std::sin(a) * f[r];
					at[r] = st.side[me][r] + (st.low[me] + 0.58 - base) * st.u[r] + 0.15 * f[r];
					look[r] = -dir[r];
				}
				const double right[3] = { st.u[1] * look[2] - st.u[2] * look[1], st.u[2] * look[0] - st.u[0] * look[2], st.u[0] * look[1] - st.u[1] * look[0] };
				const double hh = d * half, hw = hh * double(m.aspect());
				for (int r = 0; r < 3; r++) st.p[r] = at[r] + d * dir[r] - double(ax) * hw * right[r] - double(ay) * hh * st.u[r];
				st.yaw = std::atan2(dot(look, st.s0), dot(look, st.h0));
				st.pitch = 0;
			});
			m.set_freecam(true);
		}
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
		else if (cmd == "relook") {   // relook P BASE SPEC: player P's look for BASE changed mid-run, as the game does (no reset: worn from the next pick)   TESTONLY
			int p = 0, base = 0; std::string spec;
			ss >> p >> base >> spec;
			if (p < 1 || p > 2 || base < 0 || base > 10 || !lookspec(spec, looks[p - 1][base])) { fprintf(stderr, "vf2looks: %s?\n", line.c_str()); return 2; }
			m.set_custom_looks(p - 1, looks[p - 1], 11);
			printf("relook: player %d's %d now %s\n", p, base, spec.c_str());
		}
		else if (cmd == "made") { for (int s2 = 0; s2 < 2; s2++) printf("made p%d: %s\n", s2 + 1, m.random_made_look(s2).c_str()); }   // TESTONLY
		else if (cmd == "statefuzz") {   // statefuzz N SEED: a save state's looks spoilt (TESTONLY: the review's untrusted fields)
			// (the custom section, found by its tag "V2CU" in the state; random_host_state just before it; each iteration
			// one word of either set to an edge or a random value, loaded as a watcher's snapshot is; refused or run 30
			// frames; the first state loads again after each)
			int n = 0; unsigned sd = 1; ss >> n >> sd;
			std::vector<uint8_t> base;
			m.save_state(base);
			size_t tag = std::string::npos;
			for (size_t i = 0; i + 4 <= base.size(); i++) if (base[i] == 'V' && base[i + 1] == '2' && base[i + 2] == 'C' && base[i + 3] == 'U') { tag = i; break; }
			if (tag == std::string::npos) { printf("statefuzz: no custom section (no look worn?)\n"); continue; }
			const size_t rnd_words = 2 * 6 + 2 + 26 + 3 + 4 + 2 * 4 + 1 + 2 + 26, cus_words = 1 + 26 + 2 + 2 * 32 + 2 * 13 * 32 + 2;
			const size_t from = tag - 4 * rnd_words, to = tag + 4 * cus_words;
			uint64_t x = sd * 0x9E3779B97F4A7C15ull + 1;
			auto rnd = [&] { x ^= x << 13; x ^= x >> 7; x ^= x << 17; if (!x) x = 1; return x; };
			static const uint32_t EDGE[] = { 0, 1, 2, 9, 11, 12, 13, 15, 25, 26, 127, 128, 255, 0x7fffffff, 0x80000000u, 0xffffffffu, 0x4c4f4f4bu };
			int refused = 0, loaded = 0;
			for (int it = 0; it < n; it++) {
				std::vector<uint8_t> st = base;
				const size_t w = from + 4 * size_t(rnd() % ((to - from) / 4));
				const uint32_t v = rnd() % 3 ? EDGE[rnd() % std::size(EDGE)] : uint32_t(rnd());
				memcpy(&st[w], &v, 4);
				if (m.load_state(st.data(), st.size())) { loaded++; for (int k = 0; k < 30; k++) step(); }
				else refused++;
				if (!m.load_state(base.data(), base.size())) { printf("statefuzz: the first state didn't load again at %d\n", it); break; }
			}
			printf("statefuzz: %d spoilt states: %d refused, %d loaded and run 30 frames, no crash\n", n, refused, loaded);
		}
		else if (cmd == "seed") { unsigned x = 0; ss >> x; m.set_random_seed(x); }   // (Random's draws and colours from a seed, as a match's: the same every run)
		else if (cmd == "cpu") { std::string w; ss >> w; m.set_random_opponents(w == "on"); }   // (Random opponents: the computer's fighters made; VF2_CPU_ROWS: by rows)
		else if (cmd == "trace") { std::string w; ss >> w; trace_mask = w == "off" ? 0 : w == "both" ? 3 : 1 << (atoi(w.c_str()) - 1); }   // TESTONLY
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
		else if (cmd == "democheck") {   // democheck IN OUT [BASE]: each move list demonstration (classify.py's demos.txt) run on the preview board, its fighter as made (or on BASE wearing that row), the move seen started or not  TESTONLY
			std::string in_path, out_path; int on_base = -1;
			ss >> in_path >> out_path >> on_base;
			if (!pv) { fprintf(stderr, "democheck: no preview (preview BASE COSTUME SPEC first)\n"); continue; }
			FILE *in = fopen(in_path.c_str(), "r"), *o = fopen(out_path.c_str(), "w");
			if (!in || !o) { fprintf(stderr, "democheck: %s / %s?\n", in_path.c_str(), out_path.c_str()); continue; }
			char buf[512];
			int shown_base = -2, shown_row = -1, shown_who = -1, n = 0, good = 0;
			pv->board().set_draw_3d(false);   // (no pictures: the moves only)
			while (fgets(buf, sizeof buf, in)) {
				int f = 0, row = 0, mv = 0, opp = 0;
				char script[400] = {};
				if (sscanf(buf, "%d\t%d\t%d\t%d\t%399[^\t\n]", &f, &row, &mv, &opp, script) < 5 || !strcmp(script, "-")) continue;
				const int base = on_base >= 0 ? on_base : f;
				if (base != shown_base || (on_base >= 0 && (row != shown_row || f != shown_who))) {   // (the fighter, or BASE wearing f's row)
					fighter_look::Look l;
					if (on_base >= 0 && f != on_base) { l.row[row] = int8_t(f); l.moves = fighter_look::MOVES_ROWS; }
					pv->demo("", false);
					pv->show(base, 0, l);
					shown_base = base, shown_row = row, shown_who = f;
				}
				pv->demo(script, opp != 0);
				int frames = 120;   // (the script's own frames and a rest after)
				for (const char *q = script; (q = strchr(q, ':')); q++) frames += atoi(q + 1);
				bool seen = false;
				model2a &b = pv->board();
				std::string got;   // (the moves the fighter did meanwhile: a failure's)
				u32 last = ~0u;
				for (int k = 0; k < frames && !seen; k++) {
					pv->advance();
					const u32 bl = b.peek32(0x500804);
					const u32 now = bl ? b.peek32(bl + 0x19c) & 0x7fff : 0;
					seen = bl && now == (u32(mv) & 0x7fff) && !getenv("VF2LOOKS_DEMO_OPP");
					if (now && now != last && got.size() < 60) got += (got.empty() ? "" : ",") + std::to_string(now);
					last = now;
					if (getenv("VF2LOOKS_DEMO_OPP") && got.size() < 400) {   // (the opponent's moves too, "o" before them: hit or not)
						static u32 was = ~0u;
						const u32 b2 = b.peek32(0x500808), v = b2 ? b.peek32(b2 + 0x19c) & 0x7fff : 0;
						if (v != was) { got += " o" + std::to_string(v) + "@" + std::to_string(k); was = v; }
					}
				}
				fprintf(o, "%d\t%d\t%d\t%s\t%s\t%s\n", f, row, mv, seen ? "ok" : "fail", script, seen ? "" : got.c_str());
				n++; good += seen;
			}
			fclose(in); fclose(o);
			pv->demo("", false);
			pv->board().set_draw_3d(true);
			printf("democheck: %d of %d demonstrations started their move\n", good, n);
		}
		else if (cmd == "preview_stop") {   // preview_stop N: a new preview board asked to stop after N frames of its boot: it gives up at once  TESTONLY
			int n = 0; ss >> n;
			auto q = std::make_unique<look_preview>(zip);
			q->stop_if([&q, n] { return q->frames_run() >= n; });
			const auto a = std::chrono::steady_clock::now();
			const bool ok = q->start(0, 0, fighter_look::Look{});
			printf("preview_stop %d: start %s, stopped %d, %d frames run, %.0f ms\n", n, ok ? "finished" : "gave up", q->stopped(), q->frames_run(),
			       std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count());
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
		else if (cmd == "preview_settle") {   // preview_settle N: N frames of the showroom, the last at which its colours changed
			int n; ss >> n;
			if (pv) {
				video_rams was, now;
				pv->board().test_video_rams(was.t[0], was.t[1], was.pal, was.luma, was.xlat);
				int last = 0;
				for (int k = 1; k <= n; k++) {
					pv->step();
					pv->board().test_video_rams(now.t[0], now.t[1], now.pal, now.luma, now.xlat);
					if (now.xlat != was.xlat || now.pal != was.pal) last = k;
					was = now;
				}
				printf("preview_settle: colours last changed at frame %d of %d\n", last, n);
			}
		}
		else if (cmd == "preview_step") { int n; ss >> n; if (pv) for (int i = 0; i < n; i++) pv->step(); }
		else if (cmd == "preview_demo") {   // preview_demo OPPONENT SCRIPT...: a moves row demonstrated (look_preview::demo; "-" none)
			int opp = 0; ss >> opp;
			std::string script, w;
			while (ss >> w) script += (script.empty() ? "" : " ") + w;
			if (script == "-") script.clear();
			if (pv) pv->demo(script, opp != 0);
		}
		else if (cmd == "preview_every") {   // preview_every NAME N K: K showroom frames, a shot every N
			std::string n; int e, k; ss >> n >> e >> k;
			if (pv) for (int i = 1; i <= k; i++) { const bitmap_rgb32 &b = pv->step(); if (i % e == 0) { char t[32]; snprintf(t, sizeof t, "_%04d", i); write_png((out + "/" + n + t + ".png").c_str(), b.data(), b.width(), b.height()); } }
		}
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
