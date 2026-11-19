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
// the slots' screen: the slot selected and the first shown; the picker (a slot open: its fighter's whole list beside it)
int sl_line = 0, sl_top = 0, picking = -1, pk_who = 0, pk_line = 0, pk_top = 0;
constexpr int SLOT_LINES = 11, PICK_LINES = 9;
std::vector<const row_move *> pick_list(int who)
{
	std::vector<const row_move *> v;
	for (const row_move &m : ROW_MOVES) if (m.fighter == who) v.push_back(&m);
	return v;
}
// "Fill from": each slot a fighter has their move, the rest the base's own; the rows the base's (never the look)
void fill_from(Look &l, int f, int who)
{
	for (int8_t &r : l.row) r = OWN;
	for (int s = 0; s < fighter_look::SLOTS_MAX; s++) l.slot[s] = OWN;
	if (who != f) for (int s = 0; s < fighter_look::SLOTS; s++) if (!unit_of(who, s).empty()) l.slot[s] = int8_t(who);
}
// the fighter every slot's from (the fill), -1 a mix
int filled_from(const Look &l, int f)
{
	for (int8_t r : l.row) if (r != OWN) return -1;
	int who = f;
	for (int s = 0; s < fighter_look::SLOTS; s++) if (l.slot[s] != OWN) { if (who != f && who != l.slot[s]) return -1; who = l.slot[s]; }
	if (who == f) return f;
	for (int s = 0; s < fighter_look::SLOTS; s++) if (!unit_of(who, s).empty() != (l.slot[s] == who)) return -1;
	return who;
}
std::string hint_s(const char *key, const std::string &what) { return "<div class=\"hint\"><div class=\"key\">" + E(key) + "</div><div>" + E(what) + "</div></div>"; }
// Real move names (StrategyWiki's Virtua Fighter 2 move lists, read 19 Nov 2026; the prototype names Akira's and Pai's
// only, docs/VF2-MOVE-NAMES.md is to name everyone's): by fighter, input and situation; else the plain kind
struct RealName { int fighter; const char *keys; int sit; const char *name; };
constexpr RealName REAL_NAMES[] = {
	{ 0, "P", SIT_STAND, "Chusui" }, { 0, "↓P", SIT_STAND, "Housui" }, { 0, "K", SIT_STAND, "Shoutai" }, { 0, "↓K", SIT_STAND, "Youzentai" },
	{ 0, "↘K", SIT_STAND, "Sokutai" }, { 0, "→P", SIT_STAND, "Jouho Chouchu" }, { 0, "→→P", SIT_STAND, "Rimon Chouchu" },
	{ 0, "→→→P", SIT_STAND, "Yakuho Chouchu" }, { 0, "→P", SIT_CROUCH, "Mouko Kouhazan" }, { 0, "→→K", SIT_STAND, "Renkantai" },
	{ 0, "←→→P+K", SIT_STAND, "Tetsuzankou" }, { 0, "P+G", SIT_CLOSE, "Toushin Soutai" }, { 0, "↙→P", SIT_CLOSE, "Shin'iha" },
	{ 0, "→←→P+K", SIT_CLOSE, "Daiden Housui" }, { 0, "P+K+G", SIT_CLOSE, "Houken" }, { 0, "→P+G", SIT_CLOSE, "Kaiko" },
	{ 0, "←P+G", SIT_CLOSE, "Honko" }, { 0, "↓P+G", SIT_CLOSE, "Gekiho Honko" }, { 0, "↙P+G", SIT_CLOSE, "Shinporiko" },
	{ 0, "←↓P+G", SIT_CLOSE, "Junho Honko" }, { 0, "↘P", SIT_DOWN, "Soukahou" }, { 0, "↑P", SIT_DOWN, "Gekihousui" },
	{ 0, "↑P", SIT_AIR, "Rakuho Shasui" },
	{ 6, "P", SIT_STAND, "Chuken" }, { 6, "↓P", SIT_STAND, "Souchuken" }, { 6, "K", SIT_STAND, "Koushutai" }, { 6, "↓K", SIT_STAND, "Sentaitai" },
	{ 6, "↘K", SIT_STAND, "Senchutai" }, { 6, "↘P", SIT_STAND, "Haishin Chuken" }, { 6, "→K", SIT_STAND, "Sokuchukyaku" },
	{ 6, "→→K", SIT_STAND, "Koutankyaku" }, { 6, "←←P", SIT_STAND, "Rikensui" }, { 6, "←K+G", SIT_STAND, "Enjin Senpukyaku" },
	{ 6, "K+G", SIT_STAND, "Senpuga" }, { 6, "↓K+G", SIT_STAND, "Ensenshu" }, { 6, "P+G", SIT_CLOSE, "Tenshin Soutou" },
	{ 6, "→→P+K", SIT_CLOSE, "Toushin Inshou" }, { 6, "←→P", SIT_CLOSE, "Senpu Enjin" }, { 6, "→↓P", SIT_CLOSE, "Tenchi Touraku" },
	{ 6, "←↓P+G", SIT_CLOSE, "Sei'en Katou" }, { 6, "←P", SIT_VS + MA_HIGH_PUNCH, "Ensen Hairyu" }, { 6, "↙P", SIT_VS + MA_MID_PUNCH, "Ensen Hairyu" },
	{ 6, "←P", SIT_VS + MA_HIGH_KICK, "Rasen Anshou" }, { 6, "↙P", SIT_VS + MA_MID_KICK, "Kakyaku Senten" }, { 6, "↘P", SIT_DOWN, "Rai'in Shouda" },
	{ 6, "↑P", SIT_DOWN, "Enshu Raigeki" }, { 6, "↑P", SIT_AIR, "Touku Soushou" }, { 6, "↗K", SIT_AIR, "Hi'en Tankyaku" },
};
std::string label(const row_move &m)
{
	const int s = sit_of(m);
	for (const RealName &n : REAL_NAMES) if (n.fighter == m.fighter && n.sit == s && !strcmp(n.keys, m.keys)) return n.name;
	return move_name(m);
}
bool has_real(const row_move &m) { return label(m) != move_name(m); }
