// license:BSD-3-Clause
// copyright-holders:David Haywood, Juergen Buchmueller, R. Belmont
// The SH-2 interpreter, ported from MAME 0.289 (devices/cpu/sh/sh.h, sh.cpp, sh2.h, sh2.cpp, sh7604.cpp's exception
// vectoring). The instruction handlers are MAME's, unchanged (sh_ops.inc, sh_decl.inc, from tools/port/port_sh2.py).
// What MAME's device framework did is replaced by a bus the board supplies; nothing else differs from the reference.
#pragma once
#include <cstdint>
#include <type_traits>

namespace util {
// MAME's util::sext: sign-extend the low width bits of value, in value's own type
template <typename T> constexpr std::make_signed_t<T> sext(T value, unsigned width)
{
	constexpr unsigned bits = sizeof(T) * 8;
	return std::make_signed_t<T>(value << (bits - width)) >> (bits - width);
}
} // namespace util

// MAME's BIT (lib/util/coretmpl.h) and rotl_32/rotr_32 (osd/eminline.h), BSD-3-Clause
template <typename T, typename U> constexpr T BIT(T x, U n) noexcept { return (x >> n) & T(1); }
constexpr uint32_t rotl_32(uint32_t val, int shift) { shift &= 31; return shift ? (val << shift | val >> (32 - shift)) : val; }
constexpr uint32_t rotr_32(uint32_t val, int shift) { shift &= 31; return shift ? (val >> shift | val << (32 - shift)) : val; }

namespace sh2 {

using offs_t = uint32_t;
enum { CLEAR_LINE = 0, ASSERT_LINE = 1 };
constexpr int INPUT_LINE_NMI = 64;     // MAME's MAX_INPUT_LINES - 3
constexpr int SH2_INT_15 = 15;

#define REG_N  ((opcode >> 8) & 15)
#define REG_M  ((opcode >> 4) & 15)
#define SH_T   0x00000001
#define SH_S   0x00000002
#define SH_I   0x000000f0
#define SH_Q   0x00000100
#define SH_M   0x00000200
#define SH_FLAGS   (SH_M|SH_Q|SH_I|SH_S|SH_T)
#define T_SHIFT 0
#define S_SHIFT 1
#define I_SHIFT 4
#define Q_SHIFT 8
#define M_SHIFT 9
#define AM  0xc7ffffff
#define CPU_TYPE_SH2    (1)

// What the CPU sees: the board's address space (addresses already masked as MAME's sh2_device does), and the
// vector an external interrupt supplies (MAME's standard_irq_callback, with the SH7604's VECMD set).
struct bus
{
	virtual ~bus() = default;
	virtual uint8_t read8(uint32_t a) = 0;
	virtual uint16_t read16(uint32_t a) = 0;
	virtual uint32_t read32(uint32_t a) = 0;
	virtual void write8(uint32_t a, uint8_t d) = 0;
	virtual void write16(uint32_t a, uint16_t d) = 0;
	virtual void write32(uint32_t a, uint32_t d) = 0;
	virtual int irq_vector(int line) { return 64 + line / 2; }
};

class sh_common_execution
{
public:
	struct internal_sh2_state
	{
		uint32_t  pc;
		uint32_t  pr;
		uint32_t  sr;
		uint32_t  mach;
		uint32_t  macl;
		uint32_t  r[16];
		uint32_t  ea;
		uint32_t  evec;
		uint32_t  irqsr;
		uint32_t  pending_irq;
		uint32_t  pending_nmi;
		int32_t   irqline;
		uint32_t  target;
		int       internal_irq_level;
		int       icount;
		uint8_t   sleep_mode;
		uint32_t  arg0, arg1;
		uint32_t  gbr;
		uint32_t  vbr;
		uint32_t  m_delay;
	};

	internal_sh2_state *m_sh2_state = &m_state;
	internal_sh2_state m_state{};
	uint32_t m_am = AM;
	int m_cpu_type = CPU_TYPE_SH2;

	virtual ~sh_common_execution() = default;
	virtual uint8_t read_byte(offs_t offset) = 0;
	virtual uint16_t read_word(offs_t offset) = 0;
	virtual uint32_t read_long(offs_t offset) = 0;
	virtual void write_byte(offs_t offset, uint8_t data) = 0;
	virtual void write_word(offs_t offset, uint16_t data) = 0;
	virtual void write_long(offs_t offset, uint32_t data) = 0;
	virtual void set_frt_input(int state) {}           // MAME: pure virtual here, the SH7604's FRT input capture
	void pulse_frt_input() { set_frt_input(ASSERT_LINE); set_frt_input(CLEAR_LINE); }

#include "sh_decl.inc"
};

class cpu;

// The recompiled code (src/sh2/sh2_rec.h): when a CPU has one, execute_run() hands it the slice; it runs native code
// where it has some and the interpreter's own step() everywhere else
struct recompiler
{
	virtual ~recompiler() = default;
	virtual void execute(cpu &c) = 0;
	// whether it calls c's watch hook itself, at every PC c watches (step_watched); else a watch puts c on the
	// interpreter's hooked loop
	virtual bool takes_watches(const cpu &c) const { (void)c; return false; }
};

class cpu : public sh_common_execution
{
public:
	explicit cpu(bus &b) : m_bus(b) { unwatch_all(); }

	void reset();                          // MAME's sh2_device::device_reset
	void run(int cycles);                  // stage 1's single-stepping: icount = cycles, then execute_run
	void execute_run();                    // MAME's sh2_device::execute_run, interpreter half (the scheduler sets icount)
	void set_input(int irqline, int state);  // execute_set_input
	int icount() const { return m_sh2_state->icount; }
	void adjust_icount(int d) { m_sh2_state->icount += d; }   // MAME's adjust_icount / abort_timeslice
	void set_cpu_off(bool off) { m_cpu_off = off; }

	// The interpreter's loop body (execute_run's, below): one instruction at PC, as MAME's loop runs it. body() is the
	// same for an opcode already in hand (the recompiler's: its code is made from what RAM holds there).
	inline void step()
	{
		body(m_bus.read16(m_sh2_state->pc >= 0x40000000 ? m_sh2_state->pc : m_sh2_state->pc & m_am));
	}
	inline void body(uint16_t opcode)
	{
		if (m_sh2_state->m_delay)
		{
			m_sh2_state->pc = m_sh2_state->m_delay;
			m_sh2_state->m_delay = 0;
		}
		else
			m_sh2_state->pc += 2;

		execute_one(opcode);

		if (m_test_irq && !m_sh2_state->m_delay)
		{
			check_pending_irq("mame_sh2_execute");
			m_test_irq = 0;
		}
		m_sh2_state->icount--;
	}
	recompiler *m_rec = nullptr;           // set: execute_run() hands it the slice (unless a trace or watch hook is set)

	// before each instruction: the PC it is about to run and the opcode (the reference's stvlog::exec point)
	void (*trace)(void *ctx, cpu &c, uint32_t pc, uint16_t op) = nullptr;
	void *trace_ctx = nullptr;
	// the same call, but only before instructions at a few chosen PCs, for a fraction of trace's cost (a table lookup
	// an instruction instead of a call): set `watch`, then watch_pc() each PC; false if that PC's slot is taken. Both
	// hooks are looked at once a slice: set them between slices.
	void (*watch)(void *ctx, cpu &c, uint32_t pc, uint16_t op) = nullptr;
	void *watch_ctx = nullptr;
	bool watch_pc(uint32_t pc)
	{
		uint32_t &s = m_watch[(pc >> 1) & 63];
		if (s != 1 && s != pc) return false;
		s = pc;
		m_watching = true;
		m_watch_gen++;
		return true;
	}
	void unwatch_all() { for (uint32_t &s : m_watch) s = 1; m_watching = false; m_watch_gen++; }
	uint32_t watch_gen() const { return m_watch_gen; }   // (counts changes to the watched PCs)
	bool watching() const { return m_watching; }
	const uint32_t *watched() const { return m_watch; }   // (64 slots: a PC, or 1 when free)
	// one instruction as the hooked loop runs it: the watch hook first where PC is watched (the recompiler's way past
	// a watched PC, and its interpreter steps)
	inline void step_watched()
	{
		const uint32_t pc = m_sh2_state->pc;
		const uint16_t opcode = m_bus.read16(pc >= 0x40000000 ? pc : pc & m_am);
		if (m_watching && watch && m_watch[(pc >> 1) & 63] == pc) watch(watch_ctx, *this, pc, opcode);
		body(opcode);
	}

	uint8_t read_byte(offs_t offset) override;
	uint16_t read_word(offs_t offset) override;
	uint32_t read_long(offs_t offset) override;
	void write_byte(offs_t offset, uint8_t data) override;
	void write_word(offs_t offset, uint16_t data) override;
	void write_long(offs_t offset, uint32_t data) override;

	void execute_one_f000(uint16_t opcode) override;
	void RTE() override;
	void LDCSR(const uint16_t opcode) override;
	void LDCMSR(const uint16_t opcode) override;
	void TRAPA(uint32_t i) override;
	void ILLEGAL() override;

	uint32_t m_test_irq = 0;
	int32_t m_internal_irq_vector = 0;
	int8_t m_nmi_line_state = 0;
	uint32_t m_cpu_off = 0;
	uint32_t m_watch[64];                  // watched PCs by (pc >> 1) & 63; 1 (odd, never a PC) when free
	bool m_watching = false;
	uint32_t m_watch_gen = 0;
	int8_t m_irq_line_state[17] = {};

protected:
	void check_pending_irq(const char *message);
	virtual void sh2_exception(const char *message, int irqline);   // sh2_device's (the SH7604 overrides it)
	void sh2_exception_internal(const char *message, int irqline, int vector);
	int standard_irq_callback(int irqline, uint32_t pc) { return m_bus.irq_vector(irqline); }
	bus &m_bus;
};

} // namespace sh2
