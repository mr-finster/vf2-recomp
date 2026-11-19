// Moves by slots: a PROTOTYPE for the owner's review (docs/MOVES-UI-PROPOSAL.md in the private repo), filmed, not shipped.
// The moveset as slots, an input in a situation each ("→K", "←P when a high punch comes", "P+G close in"): every
// slot the cast has, the base fighter's move in it or empty. A on a slot opens a fighter's whole move list beside it,
// the moves that can go in that slot lit; the others dimmed, the reason in the info bar (VF2: a move keeps its input).
// What the prototype doesn't have: the engine's per-move dispatch (the game still takes a whole group from a fighter,
// rows_dispatch), so a chosen move puts its group's owner on the look under the hood; and nothing is saved (the picks
// live while the game runs).

// a slot's situation: as the game's programs gate a move (from the probe's set-up for it)
enum : int { SIT_STAND, SIT_CROUCH, SIT_CLOSE, SIT_AIR, SIT_RISE, SIT_DOWN, SIT_VS = 10 };
int sit_of(const row_move &m)
{
	if (m.kind == MK_REVERSAL || m.kind == MK_COUNTER) return SIT_VS + m.attack;
	if (m.row == fighter_look::ROW_JUMPING) return SIT_AIR;
	if (m.row == fighter_look::ROW_GETUP) return SIT_RISE;
	if (m.row == fighter_look::ROW_DOWN) return SIT_DOWN;
	if (m.kind == MK_THROW) return SIT_CLOSE;
	if (strstr(m.demo, "d:16")) return SIT_CROUCH;
	return SIT_STAND;
}
std::string sit_words(int s)
{
	static const char *const VS[] = { "", "vs high punch", "vs mid punch", "vs low punch", "vs high kick", "vs mid kick", "vs low kick" };
	switch (s) {
	case SIT_STAND: return "";
	case SIT_CROUCH: return "crouching";
	case SIT_CLOSE: return "close in";
	case SIT_AIR: return "jumping";
	case SIT_RISE: return "getting up";
	case SIT_DOWN: return "foe down";
	default: return VS[std::clamp(s - SIT_VS, 0, 6)];
	}
}
struct SlotDef { std::string keys; int sit, group; };
const std::vector<SlotDef> &slot_defs()
{
	static const std::vector<SlotDef> v = [] {
		std::vector<SlotDef> s;
		for (const row_move &m : ROW_MOVES) {
			if (!*m.keys || m.fighter == 9) continue;
			const int si = sit_of(m);
			auto it = std::find_if(s.begin(), s.end(), [&](const SlotDef &d) { return d.keys == m.keys && d.sit == si; });
			if (it == s.end()) s.push_back({ m.keys, si, int(m.row) });
			else it->group = std::min(it->group, int(m.row));
		}
		std::stable_sort(s.begin(), s.end(), [](const SlotDef &a, const SlotDef &b) { return a.group != b.group ? a.group < b.group : a.sit < b.sit; });
		return s;
	}();
	return v;
}
int slot_count() { return int(slot_defs().size()); }
int slot_of(const row_move &m)
{
	if (!*m.keys) return -1;
	const int si = sit_of(m);
	const auto &d = slot_defs();
	for (size_t i = 0; i < d.size(); i++) if (d[i].keys == m.keys && d[i].sit == si) return int(i);
	return -1;
}
// a fighter's move(s) for a slot (a fighter can have two for one input, by distance: they come together)
std::vector<const row_move *> unit_of(int who, int s)
{
	std::vector<const row_move *> v;
	for (const row_move &m : ROW_MOVES) if (m.fighter == who && slot_of(m) == s) v.push_back(&m);
	return v;
}
// each base fighter's slots: -1 their own (or empty), else the fighter whose move is in it
std::array<std::array<int8_t, 128>, FIGHTERS> slot_who = [] { std::array<std::array<int8_t, 128>, FIGHTERS> a; for (auto &x : a) x.fill(-1); return a; }();
int slot_owner(int f, int s) { return slot_who[size_t(f)][size_t(s)] < 0 ? f : slot_who[size_t(f)][size_t(s)]; }
// the slots' screen: the slot selected and the first shown; the picker (a slot open: its fighter's whole list beside it)
int sl_line = 0, sl_top = 0, picking = -1, pk_who = 0, pk_line = 0, pk_top = 0;
constexpr int SLOT_LINES = 11, PICK_LINES = 9;
std::vector<const row_move *> pick_list(int who)
{
	std::vector<const row_move *> v;
	for (const row_move &m : ROW_MOVES) if (m.fighter == who) v.push_back(&m);
	return v;
}
// the look's rows from the slots (the prototype's stand-in for per-move dispatch: a group's owner the last one chosen in it)
void slots_to_rows(Look &l, int f)
{
	for (int r = 0; r < fighter_look::ROWS; r++) {
		int who = f;
		for (int s = 0; s < slot_count(); s++)
			if (slot_who[size_t(f)][size_t(s)] >= 0)
				for (const row_move *m : unit_of(slot_who[size_t(f)][size_t(s)], s)) if (m->row == r) who = m->fighter;
		mv_set(l, f, MV_MOVE + r, who);
	}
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
