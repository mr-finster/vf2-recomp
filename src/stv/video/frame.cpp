// See frame.h. A plain little-endian dump, for tools only (not a save state).
#include "frame.h"
#include <cmath>
#include <cstdio>

namespace stv {

namespace {

struct out
{
	FILE *f;
	template <typename T> void v(const T &x) { std::fwrite(&x, sizeof x, 1, f); }
	template <typename T> void vec(const std::vector<T> &x) { uint32_t n = uint32_t(x.size()); v(n); if (n) std::fwrite(x.data(), sizeof(T), n, f); }
};
struct in
{
	FILE *f;
	bool ok = true;
	template <typename T> void v(T &x) { ok = ok && std::fread(&x, sizeof x, 1, f) == 1; }
	template <typename T> void vec(std::vector<T> &x) { uint32_t n = 0; v(n); if (!ok || n > (64u << 20)) { ok = false; return; } x.resize(n); if (n) ok = ok && std::fread(x.data(), sizeof(T), n, f) == n; }
};

const uint32_t magic = 0x31465453;   // "STF1"
const uint32_t magic2 = 0x32465453;  // "STF2": the same, plus each draw's cmds3d
const uint32_t magic3 = 0x33465453;  // "STF3": the same, plus the stage

} // namespace

bool save_packet(const frame_packet &p, const std::string &path)
{
	FILE *f = std::fopen(path.c_str(), "wb");
	if (!f) return false;
	out o{ f };
	o.v(magic3); o.v(p.frame); o.v(p.vblank_frame);
	o.vec(p.vdp2_regs); o.vec(p.vdp2_vram); o.vec(p.vdp2_cram);
	o.v(p.odd); o.v(p.vdp1_display); o.v(p.vdp1_fb_mode); o.v(p.vdp1_double_interlace); o.v(p.vdp1_tvmr); o.v(p.vdp1_fbcr);
	o.v(p.stage);
	uint32_t n = uint32_t(p.vdp1.size()); o.v(n);
	for (auto &e : p.vdp1)
	{
		o.v(e.kind); o.v(e.fb); o.v(e.tvmr); o.v(e.fbcr); o.v(e.ptmr); o.v(e.ewdr); o.v(e.ewlr); o.v(e.ewrr);
		o.v(e.fb_mode); o.v(e.double_interlace);
		uint8_t has = e.vram ? 1 : 0; o.v(has);
		if (has) o.vec(*e.vram);
		o.vec(e.cmds);
		o.vec(e.cmds3d);
	}
	return std::fclose(f) == 0;
}

bool load_packet(frame_packet &p, const std::string &path)
{
	FILE *f = std::fopen(path.c_str(), "rb");
	if (!f) return false;
	in i{ f };
	uint32_t m = 0; i.v(m);
	if (m != magic && m != magic2 && m != magic3) { std::fclose(f); return false; }
	i.v(p.frame); i.v(p.vblank_frame);
	i.vec(p.vdp2_regs); i.vec(p.vdp2_vram); i.vec(p.vdp2_cram);
	i.v(p.odd); i.v(p.vdp1_display); i.v(p.vdp1_fb_mode); i.v(p.vdp1_double_interlace); i.v(p.vdp1_tvmr); i.v(p.vdp1_fbcr);
	p.stage = -1;
	if (m == magic3) i.v(p.stage);
	uint32_t n = 0; i.v(n);
	if (!i.ok || n > 100000) { std::fclose(f); return false; }
	p.vdp1.resize(n);
	for (auto &e : p.vdp1)
	{
		i.v(e.kind); i.v(e.fb); i.v(e.tvmr); i.v(e.fbcr); i.v(e.ptmr); i.v(e.ewdr); i.v(e.ewlr); i.v(e.ewrr);
		i.v(e.fb_mode); i.v(e.double_interlace);
		uint8_t has = 0; i.v(has);
		if (has) { auto v = std::make_shared<std::vector<uint8_t>>(); i.vec(*v); e.vram = v; }
		i.vec(e.cmds);
		if (m != magic) i.vec(e.cmds3d);
	}
	std::fclose(f);
	return i.ok;
}

void p3d_offsets(const vdp1_event &e, double &ox, double &oy)
{
	ox = oy = 0.5;
	if (!e.vram || e.cmds3d.size() != e.cmds.size()) return;
	const std::vector<uint8_t> &v = *e.vram;
	auto rd = [&](uint32_t a) { return int16_t(uint16_t(v[a & 0x7ffff] << 8 | v[(a + 1) & 0x7ffff])); };
	double sx = 0, sy = 0;
	long count = 0;
	for (size_t i = 0; i < e.cmds.size(); i++)
	{
		const vdp1_cmd3d &k = e.cmds3d[i];
		if (k.valid != 1) continue;
		const uint32_t a = e.cmds[i].addr;
		const int type = rd(a) & 0xf;
		if (type < 2 || type > 4) continue;
		for (int j = 0; j < 4; j++)
		{
			const double dx = rd(a + 0x0c + uint32_t(j) * 4) - double(k.x[j]), dy = rd(a + 0x0e + uint32_t(j) * 4) - double(k.y[j]);
			if (std::fabs(dx) < 2.5 && std::fabs(dy) < 2.5) { sx += dx; sy += dy; count++; }
		}
	}
	if (count < 16) return;
	ox = std::round(2 * (sx / double(count) + 0.5)) / 2;
	oy = std::round(2 * (sy / double(count) + 0.5)) / 2;
}

} // namespace stv
