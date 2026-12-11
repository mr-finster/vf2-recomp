// Moves by slots: a PROTOTYPE for the owner's review (docs/MOVES-UI-PROPOSAL.md in the private repo), filmed, not shipped.
// The moveset as slots, an input in a situation each ("→K", "←P when a high punch comes", "P+G close in"): every
// slot the cast has, the base fighter's move in it or empty. A on a slot opens a fighter's whole move list beside it,
// the moves that can go in that slot lit; the others dimmed, the reason in the info bar (VF2: a move keeps its input).
// What the prototype doesn't have: the engine's per-move dispatch (the game still takes a whole group from a fighter,
// rows_dispatch), so a chosen move puts its group's owner on the look under the hood; and nothing is saved (the picks
// live while the game runs).

// a slot's situation (fighter_look's SIT_), as tools/scripts/vf2_slots.py has it: from the move list's set-up for it
using fighter_look::SLOT_DEFS;
int sit_of(const row_move &m)
{
	if (m.kind == MK_REVERSAL || m.kind == MK_COUNTER) return fighter_look::SIT_VS + m.attack;
	if (m.row == fighter_look::ROW_JUMPING) return fighter_look::SIT_AIR;
	if (m.row == fighter_look::ROW_GETUP) return fighter_look::SIT_RISE;
	if (m.row == fighter_look::ROW_DOWN) return fighter_look::SIT_DOWN;
	if (m.kind == MK_THROW) return fighter_look::SIT_CLOSE;
	if (strstr(m.demo, "d:16")) return fighter_look::SIT_CROUCH;
	return fighter_look::SIT_STAND;
}
std::string sit_words(int s)
{
	static const tr::text ATTACK[] = { tr::CU_ATK_HIGH_PUNCH, tr::CU_ATK_HIGH_PUNCH, tr::CU_ATK_MID_PUNCH, tr::CU_ATK_LOW_PUNCH, tr::CU_ATK_HIGH_KICK,
	                                    tr::CU_ATK_MID_KICK, tr::CU_ATK_LOW_KICK };
	switch (s) {
	case fighter_look::SIT_STAND: return "";
	case fighter_look::SIT_CROUCH: return tr::CU_SIT_CROUCH;
	case fighter_look::SIT_CLOSE: return tr::CU_SIT_CLOSE;
	case fighter_look::SIT_AIR: return tr::CU_SIT_AIR;
	case fighter_look::SIT_RISE: return tr::CU_SIT_RISE;
	case fighter_look::SIT_DOWN: return tr::CU_SIT_DOWN;
	default: return tr::fill(tr::CU_SIT_VS, { { "attack", std::string(ATTACK[std::clamp(s - fighter_look::SIT_VS, 0, 6)]) } });
	}
}
using SlotDef = fighter_look::slot_def;
const SlotDef *slot_defs() { return SLOT_DEFS; }
constexpr int slot_count() { return fighter_look::SLOTS; }
int slot_of(const row_move &m)
{
	if (!*m.keys) return -1;
	const int si = sit_of(m);
	for (int i = 0; i < fighter_look::SLOTS; i++) if (SLOT_DEFS[i].sit == si && !strcmp(SLOT_DEFS[i].keys, m.keys)) return i;
	return -1;
}
// a fighter's move(s) for a slot (a fighter can have two for one input, by distance: they come together)
std::vector<const row_move *> unit_of(int who, int s)
{
	std::vector<const row_move *> v;
	for (const row_move &m : ROW_MOVES) if (m.fighter == who && slot_of(m) == s) v.push_back(&m);
	return v;
}
// The look the screen changes (the profile's, the fighter's worn: page()'s look()), for the slots' helpers
looks::Book *slots_book = nullptr;
Look &cur_look() { return slots_book->profiles[size_t(prof)].worn(fighter()); }
// a slot's fighter: its own (OWN: the row's, the base's unless the look has rows)
int slot_owner(int f, int s)
{
	const Look &l = cur_look();
	return l.slot[s] != OWN ? l.slot[s] : mv_value(l, f, MV_MOVE + SLOT_DEFS[s].group);
}
// the slots' screen: the slot selected and the first shown; the picker (a slot open: one list beside the slots of every
// move that goes in it, fighter by fighter, the look's own fighter first: a move stays on its own input, so only those.
// A fighter's whole list, the rest dimmed and the fighters turned through to find one with a move for it, was fiddly).
// pk_who: the fighter of the line at the cursor
int sl_line = 0, sl_top = 0, picking = -1, pk_who = 0, pk_line = 0, pk_top = 0;
constexpr int SLOT_LINES = 11, PICK_LINES = 9;
std::vector<const row_move *> pick_list(int s, int f, const std::vector<int> &cast)
{
	std::vector<const row_move *> v;
	if (s < 0) return v;
	for (const row_move *m : unit_of(f, s)) v.push_back(m);
	for (int who : cast) if (who != f) for (const row_move *m : unit_of(who, s)) v.push_back(m);
	return v;
}
// (a fighter's first line in it, -1 none)
int pick_first(const std::vector<const row_move *> &l, int who)
{
	for (size_t i = 0; i < l.size(); i++) if (l[i]->fighter == who) return int(i);
	return -1;
}
// "Fill from": a fighter's whole moveset (every row theirs: their slots and the moves no slot lists, strings' later hits,
// motions), no slot of anyone else's; the look never touched. The base's own: all as made
void fill_from(Look &l, int f, int who)
{
	for (int8_t &r : l.row) r = who == f ? OWN : int8_t(who);
	for (int s = 0; s < fighter_look::SLOTS_MAX; s++) l.slot[s] = OWN;
	l.moves = MOVES_ROWS;   // (normalise: none set, own)
}
// the fighter the moves are all from (the fill), -1 a mix
int filled_from(const Look &l, int f)
{
	if (l.slots_set()) return -1;
	for (int8_t r : l.row) if (r != l.row[0]) return -1;
	return l.row[0] == OWN ? f : l.row[0];
}
std::string hint_s(const char *key, const std::string &what) { return "<div class=\"hint\">" + key_box(key) + "<div>" + E(what) + "</div></div>"; }
// A move's name on the slots and the picker: its published one (customise_names.inc), else its kind
std::string label(const row_move &m) { return move_name(m); }
bool has_real(const row_move &m) { return *known_name(m) != 0; }
