// Game > Customize's look (docs/CUSTOMIZE-FAMILY.md in the private repo, VF4 Recomp's Customize in one family): a
// fighter with parts, moves, voice and colours taken from the cast. Its base fighter (whose look it is: worn when that
// fighter's picked) is kept beside it (looks.h's slots, the share code's tag); every field OWN is the base fighter's
// own, so a look all OWN is the fighter as made, and changes nothing. Built through Cheats' random fighters' path
// (random_fighter.cpp: a look made into a plan, the plan built on the player's carrier, the bytes in the save state),
// which makes the book's random fighters from looks too (their dice: random_fighters::book_look).
//
// The cast is one table a game (fighter_look::VF2): what a source can be, its share codes' tags, the carriers. VF Kids
// (another ROM set) gives its own; nothing else here counts the cast.
#pragma once
#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace fighter_look {

// ---- the game's cast ----
struct cast_member {
	const char *name;    // as the game spells it ("AKIRA")
	const char *tag;     // share codes' two letters (VF4's where the fighter is the same)
	int8_t number;       // the game's fighter number, its first costume (VF2: the record +1b0 / +1b1 read)
	uint8_t costumes;    // its costumes (1: Dural)
	bool moves;          // its moves offered (the playable cast; never a boss's or a secret one's)
};
struct game_cast {
	const char *game;
	uint16_t code_seed;          // share codes' check seed (VF1 0x1F1, VF2 0x2F2, VF3 0x3F3; VF4 0x2F3)
	int8_t per_costume;          // a record's number: the fighter's number + per_costume x its costume
	int8_t records;              // the fighter numbers the game has (both costumes')
	int8_t carriers[2];          // each player's carrier (a look worn is made there: player 1's, player 2's)
	const cast_member *cast;
	int8_t n;
	// the cast's index of a fighter number (either costume), -1 none
	int index_of(int number) const
	{
		if (number < 0 || number >= records) return -1;
		for (int i = 0; i < n; i++) if (cast[i].number == number % per_costume) return i;
		return -1;
	}
	int costume_of(int record) const { return record >= per_costume ? 1 : 0; }
	int record_of(int index, int costume) const
	{
		if (index < 0 || index >= n) return -1;
		return cast[index].number + (costume && cast[index].costumes > 1 ? per_costume : 0);
	}
};

// VF2 (Version 2.1's tables): the fighters 0-10 by number, MUE 11 and KOJAC 12 the carriers (Lion's record with
// Akira's commands), 13-25 the second costumes. Dural: one costume, no moves offered (the boss)
inline constexpr cast_member VF2_CAST[] = {
	{ "AKIRA", "AK", 0, 2, true }, { "JACKY", "JA", 1, 2, true }, { "SARAH", "SR", 2, 2, true }, { "KAGE", "KA", 3, 2, true },
	{ "LAU", "LA", 4, 2, true }, { "JEFFRY", "JE", 5, 2, true }, { "PAI", "PA", 6, 2, true }, { "WOLF", "WO", 7, 2, true },
	{ "SHUN", "SH", 8, 2, true }, { "DURAL", "DU", 9, 1, false }, { "LION", "LI", 10, 2, true } };
inline constexpr game_cast VF2 = { "vf2", 0x2F2, 13, 26, { 11, 12 }, VF2_CAST, int8_t(sizeof VF2_CAST / sizeof VF2_CAST[0]) };

// ---- the look ----
constexpr int8_t OWN = -1;
// Its places, each a record (a fighter number with its costume) or OWN. The upper body: the torso (with the waist:
// the record's +38 swaps both), the upper arms, the forearms, the hands; the lower body: the hips, the thighs, the
// shins, the feet. The screen's Arms set upper arms and forearms alike, Legs thighs and shins; Random fighter's book
// deals them apart
enum part_id { HEAD, TORSO, UPPER_ARMS, FOREARMS, HANDS, HIPS, THIGHS, SHINS, FEET, PARTS };
enum moves_id : uint8_t { MOVES_OWN, MOVES_ONE, MOVES_MIXED, MOVES_ROWS };
// Customize's moveset, a row each kind of move (VF1 Recomp's one list; VF2's own kinds, from its commands: each command's
// move classed by random_fighter.cpp's MOVE_ROWS): each row a fighter number (no costume) whose moves of that kind the
// look takes, OWN the base's (MOVES_ROWS; the book's random fighters keep MOVES_MIXED's three and groups). The stance (+14),
// the win poses and the voice are rows on the screen too: the look's stance, pose and voice
enum row_id : uint8_t { ROW_PUNCHES, ROW_KICKS, ROW_LOW, ROW_THROWS, ROW_SPECIALS, ROW_JUMPING, ROW_GETUP, ROW_DOWN, ROWS };
// Random fighter's move groups (a command key's buttons): P, K, P+K, P+G (empty: a throw), K+G, P+K+G, throws, the rest
constexpr int MOVE_GROUPS = 8;
// Customize's Moves slots: an input in a situation each, every one the playable cast has (fighter_slots.inc, made by
// tools/scripts/vf2_slots.py from the screen's move list); a look's slot a fighter number whose move(s) for that input go
// there, OWN the base's (its own, or none). The game's commands keep a move on its own input, so a slot takes only the
// moves its input starts (per move: rows_dispatch's links, random_fighter.cpp)
enum sit_id : uint8_t { SIT_STAND, SIT_CROUCH, SIT_CLOSE, SIT_AIR, SIT_RISE, SIT_DOWN, SIT_VS = 10 };   // (SIT_VS + the attack answered)
struct slot_def { const char *keys; uint8_t sit, group; };   // (group: the row it's listed under)
struct slot_move { uint8_t fighter, slot; uint16_t move; };
#include "fighter_slots.inc"
constexpr int SLOTS_MAX = 128;   // (a look's room: SLOTS grows at the end, never past this)
static_assert(SLOTS <= SLOTS_MAX, "a look's slots");
constexpr int HUES = 128;   // (a hue's steps: hair's, the details')

struct Look {
	int8_t part[PARTS] = { OWN, OWN, OWN, OWN, OWN, OWN, OWN, OWN, OWN };
	uint8_t moves = MOVES_OWN;
	int8_t three[3] = { OWN, OWN, OWN };   // fighter numbers (no costume): ONE three[0]'s; MIXED the three (three[2] OWN: two)
	uint8_t group[MOVE_GROUPS] = {};        // MIXED: each move group's owner, of the three (0-2)
	int8_t row[ROWS] = { OWN, OWN, OWN, OWN, OWN, OWN, OWN, OWN };   // ROWS: each row's fighter number (no costume), OWN the base's
	// the slots (with ROWS): each slot's fighter number (no costume) whose move(s) for its input, OWN the rows' (the base's)
	int8_t slot[SLOTS_MAX];
	int8_t stance = OWN;   // a record whose basic moves (stance, walk, guards, reactions: +14): OWN the moves' first's
	int8_t voice = OWN;    // a fighter number (no costume) whose voice: OWN the base's
	int8_t pose = OWN;     // a fighter number (no costume) whose win poses: OWN the torso's
	int8_t size = OWN;     // a record whose sizes and weight (+18-2c: how close they stand, a throw's range): OWN the torso's
	bool fit = false;      // the skeleton fitted: each limb's bones its part's owner's (else the torso's)
	// Colours: in VF2's tables (game state: in the share code, the save state, sent online). The skin and the main
	// colour (the clothes', shaded in 64) each a colour of its own at its shading; the main colour of another
	// costume's set (outfit); the textures' rows' clothes colours (patterns, prints: not faces) turned to a hue; the
	// hair's hue (drawn: Random fighter's hair hue, kept in the save state)
	int8_t outfit = OWN;   // a record whose main colour the clothes take (a costume colour set): OWN the base's own
	uint32_t skin = 0;     // 0 as the colours have it, else 0x01RRGGBB (rgb15: 5 bits a channel)
	uint32_t main = 0;     // 0 as made (or the outfit's), else 0x01RRGGBB (rgb15)
	int16_t detail = -1;   // the rows' clothes colours' hue, 0 to HUES - 1; -1 as made
	int16_t hair = -1;     // the hair's hue, 0 to HUES - 1; -1 as made
	// (Random fighter's book's: its colours drawn (the match's or the clock's draw), its name blended, its energy bar's
	// the first's, built polygon by polygon at its first round's intro; never a player's)
	bool random = false;

	Look() { memset(slot, OWN, sizeof slot); }
	bool slots_set() const { for (int8_t v : slot) if (v != OWN) return true; return false; }
	bool operator==(const Look &o) const
	{
		return !memcmp(part, o.part, sizeof part) && moves == o.moves && !memcmp(three, o.three, sizeof three) &&
		       !memcmp(group, o.group, sizeof group) && !memcmp(row, o.row, sizeof row) && !memcmp(slot, o.slot, sizeof slot) && stance == o.stance && voice == o.voice && pose == o.pose &&
		       size == o.size && fit == o.fit && outfit == o.outfit && skin == o.skin && main == o.main &&
		       detail == o.detail && hair == o.hair && random == o.random;
	}
	bool operator!=(const Look &o) const { return !(*this == o); }
	bool made() const { return *this == Look{}; }   // the fighter as made: nothing changed
};

// A colour as a look keeps it: 0 none, else 0x01RRGGBB on the 15-bit grid (5 bits a channel, each spread to 8: what a
// share code carries, so a look and its code are the same look)
inline uint32_t rgb15(uint32_t rgb)
{
	auto c = [](uint32_t v) { const uint32_t q = (v * 31 + 127) / 255; return (q << 3) | (q >> 2); };
	return 0x01000000u | c(rgb >> 16 & 255) << 16 | c(rgb >> 8 & 255) << 8 | c(rgb & 255);
}

// The look in a fixed row of words (a save state's: random_host_state), its base fighter and costume first; and back
// (false: not a look's words)
constexpr int WORDS = 48;   // (28 words, then the slots: 4 bits each, 15 OWN, 8 a word)
inline void to_words(const Look &l, int base, int costume, uint32_t w[WORDS])
{
	memset(w, 0, sizeof(uint32_t) * WORDS);
	int k = 0;
	w[k++] = 0x4c4f4f4bu;   // "LOOK"
	w[k++] = uint32_t(base);
	w[k++] = uint32_t(costume);
	for (int8_t p : l.part) w[k++] = uint32_t(int32_t(p));
	w[k++] = l.moves;
	for (int8_t t : l.three) w[k++] = uint32_t(int32_t(t));
	uint32_t g = 0;
	for (int i = 0; i < MOVE_GROUPS; i++) g |= uint32_t(l.group[i] & 3) << (2 * i);
	w[k++] = g;
	uint32_t rw = 0;   // (the rows, 4 bits each: 15 OWN)
	for (int i = 0; i < ROWS; i++) rw |= uint32_t(l.row[i] == OWN ? 15 : l.row[i] & 15) << (4 * i);
	w[k++] = rw;
	w[k++] = uint32_t(int32_t(l.stance)); w[k++] = uint32_t(int32_t(l.voice)); w[k++] = uint32_t(int32_t(l.pose)); w[k++] = uint32_t(int32_t(l.size));
	w[k++] = uint32_t(l.fit) | uint32_t(l.random) << 1;
	w[k++] = uint32_t(int32_t(l.outfit)); w[k++] = l.skin; w[k++] = l.main;
	w[k++] = uint32_t(int32_t(l.detail)); w[k++] = uint32_t(int32_t(l.hair));
	for (int i = 0; i < SLOTS_MAX; i++) w[k + i / 8] |= uint32_t(l.slot[i] == OWN ? 15 : l.slot[i] & 15) << (4 * (i % 8));
}
inline bool from_words(const uint32_t w[WORDS], const game_cast &g, Look &l, int &base, int &costume)
{
	if (w[0] != 0x4c4f4f4bu) return false;
	int k = 1;
	auto sv = [&] { return int32_t(w[k++]); };
	// (each as a look the game makes has them: a record of the cast's (a costume it has), a fighter number of the cast's,
	// a row's or a moveset's fighter one whose moves are offered: a save state's or a watcher's snapshot's words can be
	// anything, and these index the game's tables)
	auto rec = [&](int32_t v) { const int i = g.index_of(v); return v == OWN || (i >= 0 && g.record_of(i, g.costume_of(v)) == v); };
	auto number = [&](int32_t v) { return v == OWN || (v >= 0 && v < g.per_costume && g.index_of(v) >= 0); };
	auto mover = [&](int32_t v) { return v == OWN || (number(v) && g.cast[g.index_of(v)].moves); };
	base = sv(); costume = sv();
	if (base < 0 || base >= g.per_costume || costume < 0 || costume > 1) return false;
	Look o;
	for (int8_t &p : o.part) { const int32_t v = sv(); if (!rec(v)) return false; p = int8_t(v); }
	o.moves = uint8_t(w[k++]);
	for (int8_t &t : o.three) { const int32_t v = sv(); if (!mover(v)) return false; t = int8_t(v); }
	const uint32_t gr = w[k++];
	for (int i = 0; i < MOVE_GROUPS; i++) o.group[i] = uint8_t(gr >> (2 * i) & 3);
	const uint32_t rw = w[k++];
	for (int i = 0; i < ROWS; i++) { const uint32_t v = rw >> (4 * i) & 15; if (v != 15 && !mover(int32_t(v))) return false; o.row[i] = v == 15 ? OWN : int8_t(v); }
	{ const int32_t v = sv(); if (!rec(v)) return false; o.stance = int8_t(v); }
	{ const int32_t v = sv(); if (!number(v)) return false; o.voice = int8_t(v); }
	{ const int32_t v = sv(); if (!number(v)) return false; o.pose = int8_t(v); }
	{ const int32_t v = sv(); if (!rec(v)) return false; o.size = int8_t(v); }
	const uint32_t fl = w[k++];
	o.fit = fl & 1; o.random = fl >> 1 & 1;
	{ const int32_t v = sv(); if (!rec(v)) return false; o.outfit = int8_t(v); }
	o.skin = w[k++]; o.main = w[k++];
	o.detail = int16_t(sv()); o.hair = int16_t(sv());
	for (int i = 0; i < SLOTS_MAX; i++) {
		const uint32_t v = w[k + i / 8] >> (4 * (i % 8)) & 15;
		if (v != 15 && (i >= SLOTS || !mover(int32_t(v)))) return false;
		o.slot[i] = v == 15 ? OWN : int8_t(v);
	}
	if (o.moves > MOVES_ROWS || o.detail < -1 || o.detail >= HUES || o.hair < -1 || o.hair >= HUES || (o.skin && o.skin >> 24 != 1) ||
	    (o.main && o.main >> 24 != 1) || (fl >> 2) || (gr >> (2 * MOVE_GROUPS)))
		return false;
	l = o;
	return true;
}

} // namespace fighter_look
