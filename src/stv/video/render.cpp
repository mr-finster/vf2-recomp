// See render.h. VDP1's framebuffers are replayed by vdp1_draw, the picture composed by vdp2_draw; both spread their
// work over a small thread pool in fixed slices, so the result never depends on timing.
#include "render.h"
#include "vdp1_draw.h"
#include "vdp2_draw.h"
#include "workers.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <thread>

namespace stv {

struct renderer::impl
{
	explicit impl(int threads) : pool(threads) {}
	workers pool;
	vdp1_draw v1;
	vdp2_draw v2;
	int pending_scale = 1;
	int w = 0, h = 0;
	std::vector<uint32_t> pic;
	timing last;
};

static int default_threads()
{
	if (const char *e = std::getenv("STV_RENDER_THREADS")) return std::clamp(std::atoi(e), 1, 64);
	const unsigned hw = std::thread::hardware_concurrency();
	return int(std::clamp(hw ? hw / 2 : 4u, 1u, 8u));
}

renderer::renderer(int scale, const mame_quirks &profile) : m(std::make_unique<impl>(default_threads()))
{
	set_mame_quirks(profile);
	m->pending_scale = std::clamp(scale, 1, 8);
	m->v1.set_scale(m->pending_scale);
}
renderer::~renderer() = default;
void renderer::set_scale(int scale) { m->pending_scale = std::clamp(scale, 1, 8); }
int renderer::scale() const { return m->pending_scale; }

void renderer::apply(const frame_packet &p, bool compose)
{
	using clock = std::chrono::steady_clock;
	// a new scale starts the framebuffers over at the next packet that erases one
	if (m->pending_scale != m->v1.scale())
		for (auto &e : p.vdp1)
			if (e.kind == vdp1_event::erase) { m->v1.set_scale(m->pending_scale); break; }
	// widescreen: VDP1's clips and erases at the 4:3 edges move out by this picture's margins (in framebuffer pixels)
	if (m->v1.margin() > 0 && p.vdp2_regs.size() >= 0x100)
	{
		static const int widths[4] = { 320, 352, 640, 704 };
		const int hres = p.vdp2_regs[0] & 7, width = widths[hres & 3];
		const int extra = int(std::lround(width * m->v2.aspect * 3.0 / 4.0)) - width;
		const int dbl = (p.vdp1_fb_mode == 0 && (hres & 2)) ? 2 : 1;
		const int left = extra / 2, right = extra - left;
		m->v1.set_widen((left + dbl - 1) / dbl, (right + dbl - 1) / dbl, width / dbl - 1);
	}
	const auto t0 = clock::now();
	for (auto &e : p.vdp1) m->v1.apply(e, m->pool);
	const auto t1 = clock::now();
	if (compose) m->v2.compose(p, m->v1, m->pool, m->pic, m->w, m->h);
	const auto t2 = clock::now();
	m->last.vdp1_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
	m->last.vdp2_ms = std::chrono::duration<double, std::milli>(t2 - t1).count();
}

int renderer::width() const { return m->w; }
int renderer::height() const { return m->h; }
const std::vector<uint32_t> &renderer::picture() const { return m->pic; }
renderer::timing renderer::last_timing() const { return m->last; }

std::vector<std::string> renderer::unported() const
{
	std::vector<std::string> u = m->v1.unported;
	for (auto &s : m->v2.unported)
		if (std::find(u.begin(), u.end(), s) == u.end()) u.push_back(s);
	return u;
}

void renderer::set_aspect(double aspect)
{
	aspect = std::clamp(aspect, 4.0 / 3.0, 4.0);
	if (aspect == m->v2.aspect) return;
	m->v2.aspect = aspect;
	// room left of x 0 for the widest native picture (704 dots)
	const int extra = int(std::lround(704 * aspect * 3.0 / 4.0)) - 704;
	m->v1.set_margin(extra > 0 ? extra / 2 + 1 : 0);
	if (extra <= 0) m->v1.set_widen(0, 0, 0);
}
double renderer::aspect() const { return m->v2.aspect; }
void renderer::set_hud_layers(int mask) { m->v2.hud_layers = mask; }
void renderer::set_wings(int variant) { m->v2.wing_variant = std::clamp(variant, -1, 3); }

void renderer::set_mame_quirks(const mame_quirks &q)
{
	m->v1.quirks = q;
	m->v2.quirks = q;
}

} // namespace stv
