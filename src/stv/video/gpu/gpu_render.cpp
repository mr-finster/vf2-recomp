// See gpu_render.h. The SDL_GPU side, as VF1 Recomp's gpu3d_sdlgpu.cpp does it: compute pipelines from the
// precompiled shaders (gpu_shaders.h: SPIR-V, MSL, DXIL when built), storage buffers grown as needed, one upload a
// packet through a transfer buffer, then one command buffer: VDP1's erases and lists in order, VDP2's planes, the
// composition into one of a few output textures used in turn.
#include "gpu_render.h"
#include "gpu_shaders.h"
#include "gpu_vdp1.h"
#include "gpu_vdp2.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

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
	SDL_GPUComputePipeline *p_wing[5] = {};   // the widescreen wings: plan, dots, shape, borrow, fill

	gpu_vdp1 v1;
	gpu_vdp2 v2;
	mame_quirks quirks;
	int pending_scale = 1;

	struct buf { SDL_GPUBuffer *b = nullptr; uint32_t size = 0; };
	buf fb[2];
	uint32_t fb_cells = 0;
	uint32_t serial[2] = { 1, 1 };
	bool fb_clear = false;
	struct list_bufs { buf vram, prims, segs, shade, lines, p3d, cuts; };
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
	bool wait = false;
	timing last;

	// per packet (kept to reuse their memory)
	std::vector<gpu_vdp1::list> lists;
	std::vector<const vdp1_event *> list_event;
	gpu_vdp2::frame_data fd;

	~impl()
	{
		if (!dev) return;
		SDL_WaitForGPUIdle(dev);
		for (SDL_GPUFence *&f : fence) if (f) SDL_ReleaseGPUFence(dev, f);
		for (SDL_GPUComputePipeline *p : { p_erase, p_mame, p_hwedges, p_hwlines, p_compose, p_mix, p_plane, p_cuts }) if (p) SDL_ReleaseGPUComputePipeline(dev, p);
		for (SDL_GPUComputePipeline *p : p_wing) if (p) SDL_ReleaseGPUComputePipeline(dev, p);
		for (SDL_GPUTexture *t : tex) SDL_ReleaseGPUTexture(dev, t);
		for (SDL_GPUTexture *t : retired) SDL_ReleaseGPUTexture(dev, t);
		auto rel = [&](buf &b) { if (b.b) SDL_ReleaseGPUBuffer(dev, b.b); b = buf{}; };
		rel(fb[0]); rel(fb[1]);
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
		p_wing[0] = make(SHADER(v2_wplan, 32, 4));
		p_wing[1] = make(SHADER(v2_wdots, 32, 4));
		p_wing[2] = make(SHADER(v2_wshape, 32, 4));
		p_wing[3] = make(SHADER(v2_wborrow, 32, 4));
		p_wing[4] = make(SHADER(v2_wfill, 32, 4));
		if (!p_erase || !p_mame || !p_hwedges || !p_hwlines || !p_cuts || !p_compose || !p_mix || !p_plane) return false;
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
		return grow(dummy, 64, false);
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
		return true;
	}

	static void dispatch_linear(SDL_GPUComputePass *c, uint32_t threads)
	{
		if (!threads) return;
		const uint32_t groups = (threads + 63) / 64;
		const uint32_t gx = std::min<uint32_t>(groups, 4096), gy = (groups + gx - 1) / gx;
		SDL_DispatchGPUCompute(c, gx, gy, 1);
	}

	void erase_pass(SDL_GPUCommandBuffer *cb, int which, const v1erase &e)
	{
		SDL_GPUStorageBufferReadWriteBinding bw = {};
		bw.buffer = fb[which].b;
		SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cb, nullptr, 0, &bw, 1);
		SDL_BindGPUComputePipeline(c, p_erase);
		SDL_PushGPUComputeUniformData(cb, 0, &e, sizeof e);
		if (e.mode != 0) dispatch_linear(c, e.cells);
		else if (e.ex > e.sx && e.ey > e.sy) SDL_DispatchGPUCompute(c, uint32_t(e.ex - e.sx + 63) / 64, uint32_t(e.ey - e.sy), 1);
		SDL_EndGPUComputePass(c);
	}
	void whole_fb_pass(SDL_GPUCommandBuffer *cb, int which, uint32_t mode)
	{
		v1erase e{};
		e.mode = mode;
		e.cells = fb_cells;
		erase_pass(cb, which, e);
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
bool gpu_renderer::use_3d() const { return m->v1.use_3d(); }
void gpu_renderer::set_wings(int variant) { m->v2.wing_variant = std::clamp(variant, -1, 3); }
int gpu_renderer::width() const { return m->w; }
int gpu_renderer::height() const { return m->h; }
void *gpu_renderer::texture() const { return m->tex_cur >= 0 ? m->tex[size_t(m->tex_cur)] : nullptr; }
uint64_t gpu_renderer::texture_generation() const { return m->tex_gen; }
void *gpu_renderer::device() const { return m->dev; }
void gpu_renderer::set_wait(bool wait) { m->wait = wait; }
gpu_renderer::timing gpu_renderer::last_timing() const { return m->last; }
const char *gpu_renderer::device_name() const { return m->name; }

std::vector<std::string> gpu_renderer::unported() const
{
	std::vector<std::string> u = m->v1.unported;
	for (auto &s : m->v2.unported)
		if (std::find(u.begin(), u.end(), s) == u.end()) u.push_back(s);
	return u;
}

void gpu_renderer::apply(const frame_packet &p, bool compose)
{
	impl &I = *m;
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
		I.v1.set_widen((left + dbl - 1) / dbl, (right + dbl - 1) / dbl, width / dbl - 1);
	}
	// VDP1's operations as erase parameters and primitive lists
	struct op { bool erase; int fb; v1erase e; size_t list; };
	std::vector<op> ops;
	size_t nl = 0;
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
	if (I.lb.size() < nl) I.lb.resize(nl);
	// VDP2
	bool composing = compose && I.v2.setup(p, I.v1.scale(), I.quirks, I.fd);
	if (composing)
	{
		I.fd.f.fb_word0 = 0;
		if (const char *d = std::getenv("STV_GPU_DEBUG")) I.fd.f.debug = std::atoi(d);
		if (I.fd.w <= 0 || I.fd.h <= 0 || !I.textures(I.fd.w, I.fd.h)) composing = false;
	}

	// the uploads: each list's VRAM, primitives, segments and Gouraud rows; VDP2's frame, data, palette and tables
	struct upload { SDL_GPUBuffer *b; const void *src; uint32_t n; };
	std::vector<upload> ups;
	auto need = [&](impl::buf &b, const void *src, size_t bytes, bool rw = false) -> bool {
		if (!I.grow(b, uint32_t(bytes), rw)) return false;
		if (bytes) ups.push_back(upload{ b.b, src, uint32_t(bytes) });
		return true;
	};
	bool ok = true;
	for (size_t i = 0; i < nl && ok; i++)
	{
		gpu_vdp1::list &L = I.lists[i];
		impl::list_bufs &B = I.lb[i];
		const vdp1_event *ev = I.list_event[i];
		ok = ev && need(B.vram, ev->vram->data(), 0x80000) && need(B.prims, L.prims.data(), L.prims.size() * sizeof(v1prim)) &&
				need(B.segs, L.segs.data(), L.segs.size() * sizeof(v1seg)) && need(B.shade, L.shade.data(), L.shade.size() * sizeof(v1shade)) &&
				need(B.p3d, L.p3d.data(), L.p3d.size() * sizeof(v1p3d)) &&
				I.grow(B.lines, uint32_t(std::max<size_t>(L.lines, 1) * sizeof(v1line)), true) &&
				I.grow(B.cuts, uint32_t(std::max<uint32_t>(L.cut_rows, 1) * 4), true);
		I.last.vdp1_units += L.units;
	}
	if (composing && I.fd.f.nhud)
	{
		// the wings' texture goes up when it changes (a new picture shape) or its buffer is made again
		const std::vector<float> &t = *I.fd.wing_tex;
		const bool fresh = !I.wtex.b || I.wtex.size < t.size() * 4;
		ok = ok && I.grow(I.wtex, uint32_t(t.size() * 4), false);
		if (ok && (I.fd.wing_tex_new || fresh)) ups.push_back(upload{ I.wtex.b, t.data(), uint32_t(t.size() * 4) });
		const uint32_t plans = uint32_t(I.fd.h) * 2;
		ok = ok && I.grow(I.wplan, plans * V2_WP_WORDS * 4, true) && I.grow(I.wedge, plans * uint32_t(I.fd.f.wtotal) * 4, true) &&
				I.grow(I.wdots, plans * uint32_t(std::max(I.fd.f.wstride, 1)) * 4, true);
	}
	if (composing)
	{
		ok = ok && need(I.v2frame_b, &I.fd.f, sizeof(v2frame)) && need(I.v2data, I.fd.data.data(), I.fd.data.size() * 4) &&
				need(I.v2pens, I.fd.pens.data(), I.fd.pens.size() * 4) && need(I.v2lines, I.fd.lines.data(), std::max<size_t>(I.fd.lines.size(), 1) * 4);
	}
	if (!ok) { std::fprintf(stderr, "gpu renderer: out of buffers\n"); return; }
	uint32_t total = 0;
	for (auto &u : ups) total += (u.n + 15) & ~15u;
	if (!I.transfer(I.up, I.up_size, total, SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD)) return;

	SDL_GPUCommandBuffer *cb = nullptr;
	{
		uint8_t *map = static_cast<uint8_t *>(SDL_MapGPUTransferBuffer(I.dev, I.up, true));
		if (!map) { std::fprintf(stderr, "gpu renderer: map: %s\n", SDL_GetError()); return; }
		uint32_t at = 0;
		for (auto &u : ups) { std::memcpy(map + at, u.src, u.n); at += (u.n + 15) & ~15u; }
		SDL_UnmapGPUTransferBuffer(I.dev, I.up);
		cb = SDL_AcquireGPUCommandBuffer(I.dev);
		if (!cb) { std::fprintf(stderr, "gpu renderer: command buffer: %s\n", SDL_GetError()); return; }
		SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
		at = 0;
		for (auto &u : ups)
		{
			SDL_GPUTransferBufferLocation l = { I.up, at };
			SDL_GPUBufferRegion r = { u.b, 0, u.n };
			SDL_UploadToGPUBuffer(cp, &l, &r, false);
			at += (u.n + 15) & ~15u;
		}
		SDL_EndGPUCopyPass(cp);
	}
	if (I.fb_clear)
	{
		I.whole_fb_pass(cb, 0, 2);
		I.whole_fb_pass(cb, 1, 2);
		{
			// (the Gouraud table too: words, cleared by the same pass)
			v1erase e{};
			e.mode = 2;
			e.cells = I.shade_table.size / 4;
			SDL_GPUStorageBufferReadWriteBinding bw = {};
			bw.buffer = I.shade_table.b;
			SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cb, nullptr, 0, &bw, 1);
			SDL_BindGPUComputePipeline(c, I.p_erase);
			SDL_PushGPUComputeUniformData(cb, 0, &e, sizeof e);
			impl::dispatch_linear(c, e.cells);
			SDL_EndGPUComputePass(c);
		}
		I.fb_clear = false;
	}

	// VDP1, in order
	for (const op &o : ops)
	{
		if (o.erase) { I.erase_pass(cb, o.fb, o.e); I.last.vdp1_dispatches++; continue; }
		gpu_vdp1::list &L = I.lists[o.list];
		impl::list_bufs &B = I.lb[o.list];
		const int fbi = L.fb;
		if (L.hw && L.hw_quads)
		{
			// the hardware quads' lines, stepped along their edges
			v1params pa = L.p;
			pa.prim0 = 0; pa.prim1 = uint32_t(L.prims.size());
			SDL_GPUStorageBufferReadWriteBinding bw = {};
			bw.buffer = B.lines.b;
			SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cb, nullptr, 0, &bw, 1);
			SDL_BindGPUComputePipeline(c, I.p_hwedges);
			SDL_GPUBuffer *ro[2] = { B.vram.b, B.prims.b };
			SDL_BindGPUComputeStorageBuffers(c, 0, ro, 2);
			SDL_PushGPUComputeUniformData(cb, 0, &pa, sizeof pa);
			impl::dispatch_linear(c, pa.prim1);
			SDL_EndGPUComputePass(c);
			I.last.vdp1_dispatches++;
		}
		if (L.cut_rows)
		{
			// the 3D primitives' texture rows: where each stops at its second end code
			v1params pa = L.p;
			pa.prim0 = 0; pa.prim1 = uint32_t(L.prims.size()); pa.units = L.cut_rows;
			SDL_GPUStorageBufferReadWriteBinding bw = {};
			bw.buffer = B.cuts.b;
			SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cb, nullptr, 0, &bw, 1);
			SDL_BindGPUComputePipeline(c, I.p_cuts);
			SDL_GPUBuffer *ro[2] = { B.vram.b, B.prims.b };
			SDL_BindGPUComputeStorageBuffers(c, 0, ro, 2);
			SDL_PushGPUComputeUniformData(cb, 0, &pa, sizeof pa);
			impl::dispatch_linear(c, pa.units);
			SDL_EndGPUComputePass(c);
			I.last.vdp1_dispatches++;
		}
		SDL_GPUBuffer *p3b = L.p3d.empty() ? I.dummy.b : B.p3d.b, *cutb = B.cuts.b;
		for (const gpu_vdp1::group &g : L.groups)
		{
			if (I.serial[fbi] + g.units > 0xffff) { I.whole_fb_pass(cb, fbi, 1); I.serial[fbi] = 1; I.last.vdp1_dispatches++; }
			v1params pa = L.p;
			pa.prim0 = g.prim0; pa.prim1 = g.prim1; pa.unit0 = g.unit0; pa.units = g.units;
			pa.serial0 = I.serial[fbi];
			pa.serial_mode = L.rows ? 2 : g.serial ? 1 : 0;
			SDL_GPUStorageBufferReadWriteBinding bw[2] = {};
			bw[0].buffer = I.fb[fbi].b;
			bw[1].buffer = I.shade_table.b;
			SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cb, nullptr, 0, bw, L.hw ? 1 : 2);
			if (L.hw)
			{
				SDL_BindGPUComputePipeline(c, I.p_hwlines);
				SDL_GPUBuffer *ro[5] = { B.vram.b, B.prims.b, B.lines.b, p3b, cutb };
				SDL_BindGPUComputeStorageBuffers(c, 0, ro, 5);
			}
			else
			{
				SDL_BindGPUComputePipeline(c, I.p_mame);
				SDL_GPUBuffer *ro[6] = { B.vram.b, B.prims.b, L.segs.empty() ? I.dummy.b : B.segs.b, L.shade.empty() ? I.dummy.b : B.shade.b, p3b, cutb };
				SDL_BindGPUComputeStorageBuffers(c, 0, ro, 6);
			}
			SDL_PushGPUComputeUniformData(cb, 0, &pa, sizeof pa);
			impl::dispatch_linear(c, L.rows ? uint32_t(pa.ylim) : g.serial ? 1u : g.units);
			SDL_EndGPUComputePass(c);
			I.serial[fbi] += g.units;
			I.last.vdp1_dispatches++;
		}
	}

	// (timing: VDP1's work waited for on its own)
	if (I.wait && composing)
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
	if (composing)
	{
		gpu_vdp2::frame_data &fd = I.fd;
		// the plane buffer: grown keeping what is in it (MAME's cached planes)
		if (fd.plane_words * 4 > I.plane.size || !I.plane.b)
		{
			impl::buf nb;
			if (!I.grow(nb, std::max<uint32_t>(fd.plane_words, 16) * 4, true)) { SDL_CancelGPUCommandBuffer(cb); return; }
			if (I.plane.b)
			{
				SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
				SDL_GPUBufferLocation src = { I.plane.b, 0 }, dst = { nb.b, 0 };
				SDL_CopyGPUBufferToBuffer(cp, &src, &dst, I.plane.size, false);
				SDL_EndGPUCopyPass(cp);
				SDL_ReleaseGPUBuffer(I.dev, I.plane.b);
			}
			I.plane = nb;
		}
		for (const gpu_vdp2::plane_job &j : fd.planes)
		{
			SDL_GPUStorageBufferReadWriteBinding bw = {};
			bw.buffer = I.plane.b;
			SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cb, nullptr, 0, &bw, 1);
			SDL_BindGPUComputePipeline(c, I.p_plane);
			SDL_GPUBuffer *ro[4] = { I.v2frame_b.b, I.v2data.b, I.v2pens.b, I.v2lines.b };
			SDL_BindGPUComputeStorageBuffers(c, 0, ro, 4);
			const int32_t u[4] = { j.rot, j.word0, j.prx, j.pry };
			SDL_PushGPUComputeUniformData(cb, 0, u, sizeof u);
			SDL_DispatchGPUCompute(c, uint32_t(j.prx + 31) / 32, uint32_t(j.pry + 3) / 4, 1);
			SDL_EndGPUComputePass(c);
		}
		const int t = I.tex_next;
		if (I.fence[size_t(t)])
		{
			SDL_WaitForGPUFences(I.dev, true, &I.fence[size_t(t)], 1);
			SDL_ReleaseGPUFence(I.dev, I.fence[size_t(t)]);
			I.fence[size_t(t)] = nullptr;
		}
		SDL_GPUStorageTextureReadWriteBinding tw = {};
		tw.texture = I.tex[size_t(t)];
		SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cb, &tw, 1, nullptr, 0);
		SDL_BindGPUComputePipeline(c, fd.f.hw_mix ? I.p_mix : I.p_compose);
		SDL_GPUBuffer *ro[6] = { I.v2frame_b.b, I.v2data.b, I.v2pens.b, I.v2lines.b, I.plane.b, I.fb[fd.f.spr.fb_which & 1].b };
		SDL_BindGPUComputeStorageBuffers(c, 0, ro, 6);
		SDL_DispatchGPUCompute(c, uint32_t(fd.w + 31) / 32, uint32_t(fd.h + 3) / 4, 1);
		SDL_EndGPUComputePass(c);
		// the widescreen wings over the picture, in five passes (vdp2.comp: "widescreen wings")
		if (fd.f.nhud)
		{
			const uint32_t plans = uint32_t(fd.h) * 2, span = uint32_t(std::max(fd.f.ml, fd.f.mr) * fd.f.n);
			const uint32_t dims[5][2] = { { (plans + 127) / 128, 1 }, { (uint32_t(fd.f.wtotal) + span + 31) / 32, (plans + 3) / 4 },
				{ (plans + 127) / 128, 1 }, { (plans + 127) / 128, 1 }, { (span + 31) / 32, (plans + 3) / 4 } };
			for (int k = 0; k < 5; k++)
			{
				SDL_GPUStorageBufferReadWriteBinding bw[3] = {};
				bw[0].buffer = I.wplan.b; bw[1].buffer = I.wedge.b; bw[2].buffer = I.wdots.b;
				SDL_GPUComputePass *wc = SDL_BeginGPUComputePass(cb, &tw, 1, bw, 3);
				SDL_BindGPUComputePipeline(wc, I.p_wing[k]);
				SDL_GPUBuffer *wro[7] = { I.v2frame_b.b, I.v2data.b, I.v2pens.b, I.v2lines.b, I.plane.b, I.fb[fd.f.spr.fb_which & 1].b, I.wtex.b };
				SDL_BindGPUComputeStorageBuffers(wc, 0, wro, 7);
				SDL_DispatchGPUCompute(wc, dims[k][0], dims[k][1], 1);
				SDL_EndGPUComputePass(wc);
			}
		}
		I.w = fd.w;
		I.h = fd.h;
		I.tex_cur = t;
		I.tex_next = (t + 1) % int(I.tex.size());
		I.pic_valid = false;
		if (!I.wait) I.last.cpu_ms = ms_since(t0);
		const auto ts = clk::now();
		SDL_GPUFence *f = SDL_SubmitGPUCommandBufferAndAcquireFence(cb);
		if (!f) { std::fprintf(stderr, "gpu renderer: submit: %s\n", SDL_GetError()); return; }
		if (I.wait)
		{
			SDL_WaitForGPUFences(I.dev, true, &f, 1);
			I.last.gpu_ms = ms_since(ts);
		}
		I.fence[size_t(t)] = f;
		return;
	}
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

} // namespace stv
