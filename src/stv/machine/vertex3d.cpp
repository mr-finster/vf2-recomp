// See vertex3d.h and docs/vertex3d.md. Ours: the games' formulas below were read from their code (addresses given);
// nothing is copied from them.
#include "vertex3d.h"
#include "../video/frame.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>
#include <vector>

namespace stv {

namespace {

uint32_t rd32(const std::vector<uint8_t> &m, uint32_t a) { a &= 0xffffc; return uint32_t(m[a]) << 24 | uint32_t(m[a + 1]) << 16 | uint32_t(m[a + 2]) << 8 | m[a + 3]; }
uint32_t rdv32(const std::vector<uint8_t> &m, uint32_t a) { a &= 0x7fffc; return uint32_t(m[a]) << 24 | uint32_t(m[a + 1]) << 16 | uint32_t(m[a + 2]) << 8 | m[a + 3]; }
bool in_wram_h(uint32_t a) { return (a & 0x07f00000) == 0x06000000; }

// a polygon as the game's code made it: its four corners as VDP1 will get them (x << 16 | y, as in the command), and
// the same corners before rounding, with 1/depth
struct key
{
	uint32_t c[4];
	bool operator==(const key &o) const { return c[0] == o.c[0] && c[1] == o.c[1] && c[2] == o.c[2] && c[3] == o.c[3]; }
};
struct key_hash
{
	size_t operator()(const key &k) const
	{
		uint64_t h = 1469598103934665603ull;
		for (uint32_t v : k.c) { h ^= v; h *= 1099511628211ull; }
		return size_t(h);
	}
};
struct poly
{
	key k;                            // its corners as the command will have them
	float x[4], y[4], w[4];
	uint32_t id;
	bool ok;                          // false: the game's code made this polygon but we couldn't follow it (refuse it)
	bool scenery;                     // one of the stage's own models (VF Remix's third and fourth projections: the ring's edge)
	bool past;                        // a corner past the camera (VF Remix: projected with the depth's size, so mirrored)
	uint64_t seq;                     // the publish it went out with
};
uint32_t mix(uint32_t a, uint32_t b, uint32_t c)
{
	uint64_t h = 1469598103934665603ull;
	for (uint32_t v : { a, b, c }) { h ^= v; h *= 1099511628211ull; }
	const uint32_t r = uint32_t(h ^ (h >> 32));
	return r ? r : 1;
}

// one corner before rounding: x, y in VDP1 coordinates (as the command's own), w = 1/depth; ok when the game's own
// rounding of it gives the packed point the game stored
struct vert { float x = 0, y = 0, w = 0; uint32_t packed = 0; bool ok = false, past = false; };

struct impl : vertex3d
{
	board &b;
	game g;
	void (*prev_trace[2])(void *, sh2::cpu &, uint32_t, uint16_t) = {};
	void *prev_ctx[2] = {};
	std::function<void(vdp1_event &)> prev_list;
	// Polygons by the slot the game keeps them in (VF Remix: the polygon's entry in its sort buffers; VF Kids: the
	// command it builds in work RAM). New ones wait in `pending` until the game publishes them to VDP1 (VF Remix:
	// its command builder starts; VF Kids: the DMA of its command buffers starts), then replace what that slot held.
	// A slot the game doesn't rebuild keeps its polygon, as the game keeps the command.
	std::unordered_map<uint32_t, poly> pending, published;
	std::unordered_map<key, std::vector<uint32_t>, key_hash> by_corners;   // published slots by their corners
	std::unordered_map<uint64_t, uint32_t> occurrence;   // (who, face) -> polygons made from that face since publishing
	std::unordered_map<uint32_t, vert> verts;            // VF Kids: projection record address -> its corner
	uint64_t publishes = 0;
	stats st;

	impl(board &bb) : b(bb), g(bb.which_game) {}

	const stats &counts() const override { return st; }

	bool traced = false;                                  // fell back to the per-instruction trace hook
	bool attached = false;

	void detach() override
	{
		if (!attached) return;
		attached = false;
		for (int c = 0; c < 2; c++)
		{
			if (traced) { b.cpu[c]->trace = prev_trace[c]; b.cpu[c]->trace_ctx = prev_ctx[c]; }
			else { b.cpu[c]->unwatch_all(); b.cpu[c]->watch = nullptr; b.cpu[c]->watch_ctx = nullptr; }
		}
		b.v1.on_list_recorded = prev_list;
	}
	~impl() override { detach(); }

	// the PCs looked at (each is also checked against the instruction the game has there)
	std::vector<uint32_t> pcs() const
	{
		if (g == game::vfremix) return { 0x060249c0, 0x06024e70, 0x06025232, 0x060255a6, 0x06027582, 0x0602760c };
		return { 0x0602a96c, 0x0602a84e, 0x0602aae0, 0x0602e5c6, 0x0602e798, 0x06051428 };
	}

	static void on_watch(void *ctx, sh2::cpu &c, uint32_t pc, uint16_t op)
	{
		impl &s = *static_cast<impl *>(ctx);
		s.check(&c == static_cast<sh2::cpu *>(s.b.cpu[0].get()) ? 0 : 1, c, pc, op);
	}
	static void on_trace(void *ctx, sh2::cpu &c, uint32_t pc, uint16_t op)
	{
		impl &s = *static_cast<impl *>(ctx);
		const int which = &c == static_cast<sh2::cpu *>(s.b.cpu[0].get()) ? 0 : 1;
		if ((pc & 0xfff00000) == 0x06000000) s.check(which, c, pc, op);
		if (s.prev_trace[which]) s.prev_trace[which](s.prev_ctx[which], c, pc, op);
	}

	void check(int which, sh2::cpu &c, uint32_t pc, uint16_t op)
	{
		// each hook is checked against the instruction the game has there, so other code at the address is left alone
		if (g == game::vfremix)
		{
			// the end of each polygon's set-up (master 0x060249C0, slave 0x06024E70): MOV.L @(disp,PC),R0 in both
			if (which == 0 && pc == 0x060249c0 && op == 0xd008) remix_face(which, c, 0x060ee000, false);
			else if (which == 1 && pc == 0x06024e70 && op == 0xd008) remix_face(which, c, 0x060ef000, false);
			// the slave's third copy (projection 0x060250A6-0x06025128, polygons up to 0x06025232), quads only: the
			// stage's own models, e.g. the ring's edge
			else if (which == 1 && pc == 0x06025232 && op == 0xd00c) remix_face(which, c, 0x060ee000, true);
			// its fourth copy (projection 0x06025412-0x06025494, polygons up to 0x060255A6), the same: the stage's models
			// in the round intros and replays (their cameras), the ring's edge among them
			else if (pc == 0x060255a6 && op == 0xd00a) remix_face(which, c, 0x060ee000, true);
			// the command builder's two entries (master): the pass is complete, its polygons go to VDP1
			else if (which == 0 && ((pc == 0x06027582 && op == 0xd513) || (pc == 0x0602760c && op == 0xd512))) publish();
			return;
		}
		if (pc == 0x0602a96c && op == 0x5300) kids_vertex(c);
		else if (op == 0x5550 && (pc == 0x0602a84e || pc == 0x0602aae0 || pc == 0x0602e5c6 || pc == 0x0602e798)) kids_face(which, c, pc);
		// the master starts the SCU DMA that copies the command buffers to VDP1
		else if (which == 0 && pc == 0x06051428 && op == 0xd01c) publish();
	}

	void add(uint32_t slot, const poly &p)
	{
		pending[slot] = p;
		st.polys++;
		if (!p.ok) st.polys_bad++;
	}
	void publish()
	{
		if (pending.empty()) return;
		publishes++;
		for (auto &[slot, p] : pending)
		{
			p.seq = publishes;
			auto old = published.find(slot);
			if (old != published.end())
			{
				auto &v = by_corners[old->second.k];
				v.erase(std::remove(v.begin(), v.end(), slot), v.end());
				if (v.empty()) by_corners.erase(old->second.k);
			}
			published[slot] = p;
			by_corners[p.k].push_back(slot);
		}
		pending.clear();
		occurrence.clear();
	}
	uint32_t next_id(int who, uint32_t face)
	{
		const uint32_t n = occurrence[uint64_t(uint32_t(who)) << 32 | face]++;
		return mix(uint32_t(who), face, n);
	}

	// VF Remix (master 0x060247F2-0x06024874, slave 0x06024CA2-0x06024D24 and 0x060250A6-0x06025128): per vertex,
	// view x, y, z (16.16) at +0, +4, +8 of a 16-byte record; d = |z| + 0x100; q = 0x351'7DBE0000 / d (the divide
	// unit, 64 by 32 bits); screen x = 2 * hi32(x * q) + 351 and y = 27 - hi32(y * q), each hi32 cut to 16 bits, stored
	// as words at +0x0C, +0x0E. Unrounded: the same with hi32 taken as a fraction (so x is up to 2 dots right of the
	// game's, y up to 1 above: the game rounds down, in 352-wide units across).
	bool remix_vertex(uint32_t rec, vert &v) const
	{
		const auto &m = b.wram_h;
		const int32_t x = int32_t(rd32(m, rec)), y = int32_t(rd32(m, rec + 4)), z = int32_t(rd32(m, rec + 8));
		const uint32_t packed = rd32(m, rec + 0x0c);
		v.past = z <= 0;   // (past the camera: the game keeps a polygon with any corner in front, z > 0, 0x060255AA)
		const uint32_t d = (z < 0 ? 0u - uint32_t(z) : uint32_t(z)) + 0x100u;
		if (d == 0) return false;
		const int64_t q = int64_t(0x3517dbe0000ll / int64_t(d));
		if (q <= 0 || q > 0x7fffffff) return false;
		const int64_t px = int64_t(x) * q, py = int64_t(y) * q;
		const int16_t sx = int16_t(2 * int16_t(px >> 32) + 351), sy = int16_t(27 - int16_t(py >> 32));
		if ((uint32_t(uint16_t(sx)) << 16 | uint16_t(sy)) != packed) return false;
		// the cut to 16 bits must not have changed anything for the unrounded value to mean the same point
		if ((px >> 32) != int16_t(px >> 32) || (py >> 32) != int16_t(py >> 32)) return false;
		v.x = float(2.0 * (double(px) / 4294967296.0) + 351.0);
		v.y = float(27.0 - double(py) / 4294967296.0);
		v.w = float(65536.0 / double(d));
		v.packed = packed;
		v.ok = true;
		return true;
	}

	// at 0x060249C0 / 0x06024E70 the polygon's entry is written: R8 = entry + 0x0C (its four points, which the
	// builder 0x06027582 / 0x0602760C copies as they are into the command's XA..YD), R14 = the face record + 12,
	// whose bytes +8..+11 are the vertex indices (a 16-byte record each from `base`), R12 != 0 for a triangle (the
	// fourth point is the third again)
	void remix_face(int which, sh2::cpu &c, uint32_t base, bool quads)
	{
		const uint32_t *r = c.m_sh2_state->r;
		const uint32_t entry = r[8], face = r[14] - 12;
		if (!in_wram_h(entry) || !in_wram_h(face)) return;
		poly p{};
		key &k = p.k;
		for (int i = 0; i < 4; i++) k.c[i] = rd32(b.wram_h, entry + uint32_t(i) * 4);
		p.id = next_id(which, face & 0xfffff);
		p.ok = true;
		p.scenery = quads;
		const bool tri = !quads && r[12] != 0;
		for (int i = 0; i < 4; i++)
		{
			const int src = (tri && i == 3) ? 2 : i;
			const uint8_t idx = b.wram_h[(face + 8 + uint32_t(src)) & 0xfffff];
			vert v;
			const bool got = remix_vertex(base + uint32_t(idx) * 16, v);
			p.past = p.past || v.past;
			if (!got || v.packed != k.c[i])
			{
				if (std::getenv("VERTEX3D_DEBUG") && st.polys_bad < 20)
					std::fprintf(stderr, "refused: cpu%d base %08x quads %d tri %d corner %d idx %u entry %08x want %08x rec %08x frame %llu\n", which, base, quads, tri, i, idx,
						entry, k.c[i], rd32(b.wram_h, base + uint32_t(idx) * 16 + 12), (unsigned long long)b.frame);
				p.ok = false;
				break;
			}
			p.x[i] = v.x; p.y[i] = v.y; p.w[i] = v.w;
		}
		add(entry - 0x0c, p);
	}

	// VF Kids (0x0602A912-0x0602A984, the projection all four polygon builders call, run by both CPUs; records from
	// 0x06097A98 and 0x06098298): per vertex, view x, y, z
	// are whole numbers (the matrix product's high word plus the translation); z picks an entry of the reciprocal
	// table at 0x06093E94 (z / 4 below 4096, z / 32 + 896 above), whose two longs mx, my scale x and y; the record (8
	// bytes from R12) gets screen x = bits 16-31 of x * mx and y = bits 16-31 of y * my, centred on 352, 224.
	// At 0x0602A96C: R1 = x, R2 + R7 = y, R11 = z, R0 = the table entry, R12 = the record.
	void kids_vertex(sh2::cpu &c)
	{
		const uint32_t *r = c.m_sh2_state->r;
		const uint32_t rec = r[12], tab = r[0];
		if (!in_wram_h(rec) || !in_wram_h(tab)) return;
		const int32_t x = int32_t(r[1]), y = int32_t(r[2] + r[7]), z = int32_t(r[11]);
		const int32_t mx = int32_t(rd32(b.wram_h, tab)), my = int32_t(rd32(b.wram_h, tab + 4));
		const int64_t px = int64_t(x) * mx, py = int64_t(y) * my;
		vert v;
		v.packed = uint32_t(uint32_t(px) >> 16) << 16 | (uint32_t(py) >> 16 & 0xffff);
		v.ok = z > 0 && px >= INT32_MIN && px <= INT32_MAX && py >= INT32_MIN && py <= INT32_MAX
			&& (px >> 16) == int16_t(px >> 16) && (py >> 16) == int16_t(py >> 16);
		v.x = float(double(px) / 65536.0);
		v.y = float(double(py) / 65536.0);
		v.w = float(256.0 / double(z > 0 ? z : 1));
		verts[rec] = v;
	}

	// the four builders (0x0602A734, 0x0602A9D4, 0x0602E4B0, 0x0602E66C) each copy a polygon's four record points into
	// the command's XA..YD; just before, R5-R8 are the records' addresses, R13 the face, R11 the command
	void kids_face(int which, sh2::cpu &c, uint32_t pc)
	{
		const uint32_t *r = c.m_sh2_state->r;
		poly p{};
		key &k = p.k;
		p.ok = true;
		for (int i = 0; i < 4; i++)
		{
			const uint32_t rec = r[5 + i];
			if (!in_wram_h(rec)) return;
			k.c[i] = rd32(b.wram_h, rec);
			auto it = verts.find(rec);
			if (it == verts.end() || !it->second.ok || it->second.packed != k.c[i]) { p.ok = false; continue; }
			p.x[i] = it->second.x; p.y[i] = it->second.y; p.w[i] = it->second.w;
		}
		p.id = next_id(int(pc & 0xffff) << 1 | which, r[13] & 0xfffff);
		add(r[11], p);
	}

	// a list has been recorded: fill its cmds3d
	void on_list(vdp1_event &e)
	{
		const auto t0 = std::chrono::steady_clock::now();
		st.lists++;
		e.cmds3d.assign(e.cmds.size(), vdp1_cmd3d{});
		const std::vector<uint8_t> &vram = *e.vram;
		for (size_t i = 0; i < e.cmds.size(); i++)
		{
			const uint32_t a = e.cmds[i].addr;
			const int type = int(rdv32(vram, a) >> 16) & 0xf;
			st.cmds++;
			if (type == 2) st.distorted++;
			if (type < 2 || type > 4) continue;   // sprites and lines: no 3D
			key k;
			for (int j = 0; j < 4; j++) k.c[j] = rdv32(vram, a + 0x0c + uint32_t(j) * 4);
			auto it = by_corners.find(k);
			if (it == by_corners.end()) continue;
			// the most recently published slot with these corners (VF Kids builds into two buffers in turn, so the same
			// polygon can sit in both, a frame apart; the newer went to VDP1); slots published together must agree
			const poly *best = nullptr;
			bool clash = false;
			for (uint32_t slot : it->second)
			{
				const poly &p = published[slot];
				if (!best || p.seq > best->seq) { best = &p; clash = false; }
				else if (p.seq == best->seq && !same(p, *best)) clash = true;
			}
			if (clash && std::getenv("VERTEX3D_DEBUG") && st.ambiguous < 12)
			{
				std::fprintf(stderr, "ambiguous %08x %08x %08x %08x:", k.c[0], k.c[1], k.c[2], k.c[3]);
				for (uint32_t slot : it->second) { const poly &p = published[slot]; std::fprintf(stderr, " [slot %08x id %08x x0 %.3f y0 %.3f w0 %.4f ok %d]", slot, p.id, p.x[0], p.y[0], p.w[0], p.ok); }
				std::fprintf(stderr, "\n");
			}
			if (best && !clash && best->past)
			{
				// a corner past the camera (VF Remix: the game projects it with its depth's size, so it lands mirrored, a
				// spike off the ring's edge): marked (valid 2), its corners its words, no id (not blended); Crisp leaves
				// it out (gpu_vdp1.cpp, as a thrown corner), Arcade draws the command as the board did
				vdp1_cmd3d &d = e.cmds3d[i];
				for (int j = 0; j < 4; j++) { d.x[j] = float(int16_t(k.c[j] >> 16)); d.y[j] = float(int16_t(k.c[j] & 0xffff)); d.w[j] = 1; }
				d.valid = 2;
				d.scenery = best->scenery ? 1 : 0;
				st.past++;
				continue;
			}
			if (!best || clash || !best->ok) { if (clash) st.ambiguous++; continue; }
			vdp1_cmd3d &d = e.cmds3d[i];
			for (int j = 0; j < 4; j++)
			{
				d.x[j] = best->x[j]; d.y[j] = best->y[j]; d.w[j] = best->w[j];
				const double dx = std::fabs(double(best->x[j]) - double(int16_t(k.c[j] >> 16)));
				const double dy = std::fabs(double(best->y[j]) - double(int16_t(k.c[j] & 0xffff)));
				st.worst_dx = std::max(st.worst_dx, dx);
				st.worst_dy = std::max(st.worst_dy, dy);
			}
			d.id = best->id;
			d.valid = 1;
			d.scenery = best->scenery ? 1 : 0;
			if (type == 2) st.matched++;
		}
		st.host_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
		if (prev_list) prev_list(e);
	}
	static bool same(const poly &a, const poly &b)
	{
		if (a.ok != b.ok) return false;
		for (int j = 0; j < 4; j++)
			if (a.x[j] != b.x[j] || a.y[j] != b.y[j] || a.w[j] != b.w[j]) return false;
		return true;
	}
};

} // namespace

std::unique_ptr<vertex3d> vertex3d::attach(board &b)
{
	if (b.which_game != game::vfremix && b.which_game != game::vfkids) return nullptr;
	auto s = std::make_unique<impl>(b);
	// the SH-2s' PC watch (a table lookup an instruction) if it's free and every PC gets a slot; else the trace hook
	// (a call an instruction, chained to whatever was there)
	bool watch_ok = b.cpu[0]->watch == nullptr && b.cpu[1]->watch == nullptr;
	for (int c = 0; c < 2 && watch_ok; c++)
		for (uint32_t pc : s->pcs()) watch_ok = watch_ok && b.cpu[c]->watch_pc(pc);
	for (int c = 0; c < 2; c++)
	{
		if (watch_ok) { b.cpu[c]->watch = &impl::on_watch; b.cpu[c]->watch_ctx = s.get(); continue; }
		b.cpu[c]->unwatch_all();
		s->prev_trace[c] = b.cpu[c]->trace;
		s->prev_ctx[c] = b.cpu[c]->trace_ctx;
		b.cpu[c]->trace = &impl::on_trace;
		b.cpu[c]->trace_ctx = s.get();
	}
	s->traced = !watch_ok;
	s->attached = true;
	s->prev_list = b.v1.on_list_recorded;
	impl *p = s.get();
	b.v1.on_list_recorded = [p](vdp1_event &e) { p->on_list(e); };
	return s;
}

} // namespace stv
