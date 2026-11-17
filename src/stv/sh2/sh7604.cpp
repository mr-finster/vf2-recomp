// license:BSD-3-Clause
// copyright-holders:Juergen Buchmueller, R. Belmont
// See sh7604.h. The constructor's values, device_start, device_reset and the register map are MAME 0.289's
// sh7604_device ones; the rest is sh7604_ops.inc, MAME's code unchanged.
#include "sh7604.h"
#include <algorithm>
#include <vector>

namespace sh2 {

sh7604::sh7604(bus &b, emu::scheduler &s, int is_slave) : cpu(b)
{
	// sh7604_device's constructor
	m_smr = m_brr = m_scr = m_tdr = m_ssr = 0;
	m_tier = m_ftcsr = m_frc_tcr = m_tocr = 0; m_frc = 0; m_ocra = m_ocrb = m_frc_icr = 0;
	m_ipra = m_iprb = m_vcra = m_vcrb = m_vcrc = m_vcrd = m_vcrwdt = m_vcrdiv = m_intc_icr = 0;
	m_vecmd = m_nmie = false;
	m_divu_ovf = m_divu_ovfie = false; m_dvsr = m_dvdntl = m_dvdnth = 0;
	m_wtcnt = m_wtcsr = m_rstcsr = 0;
	m_dmaor = 0; m_sbycr = m_ccr = 0;
	m_bcr1 = m_bcr2 = m_wcr = m_mcr = m_rtcsr = m_rtcor = m_rtcnt = 0;
	m_frc_base = 0; m_frt_input = 0;
	m_timer = m_wdtimer = nullptr;
	m_is_slave = is_slave;
	std::fill(std::begin(m_vcrdma), std::end(m_vcrdma), 0);
	std::fill(std::begin(m_dma_timer_active), std::end(m_dma_timer_active), 0);
	std::fill(std::begin(m_dma_irq), std::end(m_dma_irq), 0);
	std::fill(std::begin(m_active_dma_incs), std::end(m_active_dma_incs), 0);
	std::fill(std::begin(m_active_dma_incd), std::end(m_active_dma_incd), 0);
	std::fill(std::begin(m_active_dma_size), std::end(m_active_dma_size), 0);
	std::fill(std::begin(m_active_dma_steal), std::end(m_active_dma_steal), 0);
	std::fill(std::begin(m_active_dma_src), std::end(m_active_dma_src), 0);
	std::fill(std::begin(m_active_dma_dst), std::end(m_active_dma_dst), 0);
	std::fill(std::begin(m_active_dma_count), std::end(m_active_dma_count), 0);
	std::fill(std::begin(m_wtcw), std::end(m_wtcw), 0);
	std::fill(std::begin(m_dma_current_active_timer), std::end(m_dma_current_active_timer), nullptr);
	m_irq_vector.fic = m_irq_vector.foc = m_irq_vector.fov = m_irq_vector.divu = 0;
	std::fill(std::begin(m_irq_vector.dmac), std::end(m_irq_vector.dmac), 0);
	m_irq_level.frc = m_irq_level.sci = m_irq_level.divu = m_irq_level.dmac = m_irq_level.wdt = 0;
	for (int i = 0; i < 2; i++) m_dmac[i].drcr = m_dmac[i].sar = m_dmac[i].dar = m_dmac[i].tcr = m_dmac[i].chcr = 0;
	m_icountptr = &m_sh2_state->icount;
	(void)s;
}

void sh7604::device_start()
{
	auto &s = *sched();
	m_timer = s.timer_alloc([this](int32_t p) { sh2_timer_callback(p); }, m_tag + " frt");
	m_timer->adjust(attotime::never);
	m_wdtimer = s.timer_alloc([this](int32_t p) { sh2_wdtimer_callback(p); }, m_tag + " wdt");
	m_wdtimer->adjust(attotime::never);
	m_dma_current_active_timer[0] = s.timer_alloc([this](int32_t p) { sh2_dma_current_active_callback(p); }, m_tag + " dma0");
	m_dma_current_active_timer[0]->adjust(attotime::never);
	m_dma_current_active_timer[1] = s.timer_alloc([this](int32_t p) { sh2_dma_current_active_callback(p); }, m_tag + " dma1");
	m_dma_current_active_timer[1]->adjust(attotime::never);
}

void sh7604::device_reset()
{
	cpu::reset();   // sh2_device::device_reset
	m_frc = 0; m_ocra = 0; m_ocrb = 0; m_frc_icr = 0; m_frc_base = 0; m_frt_input = 0;
	for (int i = 0; i < 2; i++)
	{
		m_dma_timer_active[i] = 0; m_dma_irq[i] = 0; m_active_dma_incs[i] = 0; m_active_dma_incd[i] = 0;
		m_active_dma_size[i] = 0; m_active_dma_steal[i] = 0; m_active_dma_src[i] = 0; m_active_dma_dst[i] = 0;
		m_active_dma_count[i] = 0;
	}
	m_wtcnt = 0; m_wtcsr = 0;
	m_barah = 0; m_baral = 0; m_barbh = 0; m_barbl = 0;
}

#define sh7604_device sh7604
#include "sh7604_ops.inc"
#undef sh7604_device

// ---------------------------------------------------------------- the register map (sh7604_device::sh7604_map)

// Each handler with its width, as MAME's map declares it. A CPU access is split over the handlers it covers, in
// address order, each called with the bytes and the mask that fall on it (big-endian: the handler's first byte is its
// top byte). Bytes no handler covers read 0.
const std::vector<sh7604::reg_handler> &sh7604::regmap()
{
	static const std::vector<reg_handler> map = {
		// SCI
		{ 0xfffffe00, 1, [](sh7604 &d, uint32_t) { return uint32_t(d.smr_r()); }, [](sh7604 &d, uint32_t v, uint32_t) { d.smr_w(uint8_t(v)); } },
		{ 0xfffffe01, 1, [](sh7604 &d, uint32_t) { return uint32_t(d.brr_r()); }, [](sh7604 &d, uint32_t v, uint32_t) { d.brr_w(uint8_t(v)); } },
		{ 0xfffffe02, 1, [](sh7604 &d, uint32_t) { return uint32_t(d.scr_r()); }, [](sh7604 &d, uint32_t v, uint32_t) { d.scr_w(uint8_t(v)); } },
		{ 0xfffffe03, 1, [](sh7604 &d, uint32_t) { return uint32_t(d.tdr_r()); }, [](sh7604 &d, uint32_t v, uint32_t) { d.tdr_w(uint8_t(v)); } },
		{ 0xfffffe04, 1, [](sh7604 &d, uint32_t) { return uint32_t(d.ssr_r()); }, [](sh7604 &d, uint32_t v, uint32_t) { d.ssr_w(uint8_t(v)); } },
		{ 0xfffffe05, 1, [](sh7604 &d, uint32_t) { return uint32_t(d.rdr_r()); }, nullptr },
		// FRC
		{ 0xfffffe10, 1, [](sh7604 &d, uint32_t) { return uint32_t(d.tier_r()); }, [](sh7604 &d, uint32_t v, uint32_t) { d.tier_w(uint8_t(v)); } },
		{ 0xfffffe11, 1, [](sh7604 &d, uint32_t) { return uint32_t(d.ftcsr_r()); }, [](sh7604 &d, uint32_t v, uint32_t) { d.ftcsr_w(uint8_t(v)); } },
		{ 0xfffffe12, 2, [](sh7604 &d, uint32_t) { return uint32_t(d.frc_r()); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.frc_w(0, uint16_t(v), uint16_t(m)); } },
		{ 0xfffffe14, 2, [](sh7604 &d, uint32_t) { return uint32_t(d.ocra_b_r()); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.ocra_b_w(0, uint16_t(v), uint16_t(m)); } },
		{ 0xfffffe16, 1, [](sh7604 &d, uint32_t) { return uint32_t(d.frc_tcr_r()); }, [](sh7604 &d, uint32_t v, uint32_t) { d.frc_tcr_w(uint8_t(v)); } },
		{ 0xfffffe17, 1, [](sh7604 &d, uint32_t) { return uint32_t(d.tocr_r()); }, [](sh7604 &d, uint32_t v, uint32_t) { d.tocr_w(uint8_t(v)); } },
		{ 0xfffffe18, 2, [](sh7604 &d, uint32_t) { return uint32_t(d.frc_icr_r()); }, nullptr },
		// INTC
		{ 0xfffffe60, 2, [](sh7604 &d, uint32_t) { return uint32_t(d.iprb_r()); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.iprb_w(0, uint16_t(v), uint16_t(m)); } },
		{ 0xfffffe62, 2, [](sh7604 &d, uint32_t) { return uint32_t(d.vcra_r()); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.vcra_w(0, uint16_t(v), uint16_t(m)); } },
		{ 0xfffffe64, 2, [](sh7604 &d, uint32_t) { return uint32_t(d.vcrb_r()); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.vcrb_w(0, uint16_t(v), uint16_t(m)); } },
		{ 0xfffffe66, 2, [](sh7604 &d, uint32_t) { return uint32_t(d.vcrc_r()); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.vcrc_w(0, uint16_t(v), uint16_t(m)); } },
		{ 0xfffffe68, 2, [](sh7604 &d, uint32_t) { return uint32_t(d.vcrd_r()); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.vcrd_w(0, uint16_t(v), uint16_t(m)); } },
		{ 0xfffffe71, 1, [](sh7604 &d, uint32_t) { return uint32_t(d.drcr_r<0>()); }, [](sh7604 &d, uint32_t v, uint32_t) { d.drcr_w<0>(uint8_t(v)); } },
		{ 0xfffffe72, 1, [](sh7604 &d, uint32_t) { return uint32_t(d.drcr_r<1>()); }, [](sh7604 &d, uint32_t v, uint32_t) { d.drcr_w<1>(uint8_t(v)); } },
		// WTC
		{ 0xfffffe80, 2, [](sh7604 &d, uint32_t) { return uint32_t(d.wtcnt_r()); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.wtcnt_w(0, uint16_t(v), uint16_t(m)); } },
		{ 0xfffffe82, 2, [](sh7604 &d, uint32_t) { return uint32_t(d.rstcsr_r()); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.rstcsr_w(0, uint16_t(v), uint16_t(m)); } },
		// standby and cache control
		{ 0xfffffe90, 2, [](sh7604 &d, uint32_t) { return uint32_t(d.fmr_sbycr_r()); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.fmr_sbycr_w(0, uint16_t(v), uint16_t(m)); } },
		{ 0xfffffe92, 1, [](sh7604 &d, uint32_t) { return uint32_t(d.ccr_r()); }, [](sh7604 &d, uint32_t v, uint32_t) { d.ccr_w(uint8_t(v)); } },
		// INTC second section
		{ 0xfffffee0, 2, [](sh7604 &d, uint32_t) { return uint32_t(d.intc_icr_r()); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.intc_icr_w(0, uint16_t(v), uint16_t(m)); } },
		{ 0xfffffee2, 2, [](sh7604 &d, uint32_t) { return uint32_t(d.ipra_r()); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.ipra_w(0, uint16_t(v), uint16_t(m)); } },
		{ 0xfffffee4, 2, [](sh7604 &d, uint32_t) { return uint32_t(d.vcrwdt_r()); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.vcrwdt_w(0, uint16_t(v), uint16_t(m)); } },
		// DIVU
		{ 0xffffff00, 4, [](sh7604 &d, uint32_t) { return d.dvsr_r(); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.dvsr_w(0, v, m); } },
		{ 0xffffff04, 4, [](sh7604 &d, uint32_t) { return d.dvdnt_r(); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.dvdnt_w(0, v, m); } },
		{ 0xffffff08, 4, [](sh7604 &d, uint32_t) { return d.dvcr_r(); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.dvcr_w(0, v, m); } },
		{ 0xffffff0c, 4, [](sh7604 &d, uint32_t) { return d.vcrdiv_r(); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.vcrdiv_w(0, v, m); } },
		{ 0xffffff10, 4, [](sh7604 &d, uint32_t) { return d.dvdnth_r(); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.dvdnth_w(0, v, m); } },
		{ 0xffffff14, 4, [](sh7604 &d, uint32_t) { return d.dvdntl_r(); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.dvdntl_w(0, v, m); } },
		{ 0xffffff18, 4, [](sh7604 &d, uint32_t) { return d.dvdnth_r(); }, nullptr },
		{ 0xffffff1c, 4, [](sh7604 &d, uint32_t) { return d.dvdntl_r(); }, nullptr },
		// UBC
		{ 0xffffff40, 2, [](sh7604 &d, uint32_t) { return uint32_t(d.barah_r()); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.barah_w(0, uint16_t(v), uint16_t(m)); } },
		{ 0xffffff42, 2, [](sh7604 &d, uint32_t) { return uint32_t(d.baral_r()); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.baral_w(0, uint16_t(v), uint16_t(m)); } },
		{ 0xffffff60, 2, [](sh7604 &d, uint32_t) { return uint32_t(d.barbh_r()); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.barbh_w(0, uint16_t(v), uint16_t(m)); } },
		{ 0xffffff62, 2, [](sh7604 &d, uint32_t) { return uint32_t(d.barbl_r()); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.barbl_w(0, uint16_t(v), uint16_t(m)); } },
		// DMAC
		{ 0xffffff80, 4, [](sh7604 &d, uint32_t) { return d.sar_r<0>(); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.sar_w<0>(0, v, m); } },
		{ 0xffffff84, 4, [](sh7604 &d, uint32_t) { return d.dar_r<0>(); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.dar_w<0>(0, v, m); } },
		{ 0xffffff88, 4, [](sh7604 &d, uint32_t) { return d.dmac_tcr_r<0>(); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.dmac_tcr_w<0>(0, v, m); } },
		{ 0xffffff8c, 4, [](sh7604 &d, uint32_t) { return d.chcr_r<0>(); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.chcr_w<0>(0, v, m); } },
		{ 0xffffff90, 4, [](sh7604 &d, uint32_t) { return d.sar_r<1>(); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.sar_w<1>(0, v, m); } },
		{ 0xffffff94, 4, [](sh7604 &d, uint32_t) { return d.dar_r<1>(); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.dar_w<1>(0, v, m); } },
		{ 0xffffff98, 4, [](sh7604 &d, uint32_t) { return d.dmac_tcr_r<1>(); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.dmac_tcr_w<1>(0, v, m); } },
		{ 0xffffff9c, 4, [](sh7604 &d, uint32_t) { return d.chcr_r<1>(); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.chcr_w<1>(0, v, m); } },
		{ 0xffffffa0, 4, [](sh7604 &d, uint32_t) { return d.vcrdma_r<0>(); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.vcrdma_w<0>(0, v, m); } },
		{ 0xffffffa8, 4, [](sh7604 &d, uint32_t) { return d.vcrdma_r<1>(); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.vcrdma_w<1>(0, v, m); } },
		{ 0xffffffb0, 4, [](sh7604 &d, uint32_t) { return d.dmaor_r(); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.dmaor_w(0, v, m); } },
		// BSC
		{ 0xffffffe0, 4, [](sh7604 &d, uint32_t) { return d.bcr1_r(); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.bcr1_w(0, v, m); } },
		{ 0xffffffe4, 4, [](sh7604 &d, uint32_t) { return d.bcr2_r(); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.bcr2_w(0, v, m); } },
		{ 0xffffffe8, 4, [](sh7604 &d, uint32_t) { return d.wcr_r(); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.wcr_w(0, v, m); } },
		{ 0xffffffec, 4, [](sh7604 &d, uint32_t) { return d.mcr_r(); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.mcr_w(0, v, m); } },
		{ 0xfffffff0, 4, [](sh7604 &d, uint32_t) { return d.rtcsr_r(); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.rtcsr_w(0, v, m); } },
		{ 0xfffffff4, 4, [](sh7604 &d, uint32_t) { return d.rtcnt_r(); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.rtcnt_w(0, v, m); } },
		{ 0xfffffff8, 4, [](sh7604 &d, uint32_t) { return d.rtcor_r(); }, [](sh7604 &d, uint32_t v, uint32_t m) { d.rtcor_w(0, v, m); } },
	};
	return map;
}

namespace {
// the handlers an access [a, a + size) touches, in map order (at most 4)
int touched(const int16_t *table, uint32_t a, int size, int16_t *out)
{
	int n = 0;
	for (int k = 0; k < size; k++)
	{
		int16_t i = table[(a + uint32_t(k)) - 0xfffffe00u];
		if (i < 0) continue;
		bool seen = false;
		for (int j = 0; j < n; j++) seen |= out[j] == i;
		if (!seen) out[n++] = i;
	}
	std::sort(out, out + n);
	return n;
}
// Which handler covers each byte of 0xFFFFFE00-0xFFFFFFFF, for reads and for writes (-1: none), built once: an
// access then visits only the handlers it touches, in the map's order, as a scan of the whole map would.
struct handler_index
{
	int16_t rd[512], wr[512];
	// and for every access of 1, 2 or 4 bytes that fits below 0x1'0000'0000, its handlers worked out once (touched)
	struct span { int8_t n = 0; int16_t h[4] = {}; };
	span rspan[3][512], wspan[3][512];
	explicit handler_index(const std::vector<sh7604::reg_handler> &map)
	{
		std::fill(std::begin(rd), std::end(rd), int16_t(-1));
		std::fill(std::begin(wr), std::end(wr), int16_t(-1));
		for (size_t i = 0; i < map.size(); i++)
			for (uint32_t b = map[i].lo; b < map[i].lo + uint32_t(map[i].width); b++)
			{
				if (b < 0xfffffe00u) continue;
				if (map[i].rd && rd[b - 0xfffffe00u] < 0) rd[b - 0xfffffe00u] = int16_t(i);
				if (map[i].wr && wr[b - 0xfffffe00u] < 0) wr[b - 0xfffffe00u] = int16_t(i);
			}
		for (int z = 0; z < 3; z++)
			for (uint32_t o = 0; o + (1u << z) <= 512; o++)
			{
				rspan[z][o].n = int8_t(touched(rd, 0xfffffe00u + o, 1 << z, rspan[z][o].h));
				wspan[z][o].n = int8_t(touched(wr, 0xfffffe00u + o, 1 << z, wspan[z][o].h));
			}
	}
	// the handlers for an access: from the spans, or worked out as before for one that doesn't fit
	int get(bool write, uint32_t a, int size, int16_t *out) const
	{
		const uint32_t o = a - 0xfffffe00u;
		const int z = size == 4 ? 2 : size == 2 ? 1 : 0;
		if (size == (1 << z) && o + uint32_t(size) <= 512)
		{
			const span &s = (write ? wspan : rspan)[z][o];
			for (int k = 0; k < s.n; k++) out[k] = s.h[k];
			return s.n;
		}
		return touched(write ? wr : rd, a, size, out);
	}
};
} // namespace

uint32_t sh7604::internal_read(uint32_t a, int size)
{
	uint32_t result = 0;
	const auto &map = regmap();
	static const handler_index index(map);
	int16_t hs[4];
	const int n = index.get(false, a, size, hs);
	for (int k = 0; k < n; k++)
	{
		const auto &h = map[size_t(hs[k])];
		uint32_t lo = std::max(a, h.lo), hi = std::min(a + size, h.lo + h.width);
		uint32_t mask = 0;
		for (uint32_t b = lo; b < hi; b++) mask |= 0xffu << (8 * (h.lo + h.width - 1 - b));
		uint32_t v = h.rd(*this, mask);
		for (uint32_t b = lo; b < hi; b++)
		{
			uint32_t byte = (v >> (8 * (h.lo + h.width - 1 - b))) & 0xff;
			result |= byte << (8 * (a + size - 1 - b));
		}
	}
	return result;
}

void sh7604::internal_write(uint32_t a, uint32_t data, int size)
{
	const auto &map = regmap();
	static const handler_index index(map);
	int16_t hs[4];
	const int n = index.get(true, a, size, hs);
	for (int k = 0; k < n; k++)
	{
		const auto &h = map[size_t(hs[k])];
		uint32_t lo = std::max(a, h.lo), hi = std::min(a + size, h.lo + h.width);
		uint32_t mask = 0, v = 0;
		for (uint32_t b = lo; b < hi; b++)
		{
			int sh = 8 * (h.lo + h.width - 1 - b);
			mask |= 0xffu << sh;
			v |= ((data >> (8 * (a + size - 1 - b))) & 0xff) << sh;
		}
		h.wr(*this, v, mask);
	}
}

} // namespace sh2
