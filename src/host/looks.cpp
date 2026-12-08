// Game > Customize's saved looks and share codes (looks.h)
#include "looks.h"
#include "safe_file.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <vector>

namespace looks {

using namespace fighter_look;

Book::Book()
{
	for (int p = 0; p < PROFILES; p++) profiles[size_t(p)].name = "PLAYER " + std::to_string(p + 1);
}

namespace {
std::string trim(const std::string &s)
{
	const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
	return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
} // namespace

// A look as looks.ini's numbers (VF4's slot line's shape: each place a number, colours as hex), and back: the look
// normalised first (the moves as rows), so what's written is what's worn
std::string slot_fields(const Look &in)
{
	const Look l = normalise(in);
	std::string out;
	auto num = [&](int v) { out += (out.empty() ? "" : " ") + std::to_string(v); };
	auto hex = [&](uint32_t c) { char b[8]; snprintf(b, sizeof b, "%06X", c & 0xffffff); out += std::string(" ") + (c ? b : "-"); };
	for (int8_t p : l.part) num(p);
	num(l.fit ? 1 : 0);
	num(l.stance); num(l.size);
	for (int8_t r : l.row) num(r);
	num(l.pose); num(l.voice); num(l.outfit);
	hex(l.skin); hex(l.main);
	num(l.detail); num(l.hair);
	return out;
}

bool read_fields(const char *q, Look &l, std::string &name)
{
	l = Look{};
	auto word = [&](std::string &w) { while (*q == ' ' || *q == '\t') q++; const char *a = q; while (*q && *q != ' ' && *q != '\t' && *q != '\n' && *q != '\r') q++; w.assign(a, q); return !w.empty(); };
	auto num = [&](auto &v, int lo, int hi) {
		std::string w;
		if (!word(w)) return false;
		char *e = nullptr;
		const long n = strtol(w.c_str(), &e, 10);
		if (*e || n < lo || n > hi) return false;
		v = static_cast<std::remove_reference_t<decltype(v)>>(n);
		return true;
	};
	auto hex = [&](uint32_t &c) {
		std::string w;
		if (!word(w)) return false;
		if (w == "-") { c = 0; return true; }
		char *e = nullptr;
		const unsigned long n = strtoul(w.c_str(), &e, 16);
		if (*e || w.size() != 6) return false;
		c = 0x01000000u | uint32_t(n);
		return true;
	};
	int fit = 0;
	for (int8_t &p : l.part) if (!num(p, -1, 127)) return false;
	if (!num(fit, 0, 1) || !num(l.stance, -1, 127) || !num(l.size, -1, 127)) return false;
	for (int8_t &r : l.row) if (!num(r, -1, 127)) return false;
	if (!num(l.pose, -1, 127) || !num(l.voice, -1, 127) || !num(l.outfit, -1, 127) || !hex(l.skin) || !hex(l.main) ||
	    !num(l.detail, -1, HUES - 1) || !num(l.hair, -1, HUES - 1))
		return false;
	l.fit = fit != 0;
	l.moves = MOVES_ROWS;
	l = normalise(l);
	name = trim(q);
	return true;
}

bool Book::load(const std::string &path)
{
	FILE *f = fopen(path.c_str(), "r");
	if (!f) return false;
	char line[2048];
	int at = -1;   // (the profile being read)
	while (fgets(line, sizeof line, f))
	{
		const std::string l = line;
		const size_t eq = l.find('=');
		if (eq == std::string::npos || l[0] == '#') continue;
		const std::string k = trim(l.substr(0, eq)), v = trim(l.substr(eq + 1));
		if (k == "player1" || k == "player2") player[k == "player2"] = std::clamp(atoi(v.c_str()), 0, PROFILES - 1);
		else if (k == "profile") { if (++at < PROFILES) profiles[size_t(at)].name = v.substr(0, MAX_NAME); }
		else if (at < 0 || at >= PROFILES) continue;
		else if (k == "online") profiles[size_t(at)].online = std::clamp(atoi(v.c_str()), -1, FIGHTERS - 1);
		else if (k == "random") profiles[size_t(at)].random_lock = uint8_t(std::clamp(atoi(v.c_str()), 0, 2));
		else if (k == "active")
		{
			const char *q = v.c_str();
			for (int i = 0; i < FIGHTERS; i++)
			{
				char *e;
				const long n = strtol(q, &e, 10);
				if (e == q) break;
				profiles[size_t(at)].active[size_t(i)] = uint8_t(std::clamp<long>(n, 0, SLOTS - 1));
				q = e;
			}
		}
		else if (k == "slot")   // fighter, slot, the look (its numbers, VF4's shape; or its share code, before 0018), its name
		{
			int fi = -1, si = -1, n = 0;
			char first[64] = {};
			if (sscanf(v.c_str(), "%d %d %63s %n", &fi, &si, first, &n) < 3 || fi < 0 || fi >= FIGHTERS || si < 0 || si >= SLOTS) continue;
			Look lk;
			std::string name;
			char *e = nullptr;
			strtol(first, &e, 10);
			if (e && *e == 0) {   // (the numbers: slot_fields)
				const char *q = v.c_str();
				for (int skip = 0; skip < 2; skip++) { while (*q == ' ') q++; while (*q && *q != ' ') q++; }
				if (!read_fields(q, lk, name)) continue;
			}
			else {
				int cf = -1;
				if (!read_code(first, cf, lk) || cf != fi) continue;
				name = n > 0 ? trim(v.substr(size_t(n))) : std::string();
			}
			Slot &s = profiles[size_t(at)].slots[size_t(fi)][size_t(si)];
			s.look = lk;
			s.name = name.substr(0, MAX_NAME);
		}
		else if (k == "moves")   // fighter, slot, then each chosen Moves slot as S:F (fighter_look's slot, a fighter number); after its slot line
		{
			int fi = -1, si = -1, n = 0;
			if (sscanf(v.c_str(), "%d %d %n", &fi, &si, &n) < 2 || fi < 0 || fi >= FIGHTERS || si < 0 || si >= SLOTS) continue;
			Look &lk = profiles[size_t(at)].slots[size_t(fi)][size_t(si)].look;
			for (const char *q = v.c_str() + n; *q;) {
				int sl = -1, w = -1, used = 0;
				if (sscanf(q, " %d:%d%n", &sl, &w, &used) != 2) break;
				if (sl >= 0 && sl < fighter_look::SLOTS && w >= 0 && w < GAME.per_costume) lk.slot[sl] = int8_t(w);
				q += used;
			}
			lk = normalise(lk);
		}
	}
	fclose(f);
	return true;
}

bool Book::save(const std::string &path) const
{
	// (the whole file made first, then written once beside the old one, through to the disk, and swapped in: every
	// step checked; on any failure the old file's left as it was and false said, the caller tells the player)
	std::string text;
	auto put = [&text](const char *fmt, auto... a) {
		if constexpr (sizeof...(a) == 0) text += fmt;
		else {
			char buf[1024];
			const int n = snprintf(buf, sizeof buf, fmt, a...);
			if (n > 0) text.append(buf, size_t(std::min(n, int(sizeof buf) - 1)));
		}
	};
	put("# Game > Customize's looks: each profile, the look worn by each fighter (active: Akira, Jacky, Sarah, Kage, Lau,\n");
	put("# Jeffry, Pai, Wolf, Shun, Dural, Lion), and its looks: slot = fighter slot, then the head, torso, upper arms,\n");
	put("# forearms, hands, hips, thighs, shins, feet (records, -1 the fighter's own), fit (1 the bones fitted), stance,\n");
	put("# size (records), the moves' rows: punches, kicks, low, throws, specials, jumping, getting up, down (fighters),\n");
	put("# win pose, voice (fighters), costume (a record), skin, clothes (RRGGBB, - as made), details, hair (hues 0-127,\n");
	put("# -1 as made), the look's name. online = the fighter whose look goes online; random = what Random changes:\n");
	put("# 1 the looks only, 2 the moves only. A slot line with a share code in the numbers' place is read too.\n");
	put("# moves = fighter slot, then each Moves slot given another's move: slot:fighter (the slots: fighter_slots.inc)\n");
	put("player1 = %d\nplayer2 = %d\n", player[0], player[1]);
	for (const Profile &p : profiles)
	{
		put("\nprofile = %s\nactive =", p.name.c_str());
		for (uint8_t a : p.active) put(" %d", a);
		put("\n");
		if (p.online >= 0) put("online = %d\n", p.online);
		if (p.random_lock) put("random = %d\n", p.random_lock);
		for (int fi = 0; fi < FIGHTERS; fi++)
			for (int si = 0; si < SLOTS; si++)
				if (const Slot &s = p.slots[size_t(fi)][size_t(si)]; !(s == Slot{}))
				{
					put("slot = %d %d %s%s%s\n", fi, si, slot_fields(s.look).c_str(), s.name.empty() ? "" : " ", s.name.c_str());
					const Look l = normalise(s.look);
					if (l.slots_set()) {
						put("moves = %d %d", fi, si);
						for (int k = 0; k < fighter_look::SLOTS; k++) if (l.slot[k] != OWN) put(" %d:%d", k, l.slot[k]);
						put("\n");
					}
				}
	}
	const std::string tmp = path + ".new";
	FILE *out = fopen(tmp.c_str(), "w");
	if (!out) return false;
	const bool written = fwrite(text.data(), 1, text.size(), out) == text.size();
	const bool flushed = written && flush_to_disk(out);
	if (fclose(out) != 0 || !flushed) { std::error_code ec; std::filesystem::remove(tmp, ec); return false; }
	return replace_file(path, tmp);
}

std::array<Look, FIGHTERS> Book::worn_by(int pl) const
{
	std::array<Look, FIGHTERS> out{};
	const Profile &p = profiles[size_t(std::clamp(player[size_t(pl & 1)], 0, PROFILES - 1))];
	for (int f = 0; f < FIGHTERS; f++) out[size_t(f)] = p.worn(f);
	return out;
}

int Profile::online_fighter() const
{
	if (online >= 0 && online < FIGHTERS && !worn(online).made()) return online;
	// (none chosen: the first fighter whose look shows (its parts, colours, costume, sizes, win pose or voice), else the
	// first wearing one at all (a look of moves only))
	auto shows = [](Look l) {
		Look m;
		l.moves = m.moves; memcpy(l.three, m.three, sizeof l.three); memcpy(l.group, m.group, sizeof l.group);
		memcpy(l.row, m.row, sizeof l.row); memcpy(l.slot, m.slot, sizeof l.slot); l.stance = m.stance;
		return !l.made();
	};
	for (int f = 0; f < FIGHTERS; f++) if (shows(worn(f))) return f;
	for (int f = 0; f < FIGHTERS; f++) if (!worn(f).made()) return f;
	return -1;
}

bool Book::any() const
{
	for (int pl = 0; pl < 2; pl++)
		for (const Look &l : worn_by(pl))
			if (!l.made()) return true;
	return false;
}

// ---- chips ----

const std::array<uint32_t, 16> &skin_chips()
{
	static const std::array<uint32_t, 16> c = [] {
		static const uint32_t RGB[16] = { 0xffe0d0, 0xf6cfb4, 0xeab896, 0xd9a07a, 0xc68a62, 0xb07450, 0x965e3e, 0x7c4a2e,   // (light to deep)
		                                  0x603822, 0x48281a, 0xc8c8c8, 0x7aa0e0, 0x80c070, 0xd04040, 0xd8b040, 0x404040 };   // (grey, blue, green, red, gold, dark)
		std::array<uint32_t, 16> o{};
		for (int i = 0; i < 16; i++) o[size_t(i)] = rgb15(RGB[i]);
		return o;
	}();
	return c;
}

const std::array<uint32_t, 16> &main_chips()
{
	static const std::array<uint32_t, 16> c = [] {
		static const uint32_t RGB[16] = { 0xf0f0f0, 0x202020, 0x808080, 0xd02020, 0x801818, 0xe87018, 0xf0d020, 0xc09030,
		                                  0x30a030, 0x185818, 0x20a0a0, 0x60a8f0, 0x2040d0, 0x182060, 0x8030c0, 0xf080b0 };
		std::array<uint32_t, 16> o{};
		for (int i = 0; i < 16; i++) o[size_t(i)] = rgb15(RGB[i]);
		return o;
	}();
	return c;
}

// ---- share codes ----

namespace {
const char *const DIGITS = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";   // (Crockford's: no I, L, O, U)
// Codes' versions: 1 the moves as one fighter's or three mixed by button (read still: made rows), 2 the moves by rows
// (fighter_look::ROWS, each OWN or a fighter number: radix 11) and a custom hue (the details', the hair's) in 32 steps,
// not 128 (the 16 hue chips as before), so the longest look still fits the online extra (C + 31 letters)
constexpr int VERSION = 3;   // (3: the Moves slots after the fit; online still writes 2: online_code)
constexpr int HUE_STEP = 4;   // (version 2's custom hues: every 4th of HUES' 128)
// A part's source: 0 the base's own, else 1 + 2 x the cast's index + the costume; the cast's index alone in 4 bits
const int SRC = 1 + 2 * GAME.n;
const int CAST_BITS = 4;
static_assert(GAME.n <= 15, "a cast index in 4 bits (and one more for own)");
// the move groups a code carries: Random fighter's 8 less P+G (3: a throw is P+G's key, group 6; 3 stays empty)
constexpr int CODE_GROUPS[7] = { 0, 1, 2, 4, 5, 6, 7 };
// the upper body's places, the lower body's: each own, all one source's, or each its own
constexpr int UPPER[4] = { TORSO, UPPER_ARMS, FOREARMS, HANDS }, LOWER[4] = { HIPS, THIGHS, SHINS, FEET };

int bits_for(uint64_t values) { int n = 0; while ((uint64_t(1) << n) < values) n++; return n; }
uint64_t power(uint64_t r, int k) { uint64_t v = 1; while (k-- > 0) v *= r; return v; }

struct writer
{
	std::vector<uint8_t> b;   // (a bit each, the most significant first)
	void put(uint64_t v, int n) { for (int i = n - 1; i >= 0; i--) b.push_back(uint8_t(v >> i & 1)); }
	void radix(const int *v, int k, int r)   // (k values under r, as one number: the fewest bits)
	{
		uint64_t x = 0;
		for (int i = 0; i < k; i++) x = x * uint64_t(r) + uint64_t(v[i]);
		put(x, bits_for(power(uint64_t(r), k)));
	}
};
struct reader
{
	const std::vector<uint8_t> &b;
	size_t at = 0, end;
	bool ok = true;
	reader(const std::vector<uint8_t> &bits, size_t e) : b(bits), end(e) {}
	uint64_t get(int n)
	{
		uint64_t v = 0;
		for (int i = 0; i < n; i++) { if (at >= end) { ok = false; return 0; } v = v << 1 | b[at++]; }
		return v;
	}
	bool radix(int *v, int k, int r)
	{
		uint64_t x = get(bits_for(power(uint64_t(r), k)));
		if (x >= power(uint64_t(r), k)) return ok = false;
		for (int i = k - 1; i >= 0; i--) { v[i] = int(x % uint64_t(r)); x /= uint64_t(r); }
		return true;
	}
};

int src_of(int8_t rec)
{
	if (rec == OWN) return 0;
	const int i = GAME.index_of(rec);
	return i < 0 ? 0 : 1 + 2 * i + GAME.costume_of(rec);
}
bool rec_of(int v, int8_t &rec)
{
	if (v == 0) { rec = OWN; return true; }
	const int i = (v - 1) / 2, c = (v - 1) % 2;
	if (i >= GAME.n || (c && GAME.cast[i].costumes < 2)) return false;
	rec = int8_t(GAME.record_of(i, c));
	return true;
}
int cast_of(int8_t number) { return number == OWN ? GAME.n : std::max(0, GAME.index_of(number)); }   // (GAME.n: own / none)
bool number_of(int v, int8_t &number)
{
	if (v == GAME.n) { number = OWN; return true; }
	if (v < 0 || v > GAME.n) return false;
	number = GAME.cast[v].number;
	return true;
}
// a row's value in a code: its fighter's place among the cast whose moves are offered (the playable), their count own
const std::vector<int> &playable_cast()
{
	static const std::vector<int> p = [] { std::vector<int> v; for (int i = 0; i < GAME.n; i++) if (GAME.cast[i].moves) v.push_back(i); return v; }();
	return p;
}
const int ROW_VALUES = int(playable_cast().size()) + 1;
int row_code(int8_t number)
{
	const std::vector<int> &pc = playable_cast();
	const int i = number == OWN ? -1 : GAME.index_of(number);
	for (size_t k = 0; k < pc.size(); k++) if (pc[k] == i) return int(k);
	return int(pc.size());
}
bool row_of_code(int v, int8_t &number)
{
	const std::vector<int> &pc = playable_cast();
	if (v == int(pc.size())) { number = OWN; return true; }
	if (v < 0 || v > int(pc.size())) return false;
	number = GAME.cast[pc[size_t(v)]].number;
	return true;
}
int chip_of(uint32_t rgb, const std::array<uint32_t, 16> &chips)
{
	for (int i = 0; i < 16; i++) if (chips[size_t(i)] == rgb) return i;
	return -1;
}
uint32_t rgb15_bits(uint32_t c) { return (c >> 19 & 31) << 10 | (c >> 11 & 31) << 5 | (c >> 3 & 31); }
uint32_t rgb15_of(uint32_t v) { auto e = [](uint32_t q) { return (q << 3) | (q >> 2); }; return 0x01000000u | e(v >> 10 & 31) << 16 | e(v >> 5 & 31) << 8 | e(v & 31); }

// the look's fields (normalised first), as version v writes them
void put_fields(writer &w, const Look &l, int v = VERSION)
{
	w.put(uint64_t(v), 2);
	w.put(l.part[HEAD] != OWN, 1);
	if (l.part[HEAD] != OWN) w.put(uint64_t(src_of(l.part[HEAD])), 5);
	for (const int *grp : { UPPER, LOWER }) {
		int v[4];
		for (int i = 0; i < 4; i++) v[i] = src_of(l.part[grp[i]]);
		const bool own = !v[0] && !v[1] && !v[2] && !v[3], one = v[0] && v[0] == v[1] && v[0] == v[2] && v[0] == v[3];
		w.put(own ? 0 : one ? 1 : 2, 2);
		if (one) w.put(uint64_t(v[0]), 5);
		else if (!own) w.radix(v, 4, SRC);
	}
	if (v >= 2) {   // (the rows: one bit, any set; then each OWN or a cast index, radix 12 for the cast and own)
		bool any = false;   // (rows not all own: a look of slots only has moves by rows, its rows all own)
		for (int8_t x : l.row) any = any || x != OWN;
		w.put(any, 1);
		if (any) { int r[ROWS]; for (int i = 0; i < ROWS; i++) r[i] = row_code(l.row[i]); w.radix(r, ROWS, ROW_VALUES); }
	} else {
		w.put(l.moves, 2);
		if (l.moves == MOVES_ONE) w.put(uint64_t(cast_of(l.three[0])), CAST_BITS);
		if (l.moves == MOVES_MIXED) {
			const int t[3] = { cast_of(l.three[0]), cast_of(l.three[1]), cast_of(l.three[2]) };
			w.radix(t, 3, GAME.n + 1);
			int g[7];
			for (int i = 0; i < 7; i++) g[i] = l.group[CODE_GROUPS[i]];
			w.radix(g, 7, 3);
		}
	}
	w.put(l.stance != OWN, 1); if (l.stance != OWN) w.put(uint64_t(src_of(l.stance)), 5);
	w.put(l.voice != OWN, 1); if (l.voice != OWN) w.put(uint64_t(cast_of(l.voice)), CAST_BITS);
	w.put(l.pose != OWN, 1); if (l.pose != OWN) w.put(uint64_t(cast_of(l.pose)), CAST_BITS);
	w.put(l.size != OWN, 1); if (l.size != OWN) w.put(uint64_t(src_of(l.size)), 5);
	w.put(l.fit, 1);
	if (v >= 3) {   // (the Moves slots: one bit, any; then how many, and each: the slot (7 bits), its fighter (the cast's index))
		int n = 0;
		for (int k = 0; k < fighter_look::SLOTS; k++) n += l.slot[k] != OWN;
		w.put(n > 0, 1);
		if (n) {
			w.put(uint64_t(n - 1), 7);
			for (int k = 0; k < fighter_look::SLOTS; k++)
				if (l.slot[k] != OWN) { w.put(uint64_t(k), 7); w.put(uint64_t(cast_of(l.slot[k])), CAST_BITS); }
		}
	}
	const bool colours = l.skin || l.main || l.outfit != OWN || l.detail >= 0 || l.hair >= 0;
	w.put(colours, 1);
	if (!colours) return;
	auto rgb = [&](uint32_t c, const std::array<uint32_t, 16> &chips) {
		const int k = chip_of(c, chips);
		if (!c) w.put(0, 2);
		else if (k >= 0) { w.put(1, 2); w.put(uint64_t(k), 4); }
		else { w.put(2, 2); w.put(rgb15_bits(c), 15); }
	};
	rgb(l.skin, skin_chips());
	if (!l.main && l.outfit != OWN) { w.put(3, 2); w.put(uint64_t(src_of(l.outfit)), 5); }
	else rgb(l.main, main_chips());
	for (int16_t h : { l.detail, l.hair }) {
		if (h < 0) w.put(0, 2);
		else if (h % 8 == 0) { w.put(1, 2); w.put(uint64_t(h / 8), 4); }
		else if (v >= 2) { w.put(2, 2); w.put(uint64_t(h / HUE_STEP), 5); }
		else { w.put(2, 2); w.put(uint64_t(h), 7); }
	}
}

bool get_fields(reader &r, Look &out, int *version = nullptr)
{
	Look l;
	const int v = int(r.get(2));
	if (v < 1 || v > 3) return false;
	if (version) *version = v;
	if (r.get(1) && !rec_of(int(r.get(5)), l.part[HEAD])) return false;
	for (const int *grp : { UPPER, LOWER }) {
		int v[4] = {};
		switch (r.get(2)) {
		case 0: break;
		case 1: v[0] = v[1] = v[2] = v[3] = int(r.get(5)); if (!v[0]) return false; break;
		case 2: if (!r.radix(v, 4, SRC)) return false; break;
		default: return false;
		}
		for (int i = 0; i < 4; i++) if (!rec_of(v[i], l.part[grp[i]])) return false;
	}
	if (v >= 2) {
		if (r.get(1)) {
			int rw[ROWS];
			if (!r.radix(rw, ROWS, ROW_VALUES)) return false;
			bool any = false;
			for (int i = 0; i < ROWS; i++) { if (!row_of_code(rw[i], l.row[i])) return false; any = any || l.row[i] != OWN; }
			if (!any) return false;   // (all own: written as no rows)
			l.moves = MOVES_ROWS;
		}
	} else {
		l.moves = uint8_t(r.get(2));
		if (l.moves == MOVES_ONE) { if (!number_of(int(r.get(CAST_BITS)), l.three[0]) || l.three[0] == OWN) return false; }
		else if (l.moves == MOVES_MIXED) {
			int t[3], g[7];
			if (!r.radix(t, 3, GAME.n + 1) || !r.radix(g, 7, 3)) return false;
			for (int i = 0; i < 3; i++) if (!number_of(t[i], l.three[i])) return false;
			for (int i = 0; i < 7; i++) l.group[CODE_GROUPS[i]] = uint8_t(g[i]);
		}
		else if (l.moves != MOVES_OWN) return false;
	}
	if (r.get(1) && (!rec_of(int(r.get(5)), l.stance) || l.stance == OWN)) return false;
	if (r.get(1) && (!number_of(int(r.get(CAST_BITS)), l.voice) || l.voice == OWN)) return false;
	if (r.get(1) && (!number_of(int(r.get(CAST_BITS)), l.pose) || l.pose == OWN)) return false;
	if (r.get(1) && (!rec_of(int(r.get(5)), l.size) || l.size == OWN)) return false;
	l.fit = r.get(1);
	if (v >= 3 && r.get(1)) {
		const int n = int(r.get(7)) + 1;
		int last = -1;
		for (int i = 0; i < n; i++) {
			const int k = int(r.get(7));
			int8_t who = OWN;
			if (k <= last || k >= fighter_look::SLOTS || !number_of(int(r.get(CAST_BITS)), who) || who == OWN) return false;
			l.slot[k] = who;
			last = k;
		}
		if (l.moves == MOVES_OWN) l.moves = MOVES_ROWS;
	}
	if (r.get(1)) {
		auto rgb = [&](uint32_t &c, const std::array<uint32_t, 16> &chips, int8_t *outfit) {
			switch (r.get(2)) {
			case 0: c = 0; return true;
			case 1: c = chips[size_t(r.get(4))]; return true;
			case 2: c = rgb15_of(uint32_t(r.get(15))); return true;
			default: return outfit && rec_of(int(r.get(5)), *outfit) && *outfit != OWN;
			}
		};
		if (!rgb(l.skin, skin_chips(), nullptr) || !rgb(l.main, main_chips(), &l.outfit)) return false;
		for (int16_t *h : { &l.detail, &l.hair }) {
			switch (r.get(2)) {
			case 0: *h = -1; break;
			case 1: *h = int16_t(r.get(4) * 8); break;
			case 2: *h = int16_t(v >= 2 ? r.get(5) * HUE_STEP : r.get(7)); break;
			default: return false;
			}
		}
	}
	if (!r.ok) return false;
	out = l;
	return true;
}

// (a 10-bit check of the fighter and the bits before it, each 5 of them from the last: VF4's, seeded per game)
uint32_t check(int fighter, const std::vector<uint8_t> &b, size_t n)
{
	uint32_t h = uint32_t(GAME.code_seed) ^ uint32_t(fighter) * 0x9E37u;
	for (size_t end = n; end >= 5; end -= 5) {
		uint32_t g = 0;
		for (size_t i = end - 5; i < end; i++) g = g << 1 | b[i];
		h = (h * 31 + g + 7) & 0xFFFFF;
	}
	return (h ^ h >> 10) & 0x3FF;
}

std::string letters(const std::vector<uint8_t> &b)
{
	std::string s;
	for (size_t i = 0; i + 5 <= b.size(); i += 5) {
		int v = 0;
		for (size_t k = i; k < i + 5; k++) v = v << 1 | b[k];
		s += DIGITS[v];
	}
	return s;
}
bool bits_of(const std::string &s, std::vector<uint8_t> &b)
{
	b.clear();
	for (char c : s) {
		const char *d = strchr(DIGITS, c);
		if (!d || !*d) return false;
		const int v = int(d - DIGITS);
		for (int k = 4; k >= 0; k--) b.push_back(uint8_t(v >> k & 1));
	}
	return true;
}
std::string body(const std::string &code, std::string &tag)   // (the letters after the tag, as the alphabet reads them; the tag as typed)
{
	std::string s;
	tag.clear();
	for (char c : code) {
		if (!isalnum(uint8_t(c))) continue;
		c = char(toupper(uint8_t(c)));
		if (tag.size() < 2) { if (isalpha(uint8_t(c))) tag += c; else return ""; continue; }
		if (c == 'I' || c == 'L') c = '1';
		if (c == 'O') c = '0';
		s += c;
	}
	return s;
}
} // namespace

Look normalise(const Look &in)
{
	Look l = in;
	l.random = false;
	auto rec = [](int8_t &r) {   // (a part's: the cast's, a one-costume fighter's first)
		if (r == OWN) return;
		const int i = GAME.index_of(r);
		r = i < 0 ? OWN : int8_t(GAME.record_of(i, GAME.costume_of(r)));
	};
	auto number = [](int8_t &n) { if (n == OWN) return; const int i = GAME.index_of(n); n = i < 0 ? OWN : GAME.cast[i].number; };
	for (int8_t &p : l.part) rec(p);
	rec(l.stance); rec(l.size); rec(l.outfit);
	number(l.voice); number(l.pose);
	for (int8_t &t : l.three) number(t);
	// (the moves as rows: one fighter's (version 1's) every row its; three mixed by button group (version 1's) each row
	// its group's source: punches, low, in the air, from the ground and on a fighter down P's, kicks K's, commands P+K's,
	// throws the throws'; a row's fighter one whose moves are offered)
	if (l.moves == MOVES_ONE) for (int8_t &r : l.row) r = l.three[0];
	else if (l.moves != MOVES_ROWS && l.moves != MOVES_MIXED) for (int8_t &r : l.row) r = OWN;
	if (l.moves == MOVES_MIXED) {
		const int n = l.three[2] == OWN ? 2 : 3;
		auto src = [&](int g) { return l.three[l.group[g] % n]; };
		for (int r : { ROW_PUNCHES, ROW_LOW, ROW_JUMPING, ROW_GETUP, ROW_DOWN }) l.row[r] = src(0);
		l.row[ROW_KICKS] = src(1);
		l.row[ROW_SPECIALS] = src(2);
		l.row[ROW_THROWS] = src(6);
	}
	bool any = false;
	for (int8_t &r : l.row) {
		number(r);
		if (r != OWN && !GAME.cast[GAME.index_of(r)].moves) r = OWN;
		any = any || r != OWN;
	}
	for (int k = 0; k < fighter_look::SLOTS_MAX; k++) {   // (a slot: a fighter whose moves are offered, of the slots there are)
		int8_t &v = l.slot[k];
		number(v);
		if (v != OWN && (k >= fighter_look::SLOTS || !GAME.cast[GAME.index_of(v)].moves)) v = OWN;
		any = any || v != OWN;
	}
	l.moves = any ? MOVES_ROWS : MOVES_OWN;
	l.three[0] = l.three[1] = l.three[2] = OWN;
	memset(l.group, 0, sizeof l.group);
	if (l.skin) l.skin = rgb15(l.skin);
	if (l.main) { l.main = rgb15(l.main); l.outfit = OWN; }
	for (int16_t *h : { &l.detail, &l.hair }) {
		if (*h < -1 || *h >= HUES) *h = -1;
		if (*h >= 0 && *h % 8) *h = int16_t((*h + HUE_STEP / 2) / HUE_STEP * HUE_STEP % HUES);   // (a custom hue: version 2's 32 steps)
	}
	return l;
}

namespace {
std::string encode(int fighter, const Look &l, int version)   // (a look's code as version writes it, the look as it is)
{
	writer w;
	put_fields(w, l, version);
	const size_t total = (w.b.size() + 10 + 19) / 20 * 20;   // (whole groups of 4 letters)
	w.put(0, int(total - 10 - w.b.size()));
	w.put(check(fighter, w.b, w.b.size()), 10);
	const std::string s = letters(w.b);
	std::string code = GAME.cast[fighter].tag;
	for (size_t i = 0; i < s.size(); i += 4) code += "-" + s.substr(i, 4);
	return code;
}
} // namespace

std::string share_code(int fighter, const Look &look)
{
	if (fighter < 0 || fighter >= GAME.n) return "";
	return encode(fighter, normalise(look), VERSION);
}

bool read_code(const std::string &code, int &fighter, Look &look)
{
	std::string tag;
	const std::string s = body(code, tag);
	if (tag.size() != 2 || s.empty() || s.size() % 4) return false;
	int f = -1;
	for (int i = 0; i < GAME.n; i++) if (tag == GAME.cast[i].tag) f = i;
	std::vector<uint8_t> b;
	if (f < 0 || !bits_of(s, b) || b.size() < 20) return false;
	const size_t n = b.size() - 10;
	uint32_t c = 0;
	for (size_t i = n; i < b.size(); i++) c = c << 1 | b[i];
	if (c != check(f, b, n)) return false;
	reader r(b, n);
	Look l;
	int version = 0;
	if (!get_fields(r, l, &version)) return false;
	for (size_t i = r.at; i < n; i++) if (b[i]) return false;
	// (exactly the code this look has, as its version writes it: the fewest groups, its fields as they're written: a
	// look has one code a version; an older version's read as rows)
	std::string t2;
	if (body(encode(f, l, version), t2) != s) return false;
	fighter = f;
	look = normalise(l);
	return true;
}

std::string online_code(int fighter, const Look &look)
{
	const Look l = normalise(look);
	if (fighter < 0 || fighter >= GAME.n || l.made()) return "";
	// (the Moves slots stay offline for now: online, a look plays without them, as version 2 has it)
	Look plain = l;
	memset(plain.slot, OWN, sizeof plain.slot);
	plain = normalise(plain);
	if (plain.made()) return "";
	writer w;
	w.put(uint64_t(fighter), CAST_BITS);
	put_fields(w, plain, 2);
	w.put(0, int((5 - w.b.size() % 5) % 5));
	return "C" + letters(w.b);
}

std::string online_extra(int fighter, const Look &look)
{
	const std::string c = online_code(fighter, look);
	return c.empty() ? std::string("C") : c;
}

bool read_online_extra(const std::string &extra, int &fighter, Look &look)
{
	fighter = -1;
	look = Look{};
	if (extra == "C") return true;
	if (!read_online_code(extra, fighter, look)) { fighter = -1; look = Look{}; return false; }
	return true;
}

bool read_online_code(const std::string &extra, int &fighter, Look &look)
{
	if (extra.size() < 2 || extra.size() > MAX_ONLINE || extra[0] != 'C') return false;
	std::vector<uint8_t> b;
	if (!bits_of(extra.substr(1), b)) return false;
	reader r(b, b.size());
	const int f = int(r.get(CAST_BITS));
	Look l;
	if (f >= GAME.n || !get_fields(r, l)) return false;
	if (online_code(f, l) != extra) return false;   // (the one way it's written)
	fighter = f;
	look = l;
	return true;
}

} // namespace looks
