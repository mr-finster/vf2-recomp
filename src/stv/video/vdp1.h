// The ST-V's VDP1 as MAME 0.289 behaves (saturn_v.cpp, LGPL, read as documentation; this code is ours): its
// registers, VRAM, the two framebuffers with their change and erase rules, the command-list walk, and the draw-end
// flag (CEF) set 16 master-CPU cycles per command after the walk. Pixels aren't drawn yet: nothing on these boards
// reads the framebuffers back (no CPU access in any reference run), so the CPUs see the same machine either way.
// What would make drawing matter to the CPUs is reported (see `unported`).
#pragma once
#include "../emu/sched.h"
#include "frame.h"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace stv {

class vdp1
{
public:
	// cycles_to_time: the master SH-2's cycles_to_attotime, at its clock of the moment
	vdp1(emu::scheduler &s, std::function<attotime(uint64_t)> cycles_to_time) : m_sched(s), m_cycles_to_time(std::move(cycles_to_time)) {}
	void start();                                            // vdp1_start (video_start)
	void clear_vram() { std::fill(vram.begin(), vram.end(), 0); }

	uint16_t regs_r(uint32_t offset);                        // word offset, 16-bit handler
	void regs_w(uint32_t offset, uint16_t data, uint16_t mem_mask);
	uint32_t fb_r(uint32_t offset, uint32_t mem_mask);       // dword offset, 32-bit handler (framebuffer0_r)
	void fb_w(uint32_t offset, uint32_t data, uint32_t mem_mask);

	void video_update();                                     // at VBLANK-in (vdp1_video_update)
	void vblank_in_plus_one() { if (vbe()) m_clear_on_next_frame = true; }   // one line after VBLANK-in

	std::vector<uint8_t> vram = std::vector<uint8_t>(0x80000);   // big-endian bytes, as the CPUs see them
	uint16_t regs[0x10] = {};
	std::vector<uint16_t> fb[2] = { std::vector<uint16_t>(1024 * 256 * 2), std::vector<uint16_t>(1024 * 256 * 2) };

	// for renderers (frame.h): with record on, every erase, swap, config reset and list is added to events
	bool record = false;
	std::vector<vdp1_event> events;
	// called with each recorded command list as it ends (machine/vertex3d.h fills its cmds3d there, while the game's
	// projection records for it are still in work RAM)
	std::function<void(vdp1_event &)> on_list_recorded;
	int display_fb() const { return m_fb_current_display; }
	int fb_mode() const { return m_fb_mode; }
	int fb_double_interlace() const { return m_fb_double_interlace; }

	// counts, for reports
	uint64_t lists = 0, commands = 0, draw_commands = 0;
	std::vector<std::string> unported;

private:
	struct rect { int min_x = 0, max_x = 0, min_y = 0, max_y = 0; void set(int x0, int x1, int y0, int y1) { min_x = x0; max_x = x1; min_y = y0; max_y = y1; } };
	uint16_t tvmr() const { return regs[0]; }
	int tvm() const { return tvmr() & 7; }
	int vbe() const { return (tvmr() >> 3) & 1; }
	uint16_t fbcr() const { return regs[1]; }
	int die() const { return (fbcr() >> 3) & 1; }
	int ptm() const { return regs[2] & 3; }
	void cef(bool on) { if (on) regs[8] |= 2; else regs[8] &= ~2; }
	void bef(bool on) { if (on) regs[8] |= 1; else regs[8] &= ~1; }
	uint16_t vram16(uint32_t byte) const { return byte + 1 < vram.size() ? uint16_t(vram[byte] << 8 | vram[byte + 1]) : 0; }
	void note(const std::string &what);
	vdp1_event event(vdp1_event::kind_t k, int fb) const
	{
		vdp1_event e; e.kind = k; e.fb = uint8_t(fb); e.tvmr = regs[0]; e.fbcr = regs[1]; e.ptmr = regs[2];
		e.ewdr = m_ewdr; e.ewlr = regs[4]; e.ewrr = regs[5]; e.fb_mode = uint8_t(m_fb_mode); e.double_interlace = uint8_t(m_fb_double_interlace);
		return e;
	}

	void set_framebuffer_config();
	void change_framebuffers();
	void clear_framebuffer(int which);
	void process_list();

	emu::scheduler &m_sched;
	std::function<attotime(uint64_t)> m_cycles_to_time;
	emu::timer *m_draw_end = nullptr;
	int m_fb_mode = -1, m_fb_double_interlace = -1, m_fb_width = 0, m_fb_height = 0;
	int m_fb_current_display = 0, m_fb_current_draw = 1;
	bool m_fbcr_accessed = false, m_clear_on_next_frame = false;
	uint16_t m_ewdr = 0, m_lopr = 0, m_copr = 0;
	rect m_system_clip, m_user_clip;
	int m_local_x = 0, m_local_y = 0;
};

} // namespace stv
