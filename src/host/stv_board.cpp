// The ST-V board behind the host's board interface (board.h): Virtua Fighter Kids on src/stv, as the ST-V repo's test
// player (its src/host/stvplay.cpp) drives it. VF1 Recomp's copy runs Virtua Fighter Remix: the same file but for the
// game it's made with (make_vf_kids here). The machine's thread runs frames; at each frame update (MAME's screen
// update, where its inputs are read) the inputs go in, the code patches go in (widescreen, the backdrop's turn, the
// game's fixes: none for Kids yet), and the frame's packet (video/frame.h) is captured for the picture side, which
// replays every packet in order and composes the newest: on the GPU (video/gpu/gpu_render.h) on the window renderer's
// own SDL_GPU device, or on the CPU (video/render.h) where there's no GPU for it. VF Kids draws 704 x 448, interlaced:
// the renderers take its two fields as the ST-V repo's player does.
//
// On the GPU, as the test player: the 3D behind each VDP1 command, read from the game's own projection
// (machine/vertex3d.h), goes into the packets, and the renderer draws the 3D models from it (set_3d: unrounded corners,
// perspective-correct, sub-pixel edges). Smooth motion (set_smooth, compose_smooth): the picture side keeps a clock of
// game time locked to when the frames were run, and draw_smooth composes the picture for the moment the screen shows
// it, the 3D blended between the last two updates, one update behind the newest and never guessed ahead. (VF Kids
// moves its 3D each frame, 60 times a second: on a 60 Hz screen that's its own pictures, a frame and a quarter behind;
// on a faster one, pictures between them.) The machine is paced as before (by the sound).
#include "board.h"
#include "../stv/machine/romset.h"
#include "../stv/machine/stv.h"
#include "../stv/machine/widescreen.h"
#include "../stv/machine/parallax.h"
#include "../stv/machine/fixes.h"
#include "../stv/machine/attract_sound.h"
#include "../stv/machine/vertex3d.h"
#include "../stv/video/gpu/gpu_render.h"
#include "../stv/video/render.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>
#include <atomic>
#include <cstdio>
#include <deque>
#include <mutex>

namespace host {
namespace {

// the ST-V I/O gate array's player bits (MAME's STV_PLAYER_INPUTS): VF's three buttons are Guard, Punch, Kick on
// buttons 1, 2, 3; the directions are the host's bits. The cabinet's port (coins, test, service, starts) has the
// host's bits.
enum : uint8_t { B1 = 0x01, B2 = 0x02, B3 = 0x04 };

uint8_t player_port(uint8_t in)
{
	uint8_t pressed = in & (IN_DOWN | IN_UP | IN_RIGHT | IN_LEFT);
	if (in & IN_GUARD) pressed |= B1;
	if (in & IN_PUNCH) pressed |= B2;
	if (in & IN_KICK) pressed |= B3;
	return uint8_t(~pressed);   // (active low)
}

double now_s() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// Smooth motion's clock (the ST-V repo's stvplay's): game time (frame numbers) against the wall clock, locked to the
// frames' arrivals (a frame period estimated as it goes, each arrival pulling the phase 3% of the way). A picture for
// wall time t shows game time at(t): `margin` frames behind the clock, never past the newest frame, never back. (The
// frames come in bursts, as the sound is taken in chunks: a frame and a quarter behind, 99% of the pictures needn't
// wait for one.)
struct game_clock
{
	double ref_g = 0, ref_t = 0, period = 1.0 / 60, last = -1, margin = 1.25;
	uint64_t newest = 0;
	bool locked = false;
	void arrive(uint64_t f, double t)
	{
		if (locked) {
			const double pred = ref_g + (t - ref_t) / period;
			const double err = double(f) - pred;
			if (std::fabs(err) > 3) locked = false;   // a pause or a hitch: start again
			else {
				ref_g = pred + 0.03 * err;
				ref_t = t;
				period = std::clamp(period * (1 - 0.0006 * err), 1.0 / 75, 1.0 / 45);
			}
		}
		if (!locked) { ref_g = double(f); ref_t = t; locked = true; }
		newest = f;
	}
	double at(double t)
	{
		double g = std::min(ref_g + (t - ref_t) / period - margin, double(newest) + 0.999);
		if (g < last && last - g < 8) g = last;
		return last = g;
	}
};

class stv_board final : public board
{
public:
	stv_board(stv::game g, const char *name, stv::romset::result rs, std::unique_ptr<stv::gpu_renderer> gpu, const picture_options &pic)
		: m_game(g), m_name(name), m_rom(std::move(rs)), m_gpu(std::move(gpu)), m_cpu(1, stv::mame_quirks::hardware())
	{
		set_picture(pic);
	}
	~stv_board() override { m_v3d.reset(); m_board.reset(); m_gpu.reset(); m_gpu_parked.reset(); }

	const char *name() const override { return m_name; }
	double frame_hz() const override { return m_hz; }
	int sound_rate() const override { return 44100; }

	bool power_on(const std::vector<uint8_t> &nvram, std::string &why) override
	{
		make_board();
		m_board->start();
		if (!nvram.empty() && !m_board->load_nvram(nvram)) fprintf(stderr, "%s: the saved NVRAM isn't this board's (%zu bytes): its defaults instead\n", m_name, nvram.size());
		m_board->reset();
		// the frame rate the screen was set to (VDP2's TVMD at the start: 59.8 or so)
		if (const attoseconds_t p = m_board->scr.frame_period(); p > 0) m_hz = double(ATTOSECONDS_PER_SECOND) / double(p);
		(void)why;
		return true;
	}

	void power_cycle() override
	{
		const std::vector<uint8_t> nv = m_board->save_nvram();
		{ std::lock_guard<std::mutex> l(m_mu); m_queue.clear(); m_arrived.clear(); m_reset_picture = true; }
		std::string why;
		power_on(nv, why);
	}

	void run_frame(const uint8_t pressed[3]) override
	{
		m_in[0] = player_port(pressed[1]);
		m_in[1] = player_port(pressed[2]);
		m_in[2] = uint8_t(~pressed[0]);
		const uint64_t f = m_updates;
		while (m_updates == f) m_board->run_slice();
	}
	uint64_t frames() const override { return m_updates; }

	void set_options(const board_options &o) override
	{
		// (on the machine's thread, between frames: the next frame update puts the new patches in)
		const stv::game g = m_game;
		const bool wide = o.aspect > 4.0 / 3.0 + 1e-6;
		m_wide = wide ? stv::widescreen_patches(g, o.aspect) : stv::patch_set{};
		m_backdrop = o.backdrop_turns ? stv::parallax_patches(g) : stv::patch_set{};
		m_fixes = o.fix_bugs ? stv::game_fixes(g) : stv::patch_set{};
		m_attract = o.attract_sound ? stv::attract_effects(g) : stv::patch_set{};
		m_opt = o;
	}

	bool in_bios() const override { return m_in_bios; }

	// The GPU's start-up check, as the ST-V repo's stvgpu --check: the last 5 frames drawn put together again by a
	// fresh GPU renderer on the same device and by the CPU's, both at 1x with the arcade's own drawing (3D models,
	// texels, antialiasing and smooth motion off: the settings it found the two identical under), and compared by
	// VF2's rule: more than 1% of the pixels off by more than 8 is wrong.
	void want_gpu_check() override { m_check_wanted = m_gpu != nullptr; m_check_buf.clear(); }
	int gpu_check(std::string &report) override
	{
		if (!m_gpu || !m_check_wanted || m_check_buf.size() < CHECK_FRAMES) return -1;
		m_check_wanted = false;
		const std::deque<stv::frame_packet> frames = std::move(m_check_buf);
		m_check_buf.clear();
		const stv::mame_quirks q = m_pic.hardware ? stv::mame_quirks::hardware() : stv::mame_quirks::mame();
		std::unique_ptr<stv::gpu_renderer> g = stv::gpu_renderer::create(1, q, m_gpu->device());
		if (!g) { report = std::string("a second GPU renderer wouldn't start: ") + SDL_GetError(); return 0; }
		stv::renderer c(1, q);
		g->set_aspect(m_pic.aspect); c.set_aspect(m_pic.aspect);
		g->set_hud_layers(-1); c.set_hud_layers(-1);
		g->set_3d(false); g->set_sharp(false); g->set_edge_aa(false); g->set_smooth(false);
		for (const stv::frame_packet &p : frames) { g->apply(p); c.apply(p); }
		const std::vector<uint32_t> &gp = g->picture();
		const std::vector<uint32_t> &cp = c.picture();
		char t[200];
		if (g->width() != c.width() || g->height() != c.height() || gp.size() != cp.size() || gp.empty()) {
			snprintf(t, sizeof t, "the pictures' sizes differ (GPU %d x %d, CPU %d x %d)", g->width(), g->height(), c.width(), c.height());
			report = t;
			return 0;
		}
		size_t differ = 0, far = 0;
		int most = 0;
		for (size_t i = 0; i < gp.size(); i++) {
			if ((gp[i] & 0xffffff) == (cp[i] & 0xffffff)) continue;
			differ++;
			int d = 0;
			for (int sh = 0; sh < 24; sh += 8) d = std::max(d, std::abs(int(gp[i] >> sh & 255) - int(cp[i] >> sh & 255)));
			most = std::max(most, d);
			if (d > 8) far++;
		}
		const bool wrong = far * 100 > gp.size();
		snprintf(t, sizeof t, "frames %llu-%llu at 1x, %d x %d: %zu pixels differ, %zu by more than 8 (colours by %d at most)",
		         (unsigned long long)frames.front().frame, (unsigned long long)frames.back().frame, c.width(), c.height(), differ, far, most);
		report = t;
		return wrong ? 0 : 1;
	}
	// The picture on the CPU from now on (2x at most), the GPU's renderer kept aside to the end
	void use_cpu() override
	{
		if (!m_gpu) return;
		m_gpu_parked = std::move(m_gpu);
		m_recent.clear();
		m_smoothing = false;
		m_check_wanted = false;
		m_check_buf.clear();
		m_pic_dirty = true;   // (the CPU's scale and shape with the next frames)
	}

	std::vector<uint8_t> nvram() const override { return m_board ? m_board->save_nvram() : std::vector<uint8_t>(); }

	bool draw(bool compose) override
	{
		std::deque<stv::frame_packet> batch;
		std::deque<double> arrived;
		bool reset;
		{
			std::lock_guard<std::mutex> l(m_mu);
			batch.swap(m_queue);
			arrived.swap(m_arrived);
			reset = std::exchange(m_reset_picture, false);
		}
		if (reset) {
			if (m_gpu) m_gpu->reset();   // (smooth motion's updates kept go too)
			m_clock = game_clock{};
			m_recent.clear();
			m_smoothing = false;
		}
		if (m_pic_dirty) apply_picture();
		const bool keep = smooth();
		bool composed = false;
		if (reset) m_check_buf.clear();
		if (m_check_wanted)
			for (const stv::frame_packet &p : batch) {
				m_check_buf.push_back(p);
				if (m_check_buf.size() > CHECK_FRAMES) m_check_buf.pop_front();
			}
		for (size_t i = 0; i < batch.size(); i++) {
			stv::frame_packet &p = batch[i];
			if (keep && i < arrived.size()) m_clock.arrive(p.frame, arrived[i]);
			// every VDP1 step replayed (its framebuffers depend on all of them), only the newest picture composed (none
			// while smooth motion's pictures are the ones shown: draw_smooth's)
			const bool c = compose && i + 1 == batch.size() && !m_smoothing;
			if (m_gpu) m_gpu->apply(p, c);
			else m_cpu.apply(p, c);
			composed = composed || c;
		}
		if (keep && !batch.empty()) {
			for (auto &p : batch) m_recent.push_back(std::move(p));
			while (m_recent.size() > 8) m_recent.pop_front();
			m_fresh = true;
		}
		if (composed) m_pictures++;
		return composed;
	}

	bool smooth() const override { return m_gpu && m_gpu->smooth(); }

	bool draw_smooth(double show_at, std::string *note) override
	{
		if (!smooth() || m_recent.empty()) return false;
		const double g = m_clock.at(show_at);
		// (the same moment as the last picture, nothing new: the game stopped. The picture stays.)
		if (g == m_last_g && !m_fresh) return false;
		m_last_g = g;
		m_fresh = false;
		std::vector<const stv::frame_packet *> rp;
		for (auto &p : m_recent) rp.push_back(&p);
		stv::gpu_renderer::smooth_info si;
		bool drawn = false;
		if (m_gpu->compose_smooth(g, rp, &si)) drawn = m_smoothing = true;
		else if (m_smoothing) { m_smoothing = false; m_gpu->compose(m_recent.back()); drawn = true; }   // (a scene change, or no 3D)
		if (note) {
			char t[160];
			snprintf(t, sizeof t, "g %.3f newest %llu %s %llu-%llu t %.3f vdp2 %llu blended %u/%u", g, (unsigned long long)m_clock.newest,
			         m_smoothing ? "smooth" : drawn ? "plain" : "none", (unsigned long long)si.from, (unsigned long long)si.to, si.t,
			         (unsigned long long)si.vdp2_frame, si.blended, si.total);
			*note = t;
		}
		if (drawn) m_pictures++;
		return drawn;
	}

	void set_picture(const picture_options &o) override { m_pic = o; m_pic_dirty = true; }

	void *picture(int &w, int &h, uint64_t &generation) const override
	{
		if (!m_gpu) { w = m_cpu.width(); h = m_cpu.height(); generation = 0; return nullptr; }
		w = m_gpu->width(); h = m_gpu->height(); generation = m_gpu->texture_generation();
		return m_gpu->texture();
	}
	std::vector<uint32_t> read_picture(int &w, int &h) override
	{
		if (m_gpu) { w = m_gpu->width(); h = m_gpu->height(); return m_gpu->picture(); }
		w = m_cpu.width(); h = m_cpu.height();
		return m_cpu.picture();
	}
	const std::vector<uint32_t> *cpu_picture(int &w, int &h) const override
	{
		if (m_gpu) return nullptr;
		w = m_cpu.width(); h = m_cpu.height();
		return &m_cpu.picture();
	}
	size_t frames_waiting() const override { std::lock_guard<std::mutex> l(m_mu); return m_queue.size(); }

private:
	void make_board()
	{
		m_v3d.reset();   // (its hooks off the old board first)
		m_board.reset();
		m_board = std::make_unique<stv::board>(m_rom.bios, m_rom.cart, m_rom.eeprom, m_game);
		stv::board &b = *m_board;
		b.v1.record = true;
		b.scsp.samples = [this](int n, const float *l, const float *r) {
			if (!on_sound) return;
			m_mix.resize(size_t(n) * 2);
			for (int i = 0; i < n; i++) { m_mix[2 * i] = l[i]; m_mix[2 * i + 1] = r[i]; }
			on_sound(m_mix.data(), n);
		};
		m_updates = 0;
		b.scr.on_frame_update = [this] {
			stv::board &bd = *m_board;
			m_updates++;
			// (the BIOS: its ROM, or the code it runs from the first 128 KB of the high work RAM, its boot screen's and its test
			// menu's, 0x060154A8-C6 measured; the games' own runs from 0x06020000 up. Any cache area)
			const uint32_t pc = bd.cpu[0]->m_state.pc & 0x07ffffff;
			m_in_bios = pc < 0x00080000 || (pc >= 0x06000000 && pc < 0x06020000);
			// the patches first (where the game's code is in place: again after it reloads), before the frame is
			// captured, so what they change is in this frame's picture
			m_wide.apply(bd);
			m_backdrop.apply(bd);
			m_fixes.apply(bd);
			m_attract.apply(bd);
			uint8_t w[7] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
			w[0] = m_in[0]; w[1] = m_in[1]; w[2] = m_in[2];
			bd.set_inputs(w);
			stv::frame_packet p;
			bd.capture(p, m_updates);
			const double t = now_s();   // (smooth motion's clock: when each frame came)
			std::lock_guard<std::mutex> l(m_mu);
			m_queue.push_back(std::move(p));
			m_arrived.push_back(t);
		};
		// the 3D behind each VDP1 command, from the game's own projection, for the GPU renderer: after the board is made
		// and the lists are recorded (it reads, never changes, the game's running)
		if (m_with_3d) m_v3d = stv::vertex3d::attach(b);   // (made on the GPU: m_gpu is the window thread's)
	}

	void apply_picture()
	{
		m_pic_dirty = false;
		const stv::mame_quirks q = m_pic.hardware ? stv::mame_quirks::hardware() : stv::mame_quirks::mame();
		if (m_gpu) {
			m_gpu->set_scale(m_pic.scale);
			m_gpu->set_mame_quirks(q);
			if (std::abs(m_gpu->aspect() - m_pic.aspect) > 1e-6) m_gpu->set_aspect(m_pic.aspect);
			// the HUD kept in the 4:3 middle (the renderer's own rule: NBGs fixed to the screen across); the wings beside
			// the full-screen panels (select, title, logos) are the renderer's default, as in the ST-V repo's player
			m_gpu->set_hud_layers(-1);
			m_gpu->set_3d(m_pic.use_3d);
			m_gpu->set_sharp(m_pic.sharp);
			m_gpu->set_edge_aa(m_pic.edge_aa);
			if (m_gpu->smooth() != m_pic.smooth) {
				m_gpu->set_smooth(m_pic.smooth);
				m_recent.clear();
				m_smoothing = false;   // (off: the next frame's own picture composed as it's drawn)
			}
			m_last_g = -1;   // (the next in-between picture drawn with the new choices, even with the game stopped)
		} else {
			// (on the CPU, 2x at most: at 6x it takes longer than a frame, as the ST-V repo's docs/step4-picture.md measured)
			m_cpu.set_scale(std::min(m_pic.scale, 2));
			m_cpu.set_mame_quirks(q);
			if (std::abs(m_cpu.aspect() - m_pic.aspect) > 1e-6) m_cpu.set_aspect(m_pic.aspect);
			m_cpu.set_hud_layers(-1);
		}
	}

	const stv::game m_game;
	const char *const m_name;
	stv::romset::result m_rom;
	std::unique_ptr<stv::board> m_board;
	std::unique_ptr<stv::gpu_renderer> m_gpu;
	std::unique_ptr<stv::gpu_renderer> m_gpu_parked;   // (use_cpu: the GPU's, kept to the end, not drawn with)
	const bool m_with_3d = m_gpu != nullptr;          // (the 3D read for the packets: made on the GPU)
	bool m_check_wanted = false;
	std::deque<stv::frame_packet> m_check_buf;        // (the last frames drawn since gpu_check was wanted)
	stv::renderer m_cpu;               // (idle while the GPU draws)
	std::unique_ptr<stv::vertex3d> m_v3d;   // (on the GPU)
	stv::patch_set m_wide, m_backdrop, m_fixes, m_attract;
	board_options m_opt;
	picture_options m_pic;
	bool m_pic_dirty = true;
	uint8_t m_in[3] = { 0xff, 0xff, 0xff };
	uint64_t m_updates = 0, m_pictures = 0;
	double m_hz = 60;
	std::vector<float> m_mix;
	mutable std::mutex m_mu;
	std::deque<stv::frame_packet> m_queue;
	std::atomic<bool> m_in_bios{ true };
	std::deque<double> m_arrived;      // (when each queued frame was run: now_s)
	bool m_reset_picture = false;
	static constexpr size_t CHECK_FRAMES = 5;
	// smooth motion (the window's thread)
	game_clock m_clock;
	std::deque<stv::frame_packet> m_recent;   // the last frames drawn (compose_smooth's VDP2)
	bool m_smoothing = false;          // in-between pictures are what's shown
	bool m_fresh = false;              // frames drawn since the last in-between picture
	double m_last_g = -1;
};

} // namespace

std::string check_vf_kids(const std::string &folder)
{
	const stv::romset::result r = stv::romset::load(folder, stv::romset::game::vfkids);
	return r.ok ? std::string() : r.error;
}

std::unique_ptr<board> make_vf_kids(const std::string &folder, void *sdl_gpu_device, const picture_options &pic, std::string &why)
{
	stv::romset::result r = stv::romset::load(folder, stv::romset::game::vfkids);
	if (!r.ok) { why = r.error; return nullptr; }
	fprintf(stderr, "Kids: the ST-V BIOS %s, Virtua Fighter Kids from %s\n", r.bios_name.c_str(), folder.c_str());
	std::unique_ptr<stv::gpu_renderer> gpu;
	if (sdl_gpu_device) {
		gpu = stv::gpu_renderer::create(pic.scale, pic.hardware ? stv::mame_quirks::hardware() : stv::mame_quirks::mame(), sdl_gpu_device);
		if (gpu) fprintf(stderr, "Kids: the picture on the GPU (%s)\n", gpu->device_name());
		else fprintf(stderr, "Kids: no GPU renderer (%s): the picture on the CPU\n", SDL_GetError());
	} else fprintf(stderr, "Kids: no SDL_GPU device: the picture on the CPU\n");
	return std::make_unique<stv_board>(stv::game::vfkids, "ST-V (Virtua Fighter Kids)", std::move(r), std::move(gpu), pic);
}

} // namespace host
