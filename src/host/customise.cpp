// Game > Customize's screen (customise.h): VF4 Recomp's customise.cpp by way of VF1 Recomp's port, on VF2's looks
// (fighter_look::Look, looks.h). The layout, the look, the controls, the try-on by resting, the profiles and their
// looks, the options and Random are VF4's; the categories are VF2's: the head, the upper body and the lower body (tabs
// over a list of the cast's records, the lower body's last row the fitted skeleton), the colours (skin, main colour,
// costume colours, details, hair: chips, and a colour of one's own) and the moves (VF1 Recomp's one list: a preset in the
// panel's head, then a row each, the stance, the eight kinds of moves (fighter_look's rows), the win pose and the voice,
// each a fighter turned with Left / Right, the picture showing the row rested on). A row that would make a look the game
// refuses (model2a::check_look: arms of another size than the torso's frame, a texture with no room) is dimmed, its
// reason in the info bar, and never worn.
#include "customise.h"
#include "online.h"
#include "text.h"

#include <cstring>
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
enum : int { TYPE_A = 0, TYPE_B = 1, CAT = 2, CATS = 5, PREV = CAT + CATS, NEXT, PROFILE, SLOT, OPTIONS = SLOT + looks::SLOTS, TAB, TABS = 4,
             TILE = TAB + TABS, TILES = COLOUR_ROWS * ROW, STAGE = TILE + TILES, COUNT };
enum : int { C_HEAD, C_UPPER, C_LOWER, C_COLOURS, C_MOVES };
const tr::text CAT_NAME[CATS] = { tr::CU_HEAD, tr::CU_UPPER, tr::CU_LOWER, tr::CU_COLOURS, tr::CU_MOVES };
const tr::text TAB_NAME[2][TABS] = { { tr::CU_TAB_ALL, tr::CU_TAB_TORSO, tr::CU_TAB_ARMS, tr::CU_TAB_HANDS }, { tr::CU_TAB_ALL, tr::CU_TAB_HIPS, tr::CU_TAB_LEGS, tr::CU_TAB_FEET } };
// The moves' panel: the preset in its head (tile 0), then the moveset, a row each (tiles 1 on): the stance (+14: stand,
// walk, guard), fighter_look's eight kinds of moves, the win pose, the voice. Each row's value a fighter number, the
// fighter's own shown as theirs
enum : int { MV_STANCE, MV_MOVE, MV_POSE = MV_MOVE + fighter_look::ROWS, MV_VOICE, MV_ROWS };
const tr::text MV_NAME[MV_ROWS] = { tr::CU_R_STANCE, tr::CU_R_PUNCHES, tr::CU_R_KICKS, tr::CU_R_LOW, tr::CU_R_THROWS, tr::CU_R_SPECIALS, tr::CU_R_JUMP,
                                    tr::CU_R_GETUP, tr::CU_R_DOWN, tr::CU_R_POSE, tr::CU_R_VOICE };
const tr::text MV_DESC[MV_ROWS] = { tr::CU_D_STANCE, tr::CU_D_PUNCHES, tr::CU_D_KICKS, tr::CU_D_LOW, tr::CU_D_THROWS, tr::CU_D_SPECIALS, tr::CU_D_JUMP,
                                    tr::CU_D_GETUP, tr::CU_D_DOWN, tr::CU_D_POSE, tr::CU_D_VOICE };
const tr::text ROW_NAME[COLOUR_ROWS] = { tr::CU_SKIN, tr::CU_MAIN, tr::CU_OUTFIT, tr::CU_DETAILS, tr::CU_HAIR };
// each body tab's places (fighter_look's parts)
using namespace fighter_look;
const std::vector<int> PLACES[2][TABS] = {
	{ { TORSO, UPPER_ARMS, FOREARMS, HANDS }, { TORSO }, { UPPER_ARMS, FOREARMS }, { HANDS } },
	{ { HIPS, THIGHS, SHINS, FEET }, { HIPS }, { THIGHS, SHINS }, { FEET } } };

int at = 0, costume = 0, cat = 0;   // (the fighter, the costume shown, the category shown)
int tab[2] = { 0, 0 };              // (the upper body's tab, the lower body's)
std::string test_clip;              // (the clipboard of a hidden test run: the user's left alone)
bool test_clip_on = false;          // (tests: test_clipboard, the clipboard test_clip)
void clip_set(const std::string &t) { if (getenv("VF2_HIDDEN") || test_clip_on) test_clip = t; else SDL_SetClipboardText(t.c_str()); }
std::string clip_get()
{
	if (getenv("VF2_HIDDEN") || test_clip_on) return test_clip;
	char *c = SDL_GetClipboardText();
	std::string t = c ? c : "";
	SDL_free(c);
	return t;
}
int prof = 0;                       // (the profile whose looks are changed: player 1's as the screen opens)

int wrap(int i, int n) { return ((i % n) + n) % n; }
int fighter() { return std::clamp(at, 0, FIGHTERS - 1); }   // (always in range: wrap)
// The costume tabs: Type A the costume the fighter wears as player 1 (and as player 2 but against themselves), Type B the
// other. The game's select gives it (whatever's pressed): its first record for every fighter but Lion, who comes in as
// player 1 in his second (fighter 23; as player 2, his first), so his tabs show his records the other way round for
// player 1's profile: the picture as a match shows him (30 Nov: Lion with a main colour, a match's green trousers and the
// preview's blue ones, the record the select never gives player 1). Player 2's profile (and not player 1's too): Lion's
// Type A his first record, as player 2 wears him (8 Dec; VF3's preview shows player 2's outfit too). Checked in matches,
// each fighter as player 1 and as player 2: Lion the only one whose record differs by side
int p2_prof = 1;                    // (player 2's profile, when not player 1's too; else -1)
int shown_tab() { return G.cast[G.index_of(at)].costumes > 1 ? costume : 0; }
int shown_costume() { return G.cast[G.index_of(at)].costumes > 1 ? costume ^ int(fighter() == 10 && prof != p2_prof) : 0; }   // (the record's costume: 0 its first)
int shown_side() { return prof == p2_prof ? 1 : 0; }   // (the preview's side: player 2's profile previewed as player 2)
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

// A key's box, clicked as that key (menu_page::on_action's data-key: the mouse does what the key or button does): a pad's
// button as the keyboard's key it stands for; "Z/C", "LT/RT", "Left/Right" each half its own; the camera's held keys
// (J/L, I/K, U/M, A/D, W/S, the right stick) none (the mouse turns, zooms and pans the picture by dragging it and its wheel)
const char *key_of(const std::string &k)
{
	static const std::map<std::string, const char *> KEYS = {
		{ "R", "R" }, { "Del", "Delete" }, { "Esc", "Escape" }, { "Enter", "Return" }, { "Home", "Home" }, { "Tab", "Tab" },
		{ "Q", "Q" }, { "E", "E" }, { "Z", "Z" }, { "C", "C" }, { "Left", "Left" }, { "Right", "Right" },
		{ "Y", "R" }, { "X", "Delete" }, { "B", "Escape" }, { "A", "Return" }, { "R3", "Home" }, { "View", "Tab" },
		{ "LB", "Q" }, { "RB", "E" }, { "LT", "Z" }, { "RT", "C" } };
	const auto it = KEYS.find(k);
	return it == KEYS.end() ? nullptr : it->second;
}
std::string key_box(const std::string &label, const std::string &cls = "key", bool click = true)
{
	std::string in;
	for (size_t a = 0; a <= label.size();) {
		size_t b = label.find('/', a);
		if (b == std::string::npos) b = label.size();
		const std::string part = label.substr(a, b - a);
		if (a) in += "/";
		const char *k = click ? key_of(part) : nullptr;   // (a camera key: none, its "A" not the pad's A, Enter)
		in += k ? "<span class=\"click k-" + std::string(k) + "\" data-key=\"" + std::string(k) + "\">" + E(part) + "</span>" : E(part);
		a = b + 1;
	}
	return "<div class=\"" + cls + "\">" + in + "</div>";
}
// The hints at the bottom: a pad's button or a keyboard's key (clicked: that key), then what it does
std::string hint(const char *key, tr::text what, bool click = true) { return "<div class=\"hint\">" + key_box(key, "key", click) + "<div>" + E(what) + "</div></div>"; }

bool is_list(int c) { return c != C_COLOURS && c != C_MOVES; }
bool has_tabs(int c) { return c == C_UPPER || c == C_LOWER; }
int tabs_of(int) { return TABS; }
bool is_body(int c) { return c == C_UPPER || c == C_LOWER; }
int fit_row() { return nrec() + 1; }   // (the lower body's last row: the fitted skeleton)
int list_size(int c)
{
	switch (c) {
	case C_HEAD: case C_UPPER: return nrec() + 1;
	case C_LOWER: return nrec() + 2;
	case C_MOVES: return MV_ROWS + 1;
	default: return FIGHTERS + 1;
	}
}
int list_cols(int n) { return n > 28 ? 3 : 2; }
int row_size(int k) { return k == R_OUTFIT ? nrec() + 1 : CHIPS + 2; }
const std::vector<int> &places(int c) { return PLACES[c == C_LOWER][tab[c == C_LOWER]]; }
// (the shown category's tab index: the upper body's or the lower body's)
int c_tab_index() { return cat == C_LOWER ? 1 : 0; }

// The picture's camera round the fighter (customise_preview.h's camera()), VF4's: turned with the right stick, J and
// L or the mouse dragged over the picture, nearer and further with the triggers, I and K or the wheel (past the nearest,
// enlarged: the face, the hands), that close view moved up and down with the stick, U and M or a drag, back with R3 or Home
struct Cam
{
	float yaw = 135, dist = 2.8f, height = 0.5f;   // (height: the point of the picture at the box's middle, 0 its top, 1 its foot)
	void clamp()
	{
		yaw = std::fmod(std::fmod(yaw, 360.0f) + 360.0f, 360.0f);
		dist = std::clamp(dist, 0.6f, 4.2f);
		height = std::clamp(height, 0.0f, 1.0f);
	}
	bool operator!=(const Cam &o) const { return yaw != o.yaw || dist != o.dist || height != o.height; }
};
Cam cam, cam_sent{ -1, -1, -1 };
// Each fighter's eyes over their lowest model (their ankles: look_preview's pilot measures from there), in the Ready
// stance, in the preview's units (VF4's, look_preview's pilot's scale), by fighter number: measured in the preview's
// own pictures, first from PICTURE_AT (the rows of their eyes against the fighter's middle, MIDDLE over the ankles),
// then put right by the Head view's (each one's eyes against the line 0.40 down the box)
constexpr float EYES[FIGHTERS] = { 1.31f, 1.35f, 1.30f, 1.24f, 1.27f, 1.40f, 1.24f, 1.27f, 1.23f, 1.31f, 1.02f };
float eyes_over_floor(int f) { return EYES[f >= 0 && f < FIGHTERS ? f : 0]; }
float shown = 1, middle = 0.5f;   // (the host's: the part of the picture's height the box shows; the fighter's middle in it)
// A view of fighter f, VF4's: enlarged z28 times what's seen from 2.8 (dist 2.8 / z28), the point `over` the ankles at
// `down` of the way down the box. The picture's made from PICTURE_AT, where that point's at v (the fighter's middle at
// `middle`, a unit 1 / (2 PICTURE_AT tan 22.5) of the picture), enlarged PICTURE_AT / dist; the point at the box's
// middle (the camera's height) is v less the way from the middle to `down`, in the picture shown
Cam view(float yaw, float z28, float over, float down)
{
	Cam c;
	c.yaw = yaw;
	c.dist = 2.8f / z28;
	const float z = std::max(1.0f, PICTURE_AT / c.dist);
	const float v = middle - (over - MIDDLE) / (2 * std::max(c.dist, PICTURE_AT) * HALF_VIEW);
	c.height = std::clamp(v - (down - 0.5f) * shown / z, 0.0f, 1.0f);
	return c;
}
// Each category's own view (VF4's table, CUSTOMIZE-SPEC.md's), the camera moved there quickly (eased, a quarter of a
// second) when the category or the fighter changes: the head close on the face, the eyes at the same place for every
// fighter; the upper body from the head; the lower body the legs and shoes, the floor at the same place; colors the
// whole fighter. Each fighter fills the views alike: enlarged by 1.5 over their eyes' height, the head's by its square
// root (heads differ less than heights). Moves: the whole fighter from PICTURE_AT, nothing enlarged (a demonstration
// frames its move itself, and is never enlarged). The player's own turning or zoom takes over till the next change;
// Home and R3 go back to the category's view
Cam framing(int c, int f)
{
	const float eyes = eyes_over_floor(f), g = 1.5f / eyes, gh = std::sqrt(g);
	switch (c) {
	case C_HEAD: return view(135, 1.93f * gh, eyes, 0.40f);
	case C_UPPER: return view(135, 1.81f * g, eyes, 0.17f);
	case C_LOWER: return view(115, 1.6f * g, 0, 0.90f);
	case C_MOVES: return view(135, 2.8f / PICTURE_AT, MIDDLE, 0.5f);
	default: return view(135, 1.0f * g, 0, 0.84f);   // (colors)
	}
}
Cam cam_goal;
bool easing = false;
bool easing_reset = false;   // (the ease is Reset's, asked for: the player's held keys don't cancel it)
int cam_cat = -1, cam_fighter = -1;   // (the category and fighter whose view was last gone to)
float cam_shown = 0, cam_middle = 0;  // (and the host's measures then: the box's size changed, the view's worked out again)
void ease_to(const Cam &g, bool reset = false) { cam_goal = g; easing = true; easing_reset = reset; }
void steered() { if (!easing_reset) easing = false; }   // (the player's own move)
SDL_FRect cam_box{};
bool dragging = false;
bool held_j = false, held_l = false, held_i = false, held_k = false, held_u = false, held_m = false;
bool held_a = false, held_d = false, held_w = false, held_s = false;   // (W/A/S/D: the same as I/J/K/L)

// Trying on: the tile under the cursor is shown on the fighter once the cursor has rested on it a moment (a sweep across
// the list starts nothing); A keeps it, leaving it goes back to the look kept
constexpr uint64_t SETTLE_NS = 150'000'000;
int hover = -1;
uint64_t hover_since = 0;
Look sent{};
int sent_fighter = -1, sent_costume = -1, sent_side = -1;
uint64_t cam_last = 0;

// A row's move list (A on a moves row: every move of the row from its fighter, ROW_MOVES): the row open (MV_MOVE..), -1
// none; its first line shown
int listing = -1, list_top = 0;

void steer(float dt)
{
	float turn = 0, zoom = 0, rise = 0;
	if (held_j || held_a) turn -= 1;
	if (held_l || held_d) turn += 1;
	if (held_i || held_w) zoom -= 1;
	if (held_k || held_s) zoom += 1;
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
				if (listing < 0) zoom += axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER) - axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);   // (a move list's: its groups)
			}
		SDL_free(ids);
	}
	if (turn != 0 || zoom != 0 || rise != 0) steered();
	cam.yaw += turn * 120 * dt;
	cam.dist += zoom * 1.6f * dt;
	cam.height -= rise * 0.45f * dt;
	cam.clamp();
}

// Each fighter's rows: their moves' inputs as the game takes them (shown in grey, and in the info bar), and the
// preview's demonstration of the row (look_preview::demo's script): customise_rows.inc, from vf2moves' probe of every
// input in every situation (standing close, crouching, in the air, the opponent down, on the floor)
#include "customise_rows.inc"

// A row's fighters, as Left / Right turn it: the fighter's own first, then the others in the cast's order (the moves,
// the stance and the win pose the playable cast's; the voice anyone's)
std::vector<int> mv_choices(int r, int f)
{
	std::vector<int> v{ f };
	if (r == MV_VOICE) { for (int i = 0; i < G.n; i++) if (G.cast[i].number != f) v.push_back(G.cast[i].number); }
	else for (int x : playable()) if (x != f) v.push_back(x);
	// (a fighter with nothing in a row of moves isn't offered for it: every playable one has some in each, since 0018's
	// probe found Kage's and Jeffry's down attacks, their pounces)
	if (r >= MV_MOVE && r < MV_POSE) v.erase(std::remove_if(v.begin() + 1, v.end(), [r](int x) { return x >= 0 && x < FIGHTERS && !*ROW_KEYS[x][r - MV_MOVE]; }), v.end());
	return v;
}
// a row's fighter (the fighter's own: f), and a row set to one (f's own: OWN)
int mv_value(const Look &l, int f, int r)
{
	switch (r) {
	case MV_STANCE: return l.stance == OWN ? f : l.stance % G.per_costume;
	case MV_POSE: return l.pose == OWN ? f : l.pose;
	case MV_VOICE: return l.voice == OWN ? f : l.voice;
	default: return l.row[r - MV_MOVE] == OWN ? f : l.row[r - MV_MOVE];
	}
}
void mv_set(Look &l, int f, int r, int v)
{
	const bool own = v == f;
	switch (r) {
	case MV_STANCE: l.stance = own ? OWN : int8_t(G.record_of(G.index_of(v), 0)); break;
	case MV_POSE: l.pose = own ? OWN : int8_t(v); break;
	case MV_VOICE: l.voice = own ? OWN : int8_t(v); break;
	default: l.row[r - MV_MOVE] = own ? OWN : int8_t(v); l.moves = MOVES_ROWS; break;
	}
}
// The preset: the stance and the eight kinds of moves, together (the win pose and the voice are a look's own choice).
// 0 the fighter's own, 1 on each other playable fighter's whole moveset ("All Pai's"), then the random mix; -1 a mix of
// the player's own
constexpr int PRESET_ROWS = MV_POSE;   // (the stance and the moves' rows)
Look random_mix_dealt;   // (the last random mix dealt: shown as Random mix while the rows are it)
std::vector<int> preset_fighters(int f) { std::vector<int> v; for (int x : playable()) if (x != f) v.push_back(x); return v; }
int presets(int f) { return int(preset_fighters(f).size()) + 2; }
int preset_of(const Look &l, int f)
{
	const int first = mv_value(l, f, 0);
	for (int r = 1; r < PRESET_ROWS; r++) if (mv_value(l, f, r) != first) goto mixed;
	if (first == f) return 0;
	{
		const std::vector<int> pf = preset_fighters(f);
		const auto it = std::find(pf.begin(), pf.end(), first);
		if (it != pf.end()) return 1 + int(it - pf.begin());
	}
mixed:
	for (int r = 0; r < PRESET_ROWS; r++) if (mv_value(l, f, r) != mv_value(random_mix_dealt, f, r)) return -1;
	return presets(f) - 1;
}
// A random mix: n fighters drawn (none twice; the fighter's own among them as likely as any), each row of the stance and
// the moves one of them, every one of them at least once
void random_mix(Look &l, int f, int n, uint32_t seed)
{
	std::mt19937 rng(seed);
	std::vector<int> p = playable();
	std::shuffle(p.begin(), p.end(), rng);
	n = std::clamp(n, 1, 3);
	int of[PRESET_ROWS];
	for (int r = 0; r < PRESET_ROWS; r++) of[r] = int(rng() % unsigned(n));
	for (int w = 0; w < n; w++) {
		if (std::count(of, of + PRESET_ROWS, w)) continue;
		for (;;) { const int r = int(rng() % PRESET_ROWS); if (std::count(of, of + PRESET_ROWS, of[r]) > 1) { of[r] = w; break; } }
	}
	for (int r = 0; r < PRESET_ROWS; r++) mv_set(l, f, r, p[size_t(of[r])]);
}
// (the preset's words: "Lau's own", "All Pai's", "Random mix" (the rows the last random one), "Your mix")
std::string preset_words(const Look &l, int f)
{
	const int p = preset_of(l, f);
	if (p == 0) return tr::fill(tr::CU_MV_OWN_OF, { { "fighter", SHORT[f] } });
	if (p > 0 && p < presets(f) - 1) return tr::fill(tr::CU_MV_ALL_OF, { { "fighter", SHORT[preset_fighters(f)[size_t(p - 1)]] } });
	return std::string(p > 0 ? tr::CU_MV_RANDOM : tr::CU_MV_MIX);
}
// (a row not exactly its fighter's own on a look: the game's code tests the fighter's number, ROW_INEXACT)
bool mv_inexact(int r, int who) { return r >= MV_MOVE && r < MV_POSE && who >= 0 && who < FIGHTERS && ROW_INEXACT[who][r - MV_MOVE]; }
// A row's inputs, shown (the fighter it comes from: their own); "" none known
std::string mv_keys(int r, int who)
{
	if (r < MV_MOVE || r >= MV_POSE || who < 0 || who >= FIGHTERS) return "";
	return ROW_KEYS[who][r - MV_MOVE];
}
// A row's move list's lines (listing: steer's)
constexpr int LIST_LINES = 11;
std::vector<const row_move *> row_list(int r, int who)
{
	std::vector<const row_move *> v;
	if (r < MV_MOVE || r >= MV_POSE) return v;
	for (const row_move &m : ROW_MOVES) if (m.fighter == who && m.row == r - MV_MOVE) v.push_back(&m);
	return v;
}
// A move's published name (customise_names.inc: StrategyWiki's VF2 lists, where one entry surely fits), "" none
#include "customise_names.inc"
const char *known_name(const row_move &m)
{
	for (const move_known &k : MOVE_NAMES)
		if (k.fighter == m.fighter && k.row == m.row && k.move == m.move && !strcmp(k.keys, m.keys)) return k.name;
	return "";
}
// A move's plain name: its kind, a reversal's or a counter's with the attack it answers
std::string move_kind_name(const row_move &m)
{
	static const tr::text KIND[] = { tr::CU_MK_PUNCH, tr::CU_MK_KICK, tr::CU_MK_LOW_PUNCH, tr::CU_MK_LOW_KICK, tr::CU_MK_THROW, tr::CU_MK_REVERSAL,
	                                  tr::CU_MK_COUNTER, tr::CU_MK_SPECIAL, tr::CU_MK_DASH, tr::CU_MK_JUMP_PUNCH, tr::CU_MK_JUMP_KICK,
	                                  tr::CU_MK_RISING_PUNCH, tr::CU_MK_RISING_KICK, tr::CU_MK_POUNCE, tr::CU_MK_DOWN_ATTACK };
	static const tr::text ATTACK[] = { tr::CU_ATK_HIGH_PUNCH, tr::CU_ATK_HIGH_PUNCH, tr::CU_ATK_MID_PUNCH, tr::CU_ATK_LOW_PUNCH, tr::CU_ATK_HIGH_KICK,
	                                    tr::CU_ATK_MID_KICK, tr::CU_ATK_LOW_KICK };
	return tr::fill(KIND[m.kind], { { "attack", std::string(ATTACK[m.attack]) } });
}
// The list's line: its published name, else its kind
std::string move_name(const row_move &m) { return *known_name(m) ? std::string(known_name(m)) : move_kind_name(m); }

// The same in the row's own column (16 letters of the mono font at most): whole inputs only, then "…" when some are left
// for the info bar, never one cut through
std::string mv_hint(int r, int who)
{
	const std::string all = mv_keys(r, who);
	auto letters = [](const std::string &t) { int n = 0; for (unsigned char ch : t) n += (ch & 0xc0) != 0x80; return n; };
	if (letters(all) <= 16) return all;
	std::string out;
	for (size_t at = 0; at < all.size();) {
		size_t sp = all.find(' ', at);
		if (sp == std::string::npos) sp = all.size();
		const std::string word = all.substr(at, sp - at);
		if (letters(out) + (out.empty() ? 0 : 1) + letters(word) > 14) break;
		out += (out.empty() ? "" : " ") + word;
		at = sp + 1;
	}
	return out + " \u2026";
}

#include "customise_slots.inc"

} // namespace

void test_clipboard(const std::string &text) { test_clip_on = true; test_clip = text; }
std::string test_clipboard() { return test_clip; }
int test_listing() { return listing; }
int test_picking() { return picking; }
int test_slot() { return sl_line; }
int test_pick_who() { return pk_who; }
int test_fighter() { return fighter(); }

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
	p2_prof = h.book.player[1] != h.book.player[0] ? h.book.player[1] : -1;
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
		default:   // (the moves: a row not the fighter's own)
			return t >= 1 && t <= MV_ROWS && mv_value(l, fighter(), t - 1) != fighter();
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
		default: break;   // (the moves: values turned, never tried on)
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
		if (sent_fighter == fighter() && sent_costume == shown_costume() && sent_side == shown_side() && sent == l) return;
		sent = l, sent_fighter = fighter(), sent_costume = shown_costume(), sent_side = shown_side();
		if (h.show) h.show(fighter(), shown_costume(), shown_side(), l);
	};
	// (the look as kept, nothing tried on; but in Moves, where nothing's tried on by resting, the row rested on goes on
	// being demonstrated: a row turned, the preset, Random, another fighter, the picture shows it with the new moves)
	auto show = [look, send] { if (cat != C_MOVES) hover = -1; send(look()); };
	auto put_on = [&h, look, with, send](int c, int t) {
		look() = with(look(), c, t);
		h.changed();
		send(look());
	};
	auto random = [&h, look, show, fit_of, profile] {
		static std::mt19937 rng{ std::random_device{}() };
		Look &l = look();
		const int f = fighter();
		// (Options' Random changes: everything, the looks only, the moves only; in the Moves category the moves only, whatever
		// the lock: anything done there changes the moves, never the look (the owner, 19 Nov: Random in Moves made Akira another)
		const int lock = cat == C_MOVES ? 2 : profile().random_lock;
		auto pick = [&] { return int8_t(rng() % 3 == 0 ? OWN : records()[rng() % unsigned(nrec())]); };
		// (each place the fighter's own a third of the time, else any of the cast's records, all as likely; the arms one
		// place, the legs one; tried again till the game takes it, 50 times, then the body their own)
		Look n = l;
		for (int tries = 0; tries < 50 && lock != 2; tries++) {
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
		// (the moves: their own a third of the time, else each row of the stance and the moves from one of one to three
		// fighters drawn (random_mix); the win pose and the voice their own a third of the time; the colours: as made a
		// third of the time, else a chip)
		if (lock != 1) {
			for (int r = 0; r < MV_ROWS; r++) mv_set(n, f, r, f);
			if (rng() % 3) {
				random_mix(n, f, 1 + int(rng() % 3), uint32_t(rng()));
				random_mix_dealt = n;
			}
			if (rng() % 3) mv_set(n, f, MV_POSE, playable()[rng() % unsigned(nplay())]);
			if (rng() % 3) mv_set(n, f, MV_VOICE, G.cast[rng() % unsigned(FIGHTERS)].number);
		}
		if (lock != 2) {
			n.skin = rng() % 3 == 0 ? 0 : looks::skin_chips()[rng() % 16];
			n.main = rng() % 3 == 0 ? 0 : looks::main_chips()[rng() % 16];
			n.outfit = OWN;
			n.detail = int16_t(rng() % 3 == 0 ? -1 : 8 * int(rng() % 16));
			n.hair = int16_t(rng() % 3 == 0 ? -1 : 8 * int(rng() % 16));
		}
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
		// (parts this fighter can't wear in the costume shown taken off, and said)
		const int dropped = drop_refused(l, f, shown_costume(), h.fit);
		profile().worn(f) = l;
		h.changed();
		show();
		const std::string pasted = tr::fill(tr::CU_CODE_PASTED, { { "fighter", NAMES[f] } });
		if (!dropped) h.menu.toast(pasted, 3);
		else h.menu.toast(pasted + " · " + (dropped == 1 ? std::string(tr::CU_PART_LEFT_OUT) : tr::fill(tr::CU_PARTS_LEFT_OUT, { { "n", std::to_string(dropped) } })), 5);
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
		// (VF4's five in its order: Rename, Copy to next look, Copy share code, Paste share code, Clear this look; then
		// VF2's own two, Random changes and Online look, as VF1's)
		o.items.push_back({ tr::CU_RENAME, tr::CU_RENAME_HELP, {}, {}, then(rename_look) });
		o.items.push_back({ tr::CU_COPY_NEXT, tr::CU_COPY_HELP, {}, {}, then(copy_next) });
		o.items.push_back({ tr::CU_SHARE, tr::CU_SHARE_HELP, {}, {}, then(share) });
		o.items.push_back({ tr::CU_PASTE, tr::CU_PASTE_HELP, {}, {}, then(paste) });
		o.items.push_back({ tr::CU_CLEAR, tr::CU_CLEAR_HELP, {}, {}, then(clear_look) });
		static const tr::text LOCK[3] = { tr::CU_LOCK_ALL, tr::CU_LOCK_LOOKS, tr::CU_LOCK_MOVES };
		o.items.push_back({ tr::CU_RANDOM_LOCK, tr::CU_RANDOM_LOCK_HELP, [profile] { return std::string(LOCK[std::min<int>(profile().random_lock, 2)]); },
		                    [&h, profile](int d) { profile().random_lock = uint8_t(wrap(profile().random_lock + d, 3)); h.changed(); },
		                    [&h, profile] { profile().random_lock = uint8_t(wrap(profile().random_lock + 1, 3)); h.changed(); } });
		o.items.push_back({ tr::CU_ONLINE, tr::CU_ONLINE_HELP,
		                    [profile] { const int f = profile().online_fighter(); return f < 0 ? std::string(tr::CU_ONLINE_NONE) : std::string(NAMES[f]); },
		                    [online](int d) { online(d); }, [online] { online(0); } });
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
		default:   // (the moves: the preset, every row of the stance and the moves the fighter's own; a row, that one)
			if (t == 0) for (int r = 0; r < PRESET_ROWS; r++) mv_set(l, fighter(), r, fighter());
			else if (t <= MV_ROWS) mv_set(l, fighter(), t - 1, fighter());
		}
		look() = looks::normalise(l);
		h.changed();
		send(look());
	};

	// The moves turned (Left / Right; A a step on, or another random mix): the preset (the fighter's own, another's whole
	// moveset, a random mix: the stance and every kind of move so), a row (its fighter: the playable cast, the voice
	// anyone's; a stance whose frame can't take the torso worn passed by)
	auto moves_turn = [&h, look, show, fit_of](int t, int d) {
		static std::mt19937 rng{ std::random_device{}() };
		Look &l = look();
		const int f = fighter();
		if (t == 0) {
			const int n = presets(f);
			int p = preset_of(l, f);
			if (d == 0 && p == n - 1) {}   // (A on a mix: another)
			else p = wrap((p < 0 ? 0 : p) + (d ? d : 1), n);
			for (int k = 0; k < n; k++, p = wrap(p + (d < 0 ? -1 : 1), n)) {
				Look x = l;
				if (p == n - 1) {
					random_mix(x, f, 1 + int(rng() % 3), uint32_t(rng()));
					if (fit_of(looks::normalise(x)).refused()) continue;
					random_mix_dealt = looks::normalise(x);
				}
				else {
					const int who = p == 0 ? f : preset_fighters(f)[size_t(p - 1)];
					for (int r = 0; r < PRESET_ROWS; r++) mv_set(x, f, r, who);
					if (fit_of(looks::normalise(x)).refused()) continue;
				}
				l = looks::normalise(x);
				break;
			}
		}
		else if (t >= 1 && t <= MV_ROWS) {
			const int r = t - 1;
			const std::vector<int> c = mv_choices(r, f);
			int i = int(std::find(c.begin(), c.end(), mv_value(l, f, r)) - c.begin());
			for (size_t k = 0; k < c.size(); k++) {
				i = wrap(i + (d ? d : 1), int(c.size()));
				Look x = l;
				mv_set(x, f, r, c[size_t(i)]);
				if (r == MV_STANCE && fit_of(looks::normalise(x)).refused()) continue;
				l = looks::normalise(x);
				break;
			}
		}
		else return;
		h.changed();
		show();
	};

	// (the Moves slots: a change saved and shown; Random in Moves deals the slots only, never the look: own a third of the
	// time, else from one of one to three fighters drawn who have that slot)
	slots_book = &h.book;
	auto slots_changed = [&h, look, send] {
		look() = looks::normalise(look());
		h.changed();
		send(look());
	};
	auto slots_random = [slots_changed, look] {
		static std::mt19937 rng{ std::random_device{}() };
		const int f = fighter();
		Look &l = look();
		for (int8_t &r : l.row) r = OWN;
		std::vector<int> p = playable();
		std::shuffle(p.begin(), p.end(), rng);
		p.resize(size_t(1 + rng() % 3));
		for (int s = 0; s < slot_count(); s++) {
			l.slot[s] = OWN;
			if (rng() % 3 == 0) continue;
			const int w = p[rng() % p.size()];
			if (w != f && !unit_of(w, s).empty()) l.slot[s] = int8_t(w);
		}
		slots_changed();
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
		p.items[TILE + t].activate = [&h, put_on, custom, guard, guard_why, moves_turn, t] {
			if (cat == C_COLOURS && t / ROW != R_OUTFIT && t % ROW > CHIPS) { custom(t / ROW); return; }
			// (the Moves as slots: a click on the Fill chip a step on, as Right; on a slot or a move of its picker, Enter's,
			// on_event's: the keys and the pad's own never come here, on_event takes them)
			if (cat == C_MOVES) { h.menu.press_after_click(t == 0 ? "Right" : "Return"); return; }
			if (cat == C_MOVES && listing >= 0) return;   // (a move of an open list: the picture shows it; nothing to put on)
			if (cat == C_MOVES && t >= 1 + MV_MOVE && t < 1 + MV_POSE) {   // (a row of moves: its move list, the first move shown)
				listing = t - 1, list_top = 0;
				h.menu.refresh();
				h.menu.select_row(TILE + 1);
				return;
			}
			if (cat == C_MOVES) { moves_turn(t, 0); h.menu.refresh(); return; }   // (the moves: a step on; on a random mix, another)
			if (const model2a::look_fit g = guard(cat, t); g.refused()) { h.menu.toast(guard_why(cat, t, g), 2); return; }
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
		if (listing >= 0 && !(i > TILE && i < TILE + TILES)) listing = -1;   // (the cursor out of the move list (the categories, the looks): the rows again)
		// (the Moves as slots: a slot or a move of the picker selected by the pointer is the one the panel follows, as the
		// keys' Up and Down make it)
		if (cat == C_MOVES && i > TILE && i < TILE + TILES) {
			if (picking < 0 && i - TILE - 1 < slot_count()) sl_line = i - TILE - 1;
			else if (picking >= 0 && i - TILE - 1 < int(pick_list(pk_who).size())) pk_line = i - TILE - 1;
		}
		h.menu.refresh();
	};
	// A click on what isn't a row (menu_page::on_action): a group's pill (its first slot, or its first move in the picker),
	// a slot of the picker's column (its picker)
	p.on_action = [&h](const std::string &act) {
		if (cat != C_MOVES) return;
		if (act.rfind("group:", 0) == 0) {
			const int g = atoi(act.c_str() + 6);
			if (picking < 0) {
				for (int i = 0; i < slot_count(); i++)
					if (slot_defs()[size_t(i)].group == g) {
						sl_top = std::min(i, std::max(0, slot_count() - SLOT_LINES));
						sl_line = i;
						h.menu.refresh();
						h.menu.select_row(TILE + 1 + i);
						return;
					}
			}
			else {
				const auto list = pick_list(pk_who);
				for (int i = 0; i < int(list.size()); i++)
					if (list[size_t(i)]->row == g) {
						pk_top = std::min(i, std::max(0, int(list.size()) - PICK_LINES));
						pk_line = i;
						h.menu.refresh();
						h.menu.select_row(TILE + 1 + i);
						return;
					}
			}
		}
		else if (act.rfind("slot:", 0) == 0 && picking >= 0) {   // (another slot's picker, as Esc then Enter on it)
			const int s = std::clamp(atoi(act.c_str() + 5), 0, slot_count() - 1);
			picking = sl_line = s;
			pk_who = slot_owner(fighter(), s);
			if (unit_of(pk_who, s).empty())
				for (int w : playable()) if (!unit_of(w, s).empty()) { pk_who = w; break; }
			const auto list = pick_list(pk_who);
			int at = 0;
			for (size_t i = 0; i < list.size(); i++) if (slot_of(*list[i]) == s) { at = int(i); break; }
			pk_line = at;
			pk_top = std::clamp(at - PICK_LINES / 2, 0, std::max(0, int(list.size()) - PICK_LINES));
			h.menu.refresh();
			h.menu.select_row(TILE + 1 + at);
		}
	};
	auto look_now = look;
	p.on_event = [&h, random, step_fighter, step_stage, remove, exists, share, paste, profile, moves_turn, look_now, slots_changed, slots_random](const SDL_Event &e) {
		// (the mouse in the Moves: the right button out of a slot's picker, as Esc (elsewhere the menu's: back); the wheel
		// over the slots or the picker's moves Up and Down, so the lines past those shown come into view)
		if (cat == C_MOVES && ((e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_RIGHT && picking >= 0) ||
		                       (e.type == SDL_EVENT_MOUSE_WHEEL && e.wheel.y != 0 && h.menu.selected() > TILE && h.menu.selected() < TILE + TILES))) {
			bool over_picture = false;
			if (e.type == SDL_EVENT_MOUSE_WHEEL) {
				float mx = 0, my = 0;
				SDL_GetMouseState(&mx, &my);
				SDL_Window *w = h.menu.window();
				int ww = 0, wh = 0, pw = 0, ph = 0;
				if (w && SDL_GetWindowSize(w, &ww, &wh) && SDL_GetWindowSizeInPixels(w, &pw, &ph) && ww > 0 && wh > 0) {
					const float sx = mx * pw / ww, sy = my * ph / wh;
					over_picture = sx >= cam_box.x && sx < cam_box.x + cam_box.w && sy >= cam_box.y && sy < cam_box.y + cam_box.h;
				}
			}
			if (!over_picture) {
				SDL_Event k{};
				k.type = SDL_EVENT_KEY_DOWN;
				k.key.key = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? SDLK_ESCAPE : e.wheel.y > 0 ? SDLK_UP : SDLK_DOWN;
				k.key.scancode = SDL_GetScancodeFromKey(k.key.key, nullptr);
				k.key.down = true;
				for (int n = std::max(1, int(std::fabs(e.type == SDL_EVENT_MOUSE_WHEEL ? e.wheel.y : 1))); n > 0; n--) h.menu.handle_event(k);
				return true;
			}
		}
		{
			const int sel = h.menu.selected();
			const bool on_cat = sel >= CAT && sel < CAT + CATS;
			int across = 0;
			if (e.type == SDL_EVENT_KEY_DOWN && (e.key.key == SDLK_LEFT || e.key.key == SDLK_RIGHT)) across = e.key.key == SDLK_LEFT ? -1 : 1;
			if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && (e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_LEFT || e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT))
				across = e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_LEFT ? -1 : 1;
			// (the prototype's Moves: the slots, and a slot's picker; docs/MOVES-UI-PROPOSAL.md)
			if (cat == C_MOVES && (on_cat || (sel >= TILE && sel < TILE + TILES))) {
				auto key = [&e](SDL_Keycode k) { return e.type == SDL_EVENT_KEY_DOWN && e.key.key == k && !(e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)); };
				auto btn = [&e](int b) { return e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == b; };
				const int along = key(SDLK_UP) || btn(SDL_GAMEPAD_BUTTON_DPAD_UP) ? -1 : key(SDLK_DOWN) || btn(SDL_GAMEPAD_BUTTON_DPAD_DOWN) ? 1 : 0;
				const bool enter = key(SDLK_RETURN) || key(SDLK_KP_ENTER) || btn(SDL_GAMEPAD_BUTTON_SOUTH);
				const bool back = key(SDLK_ESCAPE) || key(SDLK_BACKSPACE) || btn(SDL_GAMEPAD_BUTTON_EAST);
				const bool del = key(SDLK_DELETE) || btn(SDL_GAMEPAD_BUTTON_WEST);
				const bool rnd = (key(SDLK_R) && !e.key.repeat) || btn(SDL_GAMEPAD_BUTTON_NORTH);
				int group = key(SDLK_Z) ? -1 : key(SDLK_C) ? 1 : 0;
				if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) {
					static bool pulled[2];
					const int k = e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
					if (e.gaxis.value > 16000 && !pulled[k]) group = k ? 1 : -1;
					pulled[k] = e.gaxis.value > 8000;
				}
				const int f = fighter(), n = slot_count();
				auto go_slot = [&h, n](int i) {
					sl_line = std::clamp(i, 0, n - 1);
					if (sl_line < sl_top) sl_top = sl_line;
					if (sl_line >= sl_top + SLOT_LINES) sl_top = sl_line - SLOT_LINES + 1;
					h.menu.refresh();
					h.menu.select_row(TILE + 1 + sl_line);
				};
				auto go_pick = [&h](int i) {
					const int m = int(pick_list(pk_who).size());
					pk_line = std::clamp(i, 0, std::max(m - 1, 0));
					if (pk_line < pk_top) pk_top = pk_line;
					if (pk_line >= pk_top + PICK_LINES) pk_top = pk_line - PICK_LINES + 1;
					h.menu.refresh();
					h.menu.select_row(TILE + 1 + pk_line);
				};
				auto first_fit = [](int who) {
					const auto l = pick_list(who);
					for (size_t i = 0; i < l.size(); i++) if (slot_of(*l[i]) == picking) return int(i);
					return 0;
				};
				if (on_cat) {
					if (across > 0) { picking = -1; go_slot(sl_line); return true; }
					if (rnd) { slots_random(); h.menu.refresh(); return true; }
				}
				else if (picking < 0 && sel == TILE) {   // (the Fill chip in the head: Left / Right a fighter's moves in every slot they have)
					if (across) {
						Look &lw = look_now();
						std::vector<int> c{ f };
						for (int x : playable()) if (x != f) c.push_back(x);
						const int at = filled_from(lw, f);
						const int i = at < 0 ? (across > 0 ? -1 : 0) : int(std::find(c.begin(), c.end(), at) - c.begin());
						fill_from(lw, f, c[size_t(wrap(i + across, int(c.size())))]);
						slots_changed();
						h.menu.refresh();
						return true;
					}
					if (along > 0) { go_slot(sl_line); return true; }
					if (along < 0 || back) { h.menu.select_row(CAT + cat); return true; }
					if (rnd) { slots_random(); h.menu.refresh(); return true; }
					if (enter || del) { if (del) { fill_from(look_now(), f, f); slots_changed(); h.menu.refresh(); } return true; }
				}
				else if (picking < 0) {
					if (along < 0 && sl_line == 0) { h.menu.refresh(); h.menu.select_row(TILE); return true; }
					if (along) { go_slot(sl_line + along); return true; }
					if (group) {
						const int g = slot_defs()[size_t(sl_line)].group;
						int i = sl_line;
						if (group > 0) { while (i < n - 1 && slot_defs()[size_t(i)].group == g) i++; }
						else {
							while (i > 0 && slot_defs()[size_t(i - 1)].group == g) i--;
							if (i > 0) { i--; const int g2 = slot_defs()[size_t(i)].group; while (i > 0 && slot_defs()[size_t(i - 1)].group == g2) i--; }
						}
						sl_top = i;
						go_slot(i);
						return true;
					}
					if (across < 0 || back) { h.menu.select_row(CAT + cat); return true; }
					if (across > 0) return true;
					if (enter) {
						picking = sl_line;
						pk_who = slot_owner(f, picking);
						if (unit_of(pk_who, picking).empty())
							for (int w : playable()) if (!unit_of(w, picking).empty()) { pk_who = w; break; }
						pk_top = 0;
						go_pick(first_fit(pk_who));
						return true;
					}
					if (del) { look_now().slot[sl_line] = OWN; slots_changed(); h.menu.refresh(); return true; }
					if (rnd) { slots_random(); h.menu.refresh(); return true; }
				}
				else {
					const auto list = pick_list(pk_who);
					if (along) { go_pick(pk_line + along); return true; }
					if (across) {
						const std::vector<int> &pl = playable();
						const int i = int(std::find(pl.begin(), pl.end(), pk_who) - pl.begin());
						pk_who = pl[size_t(wrap(i + across, int(pl.size())))];
						pk_top = 0;
						go_pick(first_fit(pk_who));
						return true;
					}
					if (group && !list.empty()) {
						int i = pk_line;
						const int g = list[size_t(i)]->row;
						if (group > 0) { while (i < int(list.size()) - 1 && list[size_t(i)]->row == g) i++; }
						else {
							while (i > 0 && list[size_t(i - 1)]->row == g) i--;
							if (i > 0) { i--; const int g2 = list[size_t(i)]->row; while (i > 0 && list[size_t(i - 1)]->row == g2) i--; }
						}
						pk_top = i;
						go_pick(i);
						return true;
					}
					if (back) { const int s = picking; picking = -1; go_slot(s); return true; }
					if (enter && pk_line < int(list.size())) {
						const row_move &m = *list[size_t(pk_line)];
						if (slot_of(m) == picking) {
							Look &lw = look_now();
							lw.slot[picking] = OWN;
							if (slot_owner(f, picking) != m.fighter) lw.slot[picking] = int8_t(m.fighter);
							slots_changed();
							const int s = picking;
							picking = -1;
							go_slot(s);
						}
						return true;
					}
					if (del) return true;
					if (rnd) { slots_random(); h.menu.refresh(); return true; }
				}
			}
			// (a row's move list open: Up / Down its moves, Left / Right the row from another fighter, B / Esc back to the
			// row, Delete the row the fighter's own again; the rest (Random, the camera, Q / E, codes) as ever)
			if (cat == C_MOVES && listing >= 0) {
				const bool back = (e.type == SDL_EVENT_KEY_DOWN && (e.key.key == SDLK_ESCAPE || e.key.key == SDLK_BACKSPACE)) ||
				                  (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == SDL_GAMEPAD_BUTTON_EAST);
				int along = 0;
				if (e.type == SDL_EVENT_KEY_DOWN && (e.key.key == SDLK_UP || e.key.key == SDLK_DOWN)) along = e.key.key == SDLK_UP ? -1 : 1;
				if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && (e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_UP || e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_DOWN))
					along = e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_UP ? -1 : 1;
				const int n = int(row_list(listing, mv_value(look_now(), fighter(), listing)).size());
				const int at = std::clamp(sel - TILE - 1, 0, std::max(n - 1, 0));
				auto go = [&h](int i) {   // (the line i selected, the lines shown moved to keep it in view)
					if (i < list_top) list_top = i;
					if (i >= list_top + LIST_LINES) list_top = i - LIST_LINES + 1;
					h.menu.refresh();
					h.menu.select_row(TILE + 1 + i);
				};
				if (back) {
					const int row = listing;
					listing = -1;
					h.menu.refresh();
					h.menu.select_row(TILE + 1 + row);
					return true;
				}
				if (along) { go(std::clamp(at + along, 0, std::max(n - 1, 0))); return true; }
				// (the groups, the pills over the list: Z / C, LT / RT; LB / RB (Q / E) stay the fighter's, Left / Right the
				// row's fighter)
				int group = 0;
				if (e.type == SDL_EVENT_KEY_DOWN && !(e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) && (e.key.key == SDLK_Z || e.key.key == SDLK_C))
					group = e.key.key == SDLK_Z ? -1 : 1;
				if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) {
					static bool pulled[2];
					const int k = e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
					if (e.gaxis.value > 16000 && !pulled[k]) group = k ? 1 : -1;
					pulled[k] = e.gaxis.value > 8000;
					if (!group) return true;
				}
				if (group) {
					for (int r = listing, k = 0; k < MV_POSE - MV_MOVE; k++) {
						r = MV_MOVE + wrap(r - MV_MOVE + group, MV_POSE - MV_MOVE);
						if (!row_list(r, mv_value(look_now(), fighter(), r)).empty()) { listing = r; break; }
					}
					list_top = 0;
					go(0);
					return true;
				}
				if (across) {
					moves_turn(1 + listing, across);
					const int n2 = int(row_list(listing, mv_value(look_now(), fighter(), listing)).size());
					list_top = 0;
					go(std::clamp(at, 0, std::max(n2 - 1, 0)));
					return true;
				}
				if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_DELETE) { remove(1 + listing); list_top = 0; go(0); return true; }
			}
			// (the moves' rows and preset: Left / Right turn them)
			if (cat == C_MOVES && across && sel >= TILE && sel < TILE + TILES && exists(cat, sel - TILE)) {
				moves_turn(sel - TILE, across);
				h.menu.refresh();
				return true;
			}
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
			// (the moves: the preset in the panel's head, the rows under it, Up and Down between them, none past the last)
			if (cat == C_MOVES && along > 0 && sel == TILE + int(MV_ROWS)) return true;
			// (the first row: Up to the preset, not the costume above; and Up from the preset back to the category shown:
			// Left and Right turn the rows, so Left can't; VF1's)
			if (cat == C_MOVES && along < 0 && sel == TILE + 1) { h.menu.select_row(TILE); return true; }
			if (cat == C_MOVES && along < 0 && sel == TILE) { h.menu.select_row(CAT + cat); return true; }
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
			// (not on a row over the picture, the stage's: a click there is the row's)
			if (e.button.button == SDL_BUTTON_LEFT && in_box(e.button.x, e.button.y) && !h.menu.over_row()) { dragging = true; return true; }
			break;
		case SDL_EVENT_MOUSE_BUTTON_UP:
			if (dragging) { dragging = false; return true; }
			break;
		case SDL_EVENT_MOUSE_MOTION:
			if (dragging) {
				steered();
				cam.yaw += e.motion.xrel * 0.4f;
				cam.height -= e.motion.yrel * 0.003f;   // (dragged up: the picture goes up with the hand)
				cam.clamp();
				return true;
			}
			break;
		case SDL_EVENT_MOUSE_WHEEL: {
			float mx = 0, my = 0;
			SDL_GetMouseState(&mx, &my);
			if (in_box(mx, my)) { steered(); cam.dist -= e.wheel.y * 0.25f; cam.clamp(); return true; }
			break;
		}
		case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP: {
			// (W/A/S/D as VF4's: A and D turn as J and L, W and S zoom as I and K; each its own flag, so letting go of
			// one of a pair still held by the other key keeps the camera moving)
			const SDL_Scancode sc = e.key.scancode;
			bool *k = sc == SDL_SCANCODE_J ? &held_j : sc == SDL_SCANCODE_L ? &held_l
			        : sc == SDL_SCANCODE_I ? &held_i : sc == SDL_SCANCODE_K ? &held_k
			        : sc == SDL_SCANCODE_U ? &held_u : sc == SDL_SCANCODE_M ? &held_m
			        : sc == SDL_SCANCODE_A ? &held_a : sc == SDL_SCANCODE_D ? &held_d
			        : sc == SDL_SCANCODE_W ? &held_w : sc == SDL_SCANCODE_S ? &held_s : nullptr;
			if (k) { *k = e.type == SDL_EVENT_KEY_DOWN; return true; }
			break;
		}
		case SDL_EVENT_WINDOW_FOCUS_LOST:   // (a key let go in another window never comes here: none held now)
			held_j = held_l = held_i = held_k = held_u = held_m = held_a = held_d = held_w = held_s = false;
			dragging = false;
			return false;
		default: break;
		}
		if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
			switch (e.gbutton.button) {
			case SDL_GAMEPAD_BUTTON_RIGHT_STICK: ease_to(framing(cat, fighter()), true); return true;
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
			case SDLK_HOME: ease_to(framing(cat, fighter()), true); return true;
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
		if (now - hover_since >= SETTLE_NS && cat == C_MOVES) {
			// (the prototype's Moves: a slot rested on shows its move as worn; a move of the picker is tried on: its
			// group from its fighter, under the hood, the move demonstrated)
			Look l = look();
			const row_move *m = nullptr;
			if (picking >= 0) {
				const auto list = pick_list(pk_who);
				if (pk_line < int(list.size())) m = list[size_t(pk_line)];
				if (m && slot_of(*m) >= 0) { l.slot[slot_of(*m)] = int8_t(m->fighter); l = looks::normalise(l); }
			}
			else if (hover >= 1) {
				const auto u = unit_of(slot_owner(fighter(), sl_line), sl_line);
				if (!u.empty()) m = u[0];
			}
			send(l);
			// (a strike's walk in shortened: the opponent isn't drawn for it, and the move comes sooner)
			std::string script = m && m->demo_ok && hover >= 1 ? std::string(m->demo) : std::string();
			if (m && !m->opponent && script.rfind("walk:150 ", 0) == 0) script.replace(0, 8, "walk:24");
			if (h.demo) h.demo(script, m && m->opponent);
		}
		else if (now - hover_since >= SETTLE_NS) {
			const bool typed = cat == C_COLOURS && hover >= 0 && hover / ROW != R_OUTFIT && hover % ROW > CHIPS;
			send(hover >= 0 && exists(cat, hover) && !typed && !guard(cat, hover).refused() ? with(look(), cat, hover) : look());
			// (a moves row rested on: the picture demonstrates it, the look as worn; else the showroom)
			std::string script;
			bool opponent = false;
			if (cat == C_MOVES && listing >= 0) {   // (a move of a row's list: that move, the opponent as it needs; none: the showroom)
				const std::vector<const row_move *> ms = row_list(listing, mv_value(look(), fighter(), listing));
				if (hover >= 1 && hover <= int(ms.size()) && ms[size_t(hover - 1)]->demo_ok) {
					script = ms[size_t(hover - 1)]->demo;
					opponent = ms[size_t(hover - 1)]->opponent;
				}
			}
			else if (cat == C_MOVES && hover >= 1 && hover <= MV_ROWS) {
				const int r = hover - 1, who = mv_value(look(), fighter(), r);
				if (r == MV_STANCE) script = "f:50 w:10 b:40";
				else if (r >= MV_MOVE && r < MV_POSE && who >= 0 && who < FIGHTERS) script = ROW_DEMO[who][r - MV_MOVE];
				opponent = r == int(MV_MOVE) + int(fighter_look::ROW_THROWS) || r == int(MV_MOVE) + int(fighter_look::ROW_DOWN) || r == int(MV_MOVE) + int(fighter_look::ROW_GETUP);
			}
			if (h.demo) h.demo(script, opponent);
		}
		const float dt = cam_last && now > cam_last ? (h.paced_dt > 0 ? h.paced_dt : std::min(0.1f, float(now - cam_last) / 1e9f)) : 0;
		if (h.shown) shown = h.shown();
		if (h.middle) middle = h.middle();
		// (a new category or fighter: its view; the box's measures changed while at a view (or on the way): worked out again)
		if (cat != cam_cat || fighter() != cam_fighter ||
		    ((std::fabs(shown - cam_shown) > 0.005f || std::fabs(middle - cam_middle) > 0.005f) && (easing || !(cam != cam_goal)))) {
			cam_cat = cat, cam_fighter = fighter(), cam_shown = shown, cam_middle = middle;
			ease_to(framing(cat, cam_fighter));
		}
		if (dt > 0) steer(dt);
		if (easing && dt > 0) {   // (most of the way in 0.25 s: 1 - e^-12t; the yaw the short way round)
			const float k = 1 - std::exp(-12 * dt);
			const float turn = std::fmod(std::fmod(cam_goal.yaw - cam.yaw, 360.0f) + 540.0f, 360.0f) - 180;
			cam.yaw += turn * k;
			cam.dist += (cam_goal.dist - cam.dist) * k;
			cam.height += (cam_goal.height - cam.height) * k;
			if (std::fabs(turn) < 0.2f && std::fabs(cam_goal.dist - cam.dist) < 0.002f && std::fabs(cam_goal.height - cam.height) < 0.002f)
				cam = cam_goal, easing = easing_reset = false;
			cam.clamp();
		}
		cam_last = now;
		cam_box = box;
		if (cam != cam_sent && h.camera) { h.camera(cam.yaw, cam.dist, cam.height); cam_sent = cam; }
		if (h.picture) h.picture(r, box);
	};

	p.timed_note = true;   // (its toasts for their 2-5 s, as VF4's (and VF1 Recomp's), not up till the menu closes)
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
			r += "<div class=\"cu-stage\">" + key_box(pad ? "View" : "Tab") + "<div class=\"cu-label\">" + E(tr::CU_STAGE) + "</div>";
			r += "<div " + menu_row(STAGE, sel, "cu-tab stage") + "><span class=\"tri back\"></span>" + E(h.stage_name ? h.stage_name(it == h.stages.end() ? -1 : h.stage) : std::string(tr::CU_STAGE)) + "<span class=\"tri\"></span></div></div>";
		}
		r += "<div class=\"cu-camhints\">" + (pad ? hint("RS", tr::HINT_ROTATE) + (cat == C_MOVES && listing >= 0 ? std::string() : hint("LT/RT", tr::HINT_ZOOM)) + hint("R3", tr::HINT_RESET)
		                                       : hint("A/D", tr::HINT_ROTATE, false) + hint("W/S", tr::HINT_ZOOM, false) + hint("U/M", tr::HINT_PAN, false) + hint("Home", tr::HINT_RESET)) + "</div>";
		r += "<div class=\"cu-title\">" + E(tr::G_CUSTOMISE) + "</div>";
		// the fighter: LB, an arrow, the name, an arrow, RB
		r += "<div class=\"cu-fighter\">";
		r += key_box(pad ? "LB" : "Q");
		r += "<div " + menu_row(PREV, sel, "cu-arrow back") + "></div>";
		r += "<div class=\"cu-name\">" + E(NAMES[f]) + "</div>";
		r += "<div " + menu_row(NEXT, sel, "cu-arrow") + "></div>";
		r += key_box(pad ? "RB" : "E");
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
		r += "<div " + menu_row(TYPE_A, sel, "cu-tab" + std::string(shown_tab() == 0 ? " on" : "")) + ">" + E(tr::CU_TYPE_A) + "</div>";
		r += "<div " + menu_row(TYPE_B, sel, "cu-tab" + std::string(shown_tab() == 1 ? " on" : "") + (one_costume ? " locked" : "")) + ">" + E(tr::CU_TYPE_B) + "</div>";
		r += "</div>";
		// the categories, each with how many it has
		auto count_of = [](int c) { return c == C_COLOURS ? COLOUR_ROWS : c == C_LOWER ? nrec() : c == C_MOVES ? MV_ROWS : list_size(c) - 1; };
		if (!(cat == C_MOVES && picking >= 0)) {   // (a slot open: the slots take the categories' place)
		r += "<div class=\"cu-cats\">";
		for (int c = 0; c < CATS; c++)
			r += "<div " + menu_row(CAT + c, sel, "cu-cat" + std::string(c == cat ? " on" : "")) + "><div class=\"cu-catname\">" + E(CAT_NAME[c]) +
			     "</div><div class=\"cu-count\">" + std::to_string(count_of(c)) + "</div></div>";
		r += "</div>";
		}
		// the panel: the category's name (and its tabs, or its size), then its list or chips
		const int ti = c_tab_index();
		auto row_name = [](int c, int t) -> std::string {
			if (t == 0) return tr::CU_OWN;
			if (c == C_LOWER && t == fit_row()) return tr::CU_FIT;
			if (c == C_HEAD || is_body(c)) return rec_name(records()[size_t(t - 1)]);
			return SHORT[t - 1];
		};
		if (cat == C_MOVES) {
			// (Moves as slots, docs/MOVES-UI-PROPOSAL.md in the private repo: the moveset an input in a situation a slot; a slot
			// open: the slots in a column on the left, the fighter's whole move list beside it)
			const auto &defs = slot_defs();
			const int n = slot_count();
			auto slot_line = [&](int i, bool compact) {
				const SlotDef &d = defs[size_t(i)];
				const int who = slot_owner(f, i);
				const auto u = unit_of(who, i);
				const bool set = who != f, empty = u.empty();
				std::string c = "cu-mrow cu-sline" + std::string(set ? " set" : "") + (empty ? " empty" : "") + (i == picking ? " open" : "") + (compact ? " compact" : "");
				std::string in = "<div class=\"cu-slkeys\">" + E(d.keys) + (d.sit ? "<span class=\"cu-slsit\">" + E(sit_words(d.sit)) + "</span>" : std::string()) + "</div>";
				if (!compact) in += "<div class=\"cu-slname\">" + (empty ? std::string("–") : E(label(*u[0]))) + "</div>";
				in += "<div class=\"cu-slwho\">" + (empty ? std::string() : E(SHORT[who])) + "</div>";
				return std::make_pair(c, in);
			};
			// (the groups as pills, the open one lit, as many as fit round it (VF1's 0022): each clicked goes to its group, the
			// arrows past them to the next group not shown; Z and C (LT and RT) either side, the keys that step them, each
			// clicked as that key)
			auto pills = [&](int lit, const std::vector<int> &groups, float room) {
				auto pill_w = [](const std::string &t) {
					float w = 24;
					for (size_t i = 0; i < t.size(); i++) {
						const uint8_t ch = uint8_t(t[i]);
						if ((ch & 0xc0) == 0x80) continue;
						w += ch >= 0xe3 ? 15.0f : 6.2f;   // (a CJK letter: 13.5 cut the picker's C key in Japanese)
					}
					return w;
				};
				const int ng = int(groups.size());
				const int at = std::max(0, int(std::find(groups.begin(), groups.end(), lit) - groups.begin()));
				auto gw = [&](int k) { return pill_w(MV_NAME[MV_MOVE + groups[size_t(k)]]); };
				const float ROOM = room;   // (the strip's width less the two keys' boxes and the arrows)
				int from = std::min(at, ng), to = std::min(at + 1, ng);
				float used = ng ? gw(at) : 0;
				if (from > 0 && used + gw(from - 1) <= ROOM) used += gw(--from);
				while (to < ng && to - from < 4 && used + gw(to) <= ROOM) used += gw(to++);
				while (from > 0 && to - from < 4 && used + gw(from - 1) <= ROOM) used += gw(--from);
				std::string q = "<div class=\"cu-pills\">" + key_box(pad ? "LT" : "Z", "key cu-pillkey");
				if (from > 0) q += "<span class=\"tri back cu-pillmore click\" data-act=\"group:" + std::to_string(groups[size_t(from - 1)]) + "\"></span>";
				for (int k = from; k < to; k++)
					q += "<span class=\"cu-pill click" + std::string(groups[size_t(k)] == lit ? " on" : "") + "\" data-act=\"group:" + std::to_string(groups[size_t(k)]) + "\">" +
					     E(MV_NAME[MV_MOVE + groups[size_t(k)]]) + "</span>";
				if (to < ng) q += "<span class=\"tri cu-pillmore click\" data-act=\"group:" + std::to_string(groups[size_t(to)]) + "\"></span>";
				return q + key_box(pad ? "RT" : "C", "key cu-pillkey") + "</div>";
			};
			std::vector<int> sgroups;
			for (const SlotDef &d : SLOT_DEFS) if (std::find(sgroups.begin(), sgroups.end(), d.group) == sgroups.end()) sgroups.push_back(d.group);
			int own = 0, chosen = 0;
			for (int i = 0; i < n; i++) { own += !unit_of(f, i).empty(); chosen += look().slot[i] != OWN; }
			if (picking < 0) {
				const int fw = filled_from(look(), f);
				r += "<div class=\"cu-panel\"><div class=\"cu-head\"><div class=\"cu-headname\">" + E(tr::CU_MV_YOURS) + "</div>";
				r += "<div class=\"cu-headtabs\"><span class=\"cu-fillab\">" + E(tr::CU_SL_FILL) + "</span><div " + menu_row(TILE, sel, "cu-tab mvval preset") +
				     "><span class=\"tri back\" data-key=\"Left\"></span>" + E(fw < 0 ? std::string(tr::CU_MV_MIX) : fw == f ? tr::fill(tr::CU_MV_OWN_OF, { { "fighter", SHORT[f] } }) : std::string(SHORT[fw])) +
				     "<span class=\"tri\" data-key=\"Right\"></span></div></div></div>";
				r += pills(defs[size_t(sl_line)].group, sgroups, 270) + "<div class=\"cu-mv\">";   // (the slots' panel: 384dp, its strip 340dp)
				for (int i = sl_top; i < n && i < sl_top + SLOT_LINES; i++) {
					const auto [c, in] = slot_line(i, false);
					r += "<div " + menu_row(TILE + 1 + i, sel, c) + ">" + in + "</div>";
				}
				if (sl_top + SLOT_LINES < n) r += "<div class=\"cu-mlmore\">…</div>";
				r += "</div></div>";
			}
			else {
				r += "<div class=\"cu-slotcol\"><div class=\"cu-head\"><div class=\"cu-headname\">" + E(tr::CU_MV_YOURS) + "</div></div>";
				const int top = std::clamp(picking - 5, 0, std::max(0, n - 13));
				for (int i = top; i < n && i < top + 13; i++) {
					const auto [c, in] = slot_line(i, true);
					r += "<div class=\"" + c + " click\" data-act=\"slot:" + std::to_string(i) + "\">" + in + "</div>";
				}
				r += "</div>";
				const SlotDef &d = defs[size_t(picking)];
				const auto list = pick_list(pk_who);
				int fits = 0;
				for (const row_move *m : list) fits += slot_of(*m) == picking;
				r += "<div class=\"cu-panel pick\"><div class=\"cu-head\"><div class=\"cu-headname\">" + E(tr::CU_SL_FOR) + "<span class=\"cu-forkeys\">" + E(d.keys) + "</span>" +
				     (d.sit ? "<span class=\"cu-forsit\">" + E(sit_words(d.sit)) + "</span>" : std::string()) + "</div></div>";
				std::vector<int> pgroups;
				for (const row_move *m : list) if (std::find(pgroups.begin(), pgroups.end(), int(m->row)) == pgroups.end()) pgroups.push_back(m->row);
				r += pills(list.empty() ? 0 : int(list[size_t(std::min(pk_line, int(list.size()) - 1))]->row), pgroups, 215);   // (the picker's: 84dp narrower; its C key was cut in Spanish and Japanese at 270)
				r += "<div class=\"cu-mlwho\"><span class=\"cu-mllab\">" + E(tr::CU_SL_MOVES_OF) + "</span><span class=\"bigtri back click\" data-key=\"Left\"></span><span class=\"cu-mlchip click" +
				     std::string(pk_who != f ? " set" : "") + "\" data-key=\"Right\">" + E(SHORT[pk_who]) + "<span class=\"drop\"></span></span><span class=\"bigtri click\" data-key=\"Right\"></span>" +
				     "<span class=\"cu-fits" + std::string(fits ? "" : " none") + "\">" + E(fits > 1 ? tr::fill(tr::CU_SL_FITS_N, { { "n", std::to_string(fits) } }) : std::string(fits ? tr::CU_SL_FITS_ONE : tr::CU_SL_NONE_FIT)) + "</span></div>";
				const row_move *cur = pk_line < int(list.size()) ? list[size_t(pk_line)] : nullptr;
				for (int i = pk_top; i < int(list.size()) && i < pk_top + PICK_LINES; i++) {
					const row_move &m = *list[size_t(i)];
					const bool fit = slot_of(m) == picking;
					const bool in = fit && slot_owner(f, picking) == m.fighter;
					const bool comes = cur && i != pk_line && cur->fighter == m.fighter && slot_of(*cur) >= 0 && slot_of(*cur) == slot_of(m);
					r += "<div " + menu_row(TILE + 1 + i, sel, "cu-mrow cu-mline cu-pline" + std::string(fit ? " fits" : " nofit") + (comes ? " comes" : "") + (m.demo_ok ? "" : " nodemo")) +
					     "><div class=\"cu-mlkeys\">" + (*m.keys ? E(m.keys) : std::string("–")) + "</div><div class=\"cu-mlname\">" + E(label(m)) + "</div>";
					if (in) r += "<div class=\"cu-ptag on\">" + E(tr::CU_ON) + "</div>";
					else if (fit) r += "<div class=\"cu-ptag\">" + E(tr::CU_SL_TAG_FITS) + "</div>";
					else if (comes) r += "<div class=\"cu-ptag comes\">" + E(tr::CU_SL_COMES_TAG) + "</div>";
					r += "</div>";
				}
				if (pk_top + PICK_LINES < int(list.size())) r += "<div class=\"cu-mlmore\">…</div>";
				r += "</div>";
			}
		} else {
		r += "<div class=\"cu-panel\"><div class=\"cu-head\"><div class=\"cu-headname\">" + E(CAT_NAME[cat]) + "</div>";
		if (has_tabs(cat)) {
			r += "<div class=\"cu-headtabs\">";
			for (int k = 0; k < tabs_of(cat); k++)
				r += "<div " + menu_row(TAB + k, sel, "cu-tab ptab" + std::string(k == tab[ti] ? " on" : "")) + ">" + E(TAB_NAME[ti][k]) + "</div>";
			r += "</div>";
		}
		else if (cat == C_MOVES)   // (the preset: Left / Right)
			r += "<div class=\"cu-headtabs\"><div " + menu_row(TILE, sel, "cu-tab mvval preset") + "><span class=\"tri back\"></span>" + E(preset_words(look(), f)) +
			     "<span class=\"tri\"></span></div></div>";
		else r += "<div class=\"cu-headcount\">" + std::to_string(count_of(cat)) + "</div>";
		r += "</div>";

		if (cat == C_MOVES && listing >= 0) {
			// a row's move list: the row and its fighter in the head, then a line a move: its input (grey), its plain name
			// (dimmed, "no demo", when the picture can't show it)
			const Look &lm = look();
			const int who = mv_value(lm, f, listing);
			const std::vector<const row_move *> ms = row_list(listing, who);
			// (the groups as pills, the open one lit (VF4's selected yellow), four at a time round it: Z / C, LT / RT; then the
			// row's fighter as a choice: Left / Right)
			std::vector<int> groups;
			for (int g = MV_MOVE; g < MV_POSE; g++) if (!row_list(g, mv_value(lm, f, g)).empty()) groups.push_back(g);
			const int at = int(std::find(groups.begin(), groups.end(), listing) - groups.begin());
			// (as many as fit, four at most, the open one always whole (VF1 Recomp's 0022): each pill's width reckoned from
			// its letters (13dp bold: a CJK or Hangul letter ~13.5dp, others ~6.2dp, padding and gap 24dp), the one before
			// the open one first, then those after, then the rest before; the strip 340dp)
			auto pill_w = [](const std::string &t) {
				float w = 24;
				for (size_t i = 0; i < t.size(); i++) {
					const uint8_t c = uint8_t(t[i]);
					if ((c & 0xc0) == 0x80) continue;
					w += c >= 0xe3 ? 13.5f : 6.2f;
				}
				return w;
			};
			auto gw = [&](int k) { return pill_w(MV_NAME[groups[size_t(k)]]); };
			const int ng = int(groups.size());
			int from = at, to = at + 1;
			float used = pill_w(MV_NAME[listing]);
			if (from > 0 && used + gw(from - 1) <= 340) used += gw(--from);
			while (to < ng && to - from < 4 && used + gw(to) <= 340) used += gw(to++);
			while (from > 0 && to - from < 4 && used + gw(from - 1) <= 340) used += gw(--from);
			r += "<div class=\"cu-mv\"><div class=\"cu-pills\">" + std::string(from > 0 ? "<span class=\"tri back cu-pillmore\"></span>" : "");
			for (int k = from; k < to; k++)
				r += "<span class=\"cu-pill" + std::string(groups[size_t(k)] == listing ? " on" : "") + "\">" + E(MV_NAME[groups[size_t(k)]]) + "</span>";
			if (to < ng) r += "<span class=\"tri cu-pillmore\"></span>";
			r += "</div><div class=\"cu-mlwho\"><span class=\"cu-mllab\">" + E(tr::CU_MV_FIGHTER) + "</span><span class=\"bigtri back\"></span><span class=\"cu-mlchip" +
			     std::string(who != f ? " set" : "") + "\">" + E(SHORT[who]) + "<span class=\"drop\"></span></span><span class=\"bigtri\"></span></div>";
			for (int i = list_top; i < int(ms.size()) && i < list_top + LIST_LINES; i++) {
				const row_move &m = *ms[size_t(i)];
				r += "<div " + menu_row(TILE + 1 + i, sel, "cu-mrow cu-mline" + std::string(m.demo_ok ? "" : " nodemo")) + "><div class=\"cu-mlkeys\">" + E(m.keys) +
				     "</div><div class=\"cu-mlname\">" + E(label(m)) + "</div>";
				if (!m.demo_ok) r += "<div class=\"cu-mlno\">" + E(tr::CU_MV_NO_DEMO) + "</div>";
				r += "</div>";
			}
			if (list_top + LIST_LINES < int(ms.size())) r += "<div class=\"cu-mlmore\">…</div>";
			r += "</div>";
		}
		else if (cat == C_MOVES) {
			// the moveset: a row each, its name, its inputs (grey), its fighter between arrows (yellow: not the fighter's own)
			const Look &lm = look();
			r += "<div class=\"cu-mv\"><div class=\"cu-mvhead\">" + E(tr::CU_MV_YOURS) + "</div>";
			for (int k = 0; k < MV_ROWS; k++) {
				const int who = mv_value(lm, f, k);
				r += "<div " + menu_row(TILE + 1 + k, sel, "cu-mrow" + std::string(who != f ? " set" : "") + (mv_inexact(k, who) && who != f ? " inexact" : "")) + "><div class=\"cu-mrname\">" + E(MV_NAME[k]) + "</div>";
				r += "<div class=\"cu-mrkeys\">" + E(mv_hint(k, who)) + "</div>";
				r += "<div class=\"cu-mrsrc\"><span class=\"tri back\"></span>" + E(SHORT[who]) + "<span class=\"tri\"></span></div></div>";
			}
			r += "</div>";
		}
		else if (is_list(cat)) {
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
		}
		// the bar under it: what's selected, and where it is in its row (a refused one: why it can't be worn)
		std::string what, where;
		bool two_lines = false;
		const Look &l = look();
		if (cat == C_MOVES && sel >= TILE && sel < TILE + TILES) {   // (the slots, the Fill chip, a slot's picker)
			const auto &defs = slot_defs();
			// (a translation's words escaped, then the places filled with markup of their own)
			auto F = [](tr::text t, tr::with w) { return tr::fill(E(std::string(t)), w); };
			auto keys = [](const std::string &k, int sit) { return "<span class=\"cu-keys\">" + E(k) + "</span>" + (sit ? " " + E(sit_words(sit)) : std::string()); };
			const std::string offline = l.slots_set() ? " · <span class=\"cu-guard\">" + E(tr::CU_SL_OFFLINE) + "</span>" : std::string();
			if (picking < 0 && sel == TILE) {
				int own = 0, chosen = 0;
				for (int i = 0; i < slot_count(); i++) { own += !unit_of(f, i).empty(); chosen += l.slot[i] != OWN; }
				const int fw = filled_from(l, f);
				what = E(tr::CU_SL_FILL) + " · " + (fw >= 0 && fw != f ? F(tr::CU_SL_FILL_WHAT, { { "fighter", E(SHORT[fw]) } }) :
				       F(tr::CU_SL_COUNT, { { "own", std::to_string(own) }, { "fighter", E(SHORT[f]) }, { "chosen", std::to_string(chosen) }, { "slots", std::to_string(slot_count()) } })) + offline;
				two_lines = true;
			}
			else if (picking < 0) {
				const SlotDef &d = defs[size_t(sl_line)];
				const int who = slot_owner(f, sl_line);
				const auto u = unit_of(who, sl_line), mine = unit_of(f, sl_line);
				what = keys(d.keys, d.sit) + " · ";
				if (u.empty()) what += F(tr::CU_SL_EMPTY, { { "fighter", E(SHORT[f]) } });
				else what += F(tr::CU_SL_HIS, { { "fighter", E(SHORT[who]) }, { "move", E(label(*u[0])) } });
				if (who != f)
					what += " · <span class=\"cu-onword\">" + F(tr::CU_SL_CHOSEN, { { "was", mine.empty() ? E(tr::CU_SL_NOTHING) : F(tr::CU_SL_HIS, { { "fighter", E(SHORT[f]) }, { "move", E(label(*mine[0])) } }) } }) + "</span>" + offline;
				two_lines = true;
				where = std::to_string(sl_line + 1) + " / " + std::to_string(slot_count());
			}
			else {
				const auto list = pick_list(pk_who);
				if (pk_line < int(list.size())) {
					const row_move &m = *list[size_t(pk_line)];
					const SlotDef &d = defs[size_t(picking)];
					what = E(SHORT[m.fighter]) + " · " + E(label(m)) + (has_real(m) ? " (" + E(move_kind_name(m)) + ")" : std::string()) + (*m.keys ? " <span class=\"cu-keys\">" + E(m.keys) + "</span>" : std::string());
					const int s = slot_of(m);
					if (s == picking) {
						const int was = slot_owner(f, picking);
						const auto u = unit_of(was, picking);
						if (was == m.fighter) what += " · <span class=\"cu-onword\">" + E(tr::CU_SL_NOW) + "</span>";
						else what += " · <span class=\"cu-onword\">" + F(tr::CU_SL_REPLACES, { { "was", u.empty() ? F(tr::CU_SL_NEW, { { "fighter", E(SHORT[f]) } }) : F(tr::CU_SL_HIS, { { "fighter", E(SHORT[was]) }, { "move", E(label(*u[0])) } }) } }) + "</span>";
						if (unit_of(m.fighter, s).size() > 1) what += " · " + F(tr::CU_SL_COMES, { { "keys", "<span class=\"cu-keys\">" + E(m.keys) + "</span>" } });
					}
					else if (s >= 0) what += " · <span class=\"cu-guard\">" + F(tr::CU_SL_CANT, { { "slot", keys(d.keys, d.sit) }, { "own", keys(m.keys, defs[size_t(s)].sit) } }) + "</span>";
					else what += " · <span class=\"cu-guard\">" + E(tr::CU_SL_NO_INPUT) + "</span>";
					if (!m.demo_ok) what += " · <span class=\"cu-guard\">" + E(tr::CU_MV_NO_DEMO) + "</span>";
					two_lines = true;
					where = std::to_string(pk_line + 1) + " / " + std::to_string(list.size());
				}
			}
		}
		else if (cat == C_MOVES && listing >= 0 && sel > TILE && sel < TILE + TILES) {   // (a move of a row's list: its fighter's, its name, its input)
			const int who = mv_value(l, f, listing);
			const std::vector<const row_move *> ms = row_list(listing, who);
			const int i = sel - TILE - 1;
			if (i >= 0 && i < int(ms.size())) {
				const row_move &m = *ms[size_t(i)];
				what = E(SHORT[who]) + " · " + E(move_name(m)) + (*known_name(m) ? " · " + E(move_kind_name(m)) : std::string()) + (*m.keys ? " <span class=\"cu-keys\">" + E(m.keys) + "</span>" : std::string());
				if (!m.demo_ok) what += " · <span class=\"cu-guard\">" + E(tr::CU_MV_NO_DEMO) + "</span>";
				two_lines = true;
				where = std::to_string(i + 1) + " / " + std::to_string(ms.size());
			}
		}
		else if (cat == C_MOVES && sel >= TILE && sel <= TILE + int(MV_ROWS)) {
			const int t = sel - TILE;
			if (t == 0) {   // (the preset: its words, and the fighters a mix is made of)
				what = E(tr::CU_MOVES) + " · " + E(preset_words(l, f));
				if (preset_of(l, f) < 0 || preset_of(l, f) == presets(f) - 1) {
					std::string list;
					std::vector<int> seen;
					for (int r = 0; r < PRESET_ROWS; r++) {
						const int w = mv_value(l, f, r);
						if (std::find(seen.begin(), seen.end(), w) != seen.end()) continue;
						seen.push_back(w);
						list += (list.empty() ? "" : ", ") + std::string(SHORT[w]);
					}
					what += " · " + E(tr::fill(tr::CU_MV_MIX_OF, { { "list", list } }));
				}
			}
			else {   // (a row: what it holds from its fighter, with the inputs; the same as the fighter's own when it is)
				const int r = t - 1, who = mv_value(l, f, r);
				const std::string keys = mv_keys(r, who);
				what = "<span class=\"cu-mvwhat\">" + E(tr::fill(MV_DESC[r], { { "fighter", SHORT[who] }, { "keys", "\x01" } })) + "</span>";
				const size_t k = what.find('\x01');
				if (k != std::string::npos) what.replace(k, 1, keys.empty() ? std::string() : "<span class=\"cu-keys\">" + E(keys) + "</span>");
				if (who != f && r >= MV_MOVE && r < MV_POSE && mv_keys(r, f) == keys && !keys.empty())
					what += " · " + E(tr::fill(tr::CU_MV_SAME_AS, { { "fighter", SHORT[f] } }));
				if (who != f && mv_inexact(r, who))   // (on a look, the game's code that tests the fighter's number: said)
					what += " · <span class=\"cu-guard\">" + E(tr::fill(tr::CU_MV_NOT_EXACT, { { "fighter", SHORT[who] } })) + "</span>";
				two_lines = true;
				const std::vector<int> c = mv_choices(r, f);
				where = std::to_string(int(std::find(c.begin(), c.end(), who) - c.begin()) + 1) + " / " + std::to_string(c.size());
			}
		}
		else if (sel >= TILE && sel < TILE + TILES && exists(cat, sel - TILE)) {
			const int t = sel - TILE;
			if (is_list(cat)) {
				const std::string label = has_tabs(cat) && !(tab[ti] == 0 && is_body(cat)) ? std::string(TAB_NAME[ti][tab[ti]]) : std::string(CAT_NAME[cat]);
				std::string name = row_name(cat, t);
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
		else if (sel >= CAT && sel < CAT + CATS) {
			// (a category: what of it is worn, counted as its column counts: the head worn out of the records; the body's
			// places, the colours or the moves' rows not the fighter's own out of how many there are)
			const int c = sel - CAT;
			what = E(CAT_NAME[c]);
			auto of = [](int n, int all) { return std::to_string(n) + " / " + std::to_string(all); };
			auto row_of = [](int8_t rec) { const auto &rs = records(); const auto it = std::find(rs.begin(), rs.end(), int(rec)); return rec == OWN || it == rs.end() ? 0 : int(it - rs.begin()) + 1; };
			if (c == C_HEAD) {
				const int t = row_of(l.part[HEAD]);
				what += " · " + (t == 0 ? E(row_name(c, t)) : two(t) + "  " + E(row_name(c, t))) + " <span class=\"cu-onword\">" + E(tr::CU_ON) + "</span>";
				where = of(t, nrec());
			} else if (is_body(c)) {
				const std::vector<int> &all = PLACES[c == C_LOWER][0];
				int set = 0;
				for (int p : all) set += l.part[size_t(p)] != OWN;
				const int8_t first = l.part[size_t(all[0])];
				if (set == int(all.size()) && std::all_of(all.begin(), all.end(), [&](int p) { return l.part[size_t(p)] == first; }))
					what += " · " + two(row_of(first)) + "  " + E(row_name(c, row_of(first)));
				else if (!set) what += " · " + E(row_name(c, 0));
				where = of(set, int(all.size()));
			} else if (c == C_COLOURS) {
				const int set = (l.skin != 0) + (l.main != 0) + (l.outfit != OWN) + (l.detail >= 0) + (l.hair >= 0);
				where = of(set, COLOUR_ROWS);
			} else {
				int set = 0;
				for (int r = 0; r < MV_ROWS; r++) set += mv_value(l, f, r) != f;
				what += " · " + E(preset_words(l, f));
				where = of(set, MV_ROWS);
			}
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
			int set = (l.voice != OWN) + (l.stance != OWN) + (l.pose != OWN) + l.fit + (l.skin != 0) + (l.main != 0) +
			          (l.outfit != OWN) + (l.detail >= 0) + (l.hair >= 0);
			for (int8_t x : l.part) set += x != OWN;
			for (int8_t x : l.row) set += x != OWN;
			where = std::to_string(set) + " / " + std::to_string(int(PARTS) + int(fighter_look::ROWS) + 9);
		}
		r += "<div class=\"cu-info\"><div class=\"cu-what" + std::string(two_lines ? " two" : "") + "\">" + what + "</div><div class=\"cu-where\">" + where + "</div></div>";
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
		                      : listing >= 0 ? tr::CU_HELP_MV_LIST
		                      : sel == TILE ? tr::CU_HELP_MV_PRESET : sel > TILE && sel <= TILE + int(MV_ROWS) ? tr::CU_HELP_MV_ROW : tr::CU_HELP_MOVES;
		r += "<div class=\"cu-foot\"><div class=\"cu-help\">" + E(cat == C_MOVES && sel >= TILE && sel < TILE + TILES ? std::string(picking >= 0 ? tr::CU_HELP_PICK : sel == TILE ? tr::CU_HELP_FILL : tr::CU_HELP_SLOTS) : std::string(help)) + "</div><div class=\"cu-hints\">";
		if (cat == C_MOVES && sel >= TILE && sel < TILE + TILES) {   // (the slots, the Fill chip, a slot's picker)
			if (picking >= 0) r += pad ? hint("LT/RT", tr::CU_HINT_GROUP) + hint("Left/Right", tr::CU_HINT_FIGHTER) + hint("B", tr::HINT_BACK) + hint("A", tr::CU_HINT_PUT_IN)
			                           : hint("Z/C", tr::CU_HINT_GROUP) + hint("Left/Right", tr::CU_HINT_FIGHTER) + hint("Esc", tr::HINT_BACK) + hint("Enter", tr::CU_HINT_PUT_IN);
			else r += pad ? hint("LT/RT", tr::CU_HINT_GROUP) + hint("Y", tr::CU_HINT_RANDOM_MOVES) + hint("X", tr::CU_HINT_OWN) + hint("B", tr::HINT_BACK) + (sel == TILE ? std::string() : hint("A", tr::CU_HINT_CHOOSE))
			              : hint("Z/C", tr::CU_HINT_GROUP) + hint("R", tr::CU_HINT_RANDOM_MOVES) + hint("Del", tr::CU_HINT_OWN) + hint("Esc", tr::HINT_BACK) + (sel == TILE ? std::string() : hint("Enter", tr::CU_HINT_CHOOSE));
			r += "</div></div></div>";
			return r;
		}
		const bool put = !(cat == C_MOVES && listing >= 0);   // (a move list's line: nothing to put on, A does nothing there)
		if (!put) r += pad ? hint("LT/RT", tr::CU_HINT_GROUP) : hint("Z/C", tr::CU_HINT_GROUP);   // (a move list's groups)
		if (pad) r += hint("Y", tr::HINT_RANDOM) + hint("X", tr::HINT_REMOVE) + hint("B", tr::HINT_BACK) + (put ? hint("A", tr::HINT_PUT_ON) : std::string());
		else r += hint("R", tr::HINT_RANDOM) + hint("Del", tr::HINT_REMOVE) + hint("Esc", tr::HINT_BACK) + (put ? hint("Enter", tr::HINT_PUT_ON) : std::string());
		r += "</div></div></div>";
		return r;
	};
	sent_fighter = -1;
	show();
	cam_sent = Cam{ -1, -1, -1 };
	if (h.shown) shown = h.shown();
	if (h.middle) middle = h.middle();
	cam = framing(cat, fighter()), cam_cat = cat, cam_fighter = fighter(), easing = easing_reset = false;   // (opened: straight to the category's view)
	cam_goal = cam, cam_shown = shown, cam_middle = middle;   // (that view the goal: worked out again as the box's real size comes)
	cam_last = 0;
	dragging = false;
	held_j = held_l = held_i = held_k = held_u = held_m = held_a = held_d = held_w = held_s = false;
	return p;
}

int drop_refused(looks::Look &look, int fighter, int costume, const std::function<model2a::look_fit(const looks::Look &, int, int)> &fit)
{
	if (!fit) return 0;
	int dropped = 0;
	look = looks::normalise(look);
	for (model2a::look_fit g = fit(look, fighter, costume); g.refused();) {
		int best = -1, best_score = 0;
		model2a::look_fit best_fit;
		for (int p = 0; p < fighter_look::PARTS; p++) {
			if (look.part[p] == fighter_look::OWN) continue;
			looks::Look t = look;
			t.part[p] = fighter_look::OWN;
			const model2a::look_fit tg = fit(looks::normalise(t), fighter, costume);
			const int score = tg.refused() ? (tg.arms ? 100000 : 0) + tg.lost + 1 : 0;
			if (best < 0 || score < best_score) { best = p; best_score = score; best_fit = tg; }
			if (!score) break;
		}
		if (best < 0) break;   // (no part left to take off)
		look.part[best] = fighter_look::OWN;
		look = looks::normalise(look);
		dropped++;
		g = best_fit;
	}
	return dropped;
}

const char *fighter_name(int fighter) { return fighter >= 0 && fighter < FIGHTERS ? NAMES[fighter] : ""; }

} // namespace customise
