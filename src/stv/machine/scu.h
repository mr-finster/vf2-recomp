// license:BSD-3-Clause
// copyright-holders:Angelo Salese
// The SCU: MAME 0.289's saturn_scu_device (mame/sega/saturn_scu.cpp), ported. Its DMA, timers and interrupt logic
// are MAME's code unchanged (scu_ops.inc, from tools/port/port_scu.py). Here: the device's state, start and reset,
// its register map, and a shim for the MAME calls. The SCU DSP is MAME's too (scudsp_port.h).
#pragma once
#include "../sh2/sh7604.h"
#include "../emu/sched.h"
#include "scudsp_port.h"
#include <cstdint>
#include <vector>

namespace stv {

#define IRQ_VBLANK_IN  1 << 0
#define IRQ_VBLANK_OUT 1 << 1
#define IRQ_HBLANK_IN  1 << 2
#define IRQ_TIMER_0    1 << 3
#define IRQ_TIMER_1    1 << 4
#define IRQ_DSP_END    1 << 5
#define IRQ_SOUND_REQ  1 << 6
#define IRQ_SMPC       1 << 7
#define IRQ_PAD        1 << 8
#define IRQ_DMALV2     1 << 9
#define IRQ_DMALV1     1 << 10
#define IRQ_DMALV0     1 << 11
#define IRQ_DMAILL     1 << 12
#define IRQ_VDP1_END   1 << 13
#define IRQ_ABUS       1 << 15

class scu
{
public:
	scu(emu::scheduler &s, sh2::sh7604 &host, sh2::bus &hostbus, scudsp_port &dsp) : m_sched(s), m_hostcpu(&host), m_hostbus(hostbus), m_scudsp(dsp)
	{
		// saturn_scu_device::device_add_mconfig: the DSP's end interrupt and DMA go to the SCU
		dsp.out_irq = [this](int st) { scudsp_end_w(st); };
		dsp.in_dma = [this](uint32_t o, uint16_t m) { return scudsp_dma_r(o, m); };
		dsp.out_dma = [this](uint32_t o, uint16_t d, uint16_t m) { scudsp_dma_w(o, d, m); };
	}

	void device_start();
	void device_reset();
	void device_reset_after_children() { m_scudsp.exec().set_input_line(emu::INPUT_LINE_RESET, emu::ASSERT_LINE); }

	// regs_map, offsets 0x00-0xCF (the board passes the 32-bit access split as MAME's memory system does)
	uint32_t read(uint32_t a, int size);
	void write(uint32_t a, uint32_t data, int size);

	void vblank_out_w(int state);
	void vblank_in_w(int state);
	void hblank_in_w(int state);
	void vdp1_end_w(int state);
	void check_scanline_timers(int scanline, int y_step);
	void sound_req_w(int state);
	void smpc_irq_w(int state);

	// for the logging of who writes where during a DMA (step 1's tool); the transfer level + 1, 0 when none
	int in_dma = 0;

private:
	// shims for the MAME calls the ported code makes
	struct host_space
	{
		sh2::bus &b;
		uint32_t read_dword(uint32_t a) { return b.read32(a); }
		uint16_t read_word(uint32_t a, uint16_t mem_mask = 0xffff) { return b.read16(a); }
		void write_dword(uint32_t a, uint32_t d) { b.write32(a, d); }
		void write_word(uint32_t a, uint16_t d, uint16_t mem_mask = 0xffff) { b.write16(a, d); }
	};
	struct machine_shim { emu::scheduler &s; emu::scheduler &scheduler() { return s; } };
	machine_shim machine() { return { m_sched }; }
	template <typename... A> void logerror(A...) {}
	template <typename... A> void popmessage(A...) {}
	const char *tag() const { return ":scu"; }

	emu::scheduler &m_sched;
	sh2::sh7604 *m_hostcpu;
	sh2::bus &m_hostbus;
	host_space m_hostspace_obj{ m_hostbus }, *m_hostspace = &m_hostspace_obj;
	scudsp_port &m_scudsp;

	// saturn_scu_device's state (saturn_scu.h)
	enum dma_id : int { DMALV0_ID = 0, DMALV1_ID, DMALV2_ID };
	emu::timer *m_dma_timer[3] = {};
	uint32_t m_ism = 0, m_ist = 0, m_t0c = 0, m_t1s = 0, m_status = 0;
	bool m_t1md = false, m_tenb = false;
	struct {
		uint32_t src, dst, src_add, dst_add, size, index;
		uint8_t start_factor;
		bool enable_mask, indirect_mode, rup, wup;
	} m_dma[3] = {};

	template <int Level> void dma_tick(int32_t param);
	void test_pending_irqs();
	uint32_t dma_common_r(uint8_t offset, uint8_t level);
	void dma_common_w(uint8_t offset, uint8_t level, uint32_t data);
	void handle_dma_direct(uint8_t level);
	void handle_dma_indirect(uint8_t level);
	void update_dma_status(uint8_t level, bool state);
	void dma_single_transfer(uint32_t src, uint32_t dst, uint8_t *src_shift);
	void dma_start_factor_ack(uint8_t event);
	void scudsp_end_w(int state);
	uint16_t scudsp_dma_r(uint32_t offset, uint16_t mem_mask = 0xffff);
	void scudsp_dma_w(uint32_t offset, uint16_t data, uint16_t mem_mask = 0xffff);
	uint32_t dma_lv0_r(uint32_t offset);
	void dma_lv0_w(uint32_t offset, uint32_t data);
	uint32_t dma_lv1_r(uint32_t offset);
	void dma_lv1_w(uint32_t offset, uint32_t data);
	uint32_t dma_lv2_r(uint32_t offset);
	void dma_lv2_w(uint32_t offset, uint32_t data);
	uint32_t dma_status_r();
	void t0_compare_w(uint32_t offset, uint32_t data, uint32_t mem_mask = ~0u);
	void t1_setdata_w(uint32_t offset, uint32_t data, uint32_t mem_mask = ~0u);
	void t1_mode_w(uint16_t data);
	uint32_t irq_mask_r();
	uint32_t irq_status_r();
	void irq_mask_w(uint32_t offset, uint32_t data, uint32_t mem_mask = ~0u);
	void irq_status_w(uint32_t offset, uint32_t data, uint32_t mem_mask = ~0u);
	uint32_t version_r();

	struct reg_handler { uint32_t lo; int width; uint32_t (*rd)(scu &, uint32_t off); void (*wr)(scu &, uint32_t off, uint32_t data, uint32_t mask); };
	static const std::vector<reg_handler> &regmap();
};

} // namespace stv
