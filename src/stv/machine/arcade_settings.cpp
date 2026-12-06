// See arcade_settings.h. Ours: the offsets, codes and the checksum's constants were found by changing each setting in
// the test menus and reading the BIOS's and games' code (docs/cheats.md); no game data is kept here.
#include "arcade_settings.h"

#include <tuple>
#include <algorithm>

namespace stv {

namespace {

constexpr int EE = 0;          // the EEPROM's 128 bytes start the image
constexpr int REC = 0x1e;      // slot 0's 8 game bytes
constexpr int ADVERTISE = 0x1b;   // the BIOS's System Assignments: Advertise Sound is bit 6 (set: on)
// the BIOS's Coin Assignments: COIN/CREDIT SETTING's number at 0x14 (#1 0 ... #25 24, FREE PLAY 25), with 0x15 set to 1
// for free play; 0x12-0x13 the chutes' values (both 1 for #1)
constexpr int COIN_SETTING = 0x14, FREE_FLAG = 0x15, FREE_PLAY = 25;

std::vector<uint8_t> seq(int from, int n) { std::vector<uint8_t> v; for (int i = 0; i < n; i++) v.push_back(uint8_t(from + i)); return v; }

const std::vector<arcade_setting> REMIX = {
	// GAME ASSIGNMENTS, in the menu's order; then the BIOS's Advertise Sound. Byte REC+0 is the BIOS region the record
	// was written under (0x0609F9A0's source), kept by settings_write.
	{ "rounds_cpu", "MATCH COUNT (1P)", { "1", "2", "3", "4", "5" }, 1, REC + 1, 0xff, seq(0, 5) },
	{ "rounds_vs", "MATCH COUNT (VS)", { "1", "2", "3", "4", "5" }, 1, REC + 6, 0xff, seq(0, 5) },
	{ "time", "TIME LIMIT", { "30", "60", "90" }, 0, REC + 3, 0xff, seq(0, 3) },
	{ "difficulty", "DIFFICULTY", { "EASY", "NORMAL", "HARD", "EXPERT" }, 1, REC + 2, 0xff, seq(0, 4) },
	{ "ranking", "RANKING MODE", { "OFF", "ON" }, 1, REC + 4, 0xff, { 1, 0 } },
	{ "language", "LANGUAGE", { "JAPAN", "ENGLISH", "SPANISH" }, 1, REC + 5, 0xff, seq(0, 3) },
	{ "pause", "PAUSE", { "OFF", "ON" }, 0, REC + 7, 0xff, { 1, 0 } },
	{ "demo_sound", "ADVERTISE SOUND", { "OFF", "ON" }, 1, ADVERTISE, 0x40, { 0x00, 0x40 } },
	{ "free_play", "COIN/CREDIT SETTING", { "OFF", "ON" }, 0, COIN_SETTING, 0xff, { 0x00, FREE_PLAY } },
};

const std::vector<arcade_setting> KIDS = {
	// GAME ASSIGNMENTS (the loader at 0x060477A8 masks each byte as here); byte REC+7's bits 0-1 are the game's own
	// (set from the BIOS region at boot) and are kept
	{ "com_life", "COM LIFE", { "120", "160", "200", "240" }, 1, REC + 0, 0x03, seq(0, 4) },
	{ "vs_life", "VS LIFE", { "120", "160", "200", "240" }, 2, REC + 1, 0x03, seq(0, 4) },
	{ "rounds_cpu", "GAME MATCH (COM)", { "1", "2", "3", "4", "5" }, 1, REC + 2, 0x07, seq(1, 5) },
	{ "rounds_vs", "GAME MATCH (VS)", { "1", "2", "3", "4", "5" }, 1, REC + 3, 0x07, seq(1, 5) },
	{ "ring", "STAGE WIDTH", { "8", "12", "18", "22" }, 2, REC + 4, 0x03, seq(0, 4) },
	{ "difficulty", "ENEMY LEVEL", { "EASY", "NORMAL", "HARD" }, 1, REC + 5, 0x03, seq(0, 3) },
	{ "time", "TIME", { "10", "20", "30", "60" }, 2, REC + 6, 0x07, seq(0, 4) },
	{ "ranking", "RANKING MODE", { "OFF", "ON" }, 0, REC + 7, 0x04, { 0x00, 0x04 } },
	{ "demo_sound", "ADVERTISE SOUND", { "OFF", "ON" }, 1, ADVERTISE, 0x40, { 0x00, 0x40 } },
	{ "free_play", "COIN/CREDIT SETTING", { "OFF", "ON" }, 0, COIN_SETTING, 0xff, { 0x00, FREE_PLAY } },
};

const std::vector<arcade_setting> NONE;   // Die Hard: not mapped yet

} // namespace

const std::vector<arcade_setting> &arcade_settings(game g) { return g == game::vfkids ? KIDS : g == game::vfremix ? REMIX : NONE; }

int arcade_setting_index(game g, const std::string &id)
{
	auto &s = arcade_settings(g);
	for (size_t i = 0; i < s.size(); i++) if (id == s[i].id) return int(i);
	return -1;
}

// The BIOS's own (its routine at 0x060013BC, called from 0x481E): a 32-bit register starting at 0xDEBDEB00, each byte
// ORed into its low 8 bits and shifted out MSB first through 0x10210000 (CRC-CCITT's polynomial in the top half),
// 8 more shifts at the end; the top 16 bits.
uint16_t eeprom_checksum(const uint8_t *e)
{
	uint32_t x = 0xdebdeb00u;
	auto shift8 = [&] { for (int i = 0; i < 8; i++) { bool c = x & 0x80000000u; x <<= 1; if (c) x ^= 0x10210000u; } };
	for (int i = 0x0c; i < 0x44; i++) { x |= e[i]; shift8(); }
	shift8();
	return uint16_t(x >> 16);
}

bool settings_valid(const std::vector<uint8_t> &d)
{
	if (d.size() < 128) return false;
	const uint8_t *e = d.data() + EE;
	if (e[0] != 'S' || e[1] != 'E' || e[2] != 'G' || e[3] != 'A') return false;
	return eeprom_checksum(e) == uint16_t(e[8] << 8 | e[9]);
}

bool settings_read(game g, const std::vector<uint8_t> &d, std::vector<int> &values)
{
	values.clear();
	if (!settings_valid(d)) return false;
	for (auto &s : arcade_settings(g))
	{
		uint8_t c = d[EE + s.offset] & s.mask;
		if (s.offset == COIN_SETTING) { values.push_back(c == FREE_PLAY ? 1 : 0); continue; }   // any of #1-#25 is "off"
		int v = s.def;
		for (size_t i = 0; i < s.codes.size(); i++) if (s.codes[i] == c) v = int(i);
		values.push_back(v);
	}
	return true;
}

bool settings_write(game g, std::vector<uint8_t> &d, const std::vector<int> &values, int region)
{
	auto &defs = arcade_settings(g);
	if (!settings_valid(d) || values.size() != defs.size()) return false;
	for (size_t i = 0; i < defs.size(); i++) if (values[i] >= int(defs[i].codes.size())) return false;
	uint8_t *e = d.data() + EE;
	for (size_t i = 0; i < defs.size(); i++)
	{
		if (values[i] < 0) continue;
		auto &s = defs[i];
		if (s.offset == COIN_SETTING)
		{
			// on: FREE PLAY as the BIOS writes it; off: #1 (1 coin 1 credit) if it was free play, else as it is
			if (values[i] == 1) { e[COIN_SETTING] = FREE_PLAY; e[FREE_FLAG] = 1; }
			else if (e[COIN_SETTING] == FREE_PLAY) { e[COIN_SETTING] = 0; e[FREE_FLAG] = 0; e[0x12] = 1; e[0x13] = 1; }
			continue;
		}
		e[s.offset] = uint8_t((e[s.offset] & ~s.mask) | (s.codes[size_t(values[i])] & s.mask));
	}
	if (g == game::vfremix && region > 0) e[REC] = uint8_t(region);   // (the game's check at 0x06038B28)
	const uint16_t ck = eeprom_checksum(e);
	e[8] = uint8_t(ck >> 8); e[9] = uint8_t(ck);
	for (int i = 4; i < 0x40; i++) e[0x3c + i] = e[i];   // the BIOS's second copy (0x40-0x7B), written with the first
	return true;
}

patch_set free_play_notices(game g)
{
	patch_set s;
	if (g == game::diehard) return s;
	code_patch p;
	if (g == game::vfremix)
	{
		// record 25: cell list (long), width 10, height 2 (words), tile base (long), two words; ours keeps the size
		p.what = "VF Remix: the FREE PLAY image drawn with blank cells";
		p.addr = 0x0602ba4c;
		p.len = 16;
		p.crc = 0x73c09d3cu;
		p.code = { 0x06, 0x0e, 0xa0, 0x00, 0x00, 0x0a, 0x00, 0x02, 0x00, 0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00 };
		s.patches.push_back(p);
		// its new cell list: in the 38 KB that nothing touches after the boot's clear (docs/fixes.md); kept at zero
		s.each_frame.push_back([](board &b) { std::fill(b.wram_h.begin() + 0xea000, b.wram_h.begin() + 0xea028, uint8_t(0)); });
	}
	else
	{
		// in a fight: the string (in turn with PRESS START BUTTON, bottom right)
		p.what = "VF Kids: the fight's FREE PLAY string made spaces";
		p.addr = 0x0603c664;
		p.len = 9;
		p.crc = 0x9dbd988fu;
		p.code = std::vector<uint8_t>(9, uint8_t(' '));
		s.patches.push_back(p);
		// in attract: image 0x95 of the map-image table at 0x0609CF68 (drawn by 0x06011818 from 0x0603BFEA into the
		// NBG2 map's work-RAM copy at 0x060CC000, rows 52-54), 25 x 3 cells whose list is at 0x00239C7C (width, height,
		// then a word per cell, added to 0x10FD). Every cell's word becomes 0xEF43, which gives 0x0040, the blank the
		// layer has around it; the size is kept.
		code_patch q;
		q.what = "VF Kids: the attract's FREE PLAY image drawn with blank cells";
		q.addr = 0x00239c7c;
		q.len = 4 + 2 * 25 * 3;
		q.crc = 0xc77ae95au;
		q.code = { 0x00, 25, 0x00, 3 };
		for (int i = 0; i < 25 * 3; i++) { q.code.push_back(0xef); q.code.push_back(0x43); }
		s.patches.push_back(q);
		// "WINNERS DON'T USE DRUGS" (at boot and in attract after the SEGA logo): the next screen's setup (0x060342A4)
		// shows it (setup 0x06047B20, then 0x06047C30 holds it ~190 frames) when the flag byte 0x060B032C is set and the
		// byte 0x0605F939 is 4; the frame loop (0x06034496) runs its handler on the same test. Both tests' CMP/EQ #4
		// becomes #-1, which a byte read with EXTU.B never equals, so the setup goes straight to the next screen (the
		// title) and the handler never runs. The screen stays dark between them as when the notice is cut short.
		for (auto [at, crc, tail] : { std::tuple{ 0x060342dcu, 0x75d13651u, uint8_t(0x07) }, std::tuple{ 0x060344a6u, 0xecd867ebu, uint8_t(0x04) } })
		{
			code_patch n;
			n.what = "VF Kids: the WINNERS DON'T USE DRUGS notice skipped";
			n.addr = at;
			n.len = 6;
			n.crc = crc;
			n.code = { 0x60, 0x1c, 0x88, 0xff, 0x8b, tail };   // EXTU.B R1,R0; CMP/EQ #-1,R0; BF (as it was)
			s.patches.push_back(n);
		}
	}
	return s;
}

int bios_region(const board &b)
{
	const uint8_t *m = &b.wram_h[0x248];
	const uint32_t v = uint32_t(m[0]) << 24 | m[1] << 16 | m[2] << 8 | m[3];
	return int((v >> 12) & 0xff);
}

} // namespace stv
