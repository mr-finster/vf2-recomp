// license:BSD-3-Clause
// copyright-holders:David Haywood, Juergen Buchmueller, R. Belmont
// The SH-2 interpreter: MAME 0.289's sh2_device (devices/cpu/sh/sh2.cpp) interpreter half and sh7604_device's
// sh2_exception (sh7604.cpp), ported. Each function says where it comes from; the logic is MAME's, line for line,
// with the device framework's calls replaced by the board's bus. The handlers are sh_ops.inc (MAME's sh.cpp).
#include "sh2.h"
#include <bit>

namespace sh2 {

#include "sh_ops.inc"

// sh2_device::device_reset
void cpu::reset()
{
	for (auto &r : m_sh2_state->r) r = 0;
	for (auto &l : m_irq_line_state) l = 0;
	m_sh2_state->pc = m_sh2_state->pr = m_sh2_state->sr = m_sh2_state->gbr = m_sh2_state->vbr = m_sh2_state->mach = m_sh2_state->macl = 0;
	m_sh2_state->evec = m_sh2_state->irqsr = 0;
	m_sh2_state->ea = m_sh2_state->m_delay = 0;
	m_sh2_state->pending_irq = 0;
	m_sh2_state->pending_nmi = 0;
	m_sh2_state->sleep_mode = 0;
	m_sh2_state->internal_irq_level = -1;
	m_sh2_state->sr = SH_I;
	m_sh2_state->pc = read_long(0);
	m_sh2_state->r[15] = read_long(4);
	m_test_irq = 0;
	m_cpu_off = 0;
	m_internal_irq_vector = 0;
}

// sh2_device::read_byte .. write_long: the low and cache-through areas are masked, the rest isn't
uint8_t cpu::read_byte(offs_t offset)
{
	if ((offset & 0xf0000000) == 0 || (offset & 0xf0000000) == 0x20000000) return m_bus.read8(offset & m_am);
	return m_bus.read8(offset);
}
uint16_t cpu::read_word(offs_t offset)
{
	if ((offset & 0xf0000000) == 0 || (offset & 0xf0000000) == 0x20000000) return m_bus.read16(offset & m_am);
	return m_bus.read16(offset);
}
uint32_t cpu::read_long(offs_t offset)
{
	if ((offset & 0xf0000000) == 0 || (offset & 0xf0000000) == 0x20000000) return m_bus.read32(offset & m_am);
	return m_bus.read32(offset);
}
void cpu::write_byte(offs_t offset, uint8_t data)
{
	if ((offset & 0xf0000000) == 0 || (offset & 0xf0000000) == 0x20000000) { m_bus.write8(offset & m_am, data); return; }
	m_bus.write8(offset, data);
}
void cpu::write_word(offs_t offset, uint16_t data)
{
	if ((offset & 0xf0000000) == 0 || (offset & 0xf0000000) == 0x20000000) { m_bus.write16(offset & m_am, data); return; }
	m_bus.write16(offset, data);
}
void cpu::write_long(offs_t offset, uint32_t data)
{
	if ((offset & 0xf0000000) == 0 || (offset & 0xf0000000) == 0x20000000) { m_bus.write32(offset & m_am, data); return; }
	m_bus.write32(offset, data);
}

// sh2_device::check_pending_irq
void cpu::check_pending_irq(const char *message)
{
	if (m_sh2_state->pending_nmi)
	{
		sh2_exception(message, 16);
		m_sh2_state->pending_nmi = 0;
	}
	else
	{
		int irq = m_sh2_state->internal_irq_level;
		if (m_sh2_state->pending_irq)
		{
			int external_irq = std::bit_width(m_sh2_state->pending_irq) - 1;
			if (external_irq >= irq) irq = external_irq;
		}
		if (irq >= 0) sh2_exception(message, irq);
	}
}

// sh2_device::LDCMSR: LDC.L @Rm+,SR
void cpu::LDCMSR(const uint16_t opcode)
{
	const uint32_t rn = REG_N;
	m_sh2_state->ea = m_sh2_state->r[rn];
	m_sh2_state->sr = read_long(m_sh2_state->ea) & SH_FLAGS;
	m_sh2_state->r[rn] += 4;
	m_sh2_state->icount -= 2;
	m_test_irq = 1;
}

// sh2_device::LDCSR: LDC Rm,SR
void cpu::LDCSR(const uint16_t opcode)
{
	m_sh2_state->sr = m_sh2_state->r[REG_N] & SH_FLAGS;
	m_test_irq = 1;
}

// sh2_device::RTE
void cpu::RTE()
{
	m_sh2_state->ea = m_sh2_state->r[15];
	m_sh2_state->m_delay = read_long(m_sh2_state->ea);
	m_sh2_state->r[15] += 4;
	m_sh2_state->ea = m_sh2_state->r[15];
	m_sh2_state->sr = read_long(m_sh2_state->ea) & SH_FLAGS;
	m_sh2_state->r[15] += 4;
	m_sh2_state->icount -= 3;
	m_test_irq = 1;
}

// sh2_device::TRAPA
void cpu::TRAPA(uint32_t i)
{
	uint32_t imm = i & 0xff;
	m_sh2_state->ea = m_sh2_state->vbr + imm * 4;
	m_sh2_state->r[15] -= 4;
	write_long(m_sh2_state->r[15], m_sh2_state->sr);
	m_sh2_state->r[15] -= 4;
	write_long(m_sh2_state->r[15], m_sh2_state->pc);
	m_sh2_state->pc = read_long(m_sh2_state->ea);
	m_sh2_state->icount -= 7;
}

// sh2_device::ILLEGAL
void cpu::ILLEGAL()
{
	m_sh2_state->r[15] -= 4;
	write_long(m_sh2_state->r[15], m_sh2_state->sr);
	m_sh2_state->r[15] -= 4;
	write_long(m_sh2_state->r[15], m_sh2_state->pc - 2);
	m_sh2_state->pc = read_long(m_sh2_state->vbr + 4 * 4);
	m_sh2_state->icount -= 5;
}

void cpu::execute_one_f000(uint16_t opcode) { ILLEGAL(); }

// sh2_device::execute_run, interpreter half. MAME's scheduler sets icount to the slice's cycles first; here the
// caller passes them, and the remainder (<= 0 when the slice ran out) stays in icount for the caller to account.
void cpu::run(int cycles)
{
	m_sh2_state->icount = cycles;
	execute_run();
}

void cpu::execute_run()
{
	if (m_cpu_off)
	{
		m_sh2_state->icount = 0;
		return;
	}
	// the hooks are looked at once a slice (set them between slices), so a machine without them pays nothing an instruction
	const bool hooked = trace != nullptr || m_watching;
	do
	{
		// opcodes are fetched through the same space (ST-V has no separate opcode space)
		const uint16_t opcode = m_bus.read16(m_sh2_state->pc >= 0x40000000 ? m_sh2_state->pc : m_sh2_state->pc & m_am);
		if (hooked)
		{
			if (trace) trace(trace_ctx, *this, m_sh2_state->pc, opcode);
			if (m_watch[(m_sh2_state->pc >> 1) & 63] == m_sh2_state->pc) watch(watch_ctx, *this, m_sh2_state->pc, opcode);
		}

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
	} while (m_sh2_state->icount > 0);
}

// sh2_device::execute_set_input (interpreter paths)
void cpu::set_input(int irqline, int state)
{
	if (irqline == INPUT_LINE_NMI)
	{
		if (m_nmi_line_state == state) return;
		m_nmi_line_state = state;
		if (state != CLEAR_LINE)
		{
			m_sh2_state->pending_nmi = 1;
			if (m_sh2_state->m_delay) m_test_irq = 1;
			else check_pending_irq("sh2_set_nmi_line");
		}
	}
	else
	{
		if (m_irq_line_state[irqline] == state) return;
		m_irq_line_state[irqline] = state;
		if (state == CLEAR_LINE)
			m_sh2_state->pending_irq &= ~(1 << irqline);
		else
		{
			m_sh2_state->pending_irq |= 1 << irqline;
			if (m_sh2_state->m_delay) m_test_irq = 1;
			else check_pending_irq("sh2_set_irq_line");
		}
	}
}

// sh2_device::sh2_exception (the SH7604 overrides it with its own, in sh7604_ops.inc)
void cpu::sh2_exception(const char *message, int irqline)
{
	int vector;
	if (irqline != 16)
	{
		if (irqline <= ((m_sh2_state->sr >> 4) & 15)) return;
		if (m_sh2_state->internal_irq_level == irqline)
		{
			vector = m_internal_irq_vector;
			m_sh2_state->internal_irq_level = -1;
		}
		else
		{
			standard_irq_callback(irqline, m_sh2_state->pc);
			vector = 64 + irqline / 2;
		}
	}
	else
		vector = 11;
	sh2_exception_internal(message, irqline, vector);
}

// sh2_device::sh2_exception_internal, interpreter half
void cpu::sh2_exception_internal(const char *message, int irqline, int vector)
{
	m_sh2_state->r[15] -= 4;
	write_long(m_sh2_state->r[15], m_sh2_state->sr);
	m_sh2_state->r[15] -= 4;
	write_long(m_sh2_state->r[15], m_sh2_state->pc);
	if (irqline > SH2_INT_15)
		m_sh2_state->sr = m_sh2_state->sr | SH_I;
	else
		m_sh2_state->sr = (m_sh2_state->sr & ~SH_I) | (irqline << 4);
	m_sh2_state->pc = read_long(m_sh2_state->vbr + vector * 4);
	if (m_sh2_state->sleep_mode == 1) m_sh2_state->sleep_mode = 2;
}

} // namespace sh2
