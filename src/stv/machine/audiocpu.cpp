// license:BSD-3-Clause
// copyright-holders:Olivier Galibert
// See audiocpu.h. The wait states are MAME 0.289's handler_entry_read/write_before_delay, _before_time and
// _after_delay (emu/emumem_hws.cpp) and m68000_device::vpa_sync / vpa_after, as the 68000's interruptible accesses
// meet them.
#include "audiocpu.h"
#include "emu.h"
#include "m68000.h"

namespace stv {

struct audiocpu::impl : m68000_bus
{
	audiocpu &owner;
	bus &board;
	m68000_device cpu;
	u64 last_vpa_time = 0;   // m68000_device::m_last_vpa_time (the core's own copy is unused here)
	// the two before_delay handler entries' identities (access_before_delay's tag)
	char ram_entry = 0, scsp_entry = 0;
	const void *ram_tag = &ram_entry, *scsp_tag = &scsp_entry;

	impl(audiocpu &o, bus &b) : owner(o), board(b), cpu(*this, 11289600) {}

	// m68000_device::vpa_sync
	u64 vpa_sync(u64 current_time)
	{
		if (last_vpa_time >= current_time) return last_vpa_time;
		u64 mod = current_time % 10;
		if (mod < 7) last_vpa_time = current_time - mod + 10;
		else last_vpa_time = current_time - mod + 20;
		return last_vpa_time;
	}

	u16 read(int space, offs_t a, u16 mem_mask) override
	{
		if (space == CPU_SPACE)
		{
			// default_autovectors_map: the odd bytes of 0xfffff2-0xffffff, before_time(vpa_sync), after_delay(vpa_after)
			a &= 0xffffff;
			if (a < 0xfffff2) return 0;
			u64 tc = owner.total_cycles();
			u64 ac = vpa_sync(tc);
			if (ac < tc) ac = tc;
			if (cpu.access_before_time(ac, tc)) return 0;
			u16 r = (mem_mask & 0x00ff) ? u16(0x18 + ((a >> 1) & 7)) : 0;   // autovector(level), on the low byte
			cpu.access_after_delay(1);
			return r;
		}
		switch (region_of(a))
		{
		case SOUND_RAM: if (cpu.access_before_delay(1, ram_tag)) return 0; break;
		case SCSP: if (cpu.access_before_delay(1, scsp_tag)) return 0; break;
		default: return 0;
		}
		return board.read(a & 0xffffff, mem_mask);
	}
	void write(offs_t a, u16 data, u16 mem_mask) override
	{
		switch (region_of(a))
		{
		case SOUND_RAM: if (cpu.access_before_delay(1, ram_tag)) return; break;
		case SCSP: if (cpu.access_before_delay(1, scsp_tag)) return; break;
		default: return;
		}
		board.write(a & 0xffffff, data, mem_mask);
	}
	u16 peek(offs_t a) override { return region_of(a) == UNMAPPED ? 0 : board.read(a & 0xffffff, 0xffff); }
};

audiocpu::audiocpu(bus &b) : m(std::make_unique<impl>(*this, b))
{
	m_icountptr = m->cpu.icount_ptr();
	m->cpu.on_irq_ack = [this](int line, offs_t) { acknowledge_irq(line); };   // standard_irq_callback
	m->cpu.set_reset_cb([this](int state) { if (reset_instruction) reset_instruction(state); });
}

audiocpu::~audiocpu() = default;

void audiocpu::device_start() { m->cpu.start(); m->last_vpa_time = 0; }
void audiocpu::execute_run()
{
	if (on_instruction) m->cpu.on_instruction = [this](offs_t pc) { on_instruction(pc); };
	else m->cpu.on_instruction = nullptr;
	m->cpu.execute_run();
	if (on_slice_end) on_slice_end();
}
int audiocpu::inst_state() const { return m->cpu.inst_state(); }
int audiocpu::inst_substate() const { return m->cpu.inst_substate(); }
void audiocpu::execute_set_input(int line, int state) { m->cpu.set_input_line(line == emu::INPUT_LINE_NMI ? INPUT_LINE_NMI : line, state); }
void audiocpu::execute_reset() { m->cpu.reset(); m->last_vpa_time = 0; }
uint32_t audiocpu::pc() const { return m->cpu.pc(); }
uint32_t audiocpu::genpc() const { return m->cpu.genpc(); }
uint16_t audiocpu::sr() const { return m->cpu.sr(); }
uint32_t audiocpu::reg(int n) const { return m->cpu.reg(n); }

} // namespace stv
