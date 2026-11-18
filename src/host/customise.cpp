// Game > Customize's screen (customise.h): VF4 Recomp's customise.cpp by way of VF1 Recomp's port, on VF2's looks
// (fighter_look::Look, looks.h). The layout, the look, the controls, the try-on by resting, the profiles and their
// looks, the options and Random are VF4's; the categories are VF2's: the head, the upper body and the lower body (tabs
// over a list of the cast's records, the lower body's last row the fitted skeleton), the colours (skin, main colour,
// costume colours, details, hair: chips, and a colour of one's own), the moves (tabs: the moves, the stance, the win
// pose) and the voice. A row that would make a look the game refuses (model2a::check_look: arms of another size than
// the torso's frame, a texture with no room) is dimmed, its reason in the info bar, and never worn.
#include "customise.h"
#include "online.h"
#include "text.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>
#include <string>

namespace customise {

namespace {

using fighter_look::Look;
using fighter_look::OWN;
const fighter_look::game_cast &G = fighter_look::VF2;
constexpr int FIGHTERS = looks::FIGHTERS;
const char *const NAMES[FIGHTERS] = { "Akira Yuki", "Jacky Bryant", "Sarah Bryant", "Kage-Maru", "Lau Chan", "Jeffry McWild", "Pai Chan",
                                      "Wolf Hawkfield", "Shun Di", "Dural", "Lion Rafale" };
const char *const SHORT[FIGHTERS] = { "Akira", "Jacky", "Sarah", "Kage", "Lau", "Jeffry", "Pai", "Wolf", "Shun", "Dural", "Lion" };

// The lists' rows: the cast's records (each fighter's first costume, then its second: Dural has one), the playable
// fighters (their moves, stance and win pose offered: never Dural's), the whole cast (voices)
const std::vector<int> &records()
{
	static const std::vector<int> r = [] {
		std::vector<int> v;
		for (int i = 0; i < G.n; i++)
			for (int c = 0; c < G.cast[i].costumes; c++) v.push_back(G.record_of(i, c));
		return v;
	}();
	return r;
}
const std::vector<int> &playable()
{
	static const std::vector<int> r = [] {
		std::vector<int> v;
		for (int i = 0; i < G.n; i++) if (G.cast[i].moves) v.push_back(G.cast[i].number);
		return v;
	}();
	return r;
}
int nrec() { return int(records().size()); }
int nplay() { return int(playable().size()); }
std::string rec_name(int rec)
{
	const int i = G.index_of(rec);
	if (i < 0) return "";
	return G.costume_of(rec) ? tr::fill(tr::CU_SECOND, { { "fighter", SHORT[i] } }) : std::string(SHORT[i]);
}

// The items: the costume's two tabs, the six categories, the fighter's arrows, the profile, the fighter's saved looks
// and their options, the panel's four tabs, then the panel's tiles (as many as the most a panel has: the colours' five
// rows, ROW apart: as made, 16 chips and Custom; the costume colours' as made and the 21 sets), then the stage
constexpr int CHIPS = 16, ROW = 22, COLOUR_ROWS = 5;
enum : int { R_SKIN, R_MAIN, R_OUTFIT, R_DETAIL, R_HAIR };
enum : int { TYPE_A = 0, TYPE_B = 1, CAT = 2, CATS = 6, PREV = CAT + CATS, NEXT, PROFILE, SLOT, OPTIONS = SLOT + looks::SLOTS, TAB, TABS = 4,
             TILE = TAB + TABS, TILES = COLOUR_ROWS * ROW, STAGE = TILE + TILES, COUNT };
enum : int { C_HEAD, C_UPPER, C_LOWER, C_COLOURS, C_MOVES, C_VOICE };
enum : int { M_MOVES, M_STANCE, M_POSE };
const tr::text CAT_NAME[CATS] = { tr::CU_HEAD, tr::CU_UPPER, tr::CU_LOWER, tr::CU_COLOURS, tr::CU_MOVES, tr::CU_VOICE };
const tr::text TAB_NAME[3][TABS] = { { tr::CU_TAB_ALL, tr::CU_TAB_TORSO, tr::CU_TAB_ARMS, tr::CU_TAB_HANDS }, { tr::CU_TAB_ALL, tr::CU_TAB_HIPS, tr::CU_TAB_LEGS, tr::CU_TAB_FEET },
                                     { tr::CU_TAB_MOVES, tr::CU_TAB_STANCE, tr::CU_TAB_POSE, tr::CU_TAB_POSE } };
const tr::text ROW_NAME[COLOUR_ROWS] = { tr::CU_SKIN, tr::CU_MAIN, tr::CU_OUTFIT, tr::CU_DETAILS, tr::CU_HAIR };
// each body tab's places (fighter_look's parts)
using namespace fighter_look;
const std::vector<int> PLACES[2][TABS] = {
	{ { TORSO, UPPER_ARMS, FOREARMS, HANDS }, { TORSO }, { UPPER_ARMS, FOREARMS }, { HANDS } },
	{ { HIPS, THIGHS, SHINS, FEET }, { HIPS }, { THIGHS, SHINS }, { FEET } } };

int at = 0, costume = 0, cat = 0;   // (the fighter, the costume shown, the category shown)
int tab[3] = { 0, 0, 0 };           // (the upper body's tab, the lower body's, the moves')
std::string test_clip;              // (the clipboard of a hidden test run: the user's left alone)
void clip_set(const std::string &t) { if (getenv("VF2_HIDDEN")) test_clip = t; else SDL_SetClipboardText(t.c_str()); }
std::string clip_get()
{
	if (getenv("VF2_HIDDEN")) return test_clip;
	char *c = SDL_GetClipboardText();
	std::string t = c ? c : "";
	SDL_free(c);
	return t;
}
int prof = 0;                       // (the profile whose looks are changed: player 1's as the screen opens)

int wrap(int i, int n) { return ((i % n) + n) % n; }
int fighter() { return std::clamp(at, 0, FIGHTERS - 1); }   // (always in range: wrap)
int shown_costume() { return G.cast[G.index_of(at)].costumes > 1 ? costume : 0; }
std::string E(const std::string &s) { return menu_escape(s); }
std::string two(int n) { return (n < 10 ? "0" : "") + std::to_string(n); }
std::string hex6(uint32_t c) { char b[8]; snprintf(b, sizeof b, "%06X", unsigned(c) & 0xFFFFFF); return b; }
// a hue (0 to HUES - 1) as a swatch's colour; a colour's hue
uint32_t hue_rgb(int h)
{
	const float x = float(h) / float(HUES) * 6.0f, s = 0.75f, v = 0.92f;
	const int i = int(x) % 6;
	const float f = x - std::floor(x), p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
	float r, g, b;
	switch (i) { case 0: r = v, g = t, b = p; break; case 1: r = q, g = v, b = p; break; case 2: r = p, g = v, b = t; break;
	             case 3: r = p, g = q, b = v; break; case 4: r = t, g = p, b = v; break; default: r = v, g = p, b = q; }
	return uint32_t(std::lround(r * 255)) << 16 | uint32_t(std::lround(g * 255)) << 8 | uint32_t(std::lround(b * 255));
}
int hue_of(uint32_t rgb)
{
	const float r = float(rgb >> 16 & 255) / 255, g = float(rgb >> 8 & 255) / 255, b = float(rgb & 255) / 255;
	const float mx = std::max({ r, g, b }), mn = std::min({ r, g, b }), d = mx - mn;
	if (d <= 0) return 0;
	float h = mx == r ? (g - b) / d : mx == g ? 2 + (b - r) / d : 4 + (r - g) / d;
	h /= 6;
	if (h < 0) h += 1;
	return std::clamp(int(std::lround(h * HUES)) % HUES, 0, HUES - 1);
}

// The hints at the bottom: a pad's button or a keyboard's key, then what it does
std::string hint(const char *key, tr::text what) { return "<div class=\"hint\"><div class=\"key\">" + E(key) + "</div><div>" + E(what) + "</div></div>"; }

bool is_list(int c) { return c != C_COLOURS; }
bool has_tabs(int c) { return c == C_UPPER || c == C_LOWER || c == C_MOVES; }
int tabs_of(int c) { return c == C_MOVES ? 3 : TABS; }
bool is_body(int c) { return c == C_UPPER || c == C_LOWER; }
int fit_row() { return nrec() + 1; }   // (the lower body's last row: the fitted skeleton)
int list_size(int c)
{
	switch (c) {
	case C_HEAD: case C_UPPER: return nrec() + 1;
	case C_LOWER: return nrec() + 2;
	case C_MOVES: return tab[2] == M_MOVES ? nplay() + 2 : nplay() + 1;
	default: return FIGHTERS + 1;
	}
}
int list_cols(int n) { return n > 28 ? 3 : 2; }
int row_size(int k) { return k == R_OUTFIT ? nrec() + 1 : CHIPS + 2; }
const std::vector<int> &places(int c) { return PLACES[c == C_LOWER][tab[c == C_LOWER]]; }
// (the shown category's tab index: the body's or the moves')
int c_tab_index() { return cat == C_MOVES ? 2 : cat == C_LOWER ? 1 : 0; }

// The picture's camera round the fighter (customise_preview.h's camera()), VF4's: turned with the right stick, J and
// L or the mouse dragged over the picture, nearer and further with the triggers, I and K or the wheel (past the nearest,
// enlarged: the face, the hands), that close view moved up and down with the stick, U and M or a drag, back with R3 or Home
struct Cam
{
	float yaw = 135, dist = 2.8f, height = 0;
	void clamp()
	{
		yaw = std::fmod(std::fmod(yaw, 360.0f) + 360.0f, 360.0f);
		dist = std::clamp(dist, 0.6f, 4.2f);
		height = std::clamp(height, -1.0f, 1.0f);
	}
	bool operator!=(const Cam &o) const { return yaw != o.yaw || dist != o.dist || height != o.height; }
};
Cam cam, cam_sent{ -1, -1, -1 };
SDL_FRect cam_box{};
bool dragging = false;
bool held_j = false, held_l = false, held_i = false, held_k = false, held_u = false, held_m = false;

// Trying on: the tile under the cursor is shown on the fighter once the cursor has rested on it a moment (a sweep across
// the list starts nothing); A keeps it, leaving it goes back to the look kept
constexpr uint64_t SETTLE_NS = 150'000'000;
int hover = -1;
uint64_t hover_since = 0;
Look sent{};
int sent_fighter = -1, sent_costume = -1;
uint64_t cam_last = 0;

void steer(float dt)
{
	float turn = 0, zoom = 0, rise = 0;
	if (held_j) turn -= 1;
	if (held_l) turn += 1;
	if (held_i) zoom -= 1;
	if (held_k) zoom += 1;
	if (held_u) rise += 1;
	if (held_m) rise -= 1;
	int n = 0;
	if (SDL_JoystickID *ids = SDL_GetGamepads(&n)) {
		for (int i = 0; i < n; i++)
			if (SDL_Gamepad *g = SDL_GetGamepadFromID(ids[i])) {
				auto axis = [g](SDL_GamepadAxis a) {
					const float v = SDL_GetGamepadAxis(g, a) / 32767.0f;
					return std::fabs(v) < 0.2f ? 0.0f : v;
				};
				turn += axis(SDL_GAMEPAD_AXIS_RIGHTX);
				rise -= axis(SDL_GAMEPAD_AXIS_RIGHTY);
				zoom += axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER) - axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
			}
		SDL_free(ids);
	}
	cam.yaw += turn * 120 * dt;
	cam.dist += zoom * 1.6f * dt;
	cam.height += rise * 0.9f * dt;
	cam.clamp();
}

// Mixed's three for a look: the fighter (their stance leading), then the two others it's most made of (the head 4, the
// torso 2, every other part 1), then the next playable ones; Dural, whose moves aren't offered, never one
std::array<int8_t, 3> mixed_three(const Look &l, int f)
{
	int w[FIGHTERS] = {};
	auto add = [&](int8_t rec, int k) { if (rec != OWN) w[rec % G.per_costume] += k; };
	add(l.part[HEAD], 4);
	add(l.part[TORSO], 2);
	for (int p = UPPER_ARMS; p < PARTS; p++) add(l.part[p], 1);
	const int lead = G.cast[G.index_of(f)].moves ? f : playable()[0];
	std::array<int8_t, 3> out{ int8_t(lead), int8_t(lead), int8_t(lead) };
	for (int k = 1; k < 3; k++) {
		int best = -1;
		for (int i : playable())
			if (i != out[0] && (k < 2 || i != out[1]) && w[i] > 0 && (best < 0 || w[i] > w[best])) best = i;
		for (int d = 1; best < 0 && d <= nplay(); d++) {
			const int i = playable()[size_t((std::find(playable().begin(), playable().end(), lead) - playable().begin() + d) % nplay())];
			if (i != out[0] && (k < 2 || i != out[1])) best = i;
		}
		out[size_t(k)] = int8_t(best);
	}
	return out;
}
// The move groups dealt round the three, each of them at least once (Random fighter's dealing: book_look's)
void deal(Look &l, uint32_t seed)
{
	std::mt19937 rng(seed);
	static const int GROUPS[7] = { 0, 1, 2, 4, 5, 6, 7 };   // (P+G's, 3, is always empty: a throw is group 6)
	int owner[MOVE_GROUPS] = {};
	for (int g : GROUPS) owner[g] = int(rng() % 3);
	for (int who = 0; who < 3; who++) {
		auto count = [&](int o) { int n = 0; for (int g : GROUPS) n += owner[g] == o; return n; };
		if (count(who)) continue;
		for (;;) { const int g = GROUPS[rng() % 7]; if (count(owner[g]) > 1) { owner[g] = who; break; } }
	}
	for (int g = 0; g < MOVE_GROUPS; g++) l.group[g] = uint8_t(owner[g]);
}

} // namespace

void test_show(int f, int c, int t, int k)
{
	at = wrap(f, FIGHTERS);
	costume = k & 1;
	cat = std::clamp(c, 0, CATS - 1);
	if (has_tabs(cat)) tab[c_tab_index()] = std::clamp(t, 0, tabs_of(cat) - 1);
}

menu_page page(Host &h)
{
	prof = std::clamp(h.book.player[0], 0, looks::PROFILES - 1);
	auto profile = [&h]() -> looks::Profile & { return h.book.profiles[size_t(prof)]; };
	auto look = [profile]() -> Look & { return profile().worn(fighter()); };
	auto slot = [profile]() -> looks::Slot & { looks::Profile &p = profile(); return p.slots[size_t(fighter())][p.active[size_t(fighter())]]; };
	auto exists = [](int c, int t) {
		if (c == C_COLOURS) return t >= 0 && t < TILES && t % ROW < row_size(t / ROW);
		return t >= 0 && t < list_size(c);
	};
	auto chip_of = [](int k, int v) -> uint32_t { return k == R_SKIN ? looks::skin_chips()[size_t(v - 1)] : looks::main_chips()[size_t(v - 1)]; };
	auto is_on = [look, chip_of](int c, int t) {
		const Look &l = look();
		const int8_t rec = t == 0 || t > nrec() ? OWN : int8_t(records()[size_t(t - 1)]);
		switch (c) {
		case C_HEAD: return l.part[HEAD] == rec;
		case C_UPPER: case C_LOWER:
			if (c == C_LOWER && t == fit_row()) return l.fit;
			return std::all_of(places(c).begin(), places(c).end(), [&](int p) { return l.part[p] == rec; });
		case C_COLOURS: {
			const int k = t / ROW, v = t % ROW;
			auto colour = [&](uint32_t have) {
				if (v == 0) return have == 0u;
				if (v <= CHIPS) return have == chip_of(k, v);
				for (int i = 1; i <= CHIPS; i++) if (have == chip_of(k, i)) return false;
				return have != 0u;
			};
			auto hue = [&](int16_t have) { return v == 0 ? have < 0 : v <= CHIPS ? have == 8 * (v - 1) : have >= 0 && have % 8 != 0; };
			switch (k) {
			case R_SKIN: return colour(l.skin);
			case R_MAIN: return colour(l.main);
			case R_OUTFIT: return v == 0 ? l.outfit == OWN : l.outfit == records()[size_t(v - 1)];
			case R_DETAIL: return hue(l.detail);
			default: return hue(l.hair);
			}
		}
		case C_MOVES:
			if (tab[2] == M_STANCE) return t == 0 ? l.stance == OWN : l.stance == G.record_of(G.index_of(playable()[size_t(t - 1)]), 0);
			if (tab[2] == M_POSE) return t == 0 ? l.pose == OWN : l.pose == playable()[size_t(t - 1)];
			if (t == 0) return l.moves == MOVES_OWN;
			if (t == nplay() + 1) return l.moves == MOVES_MIXED;
			return l.moves == MOVES_ONE && l.three[0] == playable()[size_t(t - 1)];
		default: return t == 0 ? l.voice == OWN : l.voice == G.cast[t - 1].number;
		}
	};
	// a look with one tile of a category on (Mixed: the fighter and the two they're most made of, its dealing kept)
	auto with = [chip_of](Look l, int c, int t) {
		const int8_t rec = t == 0 || t > nrec() ? OWN : int8_t(records()[size_t(t - 1)]);
		switch (c) {
		case C_HEAD: l.part[HEAD] = rec; break;
		case C_UPPER: case C_LOWER:
			if (c == C_LOWER && t == fit_row()) { l.fit = !l.fit; break; }
			for (int p : places(c)) l.part[p] = rec;
			break;
		case C_COLOURS: {
			const int k = t / ROW, v = t % ROW;
			if (v > CHIPS && k != R_OUTFIT) break;   // (Custom: typed, not tried on)
			switch (k) {
			case R_SKIN: l.skin = v ? chip_of(k, v) : 0; break;
			case R_MAIN: l.main = v ? chip_of(k, v) : 0; if (v) l.outfit = OWN; break;
			case R_OUTFIT: l.outfit = v ? int8_t(records()[size_t(v - 1)]) : OWN; if (v) l.main = 0; break;
			case R_DETAIL: l.detail = int16_t(v ? 8 * (v - 1) : -1); break;
			default: l.hair = int16_t(v ? 8 * (v - 1) : -1);
			}
			break;
		}
		case C_MOVES:
			if (tab[2] == M_STANCE) { l.stance = t ? int8_t(G.record_of(G.index_of(playable()[size_t(t - 1)]), 0)) : OWN; break; }
			if (tab[2] == M_POSE) { l.pose = t ? int8_t(playable()[size_t(t - 1)]) : OWN; break; }
			if (t == nplay() + 1) {
				if (l.moves != MOVES_MIXED) {
					const std::array<int8_t, 3> m = mixed_three(l, fighter());
					for (int i = 0; i < 3; i++) l.three[i] = m[size_t(i)];
					deal(l, uint32_t(0x5a17 + 977 * fighter()));
				}
				l.moves = MOVES_MIXED;
			}
			else if (t == 0) l.moves = MOVES_OWN;
			else l.moves = MOVES_ONE, l.three[0] = int8_t(playable()[size_t(t - 1)]);
			break;
		default: l.voice = t ? G.cast[t - 1].number : OWN;
		}
		return looks::normalise(l);
	};
	// what would refuse a tile's look (the game's check, model2a::check_look), remembered by the look's code; only the
	// places' tiles (the colours, moves and voice change no part)
	auto fits = std::make_shared<std::map<std::string, model2a::look_fit>>();
	auto fit_of = [&h, fits](const Look &l) -> model2a::look_fit {
		if (!h.fit) return {};
		const std::string key = std::to_string(shown_costume()) + looks::share_code(fighter(), l);
		if (const auto it = fits->find(key); it != fits->end()) return it->second;
		if (fits->size() > 4000) fits->clear();
		return (*fits)[key] = h.fit(l, fighter(), shown_costume());
	};
	auto guard = [look, with, fit_of](int c, int t) -> model2a::look_fit {
		if (c != C_HEAD && !is_body(c)) return {};
		return fit_of(with(look(), c, t));
	};
	auto guard_why = [look, with](int c, int t, const model2a::look_fit &g) -> std::string {
		if (g.arms) {
			const Look l = with(look(), c, t);
			const int torso = l.part[TORSO] == OWN ? fighter() : l.part[TORSO] % G.per_costume;
			return tr::fill(g.arms == 1 ? tr::CU_ARMS_BIG : tr::CU_ARMS_SMALL, { { "fighter", SHORT[torso] } });
		}
		return g.lost ? std::string(tr::CU_NO_ROOM) : std::string();
	};
	auto send = [&h](const Look &l) {
		if (sent_fighter == fighter() && sent_costume == shown_costume() && sent == l) return;
		sent = l, sent_fighter = fighter(), sent_costume = shown_costume();
		if (h.show) h.show(fighter(), shown_costume(), l);
	};
	auto show = [look, send] { hover = -1; send(look()); };
	auto put_on = [&h, look, with, send](int c, int t) {
		look() = with(look(), c, t);
		h.changed();
		send(look());
	};
	auto random = [&h, look, show, fit_of] {
		static std::mt19937 rng{ std::random_device{}() };
		Look &l = look();
		const int f = fighter();
		auto pick = [&] { return int8_t(rng() % 3 == 0 ? OWN : records()[rng() % unsigned(nrec())]); };
		// (each place the fighter's own a third of the time, else any of the cast's records, all as likely; the arms one
		// place, the legs one; tried again till the game takes it, 50 times, then the body their own)
		Look n = l;
		for (int tries = 0; tries < 50; tries++) {
			n = l;
			n.part[HEAD] = pick();
			for (const auto &tabs : PLACES)
				for (int k = 1; k < TABS; k++) {
					const int8_t src = pick();
					for (int p : tabs[k]) n.part[p] = src;
				}
			n.fit = rng() % 3 == 0;
			if (!fit_of(looks::normalise(n)).refused()) break;
			if (tries == 49) for (int p = TORSO; p < PARTS; p++) n.part[p] = OWN;
		}
		// (the moves: their own a third of the time, else a playable fighter's or Mixed; the stance and win pose their own
		// mostly; the voice; the colours: as made a third of the time, else a chip)
		const int mv = int(rng() % 3);
		n.moves = mv == 0 ? MOVES_OWN : uint8_t(rng() % 4 == 0 ? MOVES_MIXED : MOVES_ONE);
		if (n.moves == MOVES_ONE) n.three[0] = int8_t(playable()[rng() % unsigned(nplay())]);
		if (n.moves == MOVES_MIXED) {
			std::vector<int> p = playable();
			std::shuffle(p.begin(), p.end(), rng);
			for (int i = 0; i < 3; i++) n.three[i] = int8_t(p[size_t(i)]);
			deal(n, uint32_t(rng()));
		}
		n.stance = rng() % 4 == 0 ? int8_t(G.record_of(G.index_of(playable()[rng() % unsigned(nplay())]), 0)) : OWN;
		n.pose = rng() % 3 == 0 ? int8_t(playable()[rng() % unsigned(nplay())]) : OWN;
		n.voice = rng() % 3 == 0 ? OWN : G.cast[rng() % unsigned(FIGHTERS)].number;
		n.skin = rng() % 3 == 0 ? 0 : looks::skin_chips()[rng() % 16];
		n.main = rng() % 3 == 0 ? 0 : looks::main_chips()[rng() % 16];
		n.outfit = OWN;
		n.detail = int16_t(rng() % 3 == 0 ? -1 : 8 * int(rng() % 16));
		n.hair = int16_t(rng() % 3 == 0 ? -1 : 8 * int(rng() % 16));
		(void)f;
		l = looks::normalise(n);
		h.changed();
		show();
	};
	auto slot_name = [profile](int i) {
		const std::string &n = profile().slots[size_t(fighter())][size_t(i)].name;
		return n.empty() ? tr::fill(tr::CU_LOOK_N, { { "n", std::to_string(i + 1) } }) : n;
	};
	// the look options: renamed (typed), copied into the next empty look, cleared, its share code copied, one pasted
	auto rename_look = [&h, slot] {
		h.menu.push(online_menu::text_page(h.menu, tr::CU_NAME_LOOK, tr::CU_NAME_SUB, slot().name, looks::MAX_NAME,
		                                   [&h, slot](const std::string &t, std::string &) { slot().name = t; h.changed(); return true; }));
	};
	auto rename_profile = [&h, profile] {
		h.menu.push(online_menu::text_page(h.menu, tr::CU_NAME_PROFILE, tr::CU_NAME_SUB, profile().name, looks::MAX_NAME,
		                                   [&h, profile](const std::string &t, std::string &problem) {
			                                   if (t.empty()) { problem = tr::NAME_NEEDS; return false; }
			                                   profile().name = t;
			                                   h.changed();
			                                   return true;
		                                   }));
	};
	auto copy_next = [&h, profile, show] {
		looks::Profile &p = profile();
		auto &slots = p.slots[size_t(fighter())];
		const int from = p.active[size_t(fighter())];
		for (int k = 1; k < looks::SLOTS; k++) {
			const int to = (from + k) % looks::SLOTS;
			if (!(slots[size_t(to)] == looks::Slot{})) continue;
			slots[size_t(to)] = slots[size_t(from)];
			p.active[size_t(fighter())] = uint8_t(to);
			h.changed();
			show();
			h.menu.toast(tr::fill(tr::CU_COPIED_TO, { { "n", std::to_string(to + 1) } }), 2);
			return;
		}
		h.menu.toast(tr::CU_LOOKS_FULL, 2);
	};
	auto clear_look = [&h, slot, show] { slot() = looks::Slot{}; h.changed(); show(); };
	auto share = [&h, look] {
		const std::string code = looks::share_code(fighter(), look());
		clip_set(code);
		h.menu.toast(tr::fill(tr::CU_CODE_COPIED, { { "code", code } }), 4);
	};
	auto paste = [&h, profile, show] {
		int f = -1;
		Look l;
		if (!looks::read_code(clip_get(), f, l)) { h.menu.toast(tr::CU_CODE_BAD, 3); return; }
		at = f;
		profile().worn(f) = l;
		h.changed();
		show();
		h.menu.toast(tr::fill(tr::CU_CODE_PASTED, { { "fighter", NAMES[f] } }), 3);
	};
	// (online: one look a side, the profile's online fighter's; shown, stepped through those wearing one, Enter this one's)
	auto online = [&h, profile](int d) {
		looks::Profile &p = profile();
		if (d == 0) { if (!p.worn(fighter()).made()) { p.online = fighter(); h.changed(); } return; }
		int f = p.online_fighter();
		for (int k = 0; k < looks::FIGHTERS; k++) {
			f = wrap(f + d, looks::FIGHTERS);
			if (!p.worn(f).made()) { p.online = f; h.changed(); return; }
		}
	};
	auto options = [&h, rename_look, copy_next, clear_look, share, paste, online, profile] {
		menu_page o{ tr::CU_OPTIONS, "", {} };
		auto then = [&h](std::function<void()> f) { return [&h, f] { h.menu.pop(); f(); }; };
		o.items.push_back({ tr::CU_ONLINE, tr::CU_ONLINE_HELP,
		                    [profile] { const int f = profile().online_fighter(); return f < 0 ? std::string(tr::CU_ONLINE_NONE) : std::string(NAMES[f]); },
		                    [online](int d) { online(d); }, [online] { online(0); } });
		o.items.push_back({ tr::CU_RENAME, tr::CU_RENAME_HELP, {}, {}, then(rename_look) });
		o.items.push_back({ tr::CU_COPY_NEXT, tr::CU_COPY_HELP, {}, {}, then(copy_next) });
		o.items.push_back({ tr::CU_SHARE, tr::CU_SHARE_HELP, {}, {}, then(share) });
		o.items.push_back({ tr::CU_PASTE, tr::CU_PASTE_HELP, {}, {}, then(paste) });
		o.items.push_back({ tr::CU_CLEAR, tr::CU_CLEAR_HELP, {}, {}, then(clear_look) });
		o.items.push_back({ tr::BACK, tr::BACK_HELP, {}, {}, [&h] { h.menu.pop(); } });
		h.menu.push(o);
	};
	// Custom on a colour's row: a colour of the player's own, typed as hex (begun from the one set): the skin's and the
	// main colour's on the share code's 15-bit grid, a hue's row taking its hue
	auto custom = [&h, look, send](int k) {
		std::string from;
		const Look &l = look();
		if (k == R_SKIN && l.skin) from = hex6(l.skin);
		if (k == R_MAIN && l.main) from = hex6(l.main);
		if (k == R_DETAIL && l.detail >= 0) from = hex6(hue_rgb(l.detail));
		if (k == R_HAIR && l.hair >= 0) from = hex6(hue_rgb(l.hair));
		h.menu.push(online_menu::hex_page(h.menu, tr::CU_CUSTOM_TITLE, k == R_DETAIL || k == R_HAIR ? tr::CU_CUSTOM_HUE_SUB : tr::CU_CUSTOM_SUB, from,
		                                  [&h, look, send, k](const std::string &t, std::string &problem) {
			                                  if (t.size() != 6) { problem = tr::CU_HEX_SIX; return false; }
			                                  const uint32_t c = uint32_t(strtoul(t.c_str(), nullptr, 16) & 0xFFFFFF);
			                                  Look &l = look();
			                                  if (k == R_SKIN) l.skin = rgb15(c);
			                                  else if (k == R_MAIN) l.main = rgb15(c), l.outfit = OWN;
			                                  else if (k == R_DETAIL) l.detail = int16_t(hue_of(c));
			                                  else l.hair = int16_t(hue_of(c));
			                                  l = looks::normalise(l);
			                                  h.changed();
			                                  send(l);
			                                  return true;
		                                  }));
	};
	auto step_stage = [&h](int d) {
		if (h.stages.empty()) return;
		const auto it = std::find(h.stages.begin(), h.stages.end(), h.stage);
		const int i = it == h.stages.end() ? 0 : int(it - h.stages.begin());
		h.stage = h.stages[size_t(wrap(i + d, int(h.stages.size())))];
		if (h.stage_changed) h.stage_changed(h.stage);
		h.menu.refresh();
	};
	auto step_fighter = [&h, show](int d) {
		at = wrap(at + d, FIGHTERS);
		show();
		h.menu.refresh();
	};
	// X / Delete on a tile: its place back to the fighter's own (the tab's parts, the fit, the colour's row as made, the
	// moves' tab, the voice)
	auto remove = [&h, look, send](int t) {
		Look l = look();
		switch (cat) {
		case C_HEAD: l.part[HEAD] = OWN; break;
		case C_UPPER: case C_LOWER:
			if (cat == C_LOWER && t == fit_row()) l.fit = false;
			else for (int p : places(cat)) l.part[p] = OWN;
			break;
		case C_COLOURS:
			switch (t / ROW) {
			case R_SKIN: l.skin = 0; break;
			case R_MAIN: l.main = 0; break;
			case R_OUTFIT: l.outfit = OWN; break;
			case R_DETAIL: l.detail = -1; break;
			default: l.hair = -1;
			}
			break;
		case C_MOVES:
			if (tab[2] == M_STANCE) l.stance = OWN;
			else if (tab[2] == M_POSE) l.pose = OWN;
			else l.moves = MOVES_OWN;
			break;
		default: l.voice = OWN;
		}
		look() = looks::normalise(l);
		h.changed();
		send(look());
	};

	menu_page p{ tr::G_CUSTOMISE, "", {} };
	p.items.resize(COUNT);
	p.items[TYPE_A].activate = [&h, show] { costume = 0; show(); h.menu.refresh(); };
	p.items[TYPE_B].activate = [&h, show] { costume = 1; show(); h.menu.refresh(); };
	for (int c = 0; c < CATS; c++) p.items[CAT + c].activate = [&h, c] { cat = c; h.menu.refresh(); };
	for (int k = 0; k < TABS; k++) p.items[TAB + k].activate = [&h, k] { if (has_tabs(cat) && k < tabs_of(cat)) tab[c_tab_index()] = k; h.menu.refresh(); };
	p.items[PREV].activate = [step_fighter] { step_fighter(-1); };
	p.items[NEXT].activate = [step_fighter] { step_fighter(+1); };
	p.items[PROFILE].change = [&h, show](int d) { prof = wrap(prof + d, looks::PROFILES); show(); h.menu.refresh(); };
	p.items[PROFILE].activate = rename_profile;
	for (int k = 0; k < looks::SLOTS; k++)
		p.items[SLOT + k].activate = [&h, profile, show, k] {
			profile().active[size_t(fighter())] = uint8_t(k);
			h.changed();
			show();
			h.menu.refresh();
		};
	p.items[OPTIONS].activate = options;
	p.items[STAGE].change = [step_stage](int d) { step_stage(d); };
	p.items[STAGE].activate = [step_stage] { step_stage(+1); };
	for (int t = 0; t < TILES; t++) {
		p.items[TILE + t].activate = [&h, put_on, custom, guard, guard_why, look, t] {
			if (cat == C_COLOURS && t / ROW != R_OUTFIT && t % ROW > CHIPS) { custom(t / ROW); return; }
			if (const model2a::look_fit g = guard(cat, t); g.refused()) { h.menu.toast(guard_why(cat, t, g), 2); return; }
			// (Mixed chosen again: dealt again)
			if (cat == C_MOVES && tab[2] == M_MOVES && t == nplay() + 1 && look().moves == MOVES_MIXED) {
				static std::mt19937 rng{ std::random_device{}() };
				deal(look(), uint32_t(rng()));
				h.changed();
			}
			put_on(cat, t);
			h.menu.refresh();
		};
		p.items[TILE + t].clear = [&h, remove, t] { remove(t); h.menu.refresh(); };
	}
	p.start = CAT + cat;
	// the panel follows the category selected; from the list, Left comes back to the category shown (not the nearest)
	p.on_select = [&h](int i) {
		static int last = -1;
		const int was = last;
		last = i;
		hover = i >= TILE && i < TILE + TILES ? i - TILE : -1;
		hover_since = SDL_GetTicksNS();
		if (i >= CAT && i < CAT + CATS && i - CAT != cat) {
			if (was >= TAB && was < TILE + TILES) { h.menu.select_row(CAT + cat); return; }
			cat = i - CAT;
		}
		h.menu.refresh();
	};
	p.on_event = [&h, random, step_fighter, step_stage, remove, exists, share, paste, profile](const SDL_Event &e) {
		{
			const int sel = h.menu.selected();
			const bool on_cat = sel >= CAT && sel < CAT + CATS;
			int across = 0;
			if (e.type == SDL_EVENT_KEY_DOWN && (e.key.key == SDLK_LEFT || e.key.key == SDLK_RIGHT)) across = e.key.key == SDLK_LEFT ? -1 : 1;
			if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && (e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_LEFT || e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT))
				across = e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_LEFT ? -1 : 1;
			// from a category, Right goes into its panel and Left stays
			if (on_cat && across) {
				if (across > 0 && exists(cat, 0)) h.menu.select_row(TILE);
				return true;
			}
			int along = 0;
			if (e.type == SDL_EVENT_KEY_DOWN && (e.key.key == SDLK_UP || e.key.key == SDLK_DOWN)) along = e.key.key == SDLK_UP ? -1 : 1;
			if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && (e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_UP || e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_DOWN))
				along = e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_UP ? -1 : 1;
			// (Left from the panel's first column: back to the category shown, not the nearest thing that way)
			if (across < 0 && sel >= TILE && sel < TILE + TILES) {
				const int t = sel - TILE;
				const int n = list_size(cat), rows = (n + list_cols(n) - 1) / list_cols(n);
				const bool first = is_list(cat) ? t < rows : t % ROW == 0;
				if (first) { h.menu.select_row(CAT + cat); return true; }
			}
			if (across < 0 && sel == TAB) { h.menu.select_row(CAT + cat); return true; }
			// (the tabs: Down into the list; the list's top row: Up to the tabs)
			if (along > 0 && sel >= TAB && sel < TAB + TABS) { h.menu.select_row(TILE); return true; }
			if (along < 0 && has_tabs(cat) && sel >= TILE && sel < TILE + TILES) {
				const int n = list_size(cat), rows = (n + list_cols(n) - 1) / list_cols(n);
				if ((sel - TILE) % rows == 0) { h.menu.select_row(TAB + tab[c_tab_index()]); return true; }
			}
			// (the looks' row: Up to the profile above it, and Down from the profile or costume back to the look worn)
			if (along < 0 && sel >= SLOT && sel <= OPTIONS) { h.menu.select_row(PROFILE); return true; }
			if (along > 0 && (sel == PROFILE || sel == TYPE_A || sel == TYPE_B)) { h.menu.select_row(SLOT + profile().active[size_t(fighter())]); return true; }
			if (on_cat && along) {
				const int next = sel - CAT + along;
				if (next >= 0 && next < CATS) h.menu.select_row(CAT + next);
				else if (next < 0) h.menu.select_row(SLOT + profile().active[size_t(fighter())]);
				return true;
			}
		}
		auto in_box = [&h](float x, float y) {
			SDL_Window *w = h.menu.window();
			int ww = 0, wh = 0, pw = 0, ph = 0;
			if (!w || !SDL_GetWindowSize(w, &ww, &wh) || !SDL_GetWindowSizeInPixels(w, &pw, &ph) || ww <= 0) return false;
			const float sx = x * pw / ww, sy = y * ph / wh;
			return sx >= cam_box.x && sx < cam_box.x + cam_box.w && sy >= cam_box.y && sy < cam_box.y + cam_box.h;
		};
		switch (e.type) {
		case SDL_EVENT_MOUSE_BUTTON_DOWN:
			if (e.button.button == SDL_BUTTON_LEFT && in_box(e.button.x, e.button.y)) { dragging = true; return true; }
			break;
		case SDL_EVENT_MOUSE_BUTTON_UP:
			if (dragging) { dragging = false; return true; }
			break;
		case SDL_EVENT_MOUSE_MOTION:
			if (dragging) {
				cam.yaw += e.motion.xrel * 0.4f;
				cam.height += e.motion.yrel * 0.006f;
				cam.clamp();
				return true;
			}
			break;
		case SDL_EVENT_MOUSE_WHEEL: {
			float mx = 0, my = 0;
			SDL_GetMouseState(&mx, &my);
			if (in_box(mx, my)) { cam.dist -= e.wheel.y * 0.25f; cam.clamp(); return true; }
			break;
		}
		case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP: {
			bool *k = e.key.scancode == SDL_SCANCODE_J ? &held_j : e.key.scancode == SDL_SCANCODE_L ? &held_l
			        : e.key.scancode == SDL_SCANCODE_I ? &held_i : e.key.scancode == SDL_SCANCODE_K ? &held_k
			        : e.key.scancode == SDL_SCANCODE_U ? &held_u : e.key.scancode == SDL_SCANCODE_M ? &held_m : nullptr;
			if (k) { *k = e.type == SDL_EVENT_KEY_DOWN; return true; }
			break;
		}
		default: break;
		}
		if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
			switch (e.gbutton.button) {
			case SDL_GAMEPAD_BUTTON_RIGHT_STICK: cam = Cam{}; return true;
			case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: step_fighter(-1); return true;
			case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: step_fighter(+1); return true;
			case SDL_GAMEPAD_BUTTON_BACK: step_stage(+1); return true;
			case SDL_GAMEPAD_BUTTON_NORTH: random(); h.menu.refresh(); return true;
			case SDL_GAMEPAD_BUTTON_WEST:
				if (const int sel = h.menu.selected(); sel >= TILE && sel < TILE + TILES) { remove(sel - TILE); h.menu.refresh(); }
				return true;
			default: return false;
			}
		}
		if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
			switch (e.key.key) {
			case SDLK_Q: case SDLK_PAGEUP: step_fighter(-1); return true;
			case SDLK_E: case SDLK_PAGEDOWN: step_fighter(+1); return true;
			case SDLK_R: random(); h.menu.refresh(); return true;
			case SDLK_C: if (e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) { share(); return true; } return false;
			case SDLK_V: if (e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) { paste(); h.menu.refresh(); return true; } return false;
			case SDLK_DELETE:
				if (const int sel = h.menu.selected(); sel >= TILE && sel < TILE + TILES) { remove(sel - TILE); h.menu.refresh(); return true; }
				return false;
			case SDLK_HOME: cam = Cam{}; return true;
			case SDLK_TAB: step_stage(e.key.mod & SDL_KMOD_SHIFT ? -1 : +1); return true;
			default: return false;
			}
		}
		return false;
	};
	p.picture = [&h, look, with, send, exists, guard](SDL_Renderer *r, const SDL_FRect &box) {
		const uint64_t now = SDL_GetTicksNS();
		// what's tried on, once the cursor has rested (else the kept look, after the same rest); never a refused one, nor
		// a Custom chip (typed, not tried)
		if (now - hover_since >= SETTLE_NS) {
			const bool typed = cat == C_COLOURS && hover >= 0 && hover / ROW != R_OUTFIT && hover % ROW > CHIPS;
			send(hover >= 0 && exists(cat, hover) && !typed && !guard(cat, hover).refused() ? with(look(), cat, hover) : look());
		}
		if (cam_last && now > cam_last) steer(std::min(0.1f, float(now - cam_last) / 1e9f));
		cam_last = now;
		cam_box = box;
		if (cam != cam_sent && h.camera) { h.camera(cam.yaw, cam.dist, cam.height); cam_sent = cam; }
		if (h.picture) h.picture(r, box);
	};

	p.screen = [&h, look, exists, is_on, profile, slot_name, guard, guard_why, chip_of](int sel, bool pad) {
		const int f = fighter();
		std::string r = "<div class=\"cu\">";
		const int pic = h.status ? h.status() : 3;
		r += "<div class=\"cu-pic\" id=\"picture\">";
		if (pic == 0 || pic == 3) r += "<div class=\"cu-wait\">" + E(pic == 3 ? std::string(tr::CU_NO_PREVIEW) : std::string(tr::CU_GETTING_READY)) + "</div>";
		r += "</div>";
		// (the panel's dark and the footer's shade: drawn by the host with the picture, every renderer alike)
		if (!h.stages.empty()) {
			const auto it = std::find(h.stages.begin(), h.stages.end(), h.stage);
			r += "<div class=\"cu-stage\"><div class=\"key\">" + std::string(pad ? "View" : "Tab") + "</div><div class=\"cu-label\">" + E(tr::CU_STAGE) + "</div>";
			r += "<div " + menu_row(STAGE, sel, "cu-tab stage") + "><span class=\"tri back\"></span>" + E(h.stage_name ? h.stage_name(it == h.stages.end() ? -1 : h.stage) : std::string(tr::CU_STAGE)) + "<span class=\"tri\"></span></div></div>";
		}
		r += "<div class=\"cu-camhints\">" + (pad ? hint("RS", tr::HINT_ROTATE) + hint("LT/RT", tr::HINT_ZOOM) + hint("R3", tr::HINT_RESET)
		                                       : hint("J/L", tr::HINT_ROTATE) + hint("I/K", tr::HINT_ZOOM) + hint("U/M", tr::HINT_PAN) + hint("Home", tr::HINT_RESET)) + "</div>";
		r += "<div class=\"cu-title\">" + E(tr::G_CUSTOMISE) + "</div>";
		// the fighter: LB, an arrow, the name, an arrow, RB
		r += "<div class=\"cu-fighter\">";
		r += "<div class=\"key\">" + std::string(pad ? "LB" : "Q") + "</div>";
		r += "<div " + menu_row(PREV, sel, "cu-arrow back") + "></div>";
		r += "<div class=\"cu-name\">" + E(NAMES[f]) + "</div>";
		r += "<div " + menu_row(NEXT, sel, "cu-arrow") + "></div>";
		r += "<div class=\"key\">" + std::string(pad ? "RB" : "E") + "</div>";
		r += "</div>";
		r += "<div class=\"cu-prof\"><div class=\"cu-label\">" + E(tr::CU_PROFILE) + "</div>";
		r += "<div " + menu_row(PROFILE, sel, "cu-tab prof") + "><span class=\"tri back\"></span>" + E(profile().name) + "<span class=\"tri\"></span></div></div>";
		r += "<div class=\"cu-slots\"><div class=\"cu-label\">" + E(tr::CU_LOOK) + "</div>";
		const int act = profile().active[size_t(f)];
		for (int k = 0; k < looks::SLOTS; k++) {
			const bool used = !(profile().slots[size_t(f)][size_t(k)] == looks::Slot{});
			r += "<div " + menu_row(SLOT + k, sel, "cu-slot" + std::string(k == act ? " on" : "") + (used ? " used" : "")) + ">" + std::to_string(k + 1) + "</div>";
		}
		r += "<div " + menu_row(OPTIONS, sel, "cu-tab opts") + ">" + E(tr::CU_OPTIONS) + "</div>";
		r += "<div class=\"cu-slotname\">" + E(slot_name(act)) + "</div></div>";
		const bool one_costume = G.cast[G.index_of(f)].costumes < 2;
		r += "<div class=\"cu-costume\"><div class=\"cu-label\">" + E(tr::CU_COSTUME) + "</div>";
		r += "<div " + menu_row(TYPE_A, sel, "cu-tab" + std::string(shown_costume() == 0 ? " on" : "")) + ">" + E(tr::CU_TYPE_A) + "</div>";
		r += "<div " + menu_row(TYPE_B, sel, "cu-tab" + std::string(shown_costume() == 1 ? " on" : "") + (one_costume ? " locked" : "")) + ">" + E(tr::CU_TYPE_B) + "</div>";
		r += "</div>";
		// the categories, each with how many it has
		auto count_of = [](int c) { return c == C_COLOURS ? COLOUR_ROWS : c == C_LOWER ? nrec() : c == C_MOVES ? nplay() + 1 : list_size(c) - 1; };
		r += "<div class=\"cu-cats\">";
		for (int c = 0; c < CATS; c++)
			r += "<div " + menu_row(CAT + c, sel, "cu-cat" + std::string(c == cat ? " on" : "")) + "><div class=\"cu-catname\">" + E(CAT_NAME[c]) +
			     "</div><div class=\"cu-count\">" + std::to_string(count_of(c)) + "</div></div>";
		r += "</div>";
		// the panel: the category's name (and its tabs, or its size), then its list or chips
		const int ti = c_tab_index();
		r += "<div class=\"cu-panel\"><div class=\"cu-head\"><div class=\"cu-headname\">" + E(CAT_NAME[cat]) + "</div>";
		if (has_tabs(cat)) {
			r += "<div class=\"cu-headtabs\">";
			for (int k = 0; k < tabs_of(cat); k++)
				r += "<div " + menu_row(TAB + k, sel, "cu-tab ptab" + std::string(k == tab[ti] ? " on" : "")) + ">" + E(TAB_NAME[ti][k]) + "</div>";
			r += "</div>";
		}
		else r += "<div class=\"cu-headcount\">" + std::to_string(count_of(cat)) + "</div>";
		r += "</div>";
		auto row_name = [](int c, int t) -> std::string {
			if (t == 0) return tr::CU_OWN;
			if (c == C_LOWER && t == fit_row()) return tr::CU_FIT;
			if (c == C_HEAD || is_body(c)) return rec_name(records()[size_t(t - 1)]);
			if (c == C_MOVES) {
				if (tab[2] == M_MOVES && t == nplay() + 1) return tr::CU_MIXED;
				return SHORT[playable()[size_t(t - 1)]];
			}
			return SHORT[t - 1];
		};
		if (is_list(cat)) {
			// a list by name in two columns (down the first, then the second): "03  Pai", the first row the fighter's own
			const int n = list_size(cat), cols = list_cols(n), cw = cols == 3 ? 124 : 188;
			const int rows = (n + cols - 1) / cols;
			const int rh = std::min(36, 300 / std::max(rows, 1));
			r += "<div class=\"cu-list" + std::string(rh < 26 ? " tight" : "") + (cols == 3 ? " three" : "") + "\">";
			for (int t = 0; t < n; t++) {
				const int col = t / rows, rw = t % rows;
				const bool lk = guard(cat, t).refused();
				const bool fit = cat == C_LOWER && t == fit_row();
				r += "<div " + menu_row(TILE + t, sel, "cu-item" + std::string(is_on(cat, t) ? " on" : "") + (lk ? " locked" : "") + (fit ? " fitrow" : "")) +
				     " style=\"left: " + std::to_string(col * cw) + "dp; top: " + std::to_string(rw * rh) + "dp; height: " + std::to_string(rh - 3) +
				     "dp; line-height: " + std::to_string(rh - 3) + "dp;\">";
				r += "<div class=\"cu-inum\">" + (t == 0 || fit ? std::string("–") : two(t)) + "</div><div class=\"cu-iname\">" + E(row_name(cat, t)) + "</div>";
				if (is_on(cat, t)) r += "<div class=\"cu-ion\">" + E(tr::CU_ON) + "</div>";
				r += "</div>";
			}
			r += "</div>";
		}
		else {
			// rows of chips: a label, then as made (a dash), the chips in their colours, then Custom ("#", on its colour once
			// one's set); the costume colours' row: each record's main colour (from the game's tables, at run time)
			for (int k = 0; k < COLOUR_ROWS; k++) {
				r += "<div class=\"cu-chiprow many five\"><div class=\"cu-chiplabel\"><div class=\"cu-chipname\">" + E(ROW_NAME[k]) + "</div></div><div class=\"cu-chips\">";
				for (int v = 0; v < row_size(k); v++) {
					const int t = ROW * k + v;
					const bool own = k != R_OUTFIT && v > CHIPS;
					int32_t c = -1;
					if (v > 0 && !own) {
						if (k == R_SKIN || k == R_MAIN) c = int32_t(chip_of(k, v) & 0xFFFFFF);
						else if (k == R_OUTFIT) c = h.swatch ? h.swatch(records()[size_t(v - 1)]) : -1;
						else c = int32_t(hue_rgb(8 * (v - 1)));
					}
					if (own) {
						const Look &l = look();
						const uint32_t mine = k == R_SKIN ? l.skin : k == R_MAIN ? l.main : k == R_DETAIL ? (l.detail >= 0 ? hue_rgb(l.detail) | 0x01000000u : 0)
						                                                                          : (l.hair >= 0 ? hue_rgb(l.hair) | 0x01000000u : 0);
						const bool set = is_on(C_COLOURS, t);
						r += "<div " + menu_row(TILE + t, sel, "cu-chip cu-custom" + std::string(set ? " on sw" : "")) + ">";
						if (set) r += "<div class=\"cu-swatch\" style=\"background-color: #" + hex6(mine) + ";\"></div>";
						r += "<div class=\"cu-chipnum\">#</div></div>";
						continue;
					}
					r += "<div " + menu_row(TILE + t, sel, "cu-chip" + std::string(is_on(C_COLOURS, t) ? " on" : "") + (c >= 0 ? " sw" : "")) + ">";
					if (c >= 0) r += "<div class=\"cu-swatch\" style=\"background-color: #" + hex6(uint32_t(c)) + ";\"></div>";
					r += "<div class=\"cu-chipnum" + std::string(v == 0 ? " cu-asmade" : "") + "\">" + (v == 0 ? std::string("–") : std::to_string(v)) + "</div></div>";
				}
				r += "</div></div>";
			}
		}
		r += "</div>";
		// the bar under it: what's selected, and where it is in its row (a refused one: why it can't be worn)
		std::string what, where;
		const Look &l = look();
		if (sel >= TILE && sel < TILE + TILES && exists(cat, sel - TILE)) {
			const int t = sel - TILE;
			if (is_list(cat)) {
				const std::string label = has_tabs(cat) && !(tab[ti] == 0 && is_body(cat)) ? std::string(TAB_NAME[ti][tab[ti]]) : std::string(CAT_NAME[cat]);
				std::string name = row_name(cat, t);
				if (cat == C_MOVES && tab[2] == M_MOVES && t == nplay() + 1) {
					const std::array<int8_t, 3> m = l.moves == MOVES_MIXED ? std::array<int8_t, 3>{ l.three[0], l.three[1], l.three[2] } : mixed_three(l, f);
					auto nm = [f](int8_t x) { return std::string(SHORT[x == OWN ? f : x % G.per_costume]); };
					name = tr::fill(tr::CU_MIXED_OF, { { "a", nm(m[0]) }, { "b", nm(m[1]) }, { "c", m[2] == OWN ? std::string("-") : nm(m[2]) } });
				}
				const bool fit = cat == C_LOWER && t == fit_row();
				what = E(label) + " · " + (t == 0 || fit ? E(name) : two(t) + "  " + E(name));
				where = fit ? std::string() : std::to_string(t) + " / " + std::to_string(list_size(cat) - 1 - (cat == C_LOWER));
			}
			else {
				const int k = t / ROW, v = t % ROW;
				const bool own = k != R_OUTFIT && v > CHIPS;
				what = E(ROW_NAME[k]) + " · " + (own ? E(tr::CU_CUSTOM) : v == 0 ? E(tr::CU_AS_MADE) : k == R_OUTFIT ? E(rec_name(records()[size_t(v - 1)])) : std::to_string(v));
				where = own ? std::string() : std::to_string(v) + " / " + std::to_string(row_size(k) - 1 - (k != R_OUTFIT));
				if (own && is_on(C_COLOURS, t)) where = k == R_SKIN ? "#" + hex6(l.skin) : k == R_MAIN ? "#" + hex6(l.main) : std::to_string(k == R_DETAIL ? l.detail : l.hair) + " / 127";
			}
			if (const model2a::look_fit g = guard(cat, t); g.refused()) what += " <span class=\"cu-guard\">" + E(guard_why(cat, t, g)) + "</span>";
			else if (is_on(cat, t)) what += " <span class=\"cu-onword\">" + E(tr::CU_ON) + "</span>";
			else what += " <span class=\"cu-trying\">" + E(tr::CU_TRYING) + "</span>";
		}
		else if (sel >= TAB && sel < TAB + TABS && has_tabs(cat))
			what = E(CAT_NAME[cat]) + " · " + E(TAB_NAME[ti][sel - TAB]);
		else if (sel == TYPE_A || sel == TYPE_B)
			what = E(tr::CU_COSTUME) + " · " + E(sel == TYPE_A ? tr::CU_TYPE_A : tr::CU_TYPE_B);
		else if (sel == STAGE && !h.stages.empty()) {
			const auto it = std::find(h.stages.begin(), h.stages.end(), h.stage);
			what = E(tr::CU_STAGE) + " · " + E(h.stage_name ? h.stage_name(h.stage) : std::string());
			where = std::to_string(it == h.stages.end() ? 1 : int(it - h.stages.begin()) + 1) + " / " + std::to_string(h.stages.size());
		}
		else if (sel == PROFILE)
			what = E(tr::CU_PROFILE) + " · " + E(profile().name), where = std::to_string(prof + 1) + " / " + std::to_string(looks::PROFILES);
		else if (sel >= SLOT && sel < OPTIONS)
			what = E(NAMES[f]) + " · " + E(slot_name(sel - SLOT)), where = std::to_string(sel - SLOT + 1) + " / " + std::to_string(looks::SLOTS);
		else if (sel == OPTIONS)
			what = E(NAMES[f]) + " · " + E(slot_name(profile().active[size_t(f)])) + " · " + E(tr::CU_OPTIONS);
		else {
			// the fighter, and how many of the look's places and choices aren't their own
			what = E(NAMES[f]);
			int set = (l.moves != MOVES_OWN) + (l.voice != OWN) + (l.stance != OWN) + (l.pose != OWN) + l.fit + (l.skin != 0) + (l.main != 0) +
			          (l.outfit != OWN) + (l.detail >= 0) + (l.hair >= 0);
			for (int8_t x : l.part) set += x != OWN;
			where = std::to_string(set) + " / " + std::to_string(PARTS + 10);
		}
		r += "<div class=\"cu-info\"><div class=\"cu-what\">" + what + "</div><div class=\"cu-where\">" + where + "</div></div>";
		const tr::text help = sel == TYPE_A || sel == TYPE_B ? tr::CU_HELP_COSTUME
		                      : sel == PROFILE ? tr::CU_HELP_PROFILE
		                      : sel == STAGE ? tr::CU_HELP_STAGE
		                      : sel >= SLOT && sel < OPTIONS ? tr::CU_HELP_SLOT
		                      : sel == OPTIONS ? tr::CU_HELP_OPTIONS
		                      : cat == C_HEAD ? tr::CU_HELP_HEAD
		                      : cat == C_LOWER && sel == TILE + fit_row() ? tr::CU_HELP_FIT
		                      : is_body(cat) ? tr::CU_HELP_PART
		                      : cat == C_COLOURS ? (sel >= TILE && sel < TILE + TILES && (sel - TILE) / ROW != R_OUTFIT && (sel - TILE) % ROW > CHIPS ? tr::CU_HELP_CUSTOM
		                                            : sel >= TILE && sel < TILE + TILES && (sel - TILE) / ROW == R_OUTFIT ? tr::CU_HELP_OUTFIT : tr::CU_HELP_COLOUR)
		                      : cat == C_MOVES ? (tab[2] == M_STANCE ? tr::CU_HELP_STANCE : tab[2] == M_POSE ? tr::CU_HELP_POSE : tr::CU_HELP_MOVES) : tr::CU_HELP_VOICE;
		r += "<div class=\"cu-foot\"><div class=\"cu-help\">" + E(help) + "</div><div class=\"cu-hints\">";
		if (pad) r += hint("Y", tr::HINT_RANDOM) + hint("X", tr::HINT_REMOVE) + hint("B", tr::HINT_BACK) + hint("A", tr::HINT_PUT_ON);
		else r += hint("R", tr::HINT_RANDOM) + hint("Del", tr::HINT_REMOVE) + hint("Esc", tr::HINT_BACK) + hint("Enter", tr::HINT_PUT_ON);
		r += "</div></div></div>";
		return r;
	};
	sent_fighter = -1;
	show();
	cam_sent = Cam{ -1, -1, -1 };
	cam_last = 0;
	dragging = false;
	held_j = held_l = held_i = held_k = held_u = held_m = false;
	return p;
}

const char *fighter_name(int fighter) { return fighter >= 0 && fighter < FIGHTERS ? NAMES[fighter] : ""; }

} // namespace customise
