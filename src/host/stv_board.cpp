// The ST-V board behind the host's board interface (board.h): Virtua Fighter Kids on src/stv, as the ST-V repo's test
// player (its src/host/stvplay.cpp) drives it. VF1 Recomp's copy runs Virtua Fighter Remix: the same file but for the
// game it's made with (make_vf_kids here). The machine's thread runs frames; at each frame update (MAME's screen
// update, where its inputs are read) the inputs go in, the code patches go in (widescreen, the backdrop's turn, the
// game's fixes: none for Kids yet), and the frame's packet (video/frame.h) is captured for the picture side, which
// replays every packet in order and composes the newest: on the GPU (video/gpu/gpu_render.h) on the window renderer's
// own SDL_GPU device, or on the CPU (video/render.h) where there's no GPU for it. VF Kids draws 704 x 448, interlaced:
// the renderers take its two fields as the ST-V repo's player does.
#include "board.h"
#include "../stv/machine/romset.h"
#include "../stv/machine/stv.h"
#include "../stv/machine/widescreen.h"
#include "../stv/machine/parallax.h"
#include "../stv/machine/fixes.h"
#include "../stv/machine/attract_sound.h"
#include "../stv/video/gpu/gpu_render.h"
#include "../stv/video/render.h"
#include <SDL3/SDL.h>
#include <algorithm>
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

class stv_board final : public board
{
public:
	stv_board(stv::game g, const char *name, stv::romset::result rs, std::unique_ptr<stv::gpu_renderer> gpu, const picture_options &pic)
		: m_game(g), m_name(name), m_rom(std::move(rs)), m_gpu(std::move(gpu)), m_cpu(1, stv::mame_quirks::hardware())
	{
		set_picture(pic);
	}
	~stv_board() override { m_board.reset(); m_gpu.reset(); }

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
		{ std::lock_guard<std::mutex> l(m_mu); m_queue.clear(); m_reset_picture = true; }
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

	std::vector<uint8_t> nvram() const override { return m_board ? m_board->save_nvram() : std::vector<uint8_t>(); }

	bool draw(bool compose) override
	{
		std::deque<stv::frame_packet> batch;
		bool reset;
		{
			std::lock_guard<std::mutex> l(m_mu);
			batch.swap(m_queue);
			reset = std::exchange(m_reset_picture, false);
		}
		if (reset) { if (m_gpu) m_gpu->reset(); }
		if (m_pic_dirty) apply_picture();
		for (auto &p : batch) {
			// every VDP1 step replayed (its framebuffers depend on all of them), only the newest picture composed
			const bool c = compose && &p == &batch.back();
			if (m_gpu) m_gpu->apply(p, c);
			else m_cpu.apply(p, c);
		}
		if (!batch.empty() && compose) m_pictures++;
		return !batch.empty() && compose;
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
			std::lock_guard<std::mutex> l(m_mu);
			m_queue.push_back(std::move(p));
		};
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
	stv::renderer m_cpu;               // (idle while the GPU draws)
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
	bool m_reset_picture = false;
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
