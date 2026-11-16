// See patches.h.
#include "patches.h"
#include "stv.h"
#include <zlib.h>

namespace stv {

uint32_t crc32_of(const uint8_t *p, size_t n) { return uint32_t(crc32(0, p, uInt(n))); }

void patch_set::apply(board &b)
{
	for (auto &p : patches)
	{
		std::vector<uint8_t> *ram = nullptr;
		if ((p.addr & 0x07f00000) == 0x06000000) ram = &b.wram_h;
		else if ((p.addr & 0x07f00000) == 0x00200000) ram = &b.wram_l;
		if (!ram || p.code.size() != p.len) continue;
		const uint32_t off = p.addr & 0xfffff;
		if (off + p.len > ram->size()) continue;
		uint8_t *at = ram->data() + off;
		if (crc32_of(at, p.len) != p.crc) continue;   // not the code we expect (not loaded yet, or already patched)
		std::copy(p.code.begin(), p.code.end(), at);
		if (ram == &b.wram_h && b.rec) b.rec->code_written(off, int(p.len));   // (the recompiler stops running the old code)
		applied++;
	}
	for (auto &f : each_frame) f(b);
}

} // namespace stv
