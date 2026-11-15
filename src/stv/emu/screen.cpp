// license:BSD-3-Clause
// copyright-holders:Aaron Giles
// See screen.h. The functions are MAME 0.289's screen_device ones, minus bitmaps, partial updates' drawing and
// the debugger.
#include "screen.h"

namespace emu {

void screen::set_raw(uint32_t pixclock, int htotal, int hbend, int hbstart, int vtotal, int vbend, int vbstart)
{
	m_refresh = HZ_TO_ATTOSECONDS(pixclock) * htotal * vtotal;
	m_vblank = m_refresh / vtotal * (vtotal - (vbstart - vbend));
	m_width = htotal;
	m_height = vtotal;
	m_visarea = { hbend, hbstart ? hbstart - 1 : htotal - 1, vbend, vbstart - 1 };
}

void screen::start()
{
	m_vblank_begin_timer = m_sched.timer_alloc([this](int32_t p) { vblank_begin(p); }, "screen vblank_begin");
	m_vblank_end_timer = m_sched.timer_alloc([this](int32_t p) { vblank_end(p); }, "screen vblank_end");
	m_scanline0_timer = m_sched.timer_alloc([this](int32_t) { reset_partial_updates(); }, "screen scanline0");
	configure(m_width, m_height, m_visarea, m_refresh);
	m_vblank_start_time = attotime::zero;
	m_vblank_end_time = attotime(0, m_vblank_period);
}

void screen::configure(int width, int height, const rect &visarea, attoseconds_t frame_period)
{
	m_width = width;
	m_height = height;
	m_visarea = visarea;
	m_frame_period = frame_period;
	m_scantime = frame_period / height;
	m_pixeltime = frame_period / (height * width);
	m_vblank_period = m_scantime * (height - visarea.height());
	attoseconds_t delta = (m_sched.time() - m_vblank_start_time).as_attoseconds();
	if (delta >= m_frame_period)
		vblank_begin(0);
	else
		m_vblank_begin_timer->adjust(time_until_vblank_start());
	if (vpos() == 0)
		reset_partial_updates();
	else
		m_scanline0_timer->adjust(time_until_pos(0));
}

void screen::reset_partial_updates()
{
	m_last_partial_reset = m_sched.time();
	m_scanline0_timer->adjust(time_until_pos(0));
}

int screen::vpos() const
{
	attoseconds_t delta = (m_sched.time() - m_vblank_start_time).as_attoseconds();
	delta += m_pixeltime / 2;
	int vpos = int(delta / m_scantime);
	return (m_visarea.max_y + 1 + vpos) % m_height;
}

int screen::hpos() const
{
	attoseconds_t delta = (m_sched.time() - m_vblank_start_time).as_attoseconds();
	delta += m_pixeltime / 2;
	int vpos = int(delta / m_scantime);
	delta -= vpos * m_scantime;
	return int(delta / m_pixeltime);
}

attotime screen::time_until_pos(int vpos, int hpos) const
{
	vpos += m_height - (m_visarea.max_y + 1);
	vpos %= m_height;
	attoseconds_t targetdelta = attoseconds_t(vpos) * m_scantime + attoseconds_t(hpos) * m_pixeltime;
	attoseconds_t curdelta = (m_sched.time() - m_vblank_start_time).as_attoseconds();
	if (targetdelta <= curdelta + m_pixeltime / 2) targetdelta += m_frame_period;
	while (targetdelta <= curdelta) targetdelta += m_frame_period;
	return attotime(0, targetdelta - curdelta);
}

attotime screen::time_until_vblank_end() const
{
	attotime target_time = m_vblank_end_time;
	if (!vblank()) target_time += attotime(0, m_frame_period);
	return target_time - m_sched.time();
}

void screen::vblank_begin(int32_t)
{
	m_vblank_start_time = m_sched.time();
	m_vblank_end_time = m_vblank_start_time + attotime(0, m_vblank_period);
	if (on_vblank) on_vblank(true);
	m_vblank_begin_timer->adjust(time_until_vblank_start());
	if (m_vblank_period == 0)
		vblank_end(0);
	else
		m_vblank_end_timer->adjust(time_until_vblank_end());
}

void screen::vblank_end(int32_t)
{
	if (on_vblank) on_vblank(false);
	if (on_frame_update) on_frame_update();   // VIDEO_UPDATE_AFTER_VBLANK
	m_frame_number++;
}

} // namespace emu
