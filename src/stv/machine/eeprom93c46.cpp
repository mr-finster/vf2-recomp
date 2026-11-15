// license:BSD-3-Clause
// copyright-holders:Aaron Giles
// See eeprom93c46.h. MAME 0.289's functions, minus logging and the other chips' paths.
#include "eeprom93c46.h"

namespace stv {

void eeprom93c46::device_start()
{
	// eeprom_serial_base_device::device_start
	set_state(STATE_IN_RESET);
	m_locked = true;
	m_bits_accum = 0;
	m_command_address_accum = 0;
	m_command = COMMAND_INVALID;
	m_address = 0;
	m_shift_register = 0;
}

void eeprom93c46::load_default(const std::vector<uint8_t> &region)
{
	// nvram_default: all ones, then the region (a 16-bit big-endian region: each cell is the file's big-endian word)
	for (int i = 0; i < 64; i++) internal_write(uint32_t(i), ~0u);
	for (int i = 0; i < 64 && size_t(2 * i + 1) < region.size(); i++) m_data[i] = uint16_t(region[2 * i] << 8 | region[2 * i + 1]);
}

void eeprom93c46::write_all(uint32_t data)
{
	for (uint32_t address = 0; address < (1u << m_address_bits); address++) internal_write(address, internal_read(address) & data);
	m_completion_time = m_sched.time() + attotime::from_usec(8000);
}

void eeprom93c46::erase_all()
{
	for (uint32_t address = 0; address < (1u << m_address_bits); address++) internal_write(address, ~0u);
	m_completion_time = m_sched.time() + attotime::from_usec(8000);
}

void eeprom93c46::base_cs_write(int state)
{
	state &= 1;
	if (state == m_cs_state) return;
	m_cs_state = state;
	if (state == ASSERT_LINE) m_last_cs_rising_edge_time = m_sched.time();
	handle_event((m_cs_state == ASSERT_LINE) ? EVENT_CS_RISING_EDGE : EVENT_CS_FALLING_EDGE);
}

void eeprom93c46::base_clk_write(int state)
{
	state &= 1;
	if (state == m_clk_state) return;
	m_clk_state = state;
	handle_event((m_clk_state == ASSERT_LINE) ? EVENT_CLK_RISING_EDGE : EVENT_CLK_FALLING_EDGE);
}

int eeprom93c46::base_do_read()
{
	int result = m_do_tristate;
	if (m_state == STATE_READING_DATA) result = (m_shift_register & 0x80000000) != 0 ? ASSERT_LINE : CLEAR_LINE;
	return result;
}

void eeprom93c46::handle_event(eeprom_event event)
{
	switch (m_state)
	{
	case STATE_IN_RESET:
		if (event == EVENT_CS_RISING_EDGE) set_state(STATE_WAIT_FOR_START_BIT);
		break;
	case STATE_WAIT_FOR_START_BIT:
		if (event == EVENT_CLK_RISING_EDGE && m_di_state == ASSERT_LINE && ready() && m_sched.time() > m_last_cs_rising_edge_time)
		{
			m_command_address_accum = m_bits_accum = 0;
			set_state(STATE_WAIT_FOR_COMMAND);
		}
		else if (event == EVENT_CS_FALLING_EDGE)
			set_state(STATE_IN_RESET);
		break;
	case STATE_WAIT_FOR_COMMAND:
		if (event == EVENT_CLK_RISING_EDGE)
		{
			m_command_address_accum = (m_command_address_accum << 1) | uint32_t(m_di_state);
			if (++m_bits_accum == uint32_t(2 + m_command_address_bits)) execute_command();
		}
		else if (event == EVENT_CS_FALLING_EDGE)
			set_state(STATE_IN_RESET);
		break;
	case STATE_READING_DATA:
		if (event == (m_output_on_falling_clock_enabled ? EVENT_CLK_FALLING_EDGE : EVENT_CLK_RISING_EDGE))
		{
			int bit_index = int(m_bits_accum++);
			if (bit_index % m_data_bits == 0 && (bit_index == 0 || m_streaming_enabled))
				m_shift_register = read((m_address + m_bits_accum / m_data_bits) & ((1 << m_address_bits) - 1)) << (32 - m_data_bits);
			else
				m_shift_register = (m_shift_register << 1) | 1;
		}
		else if (event == EVENT_CS_FALLING_EDGE)
			set_state(STATE_IN_RESET);
		break;
	case STATE_WAIT_FOR_DATA:
		if (event == EVENT_CLK_RISING_EDGE)
		{
			m_shift_register = (m_shift_register << 1) | uint32_t(m_di_state);
			if (++m_bits_accum == uint32_t(m_data_bits)) execute_write_command();
		}
		else if (event == EVENT_CS_FALLING_EDGE)
			set_state(STATE_IN_RESET);
		break;
	case STATE_WAIT_FOR_COMPLETION:
		if (event == EVENT_CS_FALLING_EDGE) set_state(STATE_IN_RESET);
		break;
	}
}

void eeprom93c46::execute_command()
{
	parse_command_and_address();
	m_bits_accum = 0;
	switch (m_command)
	{
	case COMMAND_READ:
		m_shift_register = 0;
		set_state(STATE_READING_DATA);
		break;
	case COMMAND_WRITE:
	case COMMAND_WRITEALL:
		m_shift_register = 0;
		set_state(STATE_WAIT_FOR_DATA);
		break;
	case COMMAND_ERASE:
		if (m_locked) { set_state(STATE_IN_RESET); break; }
		erase(m_address);
		set_state(STATE_WAIT_FOR_COMPLETION);
		break;
	case COMMAND_LOCK:
		m_locked = true;
		set_state(STATE_IN_RESET);
		break;
	case COMMAND_UNLOCK:
		m_locked = false;
		set_state(STATE_IN_RESET);
		break;
	case COMMAND_ERASEALL:
		if (m_locked) { set_state(STATE_IN_RESET); break; }
		erase_all();
		set_state(STATE_WAIT_FOR_COMPLETION);
		break;
	default:
		break;   // MAME: fatal error (unreachable for the 93C46's parse)
	}
}

void eeprom93c46::execute_write_command()
{
	switch (m_command)
	{
	case COMMAND_WRITE:
		if (m_locked) { set_state(STATE_IN_RESET); break; }
		write(m_address, m_shift_register);
		set_state(STATE_WAIT_FOR_COMPLETION);
		break;
	case COMMAND_WRITEALL:
		if (m_locked) { set_state(STATE_IN_RESET); break; }
		write_all(m_shift_register);
		set_state(STATE_WAIT_FOR_COMPLETION);
		break;
	default:
		break;
	}
}

// eeprom_serial_93cxx_device::parse_command_and_address
void eeprom93c46::parse_command_and_address()
{
	m_command = COMMAND_INVALID;
	m_address = m_command_address_accum & ((1 << m_command_address_bits) - 1);
	switch (m_command_address_accum >> m_command_address_bits)
	{
	case 0:
		switch (m_address >> (m_command_address_bits - 2))
		{
		case 0: m_command = COMMAND_LOCK; break;
		case 1: m_command = COMMAND_WRITEALL; break;
		case 2: m_command = COMMAND_ERASEALL; break;
		case 3: m_command = COMMAND_UNLOCK; break;
		}
		m_address = 0;
		break;
	case 1: m_command = COMMAND_WRITE; break;
	case 2: m_command = COMMAND_READ; break;
	case 3: m_command = COMMAND_ERASE; break;
	}
}

} // namespace stv
