// Changes to the games' code in work RAM, for options the arcade didn't have (widescreen first). Ours.
//
// A patch names an address, the CRC-32 of the bytes it expects there (the game's own code, so no game bytes are
// kept here), and our replacement instructions. The host calls apply() at each frame update; a patch goes in only
// where the expected code is present, so a reload of that code (the boot copy, overlays) is patched again and
// anything else is left alone. MAME's SH-2 fetches from memory each time (no instruction cache contents), so a
// patched instruction takes effect at once.
//
// Patches change what the game does: runs with them on no longer match the reference, and both sides of an online
// match must agree on them.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace stv {

struct board;

struct code_patch
{
	std::string what;                 // plain words: what it changes
	uint32_t addr = 0;                // SH-2 address in WRAM-H (0x06xxxxxx) or WRAM-L (0x002xxxxx)
	uint32_t len = 0;                 // bytes checked and replaced
	uint32_t crc = 0;                 // CRC-32 (zlib's) of the game's bytes there
	std::vector<uint8_t> code;        // ours: len bytes, big-endian
};

struct patch_set
{
	std::vector<code_patch> patches;
	// run by apply() after the code patches, at every frame update: work the host does itself, e.g. finishing a value
	// a patch left in work RAM. Before the frame is captured, so what it changes is in that frame's picture.
	std::vector<std::function<void(board &)>> each_frame;
	uint64_t applied = 0;             // times a patch went in
	void apply(board &b);
};

uint32_t crc32_of(const uint8_t *p, size_t n);

} // namespace stv
