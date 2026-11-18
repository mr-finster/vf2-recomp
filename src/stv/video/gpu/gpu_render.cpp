// See gpu_render.h. The SDL_GPU side, as VF1 Recomp's gpu3d_sdlgpu.cpp does it: compute pipelines from the
// precompiled shaders (gpu_shaders.h: SPIR-V, MSL, DXIL when built), storage buffers grown as needed, one upload a
// packet through a transfer buffer, then one command buffer: VDP1's erases and lists in order, VDP2's planes, the
// composition into one of a few output textures used in turn.
#include "gpu_render.h"
#include "gpu_shaders.h"
#include "gpu_vdp1.h"
#include "gpu_vdp2.h"
#include "../render.h"
#include "../vdp2_draw.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <unordered_map>

namespace stv {

using namespace gpu;

namespace {

using clk = std::chrono::steady_clock;
double ms_since(clk::time_point t) { return std::chrono::duration<double, std::milli>(clk::now() - t).count(); }

struct shader_src
{
	const uint8_t *spv; size_t spv_n;
	const uint8_t *dxil; size_t dxil_n;
	const char *msl; size_t msl_n;
	const uint32_t *binds;
	uint32_t tx, ty;
	const char *name;
};
#define SHADER(n, x, y) shader_src{ gpu_##n##_spv, gpu_##n##_spv_size, gpu_##n##_dxil, gpu_##n##_dxil_size, gpu_##n##_msl, gpu_##n##_msl_size, gpu_##n##_binds, x, y, #n }

const int textures_in_turn = 3;

} // namespace

struct gpu_renderer::impl
{
	SDL_GPUDevice *dev = nullptr;
	bool own = false;
	char name[96] = "sdl_gpu";
	SDL_GPUComputePipeline *p_erase = nullptr, *p_mame = nullptr, *p_hwedges = nullptr, *p_hwlines = nullptr, *p_compose = nullptr, *p_mix = nullptr, *p_plane = nullptr;
	SDL_GPUComputePipeline *p_cuts = nullptr;   // 3D primitives' end codes
	SDL_GPUComputePipeline *p_post = nullptr;   // the blends the 3D asks for, after the composition
	SDL_GPUComputePipeline *p_wing[5] = {};   // the widescreen wings: plan, dots, shape, borrow, fill

	gpu_vdp1 v1;
	gpu_vdp2 v2;
	mame_quirks quirks;
	int pending_scale = 1;

	struct buf { SDL_GPUBuffer *b = nullptr; uint32_t size = 0; };
	buf fb[2];
	// the blends VDP1's 3D asks VDP2's post pass for (gpu_shared.h: anti-aliased nearest, edge anti-aliasing): an aux
	// word beside each framebuffer word (2: the in-between pictures' framebuffer), as many as the framebuffer mode in
	// use has (made when first needed, cleared when made); a small stand-in to bind when there are none
	frame_packet snapped;                     // (apply: the packet with its ring-edge strips snapped, when they were)
	bool sharp = false, edge_aa = false, aux_clear = false, hide_thrown = false, floor_with_3d = false;
	// Lighting (set_lighting): the mode and the light of each stage
	int light_mode = 0;
	light_set lights;
	buf aux[3], rw_dummy;
	uint32_t aux_cells = 0;                   // the aux words each of aux[] has
	buf pic_b;                                // the composed picture again, for the post pass
	struct fbset { SDL_GPUBuffer *w, *a; };
	bool post() const { return (sharp || edge_aa) && aux_cells > 0; }
	fbset fbs(int which)
	{
		SDL_GPUBuffer *w = which == 2 ? sfb.b : fb[which].b;
		if (!post()) return fbset{ w, rw_dummy.b };
		return fbset{ w, aux[which].b };
	}
	// the aux words for `cells` framebuffer words (cleared when made)
	bool aux_buffers(uint32_t cells)
	{
		if (!(sharp || edge_aa) || cells <= aux_cells) return true;
		for (buf &b : aux)
		{
			if (b.b) { SDL_ReleaseGPUBuffer(dev, b.b); b = buf{}; }
			if (!grow(b, cells * 4, true)) { aux_cells = 0; return false; }
		}
		aux_cells = cells;
		aux_clear = true;
		return true;
	}
	void clear_aux(SDL_GPUCommandBuffer *cb)
	{
		if (!aux_clear) return;
		for (buf &b : aux) whole_fb_pass(cb, fbset{ b.b, rw_dummy.b }, 2, aux_cells);
		aux_clear = false;
	}
	uint32_t fb_cells = 0;
	uint32_t serial[2] = { 1, 1 };
	bool fb_clear = false;
	struct list_bufs { buf vram, prims, segs, shade, lines, p3d, cuts; std::shared_ptr<const std::vector<uint8_t>> vram_of; };
	std::vector<list_bufs> lb;
	buf v2frame_b, v2data, v2pens, v2lines, plane, dummy;
	buf shade_table;                          // MAME's Gouraud table (v1shade a fine row)
	buf wtex, wplan, wedge, wdots;            // the widescreen wings: texture, plans, edge regions, wing dots
	uint32_t plane_used = 0;

	std::vector<SDL_GPUTexture *> tex, retired;   // retired: earlier sizes', kept while a player may hold them
	std::vector<SDL_GPUFence *> fence;
	int tex_w = 0, tex_h = 0, tex_next = 0, tex_cur = -1;
	uint64_t tex_gen = 0;
	SDL_GPUTransferBuffer *up = nullptr, *down = nullptr;
	uint32_t up_size = 0, down_size = 0;

	int w = 0, h = 0;
	std::vector<uint32_t> pic;
	bool pic_valid = false;
	bool wait = false, wait_apart = true;
	timing last;

	int widen_l = 0, widen_r = 0, widen_edge = 0;   // VDP1's widescreen widening for the packet being applied

	// smooth motion: what each framebuffer holds (its erase and the lists drawn since, which can be drawn again), and
	// the pictures VDP1 has shown, a game update each (a list showing the same 3D as the one before is the same update),
	// and the backdrop's glide carried from picture to picture (gpu_vdp2's scroll_glide)
	// (a list's camera, for Lighting: the floor's turn and the stage of the packet it was drawn in)
	struct camera { bool floor = false; double yaw = 0; int stage = -1; };
	struct content { bool base = false; v1erase erase{}; int wl = 0, wr = 0, edge = 0; std::vector<vdp1_event> draws; uint64_t id = 0, drawn = 0; camera cam; };   // drawn: the packet its last list was drawn in
	struct update { uint64_t start = 0; content c; };
	bool smooth = false;
	content fbc[2];
	uint64_t content_ids = 0, shown_id = 0;
	std::deque<update> updates;
	gpu_vdp2::scroll_glide glide;
	buf sfb;                                  // the in-between pictures' framebuffer
	uint32_t sserial = 1;
	bool sfb_clear = true;
	std::vector<gpu_vdp1::list> slists;
	std::vector<list_bufs> slb;
	std::vector<vdp1_event> sevents;
	const content *sown = nullptr;   // (the content sevents were copied from: their commands' own 3D)

	// per packet (kept to reuse their memory)
	std::vector<gpu_vdp1::list> lists;
	std::vector<const vdp1_event *> list_event;
	gpu_vdp2::frame_data fd;

	~impl()
	{
		if (!dev) return;
		SDL_WaitForGPUIdle(dev);
		for (SDL_GPUFence *&f : fence) if (f) SDL_ReleaseGPUFence(dev, f);
		for (SDL_GPUComputePipeline *p : { p_erase, p_mame, p_hwedges, p_hwlines, p_compose, p_mix, p_plane, p_cuts, p_post }) if (p) SDL_ReleaseGPUComputePipeline(dev, p);
		for (SDL_GPUComputePipeline *p : p_wing) if (p) SDL_ReleaseGPUComputePipeline(dev, p);
		for (SDL_GPUTexture *t : tex) SDL_ReleaseGPUTexture(dev, t);
		for (SDL_GPUTexture *t : retired) SDL_ReleaseGPUTexture(dev, t);
		auto rel = [&](buf &b) { if (b.b) SDL_ReleaseGPUBuffer(dev, b.b); b = buf{}; };
		rel(fb[0]); rel(fb[1]);
		for (buf &b : aux) rel(b);
		rel(rw_dummy); rel(pic_b);
		for (auto &l : lb) { rel(l.vram); rel(l.prims); rel(l.segs); rel(l.shade); rel(l.lines); rel(l.p3d); rel(l.cuts); }
		rel(v2frame_b); rel(v2data); rel(v2pens); rel(v2lines); rel(plane); rel(dummy); rel(shade_table);
		rel(wtex); rel(wplan); rel(wedge); rel(wdots);
		if (up) SDL_ReleaseGPUTransferBuffer(dev, up);
		if (down) SDL_ReleaseGPUTransferBuffer(dev, down);
		if (own) SDL_DestroyGPUDevice(dev);
	}

	bool init()
	{
		const SDL_GPUShaderFormat fm = SDL_GetGPUShaderFormats(dev);
		const bool msl = fm & SDL_GPU_SHADERFORMAT_MSL, spirv = fm & SDL_GPU_SHADERFORMAT_SPIRV;
		const bool dxil = (fm & SDL_GPU_SHADERFORMAT_DXIL) && gpu_v2_compose_dxil_size > 0;
		if (!msl && !spirv && !dxil) { std::fprintf(stderr, "gpu renderer: %s takes none of our shader formats\n", SDL_GetGPUDeviceDriver(dev)); return false; }
		auto make = [&](const shader_src &s) -> SDL_GPUComputePipeline * {
			SDL_GPUComputePipelineCreateInfo ci = {};
			if (spirv) { ci.code = s.spv; ci.code_size = s.spv_n; ci.format = SDL_GPU_SHADERFORMAT_SPIRV; ci.entrypoint = "main"; }
			else if (dxil) { ci.code = s.dxil; ci.code_size = s.dxil_n; ci.format = SDL_GPU_SHADERFORMAT_DXIL; ci.entrypoint = "main"; }
			else { ci.code = reinterpret_cast<const uint8_t *>(s.msl); ci.code_size = s.msl_n; ci.format = SDL_GPU_SHADERFORMAT_MSL; ci.entrypoint = "main0"; }
			ci.num_uniform_buffers = s.binds[0];
			ci.num_readonly_storage_buffers = s.binds[1];
			ci.num_readwrite_storage_buffers = s.binds[2];
			ci.num_readwrite_storage_textures = s.binds[3];
			ci.threadcount_x = s.tx; ci.threadcount_y = s.ty; ci.threadcount_z = 1;
			SDL_GPUComputePipeline *p = SDL_CreateGPUComputePipeline(dev, &ci);
			if (!p) std::fprintf(stderr, "gpu renderer: pipeline %s: %s\n", s.name, SDL_GetError());
			return p;
		};
		const auto t0 = clk::now();
		p_erase = make(SHADER(v1_erase, 64, 1));
		p_mame = make(SHADER(v1_mame, 64, 1));
		p_hwedges = make(SHADER(v1_hwedges, 64, 1));
		p_hwlines = make(SHADER(v1_hwlines, 64, 1));
		p_cuts = make(SHADER(v1_cuts, 64, 1));
		p_compose = make(SHADER(v2_compose, 32, 4));
		p_mix = make(SHADER(v2_mix, 32, 4));
		p_plane = make(SHADER(v2_plane, 32, 4));
		p_post = make(SHADER(v2_post, 32, 4));
		p_wing[0] = make(SHADER(v2_wplan, 32, 4));
		p_wing[1] = make(SHADER(v2_wdots, 32, 4));
		p_wing[2] = make(SHADER(v2_wshape, 32, 4));
		p_wing[3] = make(SHADER(v2_wborrow, 32, 4));
		p_wing[4] = make(SHADER(v2_wfill, 32, 4));
		if (!p_erase || !p_mame || !p_hwedges || !p_hwlines || !p_cuts || !p_compose || !p_mix || !p_plane || !p_post) return false;
		for (SDL_GPUComputePipeline *p : p_wing) if (!p) return false;
		if (!SDL_GPUTextureSupportsFormat(dev, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, SDL_GPU_TEXTURETYPE_2D,
				SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE))
		{
			std::fprintf(stderr, "gpu renderer: no RGBA8 textures computes can write on %s\n", SDL_GetGPUDeviceDriver(dev));
			return false;
		}
		const char *dn = SDL_GetStringProperty(SDL_GetGPUDeviceProperties(dev), SDL_PROP_GPU_DEVICE_NAME_STRING, "?");
		std::snprintf(name, sizeof name, "%s, %s (%s)", dn, SDL_GetGPUDeviceDriver(dev), spirv ? "SPIR-V" : dxil ? "DXIL" : "MSL");
		std::fprintf(stderr, "gpu renderer: %s, pipelines ready in %.0f ms\n", name, ms_since(t0));
		return grow(dummy, 64, false) && grow(rw_dummy, 64, true);
	}

	bool grow(buf &b, uint32_t n, bool rw)
	{
		n = std::max<uint32_t>(n, 16);
		if (b.b && b.size >= n) return true;
		if (b.b) SDL_ReleaseGPUBuffer(dev, b.b);
		SDL_GPUBufferCreateInfo bi = {};
		bi.usage = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ | (rw ? SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE : 0);
		bi.size = b.size = n + n / 4;
		b.b = SDL_CreateGPUBuffer(dev, &bi);
		if (!b.b) { std::fprintf(stderr, "gpu renderer: a buffer of %u bytes: %s\n", b.size, SDL_GetError()); b.size = 0; }
		return b.b != nullptr;
	}
	bool transfer(SDL_GPUTransferBuffer *&t, uint32_t &have, uint32_t n, SDL_GPUTransferBufferUsage usage)
	{
		n = std::max<uint32_t>(n, 16);
		if (t && have >= n) return true;
		if (t) SDL_ReleaseGPUTransferBuffer(dev, t);
		SDL_GPUTransferBufferCreateInfo ti = {};
		ti.usage = usage;
		ti.size = have = n + n / 4;
		t = SDL_CreateGPUTransferBuffer(dev, &ti);
		if (!t) std::fprintf(stderr, "gpu renderer: a transfer buffer of %u bytes: %s\n", have, SDL_GetError());
		return t != nullptr;
	}
	bool textures(int tw, int th)
	{
		if (tw == tex_w && th == tex_h && !tex.empty()) return true;
		for (SDL_GPUFence *&f : fence) if (f) { SDL_WaitForGPUFences(dev, true, &f, 1); SDL_ReleaseGPUFence(dev, f); f = nullptr; }
		// (a player may still be drawing one: kept until the renderer goes; sizes change once or twice a run)
		retired.insert(retired.end(), tex.begin(), tex.end());
		tex.clear();
		fence.clear();
		tex_w = tex_h = 0;
		tex_cur = -1;
		for (int i = 0; i < textures_in_turn; i++)
		{
			SDL_GPUTextureCreateInfo ti = {};
			ti.type = SDL_GPU_TEXTURETYPE_2D;
			ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
			ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE;
			ti.width = uint32_t(tw); ti.height = uint32_t(th);
			ti.layer_count_or_depth = 1; ti.num_levels = 1;
			ti.sample_count = SDL_GPU_SAMPLECOUNT_1;
			SDL_GPUTexture *t = SDL_CreateGPUTexture(dev, &ti);
			if (!t) { std::fprintf(stderr, "gpu renderer: a %dx%d texture: %s\n", tw, th, SDL_GetError()); return false; }
			tex.push_back(t);
		}
		fence.assign(tex.size(), nullptr);
		tex_w = tw; tex_h = th;
		tex_next = 0;
		tex_gen++;
		return true;
	}

	// a new scale: both framebuffers made again, cleared
	bool scale_to(int n)
	{
		v1.set_scale(n);
		fb_cells = uint32_t(v1.cells());
		for (buf &b : fb)
		{
			if (b.b && b.size >= fb_cells * 4) continue;
			if (b.b) { SDL_ReleaseGPUBuffer(dev, b.b); b = buf{}; }
			if (!grow(b, fb_cells * 4, true)) return false;
		}
		if (!grow(shade_table, uint32_t(512 * n) * sizeof(v1shade), true)) return false;
		fb_clear = true;
		serial[0] = serial[1] = 1;
		// (smooth motion's kept lists were for the old scale)
		fbc[0] = fbc[1] = content{};
		updates.clear();
		glide.clear();
		sfb_clear = true;
		return true;
	}

	static void dispatch_linear(SDL_GPUComputePass *c, uint32_t threads)
	{
		if (!threads) return;
		const uint32_t groups = (threads + 63) / 64;
		const uint32_t gx = std::min<uint32_t>(groups, 4096), gy = (groups + gx - 1) / gx;
		SDL_DispatchGPUCompute(c, gx, gy, 1);
	}

	void erase_pass(SDL_GPUCommandBuffer *cb, fbset f, const v1erase &e)
	{
		SDL_GPUStorageBufferReadWriteBinding bw[2] = {};
		bw[0].buffer = f.w; bw[1].buffer = f.a;
		SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cb, nullptr, 0, bw, 2);
		SDL_BindGPUComputePipeline(c, p_erase);
		SDL_PushGPUComputeUniformData(cb, 0, &e, sizeof e);
		if (e.mode != 0) dispatch_linear(c, e.cells);
		else if (e.ex > e.sx && e.ey > e.sy) SDL_DispatchGPUCompute(c, uint32_t(e.ex - e.sx + 63) / 64, uint32_t(e.ey - e.sy), 1);
		SDL_EndGPUComputePass(c);
	}
	void whole_fb_pass(SDL_GPUCommandBuffer *cb, fbset f, uint32_t mode, uint32_t cells = 0)
	{
		v1erase e{};
		e.mode = mode;
		e.cells = cells ? cells : fb_cells;
		e.split = int(aux_cells);
		erase_pass(cb, f, e);
	}
	// the serial numbers started again (with aux words: those that match kept, at 1)
	uint32_t renumber(SDL_GPUCommandBuffer *cb, fbset f)
	{
		const bool with_aux = f.a != rw_dummy.b;
		whole_fb_pass(cb, f, with_aux ? 3 : 1);
		last.vdp1_dispatches++;
		return with_aux ? 2 : 1;
	}

	// ---------------------------------------------------------------- uploads, VDP1 lists, VDP2's composition

	struct upload { SDL_GPUBuffer *b; const void *src; uint32_t n; };
	bool need(std::vector<upload> &ups, buf &b, const void *src, size_t bytes, bool rw = false)
	{
		if (!grow(b, uint32_t(bytes), rw)) return false;
		if (bytes) ups.push_back(upload{ b.b, src, uint32_t(bytes) });
		return true;
	}
	bool list_uploads(std::vector<upload> &ups, const gpu_vdp1::list &L, list_bufs &B, const vdp1_event &ev)
	{
		last.vdp1_units += L.units;
		// (the VRAM only when it isn't what the buffer holds: the in-between pictures draw one update's lists again)
		// (held, so no other VRAM can come at its address)
		const bool vram_there = B.vram.b && B.vram_of == ev.vram;
		B.vram_of = ev.vram;
		return (vram_there || need(ups, B.vram, ev.vram->data(), 0x80000)) && need(ups, B.prims, L.prims.data(), L.prims.size() * sizeof(v1prim)) &&
				need(ups, B.segs, L.segs.data(), L.segs.size() * sizeof(v1seg)) && need(ups, B.shade, L.shade.data(), L.shade.size() * sizeof(v1shade)) &&
				need(ups, B.p3d, L.p3d.data(), L.p3d.size() * sizeof(v1p3d)) &&
				grow(B.lines, uint32_t(std::max<size_t>(L.lines, 1) * sizeof(v1line)), true) &&
				grow(B.cuts, uint32_t(std::max<uint32_t>(L.cut_rows, 1) * 4), true);
	}
	// VDP2's buffers for fd (the wings' too)
	bool compose_uploads(std::vector<upload> &ups)
	{
		bool ok = true;
		if (fd.f.nhud)
		{
			// the wings' texture goes up when it changes (a new picture shape) or its buffer is made again
			const std::vector<float> &t = *fd.wing_tex;
			const bool fresh = !wtex.b || wtex.size < t.size() * 4;
			ok = grow(wtex, uint32_t(t.size() * 4), false);
			if (ok && (fd.wing_tex_new || fresh)) ups.push_back(upload{ wtex.b, t.data(), uint32_t(t.size() * 4) });
			const uint32_t plans = uint32_t(fd.h) * 2;
			ok = ok && grow(wplan, plans * V2_WP_WORDS * 4, true) && grow(wedge, plans * uint32_t(fd.f.wtotal) * 4, true) &&
					grow(wdots, plans * uint32_t(std::max(fd.f.wstride, 1)) * 4, true);
		}
		return ok && need(ups, v2frame_b, &fd.f, sizeof(v2frame)) && need(ups, v2data, fd.data.data(), fd.data.size() * 4) &&
				need(ups, v2pens, fd.pens.data(), fd.pens.size() * 4) && need(ups, v2lines, fd.lines.data(), std::max<size_t>(fd.lines.size(), 1) * 4);
	}
	// everything queued copied up, in a new command buffer (null: failed)
	SDL_GPUCommandBuffer *upload_all(const std::vector<upload> &ups)
	{
		uint32_t total = 0;
		for (auto &u : ups) total += (u.n + 15) & ~15u;
		if (!transfer(up, up_size, total, SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD)) return nullptr;
		uint8_t *map = static_cast<uint8_t *>(SDL_MapGPUTransferBuffer(dev, up, true));
		if (!map) { std::fprintf(stderr, "gpu renderer: map: %s\n", SDL_GetError()); return nullptr; }
		uint32_t at = 0;
		for (auto &u : ups) { std::memcpy(map + at, u.src, u.n); at += (u.n + 15) & ~15u; }
		SDL_UnmapGPUTransferBuffer(dev, up);
		SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
		if (!cb) { std::fprintf(stderr, "gpu renderer: command buffer: %s\n", SDL_GetError()); return nullptr; }
		SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
		at = 0;
		for (auto &u : ups)
		{
			SDL_GPUTransferBufferLocation l = { up, at };
			SDL_GPUBufferRegion r = { u.b, 0, u.n };
			SDL_UploadToGPUBuffer(cp, &l, &r, false);
			at += (u.n + 15) & ~15u;
		}
		SDL_EndGPUCopyPass(cp);
		return cb;
	}
	// one command list into framebuffer fbb, its units numbered on from serial
	void draw_list(SDL_GPUCommandBuffer *cb, const gpu_vdp1::list &L, list_bufs &B, fbset fbf, uint32_t &serial)
	{
		if (L.hw && L.hw_quads)
		{
			// the hardware quads' lines, stepped along their edges
			v1params pa = L.p;
			pa.prim0 = 0; pa.prim1 = uint32_t(L.prims.size());
			SDL_GPUStorageBufferReadWriteBinding bw = {};
			bw.buffer = B.lines.b;
			SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cb, nullptr, 0, &bw, 1);
			SDL_BindGPUComputePipeline(c, p_hwedges);
			SDL_GPUBuffer *ro[2] = { B.vram.b, B.prims.b };
			SDL_BindGPUComputeStorageBuffers(c, 0, ro, 2);
			SDL_PushGPUComputeUniformData(cb, 0, &pa, sizeof pa);
			dispatch_linear(c, pa.prim1);
			SDL_EndGPUComputePass(c);
			last.vdp1_dispatches++;
		}
		if (L.cut_rows)
		{
			// the 3D primitives' texture rows: where each stops at its second end code
			v1params pa = L.p;
			pa.prim0 = 0; pa.prim1 = uint32_t(L.prims.size()); pa.units = L.cut_rows;
			SDL_GPUStorageBufferReadWriteBinding bw = {};
			bw.buffer = B.cuts.b;
			SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cb, nullptr, 0, &bw, 1);
			SDL_BindGPUComputePipeline(c, p_cuts);
			SDL_GPUBuffer *ro[2] = { B.vram.b, B.prims.b };
			SDL_BindGPUComputeStorageBuffers(c, 0, ro, 2);
			SDL_PushGPUComputeUniformData(cb, 0, &pa, sizeof pa);
			dispatch_linear(c, pa.units);
			SDL_EndGPUComputePass(c);
			last.vdp1_dispatches++;
		}
		SDL_GPUBuffer *p3b = L.p3d.empty() ? dummy.b : B.p3d.b, *cutb = B.cuts.b;
		for (const gpu_vdp1::group &g : L.groups)
		{
			if (serial + g.units > 0xffff) serial = renumber(cb, fbf);
			v1params pa = L.p;
			pa.prim0 = g.prim0; pa.prim1 = g.prim1; pa.unit0 = g.unit0; pa.units = g.units;
			pa.thread0 = int(g.thread0); pa.threads = g.threads;
			pa.serial0 = serial;
			pa.serial_mode = L.rows ? 2 : g.serial ? 1 : 0;
			SDL_GPUStorageBufferReadWriteBinding bw[2] = {};
			bw[0].buffer = fbf.w;
			bw[1].buffer = L.hw ? fbf.a : shade_table.b;
			SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cb, nullptr, 0, bw, 2);
			if (L.hw)
			{
				SDL_BindGPUComputePipeline(c, p_hwlines);
				SDL_GPUBuffer *ro[5] = { B.vram.b, B.prims.b, B.lines.b, p3b, cutb };
				SDL_BindGPUComputeStorageBuffers(c, 0, ro, 5);
			}
			else
			{
				SDL_BindGPUComputePipeline(c, p_mame);
				SDL_GPUBuffer *ro[6] = { B.vram.b, B.prims.b, L.segs.empty() ? dummy.b : B.segs.b, L.shade.empty() ? dummy.b : B.shade.b, p3b, cutb };
				SDL_BindGPUComputeStorageBuffers(c, 0, ro, 6);
			}
			SDL_PushGPUComputeUniformData(cb, 0, &pa, sizeof pa);
			dispatch_linear(c, L.rows ? uint32_t(pa.ylim) : g.serial ? 1u : L.hw ? g.threads : g.units);
			SDL_EndGPUComputePass(c);
			serial += g.units;
			last.vdp1_dispatches++;
		}
	}
	// VDP2's picture (fd) over the sprites of framebuffer fbb, into the next output texture; submitted
	void compose_pass(SDL_GPUCommandBuffer *cb, fbset fbf, clk::time_point t0)
	{
		SDL_GPUBuffer *fbb = fbf.w;
		// the plane buffer: grown keeping what is in it (MAME's cached planes)
		if (fd.plane_words * 4 > plane.size || !plane.b)
		{
			buf nb;
			if (!grow(nb, std::max<uint32_t>(fd.plane_words, 16) * 4, true)) { SDL_CancelGPUCommandBuffer(cb); return; }
			if (plane.b)
			{
				SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
				SDL_GPUBufferLocation src = { plane.b, 0 }, dst = { nb.b, 0 };
				SDL_CopyGPUBufferToBuffer(cp, &src, &dst, plane.size, false);
				SDL_EndGPUCopyPass(cp);
				SDL_ReleaseGPUBuffer(dev, plane.b);
			}
			plane = nb;
		}
		for (const gpu_vdp2::plane_job &j : fd.planes)
		{
			SDL_GPUStorageBufferReadWriteBinding bw = {};
			bw.buffer = plane.b;
			SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cb, nullptr, 0, &bw, 1);
			SDL_BindGPUComputePipeline(c, p_plane);
			SDL_GPUBuffer *ro[4] = { v2frame_b.b, v2data.b, v2pens.b, v2lines.b };
			SDL_BindGPUComputeStorageBuffers(c, 0, ro, 4);
			const int32_t u[4] = { j.rot, j.word0, j.prx, j.pry };
			SDL_PushGPUComputeUniformData(cb, 0, u, sizeof u);
			SDL_DispatchGPUCompute(c, uint32_t(j.prx + 31) / 32, uint32_t(j.pry + 3) / 4, 1);
			SDL_EndGPUComputePass(c);
		}
		const int t = tex_next;
		if (fence[size_t(t)])
		{
			SDL_WaitForGPUFences(dev, true, &fence[size_t(t)], 1);
			SDL_ReleaseGPUFence(dev, fence[size_t(t)]);
			fence[size_t(t)] = nullptr;
		}
		SDL_GPUStorageTextureReadWriteBinding tw = {};
		tw.texture = tex[size_t(t)];
		const bool posting = (fd.f.sharp & 2) != 0;
		SDL_GPUStorageBufferReadWriteBinding pw = {};
		pw.buffer = posting ? pic_b.b : rw_dummy.b;
		SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cb, &tw, 1, fd.f.hw_mix ? &pw : nullptr, fd.f.hw_mix ? 1 : 0);
		SDL_BindGPUComputePipeline(c, fd.f.hw_mix ? p_mix : p_compose);
		SDL_GPUBuffer *ro[7] = { v2frame_b.b, v2data.b, v2pens.b, v2lines.b, plane.b, fbb, fbf.a };
		SDL_BindGPUComputeStorageBuffers(c, 0, ro, fd.f.hw_mix ? 7 : 6);
		SDL_DispatchGPUCompute(c, uint32_t(fd.w + 31) / 32, uint32_t(fd.h + 3) / 4, 1);
		SDL_EndGPUComputePass(c);
		// the blends the 3D asked for, before the wings
		if (posting)
		{
			SDL_GPUComputePass *pc = SDL_BeginGPUComputePass(cb, &tw, 1, nullptr, 0);
			SDL_BindGPUComputePipeline(pc, p_post);
			SDL_GPUBuffer *pro[7] = { v2frame_b.b, v2data.b, v2pens.b, v2lines.b, pic_b.b, fbb, fbf.a };
			SDL_BindGPUComputeStorageBuffers(pc, 0, pro, 7);
			SDL_DispatchGPUCompute(pc, uint32_t(fd.w + 31) / 32, uint32_t(fd.h + 3) / 4, 1);
			SDL_EndGPUComputePass(pc);
		}
		// the widescreen wings over the picture, in five passes (vdp2.comp: "widescreen wings")
		if (fd.f.nhud)
		{
			const uint32_t plans = uint32_t(fd.h) * 2, span = uint32_t(std::max(fd.f.ml, fd.f.mr) * fd.f.n);
			const uint32_t dims[5][2] = { { (plans + 127) / 128, 1 }, { (uint32_t(fd.f.wtotal) + span + 31) / 32, (plans + 3) / 4 },
				{ (plans + 127) / 128, 1 }, { (plans + 127) / 128, 1 }, { (span + 31) / 32, (plans + 3) / 4 } };
			for (int k = 0; k < 5; k++)
			{
				SDL_GPUStorageBufferReadWriteBinding bw[3] = {};
				bw[0].buffer = wplan.b; bw[1].buffer = wedge.b; bw[2].buffer = wdots.b;
				SDL_GPUComputePass *wc = SDL_BeginGPUComputePass(cb, &tw, 1, bw, 3);
				SDL_BindGPUComputePipeline(wc, p_wing[k]);
				SDL_GPUBuffer *wro[7] = { v2frame_b.b, v2data.b, v2pens.b, v2lines.b, plane.b, fbb, wtex.b };
				SDL_BindGPUComputeStorageBuffers(wc, 0, wro, 7);
				SDL_DispatchGPUCompute(wc, dims[k][0], dims[k][1], 1);
				SDL_EndGPUComputePass(wc);
			}
		}
		w = fd.w;
		h = fd.h;
		tex_cur = t;
		tex_next = (t + 1) % int(tex.size());
		pic_valid = false;
		if (!wait) last.cpu_ms = ms_since(t0);
		const auto ts = clk::now();
		SDL_GPUFence *f = SDL_SubmitGPUCommandBufferAndAcquireFence(cb);
		if (!f) { std::fprintf(stderr, "gpu renderer: submit: %s\n", SDL_GetError()); return; }
		if (wait)
		{
			SDL_WaitForGPUFences(dev, true, &f, 1);
			last.gpu_ms = ms_since(ts);
		}
		fence[size_t(t)] = f;
	}
	// VDP2's setup for p (false: nothing to show)
	bool compose_setup(const frame_packet &p)
	{
		if (!v2.setup(p, v1.scale(), quirks, fd)) return false;
		fd.f.fb_word0 = 0;
		fd.f.aux_cells = int(aux_cells);
		const bool posting = fd.f.hw_mix && post() && grow(pic_b, uint32_t(fd.w) * uint32_t(fd.h) * 4, true);
		fd.f.sharp = (sharp ? 1 : 0) | (posting ? 2 : 0);
		if (const char *d = std::getenv("STV_GPU_DEBUG")) fd.f.debug = std::atoi(d);
		return fd.w > 0 && fd.h > 0 && textures(fd.w, fd.h);
	}

	// ---------------------------------------------------------------- smooth motion

	static bool has_3d(const content &c)
	{
		for (auto &e : c.draws) for (auto &k : e.cmds3d) if (k.valid) return true;
		return false;
	}
	// ---- Lighting (set_lighting; docs/lighting.md)

	// The camera's turn, from the floor: RBG0's rotation parameter table A, while RBG0 shows, as a turn about the
	// screen's up axis only (B and E 0, A F and C -D: the matrix VF Remix sets; any scale), the yaw atan2(C, A)
	static bool floor_turn(const frame_packet &p, double &yaw)
	{
		if (p.vdp2_regs.size() < 0x100 || p.vdp2_vram.size() < 0x80000) return false;
		auto R = [&](int byte) { return p.vdp2_regs[size_t(byte >> 1)]; };
		if (!(R(0x020) & 0x10)) return false;   // (BGON: RBG0 off)
		const uint32_t a = ((((uint32_t(R(0x0bc)) & 7) << 16) | R(0x0be)) << 1) & ~0x80u;   // (table A)
		auto v = [&](int i) {
			const uint8_t *m = p.vdp2_vram.data() + ((size_t(a) + size_t(i) * 4) & 0x7fffc);
			const uint32_t w = uint32_t(m[0]) << 24 | uint32_t(m[1]) << 16 | uint32_t(m[2]) << 8 | m[3];
			return double(int32_t((w & 0x000fffc0) | ((w & 0x00080000) ? 0xfff00000 : 0))) / 65536.0;
		};
		const double A = v(7), B = v(8), C = v(9), D = v(10), E = v(11), F = v(12);
		const double r = std::hypot(A, C), tol = 0.01 * r;
		if (!(r > 1.0 / 64) || std::fabs(B) > tol || std::fabs(E) > tol || std::fabs(A - F) > tol || std::fabs(C + D) > tol) return false;
		yaw = std::atan2(C, A);
		return true;
	}
	static camera camera_of(const frame_packet &p)
	{
		camera c;
		c.floor = floor_turn(p, c.yaw);
		c.stage = p.stage;
		return c;
	}
	// VF1's light from below on Sarah's stage keeps its length (VF1 Recomp, model1_video.cpp: light_vector), which the
	// game pulses every 256 frames: 0.5, then up 0.08 every 4 frames to 1.7 (60 frames), held 8, down the same way to
	// 0.5, held there (VF1 at its own frames 10676-10932: docs/lighting.md). Here the steps as straight lines through
	// them, and by VF Remix's frame count, g (the pictures between frames get their own)
	static double pulse_length(double g)
	{
		const double ph = std::fmod(std::fmod(g, 256.0) + 256.0, 256.0);
		if (ph < 60) return 0.5 + 0.02 * ph;
		if (ph < 64) return 1.7;
		if (ph < 124) return 1.7 - 0.02 * (ph - 64);
		return 0.5;
	}
	// the light of a list drawn with camera c, at game time g
	gpu_renderer::light_now light_of(const camera &c, double g) const
	{
		gpu_renderer::light_now o;
		o.floor = c.floor; o.yaw = c.yaw;
		const bool staged = c.floor && c.stage >= 0 && size_t(c.stage) < lights.stages.size();
		const light_scene &S = staged ? lights.stages[size_t(c.stage)] : lights.other;
		o.scene = staged ? c.stage : -1;
		double d[3] = { S.dir[0], S.dir[1], S.dir[2] };
		const double len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
		if (!(len > 0)) return o;
		const double k = (S.pulse ? pulse_length(g) : 1.0) / len;
		for (double &x : d) x *= k;
		if (S.world && staged)
		{
			// a view direction (x, z) is the world's (X, Z) = (x cos - z sin, x sin + z cos), the yaw being the floor's
			// (the ring's edges, VF Remix's stage models, stay on the floor's axes so: docs/lighting.md); the other way here
			const double cs = std::cos(c.yaw), sn = std::sin(c.yaw);
			const double x = cs * d[0] + sn * d[2], z = -sn * d[0] + cs * d[2];
			d[0] = x; d[2] = z;
		}
		for (int i = 0; i < 3; i++) o.L[i] = float(d[i]);
		o.ambient = S.ambient; o.diffuse = S.diffuse;
		return o;
	}
	// the VDP1 builder's light for lists drawn with camera c at game time g (off when Lighting is)
	void light_lists(const camera &c, double g)
	{
		gpu_vdp1::light l;
		if (light_mode > 0)
		{
			const gpu_renderer::light_now o = light_of(c, g);
			l.mode = light_mode;
			for (int i = 0; i < 3; i++) l.L[i] = o.L[i];
			l.ambient = o.ambient; l.diffuse = o.diffuse; l.cap = lights.cap;
			l.cx = lights.cx; l.cy = lights.cy; l.sx = lights.sx; l.focal = lights.focal;
		}
		v1.set_light(l);
	}

	// does c show exactly a's 3D (a list drawn again for the same game update)?
	static bool same_3d(const content &a, const content &c)
	{
		std::unordered_map<uint32_t, const vdp1_cmd3d *> by_id;
		size_t n = 0, m = 0;
		for (auto &e : a.draws) for (auto &k : e.cmds3d) if (k.valid && k.id) { by_id[k.id] = &k; n++; }
		for (auto &e : c.draws)
			for (auto &k : e.cmds3d)
			{
				if (!k.valid || !k.id) continue;
				m++;
				auto it = by_id.find(k.id);
				if (it == by_id.end() || std::memcmp(it->second->x, k.x, sizeof k.x) || std::memcmp(it->second->y, k.y, sizeof k.y) ||
						std::memcmp(it->second->w, k.w, sizeof k.w)) return false;
			}
		return m && m == n;
	}
	// the framebuffers' contents through p's operations (es: the erases as their passes), and the picture VDP1 shows now
	void track(const frame_packet &p, const std::vector<const v1erase *> &es)
	{
		size_t ei = 0;
		for (auto &e : p.vdp1)
		{
			if (e.kind == vdp1_event::erase)
			{
				content &c = fbc[e.fb & 1];
				c = content{};
				c.base = true;
				c.erase = *es[ei++];
				c.wl = widen_l; c.wr = widen_r; c.edge = widen_edge;
				c.id = ++content_ids;
			}
			else if (e.kind == vdp1_event::draw && e.vram)
			{
				content &c = fbc[e.fb & 1];
				c.draws.push_back(e);
				c.id = ++content_ids;
				c.drawn = p.frame;
				c.cam = camera_of(p);
			}
		}
		const content &shown = fbc[p.vdp1_display & 1];
		if (shown.id == shown_id) return;
		shown_id = shown.id;
		if (!updates.empty() && same_3d(updates.back().c, shown)) { updates.back().c = shown; return; }
		updates.push_back(update{ p.frame, shown });
		while (updates.size() > 4) updates.pop_front();
	}
	// cur's lists with their 3D moved back toward prev's, t of the way from prev to cur, matched by id (sevents)
	void blend(const content &prev, const content &cur, double t, smooth_info *info)
	{
		std::unordered_map<uint32_t, const vdp1_cmd3d *> before;
		std::unordered_map<uint32_t, int> count;
		for (auto &e : prev.draws)
			for (auto &k : e.cmds3d)
				if (k.valid && k.id) { auto [it, fresh] = before.emplace(k.id, &k); if (!fresh) it->second = nullptr; }
		for (auto &e : cur.draws) for (auto &k : e.cmds3d) if (k.valid && k.id) count[k.id]++;
		sevents.assign(cur.draws.begin(), cur.draws.end());
		sown = &cur;
		uint32_t total = 0, found = 0, far = 0;
		for (auto &e : sevents)
			for (auto &k : e.cmds3d)
				if (k.valid == 1)
				{
					total++;
					auto it = k.id ? before.find(k.id) : before.end();
					if (it != before.end() && it->second && count[k.id] == 1)
					{
						found++;
						const vdp1_cmd3d &a = *it->second;
						for (int j = 0; j < 4; j++)
							if (std::fabs(k.x[j] - a.x[j]) > 64 || std::fabs(k.y[j] - a.y[j]) > 64) { far++; break; }
					}
				}
		if (info) { info->total = total; info->blended = 0; }
		if (t >= 1) return;
		// t 0: prev's own lists, as they were drawn (each picture of a 60 Hz game on a 60 Hz screen; every other one at
		// 120 Hz). Cur's moved all the way back drew what only cur has (a polygon turned toward the camera since) and
		// left out what only prev had (turned away since)
		if (t <= 0)
		{
			sevents.assign(prev.draws.begin(), prev.draws.end());
			sown = &prev;
			if (info) info->blended = found;
			return;
		}
		// (a scene change: most of it new; or a jump: an eighth of what is matched moving over 64 dots, a fighter
		// thrown or turned round in one update, VF Remix 27-42% of its polygons in those against at most 9% in the
		// fastest blows, VF Kids 18-31% against 10%: blended, the polygons that jumped and those that didn't tore the
		// model apart. Cur's own picture instead)
		if (found * 2 < total || far * 8 > found) return;
		uint32_t blended = 0;
		// each blended corner's move (where cur has it, to where it is drawn), for the commands that can't be blended
		struct moved { float x, y, w, dx, dy, wr; };
		std::vector<moved> moves;
		std::vector<uint8_t> done;   // (per command of sevents, in order: blended)
		// The corners each update's polygons share (the same point to the bit: the same vertex of the model), and which
		// polygons share them. A polygon whose id names another polygon in prev (VF Remix's ids count a face's draws in
		// a pass: one draw more or fewer, and a hand's polygon is named by the other hand's; about one a picture) blends
		// across the gap between them, a chip flying between two limbs. Told by its corners: one it shares with others
		// in cur is, in prev, shared with none of them. Moved with the polygons round it instead (below)
		auto pt = [](float x, float y) { uint32_t a, b; std::memcpy(&a, &x, 4); std::memcpy(&b, &y, 4); return uint64_t(a) << 32 | b; };
		std::unordered_map<uint64_t, std::vector<uint32_t>> share_prev, share_cur;
		for (auto &e : prev.draws) for (auto &k : e.cmds3d) if (k.valid && k.id) for (int j = 0; j < 4; j++) share_prev[pt(k.x[j], k.y[j])].push_back(k.id);
		for (auto &e : cur.draws) for (auto &k : e.cmds3d) if (k.valid && k.id) for (int j = 0; j < 4; j++) share_cur[pt(k.x[j], k.y[j])].push_back(k.id);
		auto same_polygon = [&](const vdp1_cmd3d &a, const vdp1_cmd3d &k) {
			for (int j = 0; j < 4; j++)
			{
				auto pa = share_prev.find(pt(a.x[j], a.y[j])), pc = share_cur.find(pt(k.x[j], k.y[j]));
				if (pa == share_prev.end() || pc == share_cur.end()) continue;
				bool others_a = false, others_c = false, common = false;
				for (uint32_t i : pa->second) if (i != k.id) others_a = true;
				for (uint32_t i : pc->second)
					if (i != k.id)
					{
						others_c = true;
						if (std::find(pa->second.begin(), pa->second.end(), i) != pa->second.end()) common = true;
					}
				if (others_a && others_c && !common) return false;
			}
			return true;
		};
		for (auto &e : sevents)
			for (auto &k : e.cmds3d)
			{
				done.push_back(0);
				if (!k.valid || !k.id || count[k.id] != 1) continue;
				auto it = before.find(k.id);
				if (it == before.end() || !it->second) continue;
				const vdp1_cmd3d &a = *it->second;
				bool near = true;   // (a corner jumping more than 64 dots: a cut, not motion)
				for (int j = 0; j < 4; j++) near = near && std::fabs(k.x[j] - a.x[j]) <= 64 && std::fabs(k.y[j] - a.y[j]) <= 64;
				if (!near || !same_polygon(a, k)) continue;
				const float f = float(t);
				for (int j = 0; j < 4; j++)
				{
					const float x = a.x[j] + (k.x[j] - a.x[j]) * f, y = a.y[j] + (k.y[j] - a.y[j]) * f, w = a.w[j] + (k.w[j] - a.w[j]) * f;
					moves.push_back(moved{ k.x[j], k.y[j], k.w[j], x - k.x[j], y - k.y[j], k.w[j] > 0 ? w / k.w[j] : 1.0f });
					k.x[j] = x; k.y[j] = y; k.w[j] = w;
				}
				done.back() = 1;
				blended++;
			}
		// The rest of cur's 3D (a polygon the previous update didn't draw: turned toward the camera since; its id not
		// one-to-one or naming another polygon; a corner jumping) moved with the blended polygons it is joined to: drawn
		// where cur has it, it stood a whole update's motion ahead of its model, a sliver or a chip floating off it (VF
		// Remix's 30 Hz fights: dozens each in-between, the edge strips of arms, backs and legs). A corner it shares
		// with blended polygons (the same point to the bit) takes their move, its other corners the mean of those. One
		// joined to none is a model of its own (a hand the game swapped for a fist, a fist's knuckles): the polygons of
		// it that share corners, together, take the move of the moved corner nearest to them where cur has both (one
		// blended, or one of a polygon joined to blended ones: a forearm's end is often that), if one is within JOIN
		// dots and at the depth of the corner it's nearest to (a tenth either way): the wrist the fist is on. (Blended
		// corners only, a punch's fist stayed a forearm ahead of its arm: the wrist's polygons were joined ones, the
		// nearest blended corner 12-20 dots away; VF Remix's match, clip v9 pictures 420-421.) Left where cur had them,
		// a fist stood a whole update's punch ahead of its arm, a hand's width off it, and knuckles floated above a fist
		// (VF Remix's match, pictures 105 and 420 of clip v4). One with no moved corner that close, at that depth, is
		// left where cur has it, as moving it with whatever is nearest on the screen moved it with what is in front of
		// it or behind it
		if (!moves.empty())
		{
			std::unordered_map<uint64_t, const moved *> at;
			for (const moved &m : moves) at.emplace(pt(m.x, m.y), &m);
			std::vector<vdp1_cmd3d *> alone;   // (joined to none, in order)
			std::vector<moved> placed;         // (the joined ones' corners: where cur has them, and their move)
			placed.reserve(256);
			size_t di = 0;
			for (auto &e : sevents)
				for (auto &k : e.cmds3d)
				{
					if (done[di++] || k.valid != 1) continue;
					const moved *mv[4] = {};
					int n = 0;
					float sx = 0, sy = 0, sw = 0;
					for (int j = 0; j < 4; j++)
					{
						auto it = at.find(pt(k.x[j], k.y[j]));
						if (it == at.end()) continue;
						mv[j] = it->second;
						n++; sx += mv[j]->dx; sy += mv[j]->dy; sw += mv[j]->wr;
					}
					if (!n) { alone.push_back(&k); continue; }
					// (one prev didn't draw that cur has edge-on, both its triangles under a quarter of a dot thick:
					// a face just turned toward the camera, the dark inside of Akira's trouser hem in VF Remix. Its 3D
					// can't draw it, so it's drawn as VDP1 does, a whole dot thick at rounded corners: in cur the cloth
					// drawn after it hides it, a dot showing at most, but placed between the updates it stood out as a
					// black line along the hem. Not drawn in the in-between: it was turned away or edge-on there)
					if (k.id && before.find(k.id) == before.end())
					{
						auto thin = [&](int a, int b, int c) {
							const float cr = std::fabs((k.x[b] - k.x[a]) * (k.y[c] - k.y[a]) - (k.y[b] - k.y[a]) * (k.x[c] - k.x[a]));
							const float l = std::max({ std::hypot(k.x[b] - k.x[a], k.y[b] - k.y[a]), std::hypot(k.x[c] - k.x[b], k.y[c] - k.y[b]), std::hypot(k.x[a] - k.x[c], k.y[a] - k.y[c]) });
							return l <= 0 || cr / l < 0.25f;
						};
						if (thin(0, 1, 2) && thin(0, 2, 3)) k.pad[0] = 1;
					}
					const moved mean{ 0, 0, 0, sx / n, sy / n, sw / n };   // (x, y, w unused: the move only)
					for (int j = 0; j < 4; j++)
					{
						const moved &m = mv[j] ? *mv[j] : mean;
						placed.push_back(moved{ k.x[j], k.y[j], k.w[j], m.dx, m.dy, m.wr });
						k.x[j] += m.dx; k.y[j] += m.dy; k.w[j] *= m.wr;
					}
				}
			// the polygons joined to none, in groups by the corners they share; each group the move of its nearest
			// blended corner (above)
			constexpr float JOIN = 6;
			std::vector<size_t> group(alone.size());
			for (size_t i = 0; i < alone.size(); i++) group[i] = i;
			auto root = [&](size_t i) { while (group[i] != i) i = group[i] = group[group[i]]; return i; };
			std::unordered_map<uint64_t, size_t> corner_of;
			for (size_t i = 0; i < alone.size(); i++)
				for (int j = 0; j < 4; j++)
				{
					auto [it, fresh] = corner_of.emplace(pt(alone[i]->x[j], alone[i]->y[j]), i);
					if (!fresh) group[root(i)] = root(it->second);
				}
			std::unordered_map<size_t, std::pair<float, const moved *>> best;   // (group: the nearest blended corner)
			// A group sharing a corner with a polygon placed above is part of that polygon's model (a shoe whose upper
			// shares a corner with the blended ankle, its sole only with the upper: the whole shoe moving over 64 dots in
			// the update, so none of it blended). It takes that polygon's move at the shared corner; by the nearest
			// blended corner it went with whatever was near it instead, the sole with Akira's toes and the upper with
			// Jacky's ankle, the shoe stretched into a strip between them (VF Remix's match, clip v6 pictures 374-375)
			std::unordered_map<uint64_t, const moved *> placed_at;
			for (const moved &m : placed) placed_at.emplace(pt(m.x, m.y), &m);
			for (size_t i = 0; i < alone.size(); i++)
				for (int j = 0; j < 4; j++)
				{
					auto it = placed_at.find(pt(alone[i]->x[j], alone[i]->y[j]));
					if (it != placed_at.end()) best.emplace(root(i), std::make_pair(-1.0f, it->second));
				}
			for (size_t i = 0; i < alone.size(); i++)
			{
				const vdp1_cmd3d &k = *alone[i];
				auto &b = best.emplace(root(i), std::make_pair(JOIN * JOIN, nullptr)).first->second;
				for (int j = 0; j < 4; j++)
					for (const auto *set : { &moves, &placed })
					for (const moved &m : *set)
					{
						const float dx = m.x - k.x[j], dy = m.y - k.y[j], d = dx * dx + dy * dy;
						if (d > b.first || k.w[j] <= 0 || m.w <= 0 || std::fabs(m.w - k.w[j]) > 0.1f * k.w[j]) continue;
						b = { d, &m };
					}
			}
			for (size_t i = 0; i < alone.size(); i++)
			{
				const moved *m = best[root(i)].second;
				if (!m) continue;
				vdp1_cmd3d &k = *alone[i];
				for (int j = 0; j < 4; j++) { k.x[j] += m->dx; k.y[j] += m->dy; k.w[j] *= m->wr; }
			}
		}
		if (info) info->blended = blended;
	}
};

gpu_renderer::gpu_renderer() : m(std::make_unique<impl>()) {}
gpu_renderer::~gpu_renderer() = default;

std::unique_ptr<gpu_renderer> gpu_renderer::create(int scale, const mame_quirks &profile, void *sdl_gpu_device)
{
	std::unique_ptr<gpu_renderer> r(new gpu_renderer());
	impl &m = *r->m;
	if (sdl_gpu_device) m.dev = static_cast<SDL_GPUDevice *>(sdl_gpu_device);
	else
	{
		SDL_GPUShaderFormat want = SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_MSL;
		if (gpu_v2_compose_dxil_size > 0) want |= SDL_GPU_SHADERFORMAT_DXIL;
		m.dev = SDL_CreateGPUDevice(want, std::getenv("STV_GPU_VALIDATE") != nullptr, nullptr);
		if (!m.dev) { std::fprintf(stderr, "gpu renderer: no SDL_GPU device: %s\n", SDL_GetError()); return nullptr; }
		m.own = true;
	}
	if (!m.init()) return nullptr;
	m.quirks = profile;
	m.pending_scale = std::clamp(scale, 1, 8);
	if (!m.scale_to(m.pending_scale)) return nullptr;
	return r;
}

void gpu_renderer::set_scale(int scale) { m->pending_scale = std::clamp(scale, 1, 8); }
void gpu_renderer::reset()
{
	gpu_vdp2 fresh;   // (cached planes forgotten; the picture's shape and choices kept)
	fresh.aspect = m->v2.aspect; fresh.fb_cap = m->v2.fb_cap; fresh.hud_layers = m->v2.hud_layers; fresh.wing_variant = m->v2.wing_variant;
	fresh.sharp = m->v2.sharp; fresh.backdrop_smooth = m->v2.backdrop_smooth; fresh.smooth_shadows = m->v2.smooth_shadows;
	fresh.floor_plane = m->v2.floor_plane; fresh.lighting = m->v2.lighting;
	m->v2 = std::move(fresh);
	m->scale_to(m->pending_scale);
	m->fb_clear = true;
}
int gpu_renderer::scale() const { return m->pending_scale; }
void gpu_renderer::set_mame_quirks(const mame_quirks &q) { m->quirks = q; }
void gpu_renderer::set_aspect(double aspect)
{
	aspect = std::clamp(aspect, 4.0 / 3.0, 4.0);
	if (aspect == m->v2.aspect) return;
	m->v2.aspect = aspect;
	// room left of x 0 for the widest native picture (704 dots)
	const int extra = int(std::lround(704 * aspect * 3.0 / 4.0)) - 704;
	m->v1.set_margin(extra > 0 ? extra / 2 + 1 : 0);
	if (extra <= 0) m->v1.set_widen(0, 0, 0);
	m->v2.fb_cap = m->v1.margin();
	m->scale_to(m->v1.scale());   // (the framebuffers made again for the margin, cleared, as vdp1_draw::set_margin)
}
double gpu_renderer::aspect() const { return m->v2.aspect; }
void gpu_renderer::set_hud_layers(int mask) { m->v2.hud_layers = mask; }
void gpu_renderer::set_3d(bool on) { m->v1.set_3d(on); }
void gpu_renderer::set_sharp(bool on) { m->sharp = on; m->v1.set_sharp(on); m->v2.sharp = on; }
void gpu_renderer::set_edge_aa(bool on) { m->edge_aa = on; m->v1.set_edge_aa(on); }
bool gpu_renderer::edge_aa() const { return m->edge_aa; }
bool gpu_renderer::sharp() const { return m->sharp; }
void gpu_renderer::set_backdrop_filter(bool smooth) { m->v2.backdrop_smooth = smooth; }
void gpu_renderer::set_smooth_shadows(bool on) { m->v1.set_smooth_shadows(on); m->v2.smooth_shadows = on; }
bool gpu_renderer::smooth_shadows() const { return m->v2.smooth_shadows; }
void gpu_renderer::set_hide_thrown(bool on) { m->hide_thrown = on; m->v1.set_hide_thrown(on); }
bool gpu_renderer::hide_thrown() const { return m->hide_thrown; }
void gpu_renderer::set_floor_with_3d(bool on) { m->floor_with_3d = on; }
void gpu_renderer::set_floor_plane(bool on) { m->v2.floor_plane = on; }
bool gpu_renderer::floor_plane() const { return m->v2.floor_plane; }
bool gpu_renderer::floor_with_3d() const { return m->floor_with_3d; }
// VF Remix's stages lit as VF1's stage with the same backdrop is (VF1 Recomp at run time: Model 1's one white light,
// docs/lighting.md). Levels as the owner chose them from the mockups (the same for Soft and VF1 hard edge): daylight
// 0.75 + 0.38, sunset and dusk 0.62 + 0.50, night 0.40 + 0.80. Each world light is the mockup's (made in view space
// at one picture of the stage, ref/scratch/lighting/stage_*.png) turned back by the floor's turn at that picture, so
// that picture is lit as approved and the light then stays put in the world as the camera turns.
gpu_renderer::light_set gpu_renderer::vf_remix_lights()
{
	// the stage byte: the arcade's order (the 1P game's fights, and the ending's stages, in this order; 0 the attract
	// intro's, 69 the boot's: the other light)
	enum { STAGE_JACKY = 1, STAGE_JEFFRY, STAGE_SARAH, STAGE_KAGE, STAGE_PAI, STAGE_WOLF, STAGE_LAU, STAGE_AKIRA, STAGE_DURAL };
	// (Jacky's mockup is the play.vfs match's frame 3301, whose packets are gone: the turn there taken as the ladder's
	// fight on the beach has it at the round's start, frame 1850 of ref/scratch/lighting/build/lad3)
	static constexpr float JACKY_YAW = 33.53f;
	struct row { int stage; float vx, vy, vz, yaw; float ambient, diffuse; bool pulse; };
	// stage (0x0609EA91), the mockup's light in view space, the floor's turn at its picture (degrees), the levels
	static const row rows[] = {
		{ STAGE_AKIRA, -0.818f, 0.349f, -0.457f, 31.93f, 0.62f, 0.50f, false },    // dusk clouds: VF1's dusk, 20 degrees up
		{ STAGE_PAI, -0.282f, 0.941f, -0.188f, 33.53f, 0.75f, 0.38f, false },      // karst: VF1's karst, 64-70 up
		{ STAGE_LAU, -0.066f, 0.996f, -0.066f, 34.03f, 0.75f, 0.38f, false },      // desert: VF1's desert, 85 up
		{ STAGE_WOLF, -0.815f, 0.349f, -0.463f, 34.89f, 0.62f, 0.50f, false },     // sunset: VF1's sunset, 20 up
		{ STAGE_JEFFRY, -0.566f, 0.662f, -0.491f, 20.77f, 0.75f, 0.38f, false },   // canyon: VF1's canyon, 41-45 up
		{ STAGE_KAGE, -0.566f, 0.707f, -0.424f, 30.71f, 0.75f, 0.38f, false },     // lake: VF1's lake, 45 up
		{ STAGE_SARAH, 0.25f, -0.9f, -0.35f, 27.43f, 0.40f, 0.80f, true },         // night city: VF1's, from below, pulsing
		{ STAGE_JACKY, -0.385f, 0.881f, -0.275f, JACKY_YAW, 0.75f, 0.38f, false }, // beach: VF1's beach, 62 up
		{ STAGE_DURAL, -0.818f, 0.349f, -0.457f, 33.47f, 0.62f, 0.50f, false },    // (VF1 has none: Akira's dusk)
	};
	light_set s;
	for (const row &r : rows)
	{
		if (s.stages.size() <= size_t(r.stage)) s.stages.resize(size_t(r.stage) + 1);
		light_scene &l = s.stages[size_t(r.stage)];
		// world from view: the inverse of impl::light_of's turn
		const double y = r.yaw * 0.017453292519943295, cs = std::cos(y), sn = std::sin(y);
		l.world = true;
		l.dir[0] = float(cs * r.vx - sn * r.vz);
		l.dir[1] = r.vy;
		l.dir[2] = float(sn * r.vx + cs * r.vz);
		l.ambient = r.ambient; l.diffuse = r.diffuse; l.pulse = r.pulse;
	}
	// elsewhere (no floor: the select screen; no stage): daylight from above, left and in front, fixed to the camera
	s.other = light_scene{};
	return s;
}

void gpu_renderer::set_lighting(int mode, const light_set &lights)
{
	m->light_mode = std::clamp(mode, 0, 2);
	m->lights = lights;
	m->v2.lighting = m->light_mode > 0;
}
int gpu_renderer::lighting() const { return m->light_mode; }
gpu_renderer::light_now gpu_renderer::light_at(const frame_packet &p, double g) const { return m->light_of(impl::camera_of(p), g); }
bool gpu_renderer::backdrop_filter() const { return m->v2.backdrop_smooth; }
bool gpu_renderer::use_3d() const { return m->v1.use_3d(); }
void gpu_renderer::set_wings(int variant) { m->v2.wing_variant = std::clamp(variant, -1, 3); }
int gpu_renderer::width() const { return m->w; }
int gpu_renderer::height() const { return m->h; }
void *gpu_renderer::texture() const { return m->tex_cur >= 0 ? m->tex[size_t(m->tex_cur)] : nullptr; }
uint64_t gpu_renderer::texture_generation() const { return m->tex_gen; }
void *gpu_renderer::device() const { return m->dev; }
void gpu_renderer::set_wait(bool wait, bool apart) { m->wait = wait; m->wait_apart = apart; }
gpu_renderer::timing gpu_renderer::last_timing() const { return m->last; }
const char *gpu_renderer::device_name() const { return m->name; }

std::vector<std::string> gpu_renderer::unported() const
{
	std::vector<std::string> u = m->v1.unported;
	for (auto &s : m->v2.unported)
		if (std::find(u.begin(), u.end(), s) == u.end()) u.push_back(s);
	return u;
}

void gpu_renderer::apply(const frame_packet &p_in, bool compose)
{
	impl &I = *m;
	// the floor as one plane (set_floor_plane) with the 3D: VF Remix's ring-edge strips snapped onto the floor's own
	// edge (vdp2_draw.h, snap_ring_edges), in a copy kept till the next packet (its events are pointed at)
	const frame_packet &p = I.v2.floor_plane && I.v1.use_3d() && I.pending_scale > 1 && snap_ring_edges(p_in, I.quirks, I.snapped) ? I.snapped : p_in;
	const auto t0 = clk::now();
	I.last = timing{};
	// a new scale starts the framebuffers over at the next packet that erases one (as stv::renderer)
	if (I.pending_scale != I.v1.scale())
		for (auto &e : p.vdp1)
			if (e.kind == vdp1_event::erase) { I.scale_to(I.pending_scale); break; }

	// widescreen: VDP1's clips and erases at the 4:3 edges move out by this picture's margins (render.cpp's rule)
	if (I.v1.margin() > 0 && p.vdp2_regs.size() >= 0x100)
	{
		static const int widths[4] = { 320, 352, 640, 704 };
		const int hres = p.vdp2_regs[0] & 7, width = widths[hres & 3];
		const int extra = int(std::lround(width * I.v2.aspect * 3.0 / 4.0)) - width;
		const int dbl = (p.vdp1_fb_mode == 0 && (hres & 2)) ? 2 : 1;
		const int left = extra / 2, right = extra - left;
		I.widen_l = (left + dbl - 1) / dbl; I.widen_r = (right + dbl - 1) / dbl; I.widen_edge = width / dbl - 1;
		I.v1.set_widen(I.widen_l, I.widen_r, I.widen_edge);
	}
	// VDP1's operations as erase parameters and primitive lists
	struct op { bool erase; int fb; v1erase e; size_t list; };
	std::vector<op> ops;
	ops.reserve(p.vdp1.size());
	size_t nl = 0;
	I.light_lists(I.camera_of(p), double(p.frame));   // (Lighting: the lists drawn in p are lit by p's camera)
	for (auto &e : p.vdp1)
	{
		if (e.kind == vdp1_event::erase)
		{
			op o{ true, e.fb & 1, {}, 0 };
			I.v1.erase(e, I.quirks, o.e);
			ops.push_back(o);
		}
		else if (e.kind == vdp1_event::draw)
		{
			if (I.lists.size() <= nl) { I.lists.resize(nl + 1); I.list_event.resize(nl + 1); }
			if (!I.v1.build(e, I.quirks, I.lists[nl])) continue;
			I.list_event[nl] = &e;
			ops.push_back(op{ false, I.lists[nl].fb, {}, nl });
			nl++;
		}
	}
	if (I.smooth)
	{
		std::vector<const v1erase *> es;
		for (const op &o : ops) if (o.erase) es.push_back(&o.e);
		I.track(p, es);
	}
	if (I.lb.size() < nl) I.lb.resize(nl);
	{
		// (the aux words: as many as this framebuffer mode's lines have words)
		uint32_t cells = 0;
		for (size_t i = 0; i < nl; i++) cells = std::max(cells, uint32_t(I.lists[i].p.stride) * uint32_t(I.lists[i].p.lines));
		if (!I.aux_buffers(cells)) { std::fprintf(stderr, "gpu renderer: out of buffers\n"); return; }
	}
	bool composing = compose && I.compose_setup(p);

	// the uploads: each list's VRAM, primitives, segments, Gouraud rows and 3D; VDP2's frame, data, palette and tables
	std::vector<impl::upload> ups;
	bool ok = true;
	for (size_t i = 0; i < nl && ok; i++) ok = I.list_event[i] && I.list_uploads(ups, I.lists[i], I.lb[i], *I.list_event[i]);
	if (composing) ok = ok && I.compose_uploads(ups);
	if (!ok) { std::fprintf(stderr, "gpu renderer: out of buffers\n"); return; }
	SDL_GPUCommandBuffer *cb = I.upload_all(ups);
	if (!cb) return;
	if (I.fb_clear)
	{
		I.whole_fb_pass(cb, I.fbs(0), 2);
		I.whole_fb_pass(cb, I.fbs(1), 2);
		I.aux_clear = I.post();
		{
			// (the Gouraud table too: words, cleared by the same pass)
			v1erase e{};
			e.mode = 2;
			e.cells = I.shade_table.size / 4;
			I.erase_pass(cb, impl::fbset{ I.shade_table.b, I.rw_dummy.b }, e);
		}
		I.fb_clear = false;
	}
	I.clear_aux(cb);

	// VDP1, in order
	for (const op &o : ops)
	{
		if (o.erase) { I.erase_pass(cb, I.fbs(o.fb), o.e); I.last.vdp1_dispatches++; continue; }
		const gpu_vdp1::list &L = I.lists[o.list];
		I.draw_list(cb, L, I.lb[o.list], I.fbs(L.fb), I.serial[L.fb]);
	}

	// (timing: VDP1's work waited for on its own)
	if (I.wait && I.wait_apart && composing)
	{
		I.last.cpu_ms = ms_since(t0);
		const auto ts = clk::now();
		SDL_GPUFence *f = SDL_SubmitGPUCommandBufferAndAcquireFence(cb);
		if (f) { SDL_WaitForGPUFences(I.dev, true, &f, 1); SDL_ReleaseGPUFence(I.dev, f); }
		I.last.vdp1_gpu_ms = ms_since(ts);
		cb = SDL_AcquireGPUCommandBuffer(I.dev);
		if (!cb) return;
	}

	// VDP2
	if (composing) { I.compose_pass(cb, I.fbs(I.fd.f.spr.fb_which & 1), t0); return; }
	I.last.cpu_ms = ms_since(t0);
	const auto ts = clk::now();
	if (I.wait)
	{
		SDL_GPUFence *f = SDL_SubmitGPUCommandBufferAndAcquireFence(cb);
		if (f) { SDL_WaitForGPUFences(I.dev, true, &f, 1); SDL_ReleaseGPUFence(I.dev, f); }
		I.last.gpu_ms = ms_since(ts);
	}
	else SDL_SubmitGPUCommandBuffer(cb);
}

void gpu_renderer::compose(const frame_packet &p)
{
	impl &I = *m;
	const auto t0 = clk::now();
	I.last = timing{};
	if (!I.compose_setup(p)) return;
	std::vector<impl::upload> ups;
	if (!I.compose_uploads(ups)) { std::fprintf(stderr, "gpu renderer: out of buffers\n"); return; }
	SDL_GPUCommandBuffer *cb = I.upload_all(ups);
	if (cb) I.compose_pass(cb, I.fbs(I.fd.f.spr.fb_which & 1), t0);
}

void gpu_renderer::set_smooth(bool on)
{
	m->smooth = on;
	m->updates.clear();
	m->glide.clear();
	m->shown_id = 0;
}
bool gpu_renderer::smooth() const { return m->smooth; }

bool gpu_renderer::compose_smooth(double g, const std::vector<const frame_packet *> &recent, smooth_info *info)
{
	impl &I = *m;
	const auto t0 = clk::now();
	if (info) *info = smooth_info{};
	// (MAME's path carries its Gouraud table from list to list: a list drawn again would step it twice)
	if (!I.smooth || I.quirks.quad_edge_walk || I.pending_scale != I.v1.scale()) return false;
	// the update shown at g, and the one before it
	int k = -1;
	for (int i = int(I.updates.size()) - 1; i >= 1; i--)
		if (double(I.updates[size_t(i)].start) <= g) { k = i; break; }
	if (k < 1) return false;
	const impl::update &cur = I.updates[size_t(k)], &prev = I.updates[size_t(k - 1)];
	if (!cur.c.base || !impl::has_3d(cur.c)) return false;
	const double period = std::clamp(double(cur.start - prev.start), 1.0, 4.0);
	const double t = std::clamp((g - double(cur.start)) / period, 0.0, 1.0);
	// VDP2 as it went with that moment: the packet `period` frames back (the arcade showed cur's list from cur.start
	// with the packets from then on)
	const double vf = std::floor(g - period + 1e-9);
	const frame_packet *vp = nullptr;
	for (const frame_packet *q : recent)
		if (q && double(q->frame) <= vf && (!vp || q->frame > vp->frame)) vp = q;
	if (!vp) for (const frame_packet *q : recent) if (q && (!vp || q->frame < vp->frame)) vp = q;
	if (!vp) return false;
	I.last = timing{};
	smooth_info bi;
	I.blend(prev.c, cur.c, t, &bi);
	if (info) { info->from = prev.start; info->to = cur.start; info->t = t; info->vdp2_frame = vp->frame; info->blended = bi.blended; info->total = bi.total; }
	// the floor (the rotation planes) and the backdrop (the NBGs' scroll and zoom) moved with the 3D: blended between the
	// packets of the two updates' moments (prev.start and cur.start: their own pictures), as far as the 3D is, unless the
	// 3D jumped (a cut). VDP2's packet otherwise changes only every `period` pictures (VF Remix writes them at its 30
	// updates a second), and the floor and backdrop stood still under the fighters for a picture, then jumped
	// (docs/step4-picture.md)
	// (and the backdrop's glide, gpu_vdp2's scroll_glide: at t 0 and 1 too, the two updates' own moments, so that a layer
	// drawn behind the game's value in its glide isn't drawn at it for those pictures)
	const frame_packet *ra = nullptr, *rb = nullptr;
	if (bi.total && bi.blended * 2 >= bi.total)
		for (const frame_packet *q : recent)
		{
			if (q && q->frame == prev.start) ra = q;
			if (q && q->frame == cur.start) rb = q;
		}
	// The floor (the rotation planes) from the packets the two lists were drawn in, not shown in. The game writes the
	// floor's table in the frame it draws the 3D's list; VDP2 takes the table at once and VDP1 shows the list only from
	// its next buffer swap, so in the arcade's pictures the floor is an update ahead of the 3D it was made with (VF
	// Remix: the ring's top one update ahead of the ring's own sides). The two step together there and it shows only
	// when the camera changes speed; blended over every picture it showed as the top sliding along the sides, back and
	// forth, a wobble of up to 5 dots at 3x (docs/step4-picture.md). Paired with its own 3D they move as one. The
	// backdrop's scroll (NBGs) stays as it was: the scenery is meant to follow the camera on its own (parallax)
	// (set_floor_with_3d; above 1x only, as Shadows Smooth: 1x keeps the arcade's picture)
	const frame_packet *fa = nullptr, *fb = nullptr;
	if (I.floor_with_3d && I.v1.scale() > 1 && ra && rb && prev.c.drawn && cur.c.drawn)
		for (const frame_packet *q : recent)
		{
			if (q && q->frame == prev.c.drawn) fa = q;
			if (q && q->frame == cur.c.drawn) fb = q;
		}
	// (but where the floor cut away between the packet a list was drawn in and the one it's shown in, the pairing is
	// off: at some of VF Remix's camera cuts the floor's table changes an update after the 3D does, so the floor of the
	// frame drawn in is the old camera's under the new 3D: clip v11 picture 391, frames 3543-3545, the floor's turn
	// 2.2 to 15.8 degrees, the ring's top swung across its own sides, a wedge of sand and boards. There that side keeps
	// the floor of the frame shown, as the board. A cut: a turn over 4 degrees between them; the camera's own turns
	// reach 3 an update in the play.vfs match and Sarah's lit run, its cuts 4.9 to 67.5)
	auto same_camera = [&](const frame_packet *drawn_in, const frame_packet *shown) {
		const impl::camera a = impl::camera_of(*drawn_in), b = impl::camera_of(*shown);
		if (!a.floor || !b.floor) return true;
		return std::fabs(std::remainder(a.yaw - b.yaw, 6.283185307179586)) <= 4.0 * 0.017453292519943295;   // (radians)
	};
	if (fa && ra && !same_camera(fa, ra)) fa = ra;
	if (fb && rb && !same_camera(fb, rb)) fb = rb;
	if (ra && rb && t > 0 && t < 1) { I.v2.mix_from = ra; I.v2.mix_to = rb; I.v2.mix_t = t; }
	if (fa && fb && t < 1) { I.v2.floor_from = fa; I.v2.floor_to = fb; I.v2.floor_t = std::max(t, 1e-9); }
	if (ra && rb) { I.v2.glide_from = ra; I.v2.glide_to = rb; I.v2.glide_t = t; I.v2.glide = &I.glide; }
	if (info) info->rotation = ra && rb && t > 0 && t < 1;

	// cur's lists as blended, drawn into a framebuffer of their own; lit for this picture (Lighting: the camera's turn
	// blended as the 3D is, the pulse at g)
	{
		impl::camera c = cur.c.cam;
		if (c.floor && prev.c.cam.floor && t < 1)
		{
			const double d = std::remainder(cur.c.cam.yaw - prev.c.cam.yaw, 6.283185307179586);
			c.yaw = cur.c.cam.yaw - d * (1 - t);
		}
		I.light_lists(c, g);
	}
	I.v1.set_widen(I.sown->wl, I.sown->wr, I.sown->edge);
	if (I.slists.size() < I.sevents.size()) I.slists.resize(I.sevents.size());
	if (I.slb.size() < I.sevents.size()) I.slb.resize(I.sevents.size());
	std::vector<size_t> drawn;
	for (size_t i = 0; i < I.sevents.size(); i++)
		if (I.v1.build(I.sevents[i], I.quirks, I.slists[i], &I.sown->draws[i])) drawn.push_back(i);
	I.v1.set_widen(I.widen_l, I.widen_r, I.widen_edge);
	const bool set_up = I.compose_setup(*vp);
	I.v2.mix_from = I.v2.mix_to = nullptr;
	I.v2.floor_from = I.v2.floor_to = nullptr;
	I.v2.glide_from = I.v2.glide_to = nullptr;
	I.v2.glide = nullptr;
	if (!set_up) return false;
	if (!I.sfb.b || I.sfb.size < I.fb_cells * 4)
	{
		if (I.sfb.b) { SDL_ReleaseGPUBuffer(I.dev, I.sfb.b); I.sfb = impl::buf{}; }
		if (!I.grow(I.sfb, I.fb_cells * 4, true)) return false;
		I.sfb_clear = true;
	}
	std::vector<impl::upload> ups;
	bool ok = true;
	for (size_t i : drawn) ok = ok && I.list_uploads(ups, I.slists[i], I.slb[i], I.sevents[i]);
	ok = ok && I.compose_uploads(ups);
	if (!ok) { std::fprintf(stderr, "gpu renderer: out of buffers\n"); return false; }
	SDL_GPUCommandBuffer *cb = I.upload_all(ups);
	if (!cb) return false;
	I.clear_aux(cb);
	if (I.sfb_clear) { I.whole_fb_pass(cb, I.fbs(2), 2); I.sserial = 1; I.sfb_clear = false; }
	I.erase_pass(cb, I.fbs(2), I.sown->base ? I.sown->erase : cur.c.erase);
	for (size_t i : drawn) I.draw_list(cb, I.slists[i], I.slb[i], I.fbs(2), I.sserial);
	if (I.wait) I.last.cpu_ms = ms_since(t0);
	I.compose_pass(cb, I.fbs(2), t0);
	return true;
}

const std::vector<uint32_t> &gpu_renderer::picture()
{
	impl &I = *m;
	if (I.pic_valid || I.tex_cur < 0) return I.pic;
	const uint32_t bytes = uint32_t(I.w) * uint32_t(I.h) * 4;
	if (!I.transfer(I.down, I.down_size, bytes, SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD)) return I.pic;
	SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(I.dev);
	if (!cb) return I.pic;
	SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
	SDL_GPUTextureRegion src = {};
	src.texture = I.tex[size_t(I.tex_cur)];
	src.w = uint32_t(I.w); src.h = uint32_t(I.h); src.d = 1;
	SDL_GPUTextureTransferInfo dst = {};
	dst.transfer_buffer = I.down;
	dst.offset = 0;
	dst.pixels_per_row = uint32_t(I.w);
	dst.rows_per_layer = uint32_t(I.h);
	SDL_DownloadFromGPUTexture(cp, &src, &dst);
	SDL_EndGPUCopyPass(cp);
	SDL_GPUFence *f = SDL_SubmitGPUCommandBufferAndAcquireFence(cb);
	if (!f) return I.pic;
	SDL_WaitForGPUFences(I.dev, true, &f, 1);
	SDL_ReleaseGPUFence(I.dev, f);
	const uint8_t *d = static_cast<const uint8_t *>(SDL_MapGPUTransferBuffer(I.dev, I.down, false));
	if (!d) return I.pic;
	I.pic.resize(size_t(I.w) * size_t(I.h));
	for (size_t i = 0; i < I.pic.size(); i++) I.pic[i] = uint32_t(d[i * 4]) << 16 | uint32_t(d[i * 4 + 1]) << 8 | uint32_t(d[i * 4 + 2]);
	SDL_UnmapGPUTransferBuffer(I.dev, I.down);
	I.pic_valid = true;
	return I.pic;
}

// ---------------------------------------------------------------- the start-up self-check

std::vector<frame_packet> gpu_renderer::test_scene()
{
	// Made up, no game data: VDP1 VRAM and VDP2 VRAM and colour RAM full of a fixed pseudo-random pattern (so whatever
	// tiles and texels the commands and maps point at are varied), VDP2 showing NBG0 (in a window), NBG1 (colour
	// calculated) and NBG2, scrolled (a fraction too), and the sprites, and a VDP1 list of each command kind: sprites, distorted sprites in several colour modes, a
	// Gouraud polygon, half-transparent and meshed ones, a shadow, lines.
	uint32_t seed = 0x2545f491u;
	auto rnd = [&]() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; };
	auto vram1 = std::make_shared<std::vector<uint8_t>>(0x80000);
	for (auto &b : *vram1) b = uint8_t(rnd());
	frame_packet p0;
	p0.frame = 1;
	p0.vdp2_regs.assign(0x100, 0);
	p0.vdp2_vram.resize(0x80000);
	for (auto &b : p0.vdp2_vram) b = uint8_t(rnd());
	p0.vdp2_cram.resize(0x1000);
	for (auto &b : p0.vdp2_cram) b = uint8_t(rnd() & 0x7f);
	auto reg = [&](uint32_t a, uint16_t v) { p0.vdp2_regs[a / 2] = v; };
	reg(0x000, 0x8000);   // TVMD: display on, 320 x 224
	reg(0x010, 0x5410); reg(0x012, 0x26ff);   // CYCA0: NBG0, NBG1 and NBG2 pattern names and characters read
	reg(0x020, 0x0007);   // BGON: NBG0, NBG1, NBG2
	reg(0x028, 0x0010);   // CHCTLA: NBG0 256 colours, NBG1 16
	reg(0x02a, 0x0001);   // CHCTLB: NBG2 16 colours, 2x2 characters
	reg(0x030, 0x0000); reg(0x032, 0x0000);   // PNCN0/1: two-word pattern names
	reg(0x034, 0x8000);   // PNCN2: one-word pattern names
	reg(0x090, 0x0005); reg(0x092, 0x0003);   // SCXN2 / SCYN2
	reg(0x0c0, 0x0040); reg(0x0c2, 0x0020); reg(0x0c4, 0x01c0); reg(0x0c6, 0x00a0);   // window 0
	reg(0x0d0, 0x0002);   // WCTLA: window 0 on NBG0
	reg(0x0ec, 0x0002);   // CCCTL: colour calculation on NBG1
	reg(0x108, 0x0c00);   // CCRNA: NBG1's ratio
	reg(0x0fa, 0x0003);   // PRINB: NBG2 3
	reg(0x070, 0x0012); reg(0x072, 0x4000);   // SCXIN0 / SCXDN0: 18.25
	reg(0x074, 0x0007);                       // SCYIN0
	reg(0x080, 0xfff3);                       // SCXIN1
	reg(0x0e0, 0x0003);                       // SPCTL: sprite type 3
	reg(0x0f0, 0x0506); reg(0x0f2, 0x0304);   // sprite priorities
	reg(0x0f8, 0x0402);                       // PRINA: NBG0 2, NBG1 4
	p0.vdp1_display = 0;
	p0.vdp1_fb_mode = 0;
	// VDP1: erase framebuffer 1, draw the list into it, then show it
	vdp1_event cfg;
	cfg.kind = vdp1_event::config;
	cfg.fb_mode = 0;
	vdp1_event er;
	er.kind = vdp1_event::erase; er.fb = 1; er.ewdr = 0; er.ewlr = 0; er.ewrr = uint16_t((40 << 9) | 223);
	vdp1_event dr;
	dr.kind = vdp1_event::draw; dr.fb = 1;
	auto put16 = [&](uint32_t a, uint16_t v) { (*vram1)[a] = uint8_t(v >> 8); (*vram1)[a + 1] = uint8_t(v); };
	struct cmdspec { uint16_t ctrl, pmod, colr, size; int16_t xy[8]; };
	const cmdspec cmds[] = {
		{ 0x0000, 0x0080 | (0 << 3), 0x0100, 0x0410, { 10, 12 } },                               // normal sprite, 16 colours
		{ 0x0002, 0x0080 | (4 << 3), 0x0000, 0x0820, { 40, 20, 120, 30, 110, 90, 30, 80 } },      // distorted, 256 colours
		{ 0x0012, 0x0000 | (1 << 3), 0x0400, 0x0418, { 150, 15, 200, 25, 190, 70, 140, 60 } },   // flipped, colour table
		{ 0x0002, 0x0080 | (5 << 3), 0x0000, 0x0410, { 210, 100, 300, 110, 280, 180, 220, 170 } }, // RGB
		{ 0x0004, 0x00c4, 0x7c1f, 0x0000, { 60, 120, 160, 110, 170, 200, 50, 210 } },             // Gouraud polygon
		{ 0x0004, 0x00c3, 0x03e0, 0x0000, { 100, 60, 180, 70, 160, 150, 90, 140 } },              // half-transparent
		{ 0x0004, 0x01c0, 0x001f, 0x0000, { 230, 20, 310, 30, 300, 90, 240, 80 } },               // meshed
		{ 0x0004, 0x80c0, 0x0000, 0x0000, { 20, 150, 90, 140, 100, 200, 10, 215 } },              // shadow (MSB on)
		{ 0x0005, 0x00c0, 0x7fff, 0x0000, { 5, 5, 315, 8, 310, 218, 8, 215 } },                   // polyline
		{ 0x0006, 0x00c0, 0x7e00, 0x0000, { 0, 223, 319, 0 } },                                   // line
	};
	uint32_t at = 0;
	for (const cmdspec &c : cmds)
	{
		put16(at + 0x00, c.ctrl); put16(at + 0x02, 0); put16(at + 0x04, c.pmod); put16(at + 0x06, c.colr);
		put16(at + 0x08, 0x2000); put16(at + 0x0a, c.size);
		for (int i = 0; i < 8; i++) put16(at + 0x0c + uint32_t(i) * 2, uint16_t(c.xy[i]));
		put16(at + 0x1c, 0x3f00);   // Gouraud table (8-byte units)
		vdp1_cmd k;
		k.addr = at; k.sys_x1 = 319; k.sys_y1 = 223;
		k.user_x0 = 0; k.user_y0 = 0; k.user_x1 = 319; k.user_y1 = 223;
		dr.cmds.push_back(k);
		at += 0x20;
	}
	put16(at, 0x8000);   // end
	dr.vram = vram1;
	vdp1_event sw;
	sw.kind = vdp1_event::swap; sw.fb = 1;
	p0.vdp1 = { cfg, er, dr };
	frame_packet p1 = p0;
	p1.frame = 2;
	p1.vdp1 = { sw };
	p1.vdp1_display = 1;
	p1.vdp2_regs[0x072 / 2] = 0x8000;   // (the scroll moved)
	return { p0, p1 };
}

bool gpu_renderer::self_check(void *sdl_gpu_device, int scale, const mame_quirks &profile, const std::vector<frame_packet> &first, std::string *why)
{
	auto fail = [&](const std::string &w) { if (why) *why = w; return false; };
	auto g = create(scale, profile, sdl_gpu_device);
	if (!g) return fail("no GPU renderer");
	auto run = [&](const std::vector<frame_packet> &ps, const char *what) -> bool {
		g->reset();
		renderer c(scale, profile);
		for (const frame_packet &p : ps) { g->apply(p); c.apply(p); }
		if (ps.empty()) return true;
		const std::vector<uint32_t> &a = g->picture(), &b = c.picture();
		if (g->width() != c.width() || g->height() != c.height() || a.size() != b.size())
			return fail(std::string(what) + ": the pictures' sizes differ");
		size_t differ = 0;
		for (size_t i = 0; i < a.size(); i++) differ += (a[i] & 0xffffff) != (b[i] & 0xffffff);
		if (differ) return fail(std::string(what) + ": " + std::to_string(differ) + " pixels differ");
		return true;
	};
	if (!run(test_scene(), "the test scene")) return false;
	if (!run(first, "the first pictures")) return false;
	if (why) why->clear();
	return true;
}

} // namespace stv
