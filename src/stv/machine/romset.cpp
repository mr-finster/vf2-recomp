#include "romset.h"
#include <cstdio>
#include <cstring>
#include <map>
#include <zlib.h>

namespace stv::romset {
namespace {

struct entry { std::string name; uint32_t crc = 0, csize = 0, usize = 0, offset = 0; uint16_t method = 0; };

uint16_t le16(const uint8_t *p) { return uint16_t(p[0] | p[1] << 8); }
uint32_t le32(const uint8_t *p) { return uint32_t(p[0] | p[1] << 8 | p[2] << 16) | uint32_t(p[3]) << 24; }

// A zip's central directory: every file's name, CRC, sizes and where its data starts.
bool read_dir(const std::vector<uint8_t> &z, std::vector<entry> &out)
{
	if (z.size() < 22) return false;
	size_t e = z.size() - 22;
	while (e > 0 && le32(&z[e]) != 0x06054b50) e--;
	if (le32(&z[e]) != 0x06054b50) return false;
	uint32_t n = le16(&z[e + 10]), off = le32(&z[e + 16]);
	for (uint32_t i = 0; i < n; i++)
	{
		if (off + 46 > z.size() || le32(&z[off]) != 0x02014b50) return false;
		entry en;
		en.method = le16(&z[off + 10]); en.crc = le32(&z[off + 16]);
		en.csize = le32(&z[off + 20]); en.usize = le32(&z[off + 24]);
		uint16_t fl = le16(&z[off + 28]), xl = le16(&z[off + 30]), cl = le16(&z[off + 32]);
		uint32_t local = le32(&z[off + 42]);
		en.name.assign((const char *)&z[off + 46], fl);
		if (local + 30 > z.size()) return false;
		en.offset = local + 30 + le16(&z[local + 26]) + le16(&z[local + 28]);
		out.push_back(en);
		off += 46 + fl + xl + cl;
	}
	return true;
}

bool extract(const std::vector<uint8_t> &z, const entry &en, std::vector<uint8_t> &out)
{
	out.assign(en.usize, 0);
	if (en.offset + en.csize > z.size()) return false;
	if (en.method == 0) { memcpy(out.data(), &z[en.offset], en.usize); }
	else if (en.method == 8)
	{
		z_stream s{};
		if (inflateInit2(&s, -MAX_WBITS) != Z_OK) return false;
		s.next_in = const_cast<Bytef *>(&z[en.offset]); s.avail_in = en.csize;
		s.next_out = out.data(); s.avail_out = en.usize;
		int r = inflate(&s, Z_FINISH);
		inflateEnd(&s);
		if (r != Z_STREAM_END) return false;
	}
	else return false;
	return uint32_t(crc32(0, out.data(), uInt(out.size()))) == en.crc;
}

bool read_file(const std::string &path, std::vector<uint8_t> &out)
{
	FILE *f = std::fopen(path.c_str(), "rb");
	if (!f) return false;
	std::fseek(f, 0, SEEK_END); long n = std::ftell(f); std::fseek(f, 0, SEEK_SET);
	out.resize(size_t(n));
	bool ok = std::fread(out.data(), 1, out.size(), f) == out.size();
	std::fclose(f);
	return ok;
}

// A ROM as MAME's ROM_LOAD lines place it in a 32-bit big-endian region.
enum class how { word_swap, odd_byte, plain };
struct part { const char *name; uint32_t crc; uint32_t size; how h; uint32_t at; std::vector<uint32_t> reload_plain; uint32_t reload_odd = 0; uint32_t first_crc = 0; };

// The cart regions (MAME 0.289 stv.cpp's ROM_START lines, read as documentation of the boards' wiring)
std::vector<part> cart_parts(game g)
{
	if (g == game::vfremix)
		return {
			// 27C040 on the odd bytes, then the same 512 KB again at 0x100001, and plain at 0x200000 and 0x300000.
			// A 1 MB dump of it is accepted: its first half is this chip (first_crc).
			{ "epr17944.13", 0x3304c175, 0x80000, how::odd_byte, 0x0000001, { 0x0200000, 0x0300000 }, 0x0100001, 0x3304c175 },
			{ "mpr17946.2", 0x4cb245f7, 0x400000, how::word_swap, 0x0400000, {} },
			{ "mpr17947.3", 0xfef4a9fb, 0x400000, how::word_swap, 0x0800000, {} },
			{ "mpr17948.4", 0x3e2b251a, 0x400000, how::word_swap, 0x0c00000, {} },
			{ "mpr17949.5", 0xb2ecea25, 0x400000, how::word_swap, 0x1000000, {} },
			{ "mpr17950.6", 0x5b1f981d, 0x400000, how::word_swap, 0x1400000, {} },
			{ "mpr17945.1", 0x03ede188, 0x200000, how::word_swap, 0x1800000, {} },
		};
	if (g == game::diehard)
		return {
			// 1 MB on the odd bytes, then plain at 0x200000 and 0x300000 (the US set's program; Dynamite Deka's
			// fpr19114.13, in the same zip, isn't used)
			{ "fpr19119.13", 0xde5c4f7c, 0x100000, how::odd_byte, 0x0000001, { 0x0200000, 0x0300000 } },
			{ "mpr19115.2", 0x6fe06a30, 0x400000, how::word_swap, 0x0400000, {} },
			{ "mpr19116.3", 0xaf9e627b, 0x400000, how::word_swap, 0x0800000, {} },
			{ "mpr19117.4", 0x74520ff1, 0x400000, how::word_swap, 0x0c00000, {} },
			{ "mpr19118.5", 0x2c9702f0, 0x400000, how::word_swap, 0x1000000, {} },
		};
	return {
		{ "fpr18914.13", 0xcd35730a, 0x100000, how::odd_byte, 0x0000001, { 0x0200000, 0x0300000 } },
		{ "mpr18916.4", 0x4aae3ddb, 0x400000, how::word_swap, 0x0c00000, {} },
		{ "mpr18917.5", 0xedf6edc3, 0x400000, how::word_swap, 0x1000000, {} },
		{ "mpr18918.6", 0xd3a95036, 0x400000, how::word_swap, 0x1400000, {} },
		{ "mpr18915.1", 0x09cc38e5, 0x400000, how::word_swap, 0x1800000, {} },
		{ "mpr18919.8", 0x4ac700de, 0x400000, how::word_swap, 0x1c00000, {} },
		{ "mpr18920.9", 0x0106e36c, 0x400000, how::word_swap, 0x2000000, {} },
		{ "mpr18921.10", 0xc23d51ad, 0x400000, how::word_swap, 0x2400000, {} },
		{ "mpr18922.11", 0x99d0ab90, 0x400000, how::word_swap, 0x2800000, {} },
		{ "mpr18923.12", 0x30a41ae9, 0x400000, how::word_swap, 0x2c00000, {} },
	};
}

struct bios_rev { const char *name; uint32_t crc; bool japan = false; };   // (japan: VF Kids seen in Japanese on it)
const bios_rev BIOSES[] = {
	{ "epr-17952a.ic8", 0xd1be2adf }, // USA 95/04/25 (the reference's)
	{ "epr-20091.ic8", 0x59ed40f4, true }, { "epr-19730.ic8", 0xd0e0889d, true }, { "epr-17951a.ic8", 0x2672f9d8, true },
	{ "epr-17740a.ic8", 0x3e23c81f }, { "epr-23603.ic8", 0xf688ae60 },
};

void place(std::vector<uint8_t> &dst, const std::vector<uint8_t> &src, uint32_t size, how h, uint32_t at)
{
	for (uint32_t i = 0; i < size; i++)
	{
		switch (h)
		{
		case how::word_swap: dst[at + i] = src[i ^ 1]; break;      // ROM_LOAD16_WORD_SWAP into a big-endian region
		case how::odd_byte: dst[at + 2 * i] = src[i]; break;       // ROM_LOAD16_BYTE at an odd offset
		case how::plain: dst[at + i] = src[i]; break;              // ROM_RELOAD_PLAIN
		}
	}
}

} // namespace

result load(const std::string &folder, game g, const std::string &bios)
{
	result r;
	const std::string gzip_name = std::string(game_set_name(g)) + ".zip";
	const char *gzip = gzip_name.c_str();
	// every ROM by CRC, from both zips (the game zip may carry the BIOS too)
	std::map<uint32_t, std::pair<std::vector<uint8_t> *, entry>> by_crc;
	std::vector<uint8_t> zips[2];
	const char *names[2] = { "stvbios.zip", gzip };
	for (int k = 0; k < 2; k++)
	{
		if (!read_file(folder + "/" + names[k], zips[k])) { if (k == 1) { r.error = std::string("can't read ") + names[k]; return r; } continue; }
		std::vector<entry> dir;
		if (!read_dir(zips[k], dir)) { r.error = std::string(names[k]) + " isn't a zip"; return r; }
		for (auto &e : dir) by_crc[e.crc] = { &zips[k], e };
	}
	auto get = [&](uint32_t crc, std::vector<uint8_t> &out) {
		auto it = by_crc.find(crc);
		return it != by_crc.end() && extract(*it->second.first, it->second.second, out);
	};
	// the BIOS
	std::vector<uint8_t> data;
	for (auto &b : BIOSES)
	{
		if (!bios.empty() && bios != b.name) continue;
		if (get(b.crc, data) && data.size() == 0x80000) { r.bios.assign(0x80000, 0); place(r.bios, data, 0x80000, how::word_swap, 0); r.bios_name = b.name; r.bios_is_japan = b.japan; break; }
	}
	for (auto &b : BIOSES)   // (Japan's too, for the host's Region)
		if (b.japan && get(b.crc, data) && data.size() == 0x80000) { r.bios_japan.assign(0x80000, 0); place(r.bios_japan, data, 0x80000, how::word_swap, 0); r.bios_japan_name = b.name; break; }
	if (r.bios.empty()) { r.error = "no ST-V BIOS found in stvbios.zip" + (bios.empty() ? std::string() : " (" + bios + ")"); return r; }
	// the EEPROM's default: MAME gives only its "stvbios" set an "eeprom" region (stvbios.nv); the games' sets have
	// none, so their EEPROM starts as all ones (nvram_default). r.eeprom stays empty.
	// the cart
	r.cart.assign(0x3000000, 0);
	for (auto &p : cart_parts(g))
	{
		bool ok = get(p.crc, data) && data.size() == p.size;
		if (!ok && p.first_crc)
		{
			// a larger dump whose first part is this chip (VF Remix's 1 MB epr17944.13)
			for (auto &kv : by_crc)
				if (kv.second.second.name == p.name && extract(*kv.second.first, kv.second.second, data) && data.size() > p.size &&
						uint32_t(crc32(0, data.data(), p.size)) == p.first_crc) { data.resize(p.size); ok = true; break; }
		}
		if (!ok) { r.error = std::string("missing or wrong: ") + p.name + " in " + gzip; return r; }
		place(r.cart, data, p.size, p.h, p.at);
		if (p.reload_odd) place(r.cart, data, p.size, how::odd_byte, p.reload_odd);
		for (uint32_t at : p.reload_plain) place(r.cart, data, p.size, how::plain, at);
	}
	r.ok = true;
	return r;
}

holds identify(const std::string &zip, game g)
{
	std::vector<uint8_t> z;
	std::vector<entry> dir;
	if (!read_file(zip, z) || !read_dir(z, dir)) return holds::neither;
	std::map<uint32_t, const entry *> crcs;
	std::map<std::string, const entry *> names;
	for (auto &e : dir) { crcs[e.crc] = &e; names[e.name] = &e; }
	bool cart = true;
	for (auto &p : cart_parts(g))
		if (!crcs.count(p.crc) && !(p.first_crc && names.count(p.name))) { cart = false; break; }
	if (cart) return holds::cart;
	for (auto &b : BIOSES) if (crcs.count(b.crc)) return holds::bios;
	return holds::neither;
}

bool has_bios(const std::string &zip)
{
	std::vector<uint8_t> z;
	std::vector<entry> dir;
	if (!read_file(zip, z) || !read_dir(z, dir)) return false;
	for (auto &e : dir) for (auto &b : BIOSES) if (e.crc == b.crc) return true;
	return false;
}

} // namespace stv::romset
