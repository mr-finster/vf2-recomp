// license:BSD-3-Clause
// copyright-holders:Aaron Giles
// MAME 0.289's screen_device timing (emu/screen.cpp/.h), ported: raw parameters, configure(), the beam position and
// the time until a position, the VBLANK begin/end timers and the line-0 timer, with MAME's integer arithmetic.
// Drawing isn't here: the frame callback (MAME's video().frame_update, after VBLANK on the ST-V) is a hook.
#pragma once
#include "sched.h"
#include <functional>

namespace emu {

struct rect { int min_x = 0, max_x = 0, min_y = 0, max_y = 0; int height() const { return max_y + 1 - min_y; } };

class screen
{
public:
	explicit screen(scheduler &s) : m_sched(s) {}
	// set_raw(pixclock, htotal, hbend, hbstart, vtotal, vbend, vbstart)
	void set_raw(uint32_t pixclock, int htotal, int hbend, int hbstart, int vtotal, int vbend, int vbstart);
	void start();                                   // device_start: the timers, configure, the first VBLANK times
	void configure(int width, int height, const rect &visarea, attoseconds_t frame_period);

	int vpos() const;
	int hpos() const;
	int vblank() const { return (m_sched.time() < m_vblank_end_time) ? 1 : 0; }
	int hblank() const { int const curpos = hpos(); return (curpos < m_visarea.min_x || curpos > m_visarea.max_x) ? 1 : 0; }
	attotime time_until_pos(int vpos, int hpos = 0) const;
	attotime time_until_vblank_start() const { return time_until_pos(m_visarea.max_y + 1); }
	attotime time_until_vblank_end() const;
	int width() const { return m_width; }
	int height() const { return m_height; }
	const rect &visible_area() const { return m_visarea; }
	uint64_t frame_number() const { return m_frame_number; }
	attoseconds_t frame_period() const { return m_frame_period; }

	std::function<void()> on_frame_update;          // MAME's video().frame_update (Lua's frame_done runs there)
	std::function<void(bool)> on_vblank;            // vblank callbacks

private:
	void vblank_begin(int32_t);
	void vblank_end(int32_t);
	void reset_partial_updates();
	scheduler &m_sched;
	int m_width = 0, m_height = 0;
	rect m_visarea;
	attoseconds_t m_refresh = 0, m_vblank = 0;
	attoseconds_t m_frame_period = 0, m_scantime = 0, m_pixeltime = 0, m_vblank_period = 0;
	attotime m_vblank_start_time, m_vblank_end_time, m_last_partial_reset;
	uint64_t m_frame_number = 0;
	timer *m_vblank_begin_timer = nullptr, *m_vblank_end_timer = nullptr, *m_scanline0_timer = nullptr;
};

} // namespace emu
