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
#include <map>
#include "board.h"
#include "../stv/machine/romset.h"
#include "../stv/machine/stv.h"
#include "../stv/machine/widescreen.h"
#include "../stv/machine/parallax.h"
#include "../stv/machine/fixes.h"
#include "../stv/machine/attract_sound.h"
#include "../stv/machine/vertex3d.h"
#include "../stv/machine/arcade_settings.h"
#include "../stv/machine/cheats.h"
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
		// (board.h's kids_setting: the ST-V repo's order, checked)
		static const char *const IDS[KS_COUNT] = { "com_life", "vs_life", "rounds_cpu", "rounds_vs", "ring", "difficulty", "time", "ranking", "demo_sound", "free_play" };
		if (g == stv::game::vfkids)
			for (int i = 0; i < KS_COUNT; i++)
				if (stv::arcade_setting_index(g, IDS[i]) != i) fprintf(stderr, "%s: the arcade setting %s isn't where board.h has it\n", name, IDS[i]);
	}
	~stv_board() override
	{
		if (m_gpu_pictures) fprintf(stderr, "%s: the GPU %.2f ms a smooth picture (%llu timed, STV_GPU_TIMES)\n", m_name, m_gpu_ms / double(m_gpu_pictures), (unsigned long long)m_gpu_pictures);
		m_v3d.reset(); m_board.reset(); m_gpu.reset(); m_gpu_parked.reset();
	}

	const char *name() const override { return m_name; }
	double frame_hz() const override { return m_hz; }
	int sound_rate() const override { return 44100; }

	bool power_on(const std::vector<uint8_t> &nvram, std::string &why) override
	{
		std::vector<uint8_t> nv = nvram;
		bool want;
		{ std::lock_guard<std::mutex> l(m_arcade_mu); want = !m_arcade_pending.empty() || m_free_set; }
		if (want && !stv::settings_valid(nv)) {
			// (a fresh EEPROM, all ones: the BIOS sets it up in its first frames, so 60 run unseen and unheard first, as
			// the ST-V repo's stvrun --settings does, and the settings written into what it made)
			make_board();
			m_board->start();
			if (!nv.empty()) m_board->load_nvram(nv);
			m_board->reset();
			m_quiet = true;
			for (int i = 0; i < 60; i++) { const uint64_t f = m_updates; while (m_updates == f) m_board->run_slice(); }
			m_quiet = false;
			nv = m_board->save_nvram();
		}
		if (want) write_arcade(nv);
		make_board();
		m_board->start();
		if (!nv.empty() && !m_board->load_nvram(nv)) fprintf(stderr, "%s: the saved NVRAM isn't this board's (%zu bytes): its defaults instead\n", m_name, nv.size());
		m_board->reset();
		// the frame rate the screen was set to (VDP2's TVMD at the start: 59.8 or so)
		if (const attoseconds_t p = m_board->scr.frame_period(); p > 0) m_hz = double(ATTOSECONDS_PER_SECOND) / double(p);
		(void)why;
		return true;
	}

	void power_cycle() override { restart_with(m_board->save_nvram()); }
	bool has_regions() const override { return !m_rom.bios_japan.empty() && !m_rom.bios_is_japan; }
	void set_japan(bool on) override
	{
		if (!has_regions() || on == m_japan) return;
		m_japan = on;
		fprintf(stderr, "%s: the ST-V BIOS from the next start: %s\n", m_name, on ? m_rom.bios_japan_name.c_str() : m_rom.bios_name.c_str());
	}

	void run_frame(const uint8_t pressed[3]) override
	{
		m_in[0] = player_port(pressed[1]);
		m_in[1] = player_port(pressed[2]);
		m_in[2] = uint8_t(~pressed[0]);
		if (m_volumes_new.exchange(false)) m_board->set_volumes(m_music, m_effects);
		const uint64_t f = m_updates;
		while (m_updates == f) m_board->run_slice();
	}
	uint64_t frames() const override { return m_updates; }

	void set_volumes(float music, float effects) override
	{
		m_music = std::clamp(music, 0.0f, 1.0f);
		m_effects = std::clamp(effects, 0.0f, 1.0f);
		m_volumes_new = true;
	}

	void set_options(const board_options &o) override
	{
		// (the fight switches: the options' own, the clock's start kept in m_cheats.seen)
		m_cheats.infinite = o.infinite & 3;
		m_cheats.one_hit = o.one_hit;
		m_cheats.no_time = o.no_time;
		m_cheats.ring = std::clamp(o.ring, 0, 2);
		// (on the machine's thread, between frames: the next frame update puts the new patches in)
		const stv::game g = m_game;
		const bool wide = o.aspect > 4.0 / 3.0 + 1e-6;
		m_wide = wide ? stv::widescreen_patches(g, o.aspect) : stv::patch_set{};
		m_backdrop = o.backdrop_turns ? stv::parallax_patches(g) : stv::patch_set{};
		m_fixes = o.fix_bugs ? stv::game_fixes(g) : stv::patch_set{};
		m_attract = o.attract_sound ? stv::attract_effects(g) : stv::patch_set{};
		m_notices = o.hide_free_play ? stv::free_play_notices(g) : stv::patch_set{};
		m_opt = o;
	}

	bool in_bios() const override { return m_in_bios; }

	std::vector<int> arcade_values() const override { std::lock_guard<std::mutex> l(m_arcade_mu); return m_arcade_now; }
	void set_arcade(const std::vector<int> &values) override
	{
		std::lock_guard<std::mutex> l(m_arcade_mu);
		m_arcade_pending = values;
		m_arcade_pending.resize(KS_COUNT, -1);
	}
	void set_free_play(bool on, int32_t kept) override
	{
		std::lock_guard<std::mutex> l(m_arcade_mu);
		m_free_set = true; m_free_on = on; m_kept = kept;
	}
	int32_t coins_kept() const override { std::lock_guard<std::mutex> l(m_arcade_mu); return m_kept; }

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
		const std::vector<stv::frame_packet> first(frames.begin(), frames.end());
		std::string why;
		const double t0 = now_s();
		const bool same = stv::gpu_renderer::self_check(m_gpu->device(), 1, q, first, &why);
		char t[160];
		snprintf(t, sizeof t, "the test scene and frames %llu-%llu at 1x, %.0f ms: %s", (unsigned long long)first.front().frame,
		         (unsigned long long)first.back().frame, (now_s() - t0) * 1e3, same ? "the same" : why.c_str());
		report = t;
		return same ? 1 : 0;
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
			const bool held = track_cut(p);
			if (m_gpu && held && c) { m_gpu->apply(p, false); m_gpu->compose(with_held(p)); }
			else if (m_gpu) m_gpu->apply(p, c);
			else m_cpu.apply(p, c);
			composed = composed || c;
			if (c) note_screen(p);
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
	void clock_by_frames(bool on) override { m_by_frames = on; }

	bool draw_smooth(double show_at, std::string *note) override
	{
		if (!smooth() || m_recent.empty()) return false;
		const double g = m_clock.at(show_at);
		// (the same moment as the last picture, nothing new: the game stopped. The picture stays.)
		if (g == m_last_g && !m_fresh) return false;
		m_last_g = g;
		m_fresh = false;
		std::vector<const stv::frame_packet *> rp;
		std::deque<stv::frame_packet> held;   // (cut_hold: the updates whose VDP2 is held, copies with the held VDP2)
		for (auto &p : m_recent) {
			auto h = m_held_at.find(p.frame);
			if (h == m_held_at.end()) { rp.push_back(&p); continue; }
			held.push_back(p);
			put_vdp2(held.back(), *h->second);
			rp.push_back(&held.back());
		}
		stv::gpu_renderer::smooth_info si;
		bool drawn = false;
		note_screen(m_recent.back());
		if (m_gpu->compose_smooth(g, rp, &si)) {
			drawn = m_smoothing = true;
			if (gpu_times()) { m_gpu_ms += m_gpu->last_timing().gpu_ms; m_gpu_pictures++; }
		}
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
	bool wall_screen() const override { return m_wall; }
	bool title_screen() const override { return m_title; }

	// --interp (or VF2_INTERP=1): the SH-2s on the interpreter. Else recompiled, as the other games' CPUs, once the board's
	// start-up self-check has passed (the interpreter if it fails: the board's log line says why)
	bool m_interp = false;

private:
	// off and on again with this NVRAM: the picture side's frames dropped and its framebuffers cleared
	void restart_with(const std::vector<uint8_t> &nv)
	{
		{ std::lock_guard<std::mutex> l(m_mu); m_queue.clear(); m_arrived.clear(); m_reset_picture = true; }
		std::string why;
		power_on(nv, why);
	}
	// the EEPROM's arcade settings as the host asked (set_arcade), and free play (set_free_play), into the image `nv`
	void write_arcade(std::vector<uint8_t> &nv)
	{
		std::lock_guard<std::mutex> l(m_arcade_mu);
		std::vector<int> values = m_arcade_pending;
		values.resize(KS_COUNT, -1);
		m_arcade_pending.clear();
		std::vector<int> now;
		if (!stv::settings_read(m_game, nv, now) || now.size() != size_t(KS_COUNT)) {
			fprintf(stderr, "%s: the EEPROM isn't the BIOS's yet: the arcade settings not written\n", m_name);
			return;
		}
		// (the BIOS's coin bytes, 0x12-0x15: the chutes' values, COIN/CREDIT SETTING's number, the free play flag)
		auto coin_bytes = [&] { return int32_t(nv[0x12]) | int32_t(nv[0x13]) << 8 | int32_t(nv[0x14]) << 16 | int32_t(nv[0x15]) << 24; };
		bool give_back = false;
		if (m_free_set && values[KS_FREE_PLAY] < 0) {
			if (m_free_on) {
				if (!now[KS_FREE_PLAY]) m_kept = coin_bytes();   // (the arcade's own, kept before FREE PLAY replaces it)
				values[KS_FREE_PLAY] = 1;
			} else if (now[KS_FREE_PLAY] && m_kept >= 0) {
				values[KS_FREE_PLAY] = 0;
				give_back = true;
			}
		}
		if (!stv::settings_write(m_game, nv, values)) { fprintf(stderr, "%s: the arcade settings: not written (a value out of range)\n", m_name); return; }
		if (give_back) {
			// (settings_write puts back #1; the kept setting over it, the BIOS's checksum and second copy fixed up as
			// settings_write does)
			uint8_t *e = nv.data();
			e[0x12] = uint8_t(m_kept); e[0x13] = uint8_t(m_kept >> 8); e[0x14] = uint8_t(m_kept >> 16); e[0x15] = uint8_t(m_kept >> 24);
			const uint16_t ck = stv::eeprom_checksum(e);
			e[8] = uint8_t(ck >> 8); e[9] = uint8_t(ck);
			for (int i = 4; i < 0x40; i++) e[0x3c + i] = e[i];
			fprintf(stderr, "%s: Play style Arcade: the arcade's coin setting #%d back over FREE PLAY\n", m_name, int(e[0x14]) + 1);
			m_kept = -1;
		}
		std::string said;
		const auto &defs = stv::arcade_settings(m_game);
		std::vector<int> after;
		stv::settings_read(m_game, nv, after);
		for (size_t i = 0; i < defs.size() && i < after.size(); i++)
			said += std::string(i ? ", " : "") + defs[i].id + " " + defs[i].values[size_t(after[i])];
		fprintf(stderr, "%s: arcade settings: %s\n", m_name, said.c_str());
	}
	void read_arcade()
	{
		std::vector<int> v;
		const std::vector<uint8_t> nv = m_board->save_nvram();
		if (!stv::settings_read(m_game, nv, v)) v.clear();
		// VF Remix keeps the BIOS region it wrote its record under beside it (EEPROM byte 0x1E) and, finding another at
		// boot, plays in that region's language (Japanese in Japan, else English) whatever is stored (docs/cheats.md):
		// the language it shows, then, not the stored one (written back with the region at the next write)
		const int lang = stv::arcade_setting_index(m_game, "language");
		if (m_game == stv::game::vfremix && lang >= 0 && nv.size() > 0x1E && !v.empty()) {
			const int region = stv::bios_region(*m_board);
			if (region > 0 && nv[0x1E] != region) v[size_t(lang)] = region == 1 ? 0 : 1;
		}
		if (m_game == stv::game::vfkids && v.size() != size_t(KS_COUNT)) v.clear();
		std::lock_guard<std::mutex> l(m_arcade_mu);
		m_arcade_now = std::move(v);
	}

	void make_board()
	{
		m_v3d.reset();   // (its hooks off the old board first)
		m_board.reset();
		m_board = std::make_unique<stv::board>(m_japan ? m_rom.bios_japan : m_rom.bios, m_rom.cart, m_rom.eeprom, m_game);
		stv::board &b = *m_board;
		b.rec_wanted = !m_interp;
		b.v1.record = true;
		// the board's timing, as the ST-V repo's player has it (stv.h: SH-2 reads of sound RAM wait as on the board), so
		// VF Kids' requests to its sound board aren't dropped (its fights' music)
		b.sound_ram_read_wait = stv::board::SOUND_RAM_READ_WAIT;
		b.set_volumes(m_music, m_effects);   // (Sound > Music and Effects, kept through a power cycle)
		b.scsp.samples = [this](int n, const float *l, const float *r) {
			if (!on_sound || m_quiet) return;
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
			m_notices.apply(bd);   // (Play style PC: the FREE PLAY notices blanked)
			stv::fight_cheats(bd, m_cheats);   // (Cheats > Fight switches: in a round being fought only)
			if (m_updates % 60 == 20 && !m_quiet) read_arcade();   // (the arcade settings, as the test menu may have changed them)
			if (m_quiet) return;   // (power_on's first frames for a fresh EEPROM: no picture)
			uint8_t w[7] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
			w[0] = m_in[0]; w[1] = m_in[1]; w[2] = m_in[2];
			bd.set_inputs(w);
			stv::frame_packet p;
			bd.capture(p, m_updates);
			const double t = m_by_frames ? (double(m_updates) - game_clock{}.margin) / 60.0 : now_s();   // (smooth motion's clock: when each frame came; clock_by_frames: at(t) is 60 t)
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
			m_gpu->set_wait(gpu_times());   // (tests: each picture's GPU work waited for, and timed)
			m_gpu->set_3d(m_pic.use_3d);
			m_gpu->set_sharp(m_pic.sharp);
			m_gpu->set_edge_aa(m_pic.edge_aa);
			m_gpu->set_backdrop_filter(m_pic.backdrop_filter);
			m_gpu->set_smooth_shadows(!m_pic.arcade_shadows);
			// (with 3D models Crisp, as their 3D: a strip or polygon the game's projection throws across the screen, a corner
			// past the camera, left out; Arcade keeps every command as the board drew it. gpu_render.h, set_hide_thrown)
			m_gpu->set_hide_thrown(m_pic.use_3d);
			// (and with them, smooth motion's floor from the frames the 3D was drawn in, not shown in: VF Remix's ring top
			// stays on its own sides between updates; above 1x. gpu_render.h, set_floor_with_3d)
			m_gpu->set_floor_with_3d(m_pic.use_3d);
			m_gpu->set_floor_plane(m_pic.use_3d);   // (the floor as one plane, its sand averaged: gpu_render.h, set_floor_plane)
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

	// tests: STV_GPU_TIMES=1 waits for each picture's GPU work and logs its mean time at the end
	static bool gpu_times() { static const bool on = getenv("STV_GPU_TIMES") != nullptr; return on; }
	double m_gpu_ms = 0;
	uint64_t m_gpu_pictures = 0;
	const stv::game m_game;
	const char *const m_name;
	stv::romset::result m_rom;
	bool m_japan = false;   // (set_japan)
	std::unique_ptr<stv::board> m_board;
	std::unique_ptr<stv::gpu_renderer> m_gpu;
	std::unique_ptr<stv::gpu_renderer> m_gpu_parked;   // (use_cpu: the GPU's, kept to the end, not drawn with)
	const bool m_with_3d = m_gpu != nullptr;          // (the 3D read for the packets: made on the GPU)
	bool m_check_wanted = false;
	std::deque<stv::frame_packet> m_check_buf;        // (the last frames drawn since gpu_check was wanted)
	stv::renderer m_cpu;               // (idle while the GPU draws)
	std::unique_ptr<stv::vertex3d> m_v3d;   // (on the GPU)
	stv::patch_set m_wide, m_backdrop, m_fixes, m_attract, m_notices;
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
	// the arcade settings (the machine's thread writes them; any reads)
	mutable std::mutex m_arcade_mu;
	std::vector<int> m_arcade_now, m_arcade_pending;
	bool m_free_set = false, m_free_on = false;
	int32_t m_kept = -1;
	stv::cheat_options m_cheats;
	std::atomic<bool> m_by_frames{ false };   // (clock_by_frames: a recording's)
	std::atomic<bool> m_quiet{ false };   // (power_on's frames for a fresh EEPROM: unseen, unheard)
	std::atomic<float> m_music{ 1 }, m_effects{ 1 };   // (Sound > Music and Effects: set_volumes)
	std::atomic<bool> m_volumes_new{ false };
	// smooth motion (the window's thread)
	game_clock m_clock;
	std::deque<stv::frame_packet> m_recent;   // the last frames drawn (compose_smooth's VDP2)
	bool m_smoothing = false;          // in-between pictures are what's shown
	bool m_fresh = false;              // frames drawn since the last in-between picture
	double m_last_g = -1;
	// ---- cut_hold: on a camera cut, VDP2's picture held until VDP1's shows the cut too ----
	// VF Kids' 3D runs some frames behind the camera it gives VDP2: at a cut (TIME OVER to WINNER) the backdrop and
	// floor jump to the new camera while the fighters are still drawn from the old one for up to 4 frames (the game's
	// own; with smooth motion and the 3D models off too). Above 1x with the 3D models (not Arcade), when VDP2's floor
	// the NBGs' scroll jumps in an update whose VDP1 list doesn't, the NBGs' scroll from before
	// the jump is kept (put_vdp2) until VDP1's 3D jumps too, at most HOLD_MAX updates.
	struct vdp2_state { std::vector<uint16_t> regs; std::vector<uint8_t> vram, cram; };
	static constexpr int HOLD_MAX = 4;   // (the game's lag at the cuts seen: 1-4 updates)
	std::shared_ptr<const vdp2_state> m_prev2, m_hold2;
	int m_hold_left = 0;
	bool m_have_sig = false;
	double m_v2sig[9] = {}, m_v1sig[3] = {};
	uint16_t m_sc[9] = {};
	std::map<uint64_t, std::shared_ptr<const vdp2_state>> m_held_at;   // (updates shown with a held VDP2, for smooth motion)
	// the held picture: the update's own VDP2 with the NBGs' scroll (0x070-0x09F) from before the cut, so the
	// backdrop stays on the old view and the HUD's text (layers that didn't scroll) stays current
	static void put_vdp2(stv::frame_packet &q, const vdp2_state &v)
	{
		if (q.vdp2_regs.size() < 0x100 || v.regs.size() < 0x100) return;
		for (int r = 0x070; r < 0x0a0; r += 2) q.vdp2_regs[size_t(r >> 1)] = v.regs[size_t(r >> 1)];
	}
	stv::frame_packet with_held(const stv::frame_packet &p) const
	{
		stv::frame_packet q;
		q.frame = p.frame; q.vblank_frame = p.vblank_frame; q.odd = p.odd; q.vdp1_display = p.vdp1_display;
		q.vdp1_fb_mode = p.vdp1_fb_mode; q.vdp1_double_interlace = p.vdp1_double_interlace; q.vdp1_tvmr = p.vdp1_tvmr;
		q.vdp1_fbcr = p.vdp1_fbcr; q.stage = p.stage;
		q.vdp2_regs = p.vdp2_regs; q.vdp2_vram = p.vdp2_vram; q.vdp2_cram = p.vdp2_cram;
		put_vdp2(q, *m_hold2);
		return q;
	}
	// RBG0's parameter table A: Xst, Yst, Zst and the matrix A-F, as numbers
	static bool v2_sig(const stv::frame_packet &p, double *o)
	{
		if (p.vdp2_regs.size() < 0x100 || p.vdp2_vram.size() < 0x80000) return false;
		auto R = [&](int byte) { return p.vdp2_regs[size_t(byte >> 1)]; };
		if (!(R(0x020) & 0x10)) return false;   // (RBG0 on)
		const uint32_t t = ((uint32_t(R(0x0bc) & 7) << 16 | (R(0x0be) & 0xfffe)) * 2) & 0x7ffff;
		auto L = [&](int off) { const uint32_t a = (t + uint32_t(off)) & 0x7fffc; return int32_t(uint32_t(p.vdp2_vram[a]) << 24 | uint32_t(p.vdp2_vram[a + 1]) << 16 | uint32_t(p.vdp2_vram[a + 2]) << 8 | p.vdp2_vram[a + 3]); };
		for (int k = 0; k < 3; k++) o[k] = (L(k * 4) >> 6) / 1024.0;              // (13.10)
		for (int k = 0; k < 6; k++) o[3 + k] = (L(0x1c + k * 4) >> 6) / 1024.0;   // (4.10)
		return true;
	}
	// VDP1's 3D: the mean corner and the mean spread of the polygons and distorted sprites of the update's last list
	static bool v1_sig(const stv::frame_packet &p, double *o)
	{
		for (auto e = p.vdp1.rbegin(); e != p.vdp1.rend(); ++e) {
			if (e->kind != stv::vdp1_event::draw || !e->vram) continue;
			const std::vector<uint8_t> &v = *e->vram;
			double sx = 0, sy = 0; int n = 0;
			std::vector<std::pair<double, double>> pts;
			for (const stv::vdp1_cmd &c : e->cmds) {
				if (c.addr + 0x20 > v.size()) continue;
				const int type = v[c.addr + 1] & 0xf;
				if (type != 2 && type != 4) continue;
				for (int k = 0; k < 4; k++) {
					const double x = int16_t(v[c.addr + 0x0c + k * 4] << 8 | v[c.addr + 0x0d + k * 4]) + c.local_x;
					const double y = int16_t(v[c.addr + 0x0e + k * 4] << 8 | v[c.addr + 0x0f + k * 4]) + c.local_y;
					sx += x; sy += y; n++; pts.push_back({ x, y });
				}
			}
			if (n < 40) return false;
			o[0] = sx / n; o[1] = sy / n;
			double d = 0;
			for (auto &q : pts) d += std::abs(q.first - o[0]) + std::abs(q.second - o[1]);
			o[2] = d / n;
			return true;
		}
		return false;
	}
	bool track_cut(const stv::frame_packet &p)
	{
		auto cur = std::make_shared<vdp2_state>(vdp2_state{ p.vdp2_regs, {}, {} });   // (the registers only: 512 bytes)
		double s2[9], s1[3];
		const bool h2 = v2_sig(p, s2), h1 = v1_sig(p, s1);
		double d2 = 0, d1 = 0, dn = 0;
		uint16_t sc[9] = {};
		if (p.vdp2_regs.size() >= 0x100) {   // (the NBGs' scroll: NBG0/1 integer x, y; NBG2/3 x, y)
			const int at[9] = { 0x070, 0x074, 0x080, 0x084, 0x090, 0x092, 0x094, 0x096, 0x020 };
			for (int k = 0; k < 9; k++) sc[k] = p.vdp2_regs[size_t(at[k] >> 1)];
			if (m_have_sig && sc[8] == m_sc[8])
				for (int k = 0; k < 8; k++) { const int d = std::abs(int16_t((sc[k] - m_sc[k]) << 5) >> 5); dn = std::max(dn, d / 48.0); }
			std::copy(sc, sc + 9, m_sc);
		}
		if (h2 && m_have_sig) for (int k = 0; k < 9; k++) d2 += std::abs(s2[k] - m_v2sig[k]) / (k < 3 ? 64.0 : 0.25);
		if (h1 && m_have_sig) d1 = (std::abs(s1[0] - m_v1sig[0]) + std::abs(s1[1] - m_v1sig[1])) / 24.0 + std::abs(s1[2] - m_v1sig[2]) / 8.0;
		const bool jump2 = dn > 2.0 && h1, jump1 = d1 > 1.0;   // (the backdrop's jump, > 96 dots, with the 3D on screen; RBG0's isn't held, so it isn't a cause)
		const bool on = m_gpu && m_pic.scale > 1 && m_pic.use_3d && !getenv("VF2_KIDS_NO_HOLD");
		if (!on) m_hold_left = 0;
		else if (m_hold_left > 0) {
			if (jump1) m_hold_left = 0;   // (the update whose list has the cut: its own backdrop)
			else --m_hold_left;
		}
		else if (jump2 && !jump1 && m_prev2) { m_hold2 = m_prev2; m_hold_left = HOLD_MAX; }
		if (getenv("VF2_KIDS_CUTLOG"))
			fprintf(stderr, "cut %llu d2 %.2f dn %.2f d1 %.2f hold %d\n", (unsigned long long)p.frame, d2, dn, d1, m_hold_left);
		if (h2) std::copy(s2, s2 + 9, m_v2sig);
		if (h1) std::copy(s1, s1 + 3, m_v1sig);
		m_have_sig = m_have_sig || (h1 && h2);
		m_prev2 = cur;
		while (!m_held_at.empty() && m_held_at.begin()->first + 16 < p.frame) m_held_at.erase(m_held_at.begin());
		if (m_hold_left > 0) { m_held_at[p.frame] = m_hold2; return true; }
		return false;
	}
	bool m_wall = false;               // the newest picture is "TRY NEXT STAGE" (wall_screen)

	// "TRY NEXT STAGE": its wall is NBG2's (the layer kept in the 4:3 middle), recognised by a hash of the map's
	// 44 x 28 cells the screen shows (plane A, one-word names, 8 x 8 cells, a 64 x 64 plane: the game's set-up for
	// NBG2 throughout). In a scripted run of 6,500 frames (stvrun, play, Fight cheats) the hash came only on that screen.
	static bool try_next_stage(const stv::frame_packet &p) { return map_hash(p, 4, 0x044) == 0x00405713u; }
	// The title (the yellow Virtua Fighter Kids, its rows of bolts): NBG0's map, the same way (in the attract mode's
	// first 4,000 frames the hash came only on the title, 771-1117)
	static bool title(const stv::frame_packet &p) { return map_hash(p, 1, 0x040) == 0x83a5903fu; }
	bool m_title = false;              // the newest picture is the title (title_screen)
	void note_screen(const stv::frame_packet &p)
	{
		m_wall = try_next_stage(p);
		m_title = title(p);
		if (getenv("VF2_KIDS_MAPHASH"))   // (tests: the maps' hashes, a line a picture: how screens are recognised)
			fprintf(stderr, "maphash %llu %08x %08x %08x %08x\n", (unsigned long long)p.frame, map_hash(p, 1, 0x040),
			        map_hash(p, 2, 0x044), map_hash(p, 4, 0x048), map_hash(p, 8, 0x04c));
	}
	// a hash of the 44 x 28 cells a layer's map shows (plane A, one-word names, 64 x 64 cells a plane), 0 with the layer
	// off. on: its BGON bit; mp: its map register (TRY NEXT STAGE's NBG2 as first found: 0x044 and MPOFN's bits 8-10)
	static uint32_t map_hash(const stv::frame_packet &p, int on, int mp)
	{
		if (p.vdp2_regs.size() < 0x100 || p.vdp2_vram.size() < 0x80000) return 0;
		auto R = [&](int byte) { return p.vdp2_regs[size_t(byte >> 1)]; };
		if (!(R(0x020) & on)) return 0;
		const int ofs = on == 4 && mp == 0x044 ? 8 : on == 1 ? 0 : on == 2 ? 4 : on == 4 ? 8 : 12;
		const uint32_t base = ((uint32_t((R(0x03c) >> ofs) & 7) << 6 | (R(mp) & 0x3f)) * 0x2000u) & 0x7ffff;
		uint32_t h = 2166136261u;
		for (int y = 0; y < 28; y++)
			for (int x = 0; x < 44; x++) {
				const uint32_t a = (base + uint32_t(y * 64 + x) * 2) & 0x7ffff;
				h = (h ^ (uint32_t(p.vdp2_vram[a]) << 8 | p.vdp2_vram[a + 1])) * 16777619u;
			}
		return h;
	}
};

} // namespace

bool self_check_vf_kids(void *sdl_gpu_device, const picture_options &pic, std::string &why)
{
	return stv::gpu_renderer::self_check(sdl_gpu_device, pic.scale, pic.hardware ? stv::mame_quirks::hardware() : stv::mame_quirks::mame(), {}, &why);
}

std::string check_vf_kids(const std::string &folder)
{
	const stv::romset::result r = stv::romset::load(folder, stv::romset::game::vfkids);
	return r.ok ? std::string() : r.error;
}

std::unique_ptr<board> make_vf_kids(const std::string &folder, void *sdl_gpu_device, const picture_options &pic, std::string &why, bool interp)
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
	auto b = std::make_unique<stv_board>(stv::game::vfkids, "ST-V (Virtua Fighter Kids)", std::move(r), std::move(gpu), pic);
	b->m_interp = interp;
	if (interp) fprintf(stderr, "Kids: the SH-2s on the interpreter (--interp or VF2_INTERP)\n");
	else fprintf(stderr, "Kids: the SH-2s recompiled once the game's program is in (the interpreter if the start-up self-check fails)\n");
	return b;
}

} // namespace host
