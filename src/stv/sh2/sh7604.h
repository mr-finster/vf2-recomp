// license:BSD-3-Clause
// copyright-holders:Juergen Buchmueller, R. Belmont
// The SH7604 (the ST-V's two SH-2s): MAME 0.289's sh7604_device, ported. Its on-chip units (FRT, WDT, DMAC, DIVU,
// INTC, BSC, cache registers) and exception vectoring are MAME's code unchanged (sh7604_ops.inc, sh7604_decl.inc,
// from tools/port/port_sh7604.py). Here: the device's start and reset, its register map, and a small shim for the
// MAME framework calls that code makes.
#pragma once
#include "sh2.h"
#include "../emu/sched.h"
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <vector>

namespace sh2 {

using emu::SUSPEND_REASON_HALT;
using emu::SUSPEND_REASON_RESET;
using emu::SUSPEND_REASON_TRIGGER;

// shims for the MAME calls the ported code makes
#define LOG(...) do { } while (0)
#define LOGMASKED(...) do { } while (0)
#define COMBINE_DATA(varptr) (*(varptr) = (*(varptr) & ~mem_mask) | (data & mem_mask))
#define ACCESSING_BITS_0_7  ((mem_mask & 0x000000ffU) != 0)
#define ACCESSING_BITS_8_15 ((mem_mask & 0x0000ff00U) != 0)
#define ACCESSING_BITS_0_15 ((mem_mask & 0x0000ffffU) != 0)
#define ACCESSING_BITS_16_31 ((mem_mask & 0xffff0000U) != 0)
#define ACCESSING_BITS_0_31 ((mem_mask & 0xffffffffU) != 0)
#define TIMER_CALLBACK_MEMBER(name) void name(int32_t param)
#define ATTR_COLD

class sh7604 : public cpu, public emu::exec_device
{
public:
	sh7604(bus &b, emu::scheduler &s, int is_slave);

	// MAME's device_start (the timers) and device_reset
	void device_start();
	void device_reset();

	// emu::exec_device
	void execute_run() override { cpu::execute_run(); }
	void execute_set_input(int line, int state) override { cpu::set_input(line, state); }
	void execute_reset() override { device_reset(); }
	uint32_t execute_min_cycles() const override { return 1; }       // sh2_device: 1
	bool input_edge_triggered(int line) const override { return line == emu::INPUT_LINE_NMI; }

	// the on-chip registers (0xFFFFFE00-0xFFFFFFFF) and the 0x40000000-0xBFFFFFFF reads, as MAME's internal map lays
	// them out: each handler with its own width, accesses split and masked as MAME's memory system does
	bool internal(uint32_t a) const { return a >= 0xfffffe00; }
	uint32_t internal_read(uint32_t a, int size);
	void internal_write(uint32_t a, uint32_t data, int size);

	void sh2_notify_dma_data_available();

	struct reg_handler
	{
		uint32_t lo; int width;
		uint32_t (*rd)(sh7604 &, uint32_t mask);
		void (*wr)(sh7604 &, uint32_t data, uint32_t mask);
	};

private:
	static const std::vector<reg_handler> &regmap();
	// MAME's device_delegate, unset on the ST-V
	template <typename F> struct delegate { std::function<F> f; bool isnull() const { return !f; } template <typename... A> auto operator()(A... a) { return f(a...); } };
	using dma_kludge_delegate = delegate<int(uint32_t, uint32_t, uint32_t, int)>;
	using dma_fifo_data_available_delegate = delegate<int(uint32_t, uint32_t, uint32_t, int)>;
	using ftcsr_read_delegate = delegate<void(uint32_t)>;
	// MAME's m_program, for the DMAC: the CPU's whole space, without the CPU's address mask
	struct program_space
	{
		bus *b;
		uint8_t read_byte(uint32_t a) { return b->read8(a); }
		uint16_t read_word(uint32_t a) { return b->read16(a); }
		uint32_t read_dword(uint32_t a) { return b->read32(a); }
		void write_byte(uint32_t a, uint8_t d) { b->write8(a, d); }
		void write_word(uint32_t a, uint16_t d) { b->write16(a, d); }
		void write_dword(uint32_t a, uint32_t d) { b->write32(a, d); }
	} m_program_space{ &m_bus }, *m_program = &m_program_space;
	template <typename... A> void logerror(A...) {}
	[[noreturn]] static void fatalerror(const char *fmt, ...) { va_list ap; va_start(ap, fmt); std::vfprintf(stderr, fmt, ap); va_end(ap); std::abort(); }
	void sh2_exception(const char *message, int irqline) override;

	// sh7604_device shadows these two of sh2_device's (MAME 0.289's sh7604.h): its own code reads and writes these,
	// the base run loop checks the base's. Kept exactly so, as in the reference.
	uint32_t m_test_irq = 0;
	int m_internal_irq_vector = 0;

#include "sh7604_decl.inc"
};

} // namespace sh2
