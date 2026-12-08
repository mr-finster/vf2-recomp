// lookstest: Game > Customize's share codes and looks.ini (src/host/looks.h), no ROM: round trips (look to code to look
// and code to look to code, the online form too), typos caught (every one-letter change and neighbour swap of many
// codes), codes of the other games refused (VF4's, its own layout and check seed 0x2F3; and VF1's or VF3's, the
// family's layout checked with their seeds 0x1F1, 0x3F3: the check below written from the spec, not looks.cpp's),
// the longest look within the online extra, looks.ini saved and read back. Exits 1 on any failure.
#include "../src/host/looks.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <sstream>
#include <random>
#include <string>
#include <vector>

using namespace fighter_look;

namespace {
int failures = 0;
void expect(bool ok, const char *what, const std::string &detail = "")
{
	if (ok) return;
	failures++;
	printf("FAILED: %s %s\n", what, detail.c_str());
}

const char *const DIGITS = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

// a random look (the cast's records, both costumes; any field), normalised as the screen keeps them
Look random_look(std::mt19937 &r, int how)
{
	Look l;
	auto rec = [&]() { const int i = int(r() % unsigned(VF2.n)); return int8_t(VF2.record_of(i, VF2.cast[i].costumes > 1 ? int(r() % 2) : 0)); };
	auto num = [&]() { return int8_t(VF2.cast[r() % unsigned(VF2.n)].number); };
	auto maybe = [&](int in) { return int(r() % unsigned(in)) == 0; };
	const int odds = how == 0 ? 3 : how == 1 ? 2 : 1;   // (0 a few places, 2 everything)
	auto play = [&]() { int8_t n; do n = num(); while (!VF2.cast[VF2.index_of(n)].moves); return n; };
	for (int8_t &p : l.part) if (maybe(odds)) p = rec();
	// (the moves: rows, each any playable fighter; now and then version 1's forms, which normalise makes rows)
	if (how == 2 || maybe(odds)) { l.moves = MOVES_ROWS; for (int8_t &x : l.row) if (how == 2 || maybe(2)) x = play(); }
	else if (maybe(6)) { l.moves = MOVES_ONE; l.three[0] = num(); }
	else if (maybe(6)) {
		l.moves = MOVES_MIXED;
		for (int8_t &t : l.three) t = num();
		if (maybe(3)) l.three[2] = OWN;
		for (uint8_t &g : l.group) g = uint8_t(r() % 3);
	}
	// (the Moves slots: none, a few or many, each a playable fighter: the share code and looks.ini carry them, online not)
	if (how == 2 || maybe(odds)) { const int n = how == 2 ? int(r() % unsigned(SLOTS)) + 1 : int(r() % 6); for (int i = 0; i < n; i++) l.slot[r() % unsigned(SLOTS)] = play(); }
	if (maybe(odds)) l.stance = rec();
	if (maybe(odds)) l.voice = num();
	if (maybe(odds)) l.pose = num();
	if (maybe(odds)) l.size = rec();
	l.fit = maybe(2);
	if (maybe(odds)) l.skin = maybe(2) ? looks::skin_chips()[r() % 16] : rgb15(r() & 0xffffff);
	if (maybe(odds)) l.main = maybe(2) ? looks::main_chips()[r() % 16] : rgb15(r() & 0xffffff);
	if (!l.main && maybe(odds)) l.outfit = rec();
	if (maybe(odds)) l.detail = int16_t(r() % HUES);
	if (maybe(odds)) l.hair = int16_t(r() % HUES);
	return looks::normalise(l);
}

// The longest look a code can hold: every place its own source, every row of moves another fighter's, every choice
// made, every colour its own RGB and hue
Look longest()
{
	Look l;
	const int8_t recs[PARTS] = { 14, 20, 3, 18, 6, 17, 2, 21, 23 };
	memcpy(l.part, recs, sizeof recs);
	l.moves = MOVES_ROWS;
	const int8_t rows[ROWS] = { 0, 1, 2, 3, 4, 5, 6, 10 };
	memcpy(l.row, rows, sizeof rows);
	l.stance = 20; l.voice = 6; l.pose = 5; l.size = 18; l.fit = true;
	l.skin = rgb15(0x8a5031); l.main = rgb15(0x13a5e7); l.detail = 37; l.hair = 101;
	return looks::normalise(l);
}

// The family's check (docs/CUSTOMIZE-FAMILY.md, VF4's CUSTOMIZE-SPEC.md section 6), from the spec: h = seed ^ fighter *
// 0x9E37; for each 5 bits of the look before the check, the last first: h = (h * 31 + those 5 bits + 7) & 0xFFFFF;
// check = (h ^ h >> 10) & 0x3FF. A code's letters with its check made again with another game's seed
std::string reseeded(const std::string &code, unsigned seed, int fighter)
{
	std::string body;
	for (char c : code.substr(3)) if (c != '-') body += c;
	std::vector<int> v;
	for (char c : body) v.push_back(int(strchr(DIGITS, c) - DIGITS));
	// the bits before the check: all the letters but the last two, then the top 0 bits of those two (10 bits: exactly
	// the last two letters)
	uint32_t h = seed ^ uint32_t(fighter) * 0x9E37u;
	for (size_t i = v.size() - 2; i-- > 0;) h = (h * 31 + uint32_t(v[i]) + 7) & 0xFFFFF;
	const uint32_t check = (h ^ h >> 10) & 0x3FF;
	v[v.size() - 2] = int(check >> 5);
	v[v.size() - 1] = int(check & 31);
	std::string out = code.substr(0, 2);
	for (size_t i = 0; i < v.size(); i++) { if (i % 4 == 0) out += "-"; out += DIGITS[v[i]]; }
	return out;
}

// VF4's own code (vf4-recomp-private src/host/looks.cpp, version 1): version 1, 4 items of 7 bits, 4 colours of 4, hair
// 2, eyes 2, its 10-bit check seeded 0x2F3; tags AK SR LA SH JE PA JA KA LI WO AO LE VA DU GO BR
std::string vf4_code(int fighter, const uint8_t item[4], const uint8_t colour[4], int hair, int eye)
{
	static const char *const TAGS[16] = { "AK", "SR", "LA", "SH", "JE", "PA", "JA", "KA", "LI", "WO", "AO", "LE", "VA", "DU", "GO", "BR" };
	unsigned __int128 v = 1;
	for (int i = 0; i < 4; i++) v = v << 7 | (item[i] & 127);
	for (int i = 0; i < 4; i++) v = v << 4 | (colour[i] & 15);
	v = v << 2 | unsigned(hair & 3);
	v = v << 2 | unsigned(eye & 3);
	uint32_t h = 0x2F3u ^ uint32_t(fighter) * 0x9E37u;
	for (int i = 0; i < 50; i += 5) h = (h * 31 + uint32_t(v >> i & 31) + 7) & 0xFFFFF;
	const unsigned __int128 all = v << 10 | ((h ^ h >> 10) & 0x3FF);
	std::string body;
	for (int i = 11; i >= 0; i--) body += DIGITS[int(all >> (5 * i) & 31)];
	std::string code = TAGS[fighter];
	for (size_t i = 0; i < body.size(); i += 4) code += "-" + body.substr(i, 4);
	return code;
}
} // namespace

int main()
{
	std::mt19937 r(2026);
	// ---- examples: lengths ----
	struct ex { const char *what; int fighter; Look look; };
	std::vector<ex> examples;
	{
		Look a; examples.push_back({ "as made (Wolf)", 7, a });
		Look b; b.part[HEAD] = 6; examples.push_back({ "Wolf with Pai's head", 7, b });
		Look c = b; for (int p : { HIPS, THIGHS, SHINS, FEET }) c.part[p] = 4; c.moves = MOVES_ROWS; for (int8_t &x : c.row) x = 2; examples.push_back({ "... Lau's lower body, Sarah's moves", 7, c });
		Look c2 = c; c2.row[ROW_THROWS] = 5; c2.row[ROW_KICKS] = 4; examples.push_back({ "... Jeffry's throws, Lau's kicks", 7, c2 });
		Look d = c; d.skin = looks::skin_chips()[3]; d.main = looks::main_chips()[8]; d.hair = 40; examples.push_back({ "... in chips' colours and a hair hue", 7, d });
		Look e = d; e.skin = rgb15(0x8a5031); e.main = rgb15(0x13a5e7); e.detail = 37; examples.push_back({ "... colours its own (RGB, a details' hue)", 7, e });
		examples.push_back({ "the longest", 7, longest() });
	}
	for (const ex &e : examples) {
		const std::string c = looks::share_code(e.fighter, e.look), o = looks::online_code(e.fighter, e.look);
		int f = -1; Look back;
		const bool ok = looks::read_code(c, f, back) && f == e.fighter && back == looks::normalise(e.look);
		size_t letters = 0;
		for (char ch : c) letters += ch != '-';
		printf("%-44s %-44s %2zu letters; online %2zu: %s\n", e.what, c.c_str(), letters - 2, o.size(), ok ? "round trip ok" : "ROUND TRIP FAILED");
		expect(ok, "example round trip", e.what);
	}
	// ---- version 1's codes (milestone 2's: looks1) still read, their moves made rows ----
	{
		struct old { const char *code; int fighter; int8_t rows[ROWS]; };
		const old olds[] = {
			// (made by version 1's looks.cpp, d980fb8) Wolf with Pai's head, Lau's lower body, Sarah's moves (one
			// fighter's): every row Sarah's
			{ "WO-DMAA-80PA", 7, { 2, 2, 2, 2, 2, 2, 2, 2 } },
			// version 1's longest (three mixed: Wolf, Lau, Lion, the groups dealt 2 1 0 0 2 1 2 1): P's (Lion) punches,
			// low, in the air, getting up, down; K's (Lau) kicks; P+K's (Wolf) specials; the throws' (Lion) throws
			{ "WO-CJC4-0H3S-TFM5-9QBR-BAV7-8N38-AKJ9-DJG0-00PC", 7, { 10, 4, 10, 10, 7, 10, 10, 10 } },
		};
		for (const old &o : olds) {
			int f = -1; Look l;
			const bool ok = looks::read_code(o.code, f, l) && f == o.fighter && l.moves == MOVES_ROWS && !memcmp(l.row, o.rows, sizeof o.rows);
			std::string got;
			for (int8_t x : l.row) got += " " + std::to_string(x);
			printf("version 1 %-46s read as rows%s: %s\n", o.code, got.c_str(), ok ? "ok" : "FAILED");
			expect(ok, "a version 1 code read as rows", o.code);
		}
	}
	// ---- round trips ----
	int trips = 0;
	for (int i = 0; i < 30000; i++) {
		const int fighter = int(r() % unsigned(VF2.n));
		const Look l = random_look(r, i % 3);
		const std::string c = looks::share_code(fighter, l);
		int f = -1; Look back;
		const bool ok = looks::read_code(c, f, back) && f == fighter && back == l && looks::share_code(f, back) == c;
		expect(ok, "round trip", c);
		// the same in lower case, without dashes, with I L O typed for 1 1 0
		std::string typed;
		for (char ch : c) if (ch != '-') typed += char(tolower(uint8_t(ch)));
		for (size_t k = 2; k < typed.size(); k++) { if (typed[k] == '1') typed[k] = (k & 1) ? 'l' : 'i'; else if (typed[k] == '0') typed[k] = 'o'; }
		expect(looks::read_code(typed, f, back) && back == l, "read as typed", typed);
		const std::string o = looks::online_code(fighter, l);
		Look plain = l;   // (online, the look without its Moves slots: they stay offline for now)
		memset(plain.slot, OWN, sizeof plain.slot);
		plain = looks::normalise(plain);
		if (o.empty()) expect(plain.made(), "online: nothing for a look of only slots", c);
		if (!plain.made()) {
			expect(o.size() <= looks::MAX_ONLINE && o[0] == 'C', "online code's length", o);
			expect(looks::read_online_code(o, f, back) && f == fighter && back == plain, "online round trip (without the slots)", o);
		} else expect(o.empty(), "a look as made sends nothing", o);
		trips++;
	}
	printf("round trips: %d looks (share code, typed in lower case with I L O, online form)\n", trips);
	// ---- the longest fits the online extra ----
	{
		const std::string o = looks::online_code(10, longest());
		printf("the longest look online: %s (%zu of %zu)\n", o.c_str(), o.size(), looks::MAX_ONLINE);
		expect(o.size() == looks::MAX_ONLINE, "the longest look fills the online extra exactly", o);
		// (what goes online: the look's form, "C" for none; a release's extras and C= forms aren't one)
		int f = -2;
		Look back;
		expect(looks::online_extra(3, Look{}) == "C" && looks::read_online_extra("C", f, back) && f == -1 && back.made(), "no look online: C", "C");
		expect(looks::online_extra(10, longest()) == o && looks::read_online_extra(o, f, back) && f == 10 && back == looks::normalise(longest()), "the longest online and back", o);
		for (const char *x : { "", "R", "S12", "C=R", "C=S12", "X", "c" }) expect(!looks::read_online_extra(x, f, back), "not a look's online form", x);
		// (the online fighter: the one set if it wears a look, else the first wearing one, else none)
		looks::Profile p;
		expect(p.online_fighter() == -1, "no look worn: no online fighter", "");
		p.worn(6) = longest();
		p.worn(2) = longest();
		expect(p.online_fighter() == 2, "the first wearing one", "");
		p.online = 6;
		expect(p.online_fighter() == 6, "the one chosen", "");
		p.online = 4;
		expect(p.online_fighter() == 2, "the one chosen wears none: the first", "");
		printf("online: \"C\" for none, the longest's form read back, a release's extras refused, the online fighter\n");
	}
	// ---- typos ----
	long caught = 0, total = 0;
	for (int i = 0; i < 4000; i++) {
		const int fighter = int(r() % unsigned(VF2.n));
		const Look l = random_look(r, i % 3);
		const std::string c = looks::share_code(fighter, l);
		std::string body;
		for (char ch : c.substr(3)) if (ch != '-') body += ch;
		for (size_t k = 0; k < body.size(); k++) {
			for (int d = 0; d < 32; d++) {   // (every letter changed to every other)
				if (DIGITS[d] == body[k]) continue;
				std::string t = body;
				t[k] = DIGITS[d];
				int f; Look back;
				caught += !looks::read_code(c.substr(0, 2) + t, f, back);
				total++;
			}
			if (k + 1 < body.size() && body[k] != body[k + 1]) {   // (neighbours swapped)
				std::string t = body;
				std::swap(t[k], t[k + 1]);
				int f; Look back;
				caught += !looks::read_code(c.substr(0, 2) + t, f, back);
				total++;
			}
		}
	}
	printf("typos caught: %ld of %ld (%.3f%%)\n", caught, total, 100.0 * double(caught) / double(total));
	expect(double(caught) / double(total) > 0.998, "typos caught (a 10-bit check: about 1 in 1024 slips through)");
	// ---- another fighter's tag, other games' codes ----
	long wrong_tag = 0, wrong_total = 0, vf1 = 0, vf3 = 0, others = 0;
	for (int i = 0; i < 6000; i++) {
		const int fighter = int(r() % unsigned(VF2.n));
		const Look l = random_look(r, i % 3);
		const std::string c = looks::share_code(fighter, l);
		int f; Look back;
		const int to = (fighter + 1 + int(r() % unsigned(VF2.n - 1))) % VF2.n;
		wrong_tag += !looks::read_code(VF2.cast[to].tag + c.substr(2), f, back);
		wrong_total++;
		vf1 += !looks::read_code(reseeded(c, 0x1F1, fighter), f, back);
		vf3 += !looks::read_code(reseeded(c, 0x3F3, fighter), f, back);
		others++;
		// (the spec's check gives back VF2's own code with VF2's seed: the reseeding is right)
		if (i < 200) expect(reseeded(c, 0x2F2, fighter) == c, "the spec's check is the code's", c);
	}
	printf("a code under another fighter's tag refused: %ld of %ld\n", wrong_tag, wrong_total);
	printf("the same looks' codes checked with VF1's seed refused: %ld of %ld; VF3's: %ld of %ld\n", vf1, others, vf3, others);
	expect(double(wrong_tag) / double(wrong_total) > 0.995 && double(vf1) / double(others) > 0.995 && double(vf3) / double(others) > 0.995,
	       "codes for another fighter or game refused (all but the check's chance)");
	long vf4 = 0, vf4_total = 0;
	for (int fighter = 0; fighter < 16; fighter++)
		for (int k = 0; k < 400; k++) {
			uint8_t item[4], colour[4];
			for (int j = 0; j < 4; j++) { item[j] = uint8_t(r() % 128); colour[j] = uint8_t(r() % 16); }
			const std::string c = vf4_code(fighter, item, colour, int(r() % 3), int(r() % 4));
			int f; Look back;
			vf4 += !looks::read_code(c, f, back);
			vf4_total++;
		}
	printf("VF4's codes refused: %ld of %ld\n", vf4, vf4_total);
	expect(vf4 == vf4_total, "every VF4 code refused");
	// (named examples: always refused)
	{
		int f; Look back;
		const uint8_t item[4] = { 3, 0, 12, 0 }, colour[4] = { 4, 0, 0, 9 };
		const std::string c = vf4_code(1, item, colour, 1, 2);
		expect(!looks::read_code(c, f, back), "VF4's Sarah code refused", c);
		expect(!looks::read_code("SR-4K7Q-9M2P-X3D0", f, back), "VF4's spec example refused");
		Look l; l.part[HEAD] = 6;
		const std::string mine = looks::share_code(7, l);
		expect(!looks::read_code(reseeded(mine, 0x1F1, 7), f, back), "a VF1-seeded code refused", reseeded(mine, 0x1F1, 7));
		expect(!looks::read_code(reseeded(mine, 0x2F3, 7), f, back), "a VF4-seeded code refused", reseeded(mine, 0x2F3, 7));
		expect(!looks::read_online_code("R", f, back) && !looks::read_online_code("S12", f, back) && !looks::read_online_code("C", f, back) &&
		       !looks::read_online_code(std::string("C") + std::string(32, '0'), f, back), "other extras refused");
	}
	// ---- looks.ini ----
	{
		const std::string path = (std::filesystem::temp_directory_path() / "lookstest-looks.ini").string();
		looks::Book b;
		b.player = { 2, 1 };
		b.profiles[2].name = "PLAYER1";
		for (int i = 0; i < 40; i++) {
			const int p = int(r() % looks::PROFILES), fi = int(r() % looks::FIGHTERS), si = int(r() % looks::SLOTS);
			b.profiles[size_t(p)].slots[size_t(fi)][size_t(si)] = { i % 2 ? "LOOK " + std::to_string(i) : "", random_look(r, i % 3) };
			b.profiles[size_t(p)].active[size_t(fi)] = uint8_t(si);
		}
		expect(b.save(path), "looks.ini saved");
		{   // (saved twice in a row, the second over the first (Windows' rename failed over an existing file): both read back)
			looks::Book twice = b;
			twice.profiles[1].name = "SECOND";
			twice.profiles[1].slots[4][5] = { "AGAIN", random_look(r, 2) };
			looks::Book back1, back2;
			expect(b.save(path) && back1.load(path) && back1.profiles[1].name == b.profiles[1].name, "looks.ini saved again, over the first, and read back");
			expect(twice.save(path) && back2.load(path) && back2.profiles[1].name == "SECOND" && back2.profiles[1].slots[4][5] == twice.profiles[1].slots[4][5],
			       "looks.ini's next save over it read back (not left in .new)");
			expect(!std::filesystem::exists(path + ".new"), "no looks.ini.new left");
			// (a save that can't be made: false said, the file there before left whole)
			const std::string bad = (std::filesystem::temp_directory_path() / "lookstest-no-such-folder" / "looks.ini").string();
			expect(!b.save(bad), "a save that can't be written says so");
			expect(b.save(path), "looks.ini saved");
		}
		looks::Book c;
		expect(c.load(path), "looks.ini read");
		bool same = c.player == b.player;
		for (int p = 0; p < looks::PROFILES; p++) {
			same = same && c.profiles[size_t(p)].name == b.profiles[size_t(p)].name && c.profiles[size_t(p)].active == b.profiles[size_t(p)].active;
			for (int fi = 0; fi < looks::FIGHTERS; fi++)
				for (int si = 0; si < looks::SLOTS; si++) same = same && c.profiles[size_t(p)].slots[size_t(fi)][size_t(si)] == b.profiles[size_t(p)].slots[size_t(fi)][size_t(si)];
		}
		expect(same, "looks.ini round trip");
		{   // (VF4's slot lines: numbers; a line as 0001-0017 wrote it, a share code in their place, read too)
			std::string text;
			if (FILE *t = fopen(path.c_str(), "r")) { char buf[512]; while (fgets(buf, sizeof buf, t)) text += buf; fclose(t); }
			const size_t at = text.find("\nslot = ");
			int fields = 0;
			if (at != std::string::npos) { std::stringstream ls(text.substr(at + 8, text.find('\n', at + 1) - at - 8)); std::string w; while (ls >> w) fields++; }
			expect(at != std::string::npos && fields >= 29, ("looks.ini's slot lines are numbers (" + std::to_string(fields) + " words)").c_str());
			looks::Look old;
			old.part[fighter_look::TORSO] = 7;
			old.row[fighter_look::ROW_THROWS] = 3;
			old.moves = fighter_look::MOVES_ROWS;
			old.hair = 40;
			old = looks::normalise(old);
			if (FILE *t = fopen(path.c_str(), "w")) {
				fprintf(t, "player1 = 0\nplayer2 = 1\nprofile = OLD\nactive = 2 0 0 0 0 0 0 0 0 0 0\nslot = 0 2 %s RED ONE\n", looks::share_code(0, old).c_str());
				fclose(t);
			}
			looks::Book o;
			expect(o.load(path) && o.profiles[0].slots[0][2].look == old && o.profiles[0].slots[0][2].name == "RED ONE" && o.profiles[0].worn(0) == old,
			       "looks.ini: a slot line with a share code (0001-0017's) read");
		}
		expect(c.worn_by(0)[3] == b.profiles[2].worn(3), "player 1's looks from their profile");
		looks::Book none;
		expect(!none.any() && !none.load(path + ".none"), "no looks.ini: nothing worn");
		std::filesystem::remove(path);
		printf("looks.ini: saved and read back (4 profiles, 40 looks)\n");
	}
	{   // Online look picked by itself (Options' Online look not set): the first fighter whose look shows, not one of moves only
		looks::Profile p;
		expect(p.online_fighter() == -1, "online look: none worn, none");
		p.worn(1).slot[0] = 3;   // (Jacky: Moves slots only)
		p.worn(4).row[0] = 2;    // (Lau: a moves row only)
		expect(p.online_fighter() == 1, "online look: only moves worn, the first wearing one");
		p.worn(6).hair = 40;     // (Pai: her hair's colour)
		expect(p.online_fighter() == 6, "online look: the first whose look shows, past moves-only looks");
		p.worn(5).voice = 0;     // (Jeffry: Akira's voice)
		expect(p.online_fighter() == 5, "online look: a voice shows");
		p.online = 1;
		expect(p.online_fighter() == 1, "online look: the one chosen, moves only or not");
		printf("online look: the first visible look when none's chosen\n");
	}
	printf(failures ? "lookstest: %d FAILED\n" : "lookstest: all passed\n", failures);
	return failures ? 1 : 0;
}
