// license:BSD-3-Clause
// copyright-holders:Angelo Salese
// See scu.h. device_start, device_reset and the register map are MAME 0.289's saturn_scu_device ones; the rest is
// scu_ops.inc, MAME's code unchanged.
#include "scu.h"
#include <algorithm>

namespace stv {

using emu::HOLD_LINE;
using emu::ASSERT_LINE;
using emu::CLEAR_LINE;
using offs_t = uint32_t;

void scu::device_start()
{
	m_dma_timer[0] = m_sched.timer_alloc([this](int32_t p) { dma_tick<DMALV0_ID>(p); }, "scu dma0");
	m_dma_timer[1] = m_sched.timer_alloc([this](int32_t p) { dma_tick<DMALV1_ID>(p); }, "scu dma1");
	m_dma_timer[2] = m_sched.timer_alloc([this](int32_t p) { dma_tick<DMALV2_ID>(p); }, "scu dma2");
}

void scu::device_reset()
{
	m_ism = 0xbfff;
	m_ist = 0;
	for (int i = 0; i < 3; i++)
	{
		m_dma[i].start_factor = 7;
		m_dma_timer[i]->reset();
	}
	m_status = 0;
}

#define saturn_scu_device scu
#define TIMER_CALLBACK_MEMBER(name) void name(int32_t param)
#include "scu_ops.inc"
#undef saturn_scu_device

// regs_map. The DSP's four registers (0x80-0x8F) are plain until the DSP is ported.
const std::vector<scu::reg_handler> &scu::regmap()
{
	static const std::vector<reg_handler> map = {
		{ 0x00, 0x18, [](scu &d, uint32_t o) { return d.dma_lv0_r(o); }, [](scu &d, uint32_t o, uint32_t v, uint32_t) { d.dma_lv0_w(o, v); } },
		{ 0x20, 0x18, [](scu &d, uint32_t o) { return d.dma_lv1_r(o); }, [](scu &d, uint32_t o, uint32_t v, uint32_t) { d.dma_lv1_w(o, v); } },
		{ 0x40, 0x18, [](scu &d, uint32_t o) { return d.dma_lv2_r(o); }, [](scu &d, uint32_t o, uint32_t v, uint32_t) { d.dma_lv2_w(o, v); } },
		{ 0x5c, 4, [](scu &d, uint32_t) { return d.dma_status_r(); }, nullptr },
		{ 0x7c, 4, [](scu &d, uint32_t) { return d.dma_status_r(); }, nullptr },
		{ 0x80, 4, [](scu &d, uint32_t) { return d.m_scudsp.program_control_r(); }, [](scu &d, uint32_t, uint32_t v, uint32_t m) { d.m_scudsp.program_control_w(v, m); } },
		{ 0x84, 4, nullptr, [](scu &d, uint32_t, uint32_t v, uint32_t) { d.m_scudsp.program_w(v); } },
		{ 0x88, 4, nullptr, [](scu &d, uint32_t, uint32_t v, uint32_t) { d.m_scudsp.ram_address_control_w(v); } },
		{ 0x8c, 4, [](scu &d, uint32_t) { return d.m_scudsp.ram_address_r(); }, [](scu &d, uint32_t, uint32_t v, uint32_t) { d.m_scudsp.ram_address_w(v); } },
		{ 0x90, 4, nullptr, [](scu &d, uint32_t o, uint32_t v, uint32_t m) { d.t0_compare_w(o, v, m); } },
		{ 0x94, 4, nullptr, [](scu &d, uint32_t o, uint32_t v, uint32_t m) { d.t1_setdata_w(o, v, m); } },
		{ 0x9a, 2, nullptr, [](scu &d, uint32_t, uint32_t v, uint32_t) { d.t1_mode_w(uint16_t(v)); } },
		{ 0xa0, 4, [](scu &d, uint32_t) { return d.irq_mask_r(); }, [](scu &d, uint32_t o, uint32_t v, uint32_t m) { d.irq_mask_w(o, v, m); } },
		{ 0xa4, 4, [](scu &d, uint32_t) { return d.irq_status_r(); }, [](scu &d, uint32_t o, uint32_t v, uint32_t m) { d.irq_status_w(o, v, m); } },
		{ 0xc8, 4, [](scu &d, uint32_t) { return d.version_r(); }, nullptr },
	};
	return map;
}

// An access split over the handlers it covers, as MAME's memory system does: a handler sees the bytes that fall on
// its unit (32 or 16 bits wide), the others zero, with the mask of those bytes, and the index of its unit in its range.
uint32_t scu::read(uint32_t a, int size)
{
	uint32_t result = 0;
	for (const auto &h : regmap())
	{
		if (!h.rd) continue;
		int unit = h.width >= 4 ? 4 : h.width;
		for (uint32_t u = h.lo; u < h.lo + uint32_t(h.width); u += unit)
		{
			uint32_t lo = std::max(a, u), hi = std::min(a + uint32_t(size), u + unit);
			if (lo >= hi) continue;
			uint32_t v = h.rd(*this, (u - h.lo) / unit);
			for (uint32_t b = lo; b < hi; b++)
				result |= ((v >> (8 * (u + unit - 1 - b))) & 0xff) << (8 * (a + size - 1 - b));
		}
	}
	return result;
}

void scu::write(uint32_t a, uint32_t data, int size)
{
	for (const auto &h : regmap())
	{
		if (!h.wr) continue;
		int unit = h.width >= 4 ? 4 : h.width;
		for (uint32_t u = h.lo; u < h.lo + uint32_t(h.width); u += unit)
		{
			uint32_t lo = std::max(a, u), hi = std::min(a + uint32_t(size), u + unit);
			if (lo >= hi) continue;
			uint32_t mask = 0, v = 0;
			for (uint32_t b = lo; b < hi; b++)
			{
				int sh = 8 * (u + unit - 1 - b);
				mask |= 0xffu << sh;
				v |= ((data >> (8 * (a + size - 1 - b))) & 0xff) << sh;
			}
			h.wr(*this, (u - h.lo) / unit, v, mask);
		}
	}
}

} // namespace stv
