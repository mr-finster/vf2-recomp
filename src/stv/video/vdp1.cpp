// See vdp1.h. Each function names the MAME 0.289 behaviour it reproduces.
#include "vdp1.h"
#include <algorithm>

namespace stv {

void vdp1::note(const std::string &what)
{
	if (std::find(unported.begin(), unported.end(), what) == unported.end()) unported.push_back(what);
}

void vdp1::start()
{
	m_fb_width = m_fb_height = 0;
	m_fb_mode = -1;
	m_fb_double_interlace = -1;
	m_fbcr_accessed = false;
	m_fb_current_display = 0;
	m_fb_current_draw = 1;
	clear_framebuffer(m_fb_current_draw);    // with the erase area all zero this touches nothing
	m_clear_on_next_frame = false;
	m_system_clip.set(0, 0, 0, 0);
	m_user_clip.set(0, 512, 0, 256);
	m_draw_end = m_sched.timer_alloc([this](int32_t) { cef(true); }, "vdp1 draw end");   // vdp1_draw_end: CEF only
}

// vdp1_regs_r
uint16_t vdp1::regs_r(uint32_t offset)
{
	offset &= 0xf;
	switch (offset)
	{
	case 0x02 / 2: return 0;
	case 0x12 / 2: return m_lopr;
	case 0x14 / 2: return m_copr;
	case 0x16 / 2:
	{
		uint16_t modr = 0x1000;                      // version
		modr |= uint16_t((ptm() >> 1) << 8);
		modr |= uint16_t(((fbcr() >> 4) & 1) << 7);  // EOS
		modr |= uint16_t(die() << 6);
		modr |= uint16_t(((fbcr() >> 2) & 1) << 5);  // DIL
		modr |= uint16_t(((fbcr() >> 1) & 1) << 4);  // FCM
		modr |= uint16_t(vbe() << 3);
		modr |= uint16_t(tvm() & 7);
		return modr;
	}
	}
	return regs[offset];
}

// vdp1_regs_w
void vdp1::regs_w(uint32_t offset, uint16_t data, uint16_t mem_mask)
{
	offset &= 0xf;
	regs[offset] = uint16_t((regs[offset] & ~mem_mask) | (data & mem_mask));
	switch (offset)
	{
	case 0x00 / 2: set_framebuffer_config(); break;
	case 0x02 / 2: set_framebuffer_config(); m_fbcr_accessed = true; break;
	case 0x04 / 2: if (regs[2] == 1) process_list(); break;   // the whole register, not just PTM, must be 1
	case 0x06 / 2: m_ewdr = regs[3]; break;
	}
}

// vdp1_framebuffer0_r: the draw framebuffer; 8-bit modes split each 16-bit cell in two bytes
uint32_t vdp1::fb_r(uint32_t offset, uint32_t mem_mask)
{
	auto &f = fb[m_fb_current_draw];
	uint32_t i = (offset * 2) % f.size(), r = 0;
	if (tvm() & 1)
	{
		if (mem_mask & 0xff000000) r |= uint32_t(f[i] & 0xff00) << 16;
		if (mem_mask & 0x00ff0000) r |= uint32_t(f[i] & 0x00ff) << 16;
		if (mem_mask & 0x0000ff00) r |= f[i + 1] & 0xff00;
		if (mem_mask & 0x000000ff) r |= f[i + 1] & 0x00ff;
	}
	else
	{
		if (mem_mask & 0xffff0000) r |= uint32_t(f[i]) << 16;
		if (mem_mask & 0x0000ffff) r |= f[i + 1];
	}
	return r;
}

// vdp1_framebuffer0_w. In 16-bit mode a byte write stores its whole half (MAME's ACCESSING_BITS_16_31 /
// ACCESSING_BITS_0_15 test), the other byte taken from the bus data.
void vdp1::fb_w(uint32_t offset, uint32_t data, uint32_t mem_mask)
{
	auto &f = fb[m_fb_current_draw];
	uint32_t i = (offset * 2) % f.size();
	if (tvm() & 1)
	{
		if (mem_mask & 0xff000000) f[i] = uint16_t((f[i] & 0x00ff) | ((data >> 16) & 0xff00));
		if (mem_mask & 0x00ff0000) f[i] = uint16_t((f[i] & 0xff00) | ((data >> 16) & 0x00ff));
		if (mem_mask & 0x0000ff00) f[i + 1] = uint16_t((f[i + 1] & 0x00ff) | (data & 0xff00));
		if (mem_mask & 0x000000ff) f[i + 1] = uint16_t((f[i + 1] & 0xff00) | (data & 0x00ff));
	}
	else
	{
		if (mem_mask & 0xffff0000) f[i] = uint16_t(data >> 16);
		if (mem_mask & 0x0000ffff) f[i + 1] = uint16_t(data);
	}
}

// vdp1_set_framebuffer_config: a TVM or DIE change resets which buffer is drawn
void vdp1::set_framebuffer_config()
{
	if (m_fb_mode == tvm() && m_fb_double_interlace == die()) return;
	m_fb_mode = tvm();
	m_fb_double_interlace = die();
	switch (m_fb_mode)
	{
	case 1: m_fb_width = 1024; m_fb_height = 256; break;
	case 3: m_fb_width = 512; m_fb_height = 512; break;
	default: m_fb_width = 512; m_fb_height = 256; break;
	}
	if (die()) m_fb_height *= 2;
	m_fb_current_draw = 0;
	m_fb_current_display = 1;
	if (record) events.push_back(event(vdp1_event::config, m_fb_current_display));
}

// vdp1_change_framebuffers
void vdp1::change_framebuffers()
{
	m_fb_current_display ^= 1;
	m_fb_current_draw ^= 1;
	cef(false);
	if (record) events.push_back(event(vdp1_event::swap, m_fb_current_display));
}

// vdp1_clear_framebuffer: the erase rectangle from EWLR/EWRR, in 8- or 16-pixel units across
void vdp1::clear_framebuffer(int which)
{
	const uint16_t ewlr = regs[4], ewrr = regs[5];
	const int unit = (tvm() & 1) ? 16 : 8, lines = m_fb_double_interlace + 1;
	const int start_x = ((ewlr & 0x7e00) >> 9) * unit, start_y = (ewlr & 0x01ff) * lines;
	const int end_x = ((ewrr & 0xfe00) >> 9) * unit, end_y = ((ewrr & 0x01ff) + 1) * lines;
	if (record) events.push_back(event(vdp1_event::erase, which));
	auto &f = fb[which];
	// (each line's span as MAME's loop writes it, x wrapping round the framebuffer's width: filled a run at a time)
	const int w = (tvm() & 1) ? 1024 : 512;
	if (end_x <= start_x) return;
	for (int y = start_y; y < end_y; y++)
	{
		auto row = f.begin() + (y & 511) * w;
		if (end_x - start_x >= w) { std::fill(row, row + w, m_ewdr); continue; }
		const int x0 = start_x & (w - 1), n = end_x - start_x;
		if (x0 + n <= w) std::fill(row + x0, row + x0 + n, m_ewdr);
		else { std::fill(row + x0, row + w, m_ewdr); std::fill(row, row + (x0 + n - w), m_ewdr); }
	}
}

// vdp1_process_list: the command walk (jumps, one level of call, skips, the end code, illegal commands),
// then the draw-end flag after 16 master cycles a command
void vdp1::process_list()
{
	lists++;
	int position = 0, nest = -1, count = 0;
	vdp1_event *job = nullptr;
	if (record)
	{
		events.push_back(event(vdp1_event::draw, m_fb_current_draw));
		job = &events.back();
		job->vram = std::make_shared<const std::vector<uint8_t>>(vram);
	}
	auto add = [&](uint32_t at) {
		if (!job) return;
		vdp1_cmd c; c.addr = at;
		c.sys_x1 = int16_t(m_system_clip.max_x); c.sys_y1 = int16_t(m_system_clip.max_y);
		c.user_x0 = int16_t(m_user_clip.min_x); c.user_y0 = int16_t(m_user_clip.min_y);
		c.user_x1 = int16_t(m_user_clip.max_x); c.user_y1 = int16_t(m_user_clip.max_y);
		c.local_x = int16_t(m_local_x); c.local_y = int16_t(m_local_y);
		job->cmds.push_back(c);
	};
	cef(false);
	while (count < 16383)
	{
		count++;
		const uint32_t at = uint32_t(position) * 0x20;
		const uint16_t ctrl = vram16(at);
		if (ctrl == 0x8000) break;   // the end code
		const uint16_t link = vram16(at + 2), pmod = vram16(at + 4);
		bool draw = true;
		switch (ctrl & 0x7000)
		{
		case 0x0000: position++; break;
		case 0x1000: position = link >> 2; break;
		case 0x2000: if (nest == -1) { nest = position + 1; position = link >> 2; } else position++; break;
		case 0x3000: if (nest != -1) { position = nest; nest = -1; } else { position++; goto end; } break;
		case 0x4000: draw = false; position++; break;
		case 0x5000: draw = false; position = link >> 2; break;
		case 0x6000: draw = false; if (nest == -1) { nest = position + 1; position = link >> 2; } else position++; break;
		case 0x7000: draw = false; if (nest != -1) { position = nest; nest = -1; } else { position++; goto end; } break;
		}
		if (!draw) continue;
		commands++;
		switch (ctrl & 0xf)
		{
		case 0x0: case 0x1: case 0x2: case 0x3:
			// sprites: MAME's generic pixel path draws machine().rand() for colour mode 6, which would advance the
			// machine's random numbers once per pixel
			if ((pmod & 0x38) == 0x30) note("VDP1 sprite in colour mode 6 (random pixels)");
			draw_commands++;
			add(at);
			break;
		case 0x4: case 0x5: case 0x6: case 0x7:
			draw_commands++;
			add(at);
			break;
		case 0x8: m_user_clip.set(vram16(at + 0x0c), vram16(at + 0x14), vram16(at + 0x0e), vram16(at + 0x16)); break;
		case 0x9: m_system_clip.set(0, vram16(at + 0x14), 0, vram16(at + 0x16)); break;
		case 0xa: m_local_x = int16_t(vram16(at + 0x0c)); m_local_y = int16_t(vram16(at + 0x0e)); break;
		default:
			m_lopr = uint16_t((position * 0x20) >> 3);   // an illegal command ends the list
			goto end;
		}
	}
end:
	if (job && on_list_recorded) on_list_recorded(*job);
	m_copr = uint16_t((position * 0x20) >> 3);
	m_draw_end->adjust(m_cycles_to_time(uint64_t(count) * 16));
}

// vdp1_video_update, at VBLANK-in
void vdp1::video_update()
{
	bool changed = false;
	bef(regs[8] & 2);   // BEF takes CEF
	if (m_clear_on_next_frame && (fbcr() & 3) == 3 && m_fbcr_accessed)
	{
		clear_framebuffer(m_fb_current_display);
		m_clear_on_next_frame = false;
	}
	switch (fbcr() & 3)
	{
	case 0: change_framebuffers(); clear_framebuffer(m_fb_current_draw); changed = true; break;   // automatic
	case 2: if (m_fbcr_accessed) m_clear_on_next_frame = true; break;                              // manual erase
	case 3:                                                                                         // manual change
		if (m_fbcr_accessed)
		{
			change_framebuffers();
			if (vbe()) clear_framebuffer(m_fb_current_draw);
			changed = true;
		}
		break;
	}
	m_fbcr_accessed = false;
	if (ptm() == 2 && changed) process_list();   // automatic draw
}

} // namespace stv
