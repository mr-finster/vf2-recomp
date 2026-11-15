// license:BSD-3-Clause
// copyright-holders:Aaron Giles
// The ST-V's 93C46 serial EEPROM (16-bit cells, 64 of them): MAME 0.289's eeprom_base_device (machine/eeprom.cpp),
// eeprom_serial_base_device and eeprom_serial_93cxx_device (machine/eepromser.cpp), ported for that one chip,
// streaming off (EEPROM_93C46_16BIT's default). Its write delays use the scheduler's current time, as MAME's do.
#pragma once
#include "../emu/sched.h"
#include <cstdint>
#include <vector>

namespace stv {

class eeprom93c46
{
public:
	explicit eeprom93c46(emu::scheduler &s) : m_sched(s) {}
	void device_start();
	void device_reset() { m_completion_time = attotime::zero; }
	// nvram_default from the "eeprom" region (stvbios.nv: big-endian 16-bit cells)
	void load_default(const std::vector<uint8_t> &region);

	void cs_write(int state) { base_cs_write(state); }
	void clk_write(int state) { base_clk_write(state); }
	void di_write(int state) { base_di_write(state); }
	int do_read() { return (m_state == STATE_WAIT_FOR_START_BIT) ? base_ready_read() : base_do_read(); }

	uint16_t cell(int i) const { return m_data[i]; }
	void set_cell(int i, uint16_t v) { m_data[i] = v; }   // for loading saved contents (MAME's nvram_read)
	// for diagnostics
	int debug_state() const { return m_state; }
	uint32_t debug_shift() const { return m_shift_register; }
	uint32_t debug_bits() const { return m_bits_accum; }
	uint32_t debug_address() const { return m_address; }
	int debug_command() const { return m_command; }

private:
	enum eeprom_state { STATE_IN_RESET, STATE_WAIT_FOR_START_BIT, STATE_WAIT_FOR_COMMAND, STATE_READING_DATA, STATE_WAIT_FOR_DATA, STATE_WAIT_FOR_COMPLETION };
	enum eeprom_event { EVENT_CS_RISING_EDGE = 1 << 0, EVENT_CS_FALLING_EDGE = 1 << 1, EVENT_CLK_RISING_EDGE = 1 << 2, EVENT_CLK_FALLING_EDGE = 1 << 3 };
	enum eeprom_command { COMMAND_INVALID, COMMAND_READ, COMMAND_WRITE, COMMAND_ERASE, COMMAND_LOCK, COMMAND_UNLOCK, COMMAND_WRITEALL, COMMAND_ERASEALL, COMMAND_COPY_EEPROM_TO_RAM, COMMAND_COPY_RAM_TO_EEPROM };
	static constexpr int ASSERT_LINE = 1, CLEAR_LINE = 0;

	bool ready() const { return m_sched.time() >= m_completion_time; }
	uint32_t read(uint32_t address) { return internal_read(address); }
	void write(uint32_t address, uint32_t data) { internal_write(address, data); m_completion_time = m_sched.time() + attotime::from_usec(1750); }
	void write_all(uint32_t data);
	void erase(uint32_t address) { internal_write(address, ~0u); m_completion_time = m_sched.time() + attotime::from_usec(1000); }
	void erase_all();
	uint32_t internal_read(uint32_t address) { return m_data[address]; }
	void internal_write(uint32_t address, uint32_t data) { m_data[address] = uint16_t(data); }

	void base_cs_write(int state);
	void base_clk_write(int state);
	void base_di_write(int state) { m_di_state = state & 1; }
	int base_do_read();
	int base_ready_read() { return ready() ? ASSERT_LINE : CLEAR_LINE; }
	void set_state(eeprom_state newstate) { m_state = newstate; }
	void handle_event(eeprom_event event);
	void execute_command();
	void execute_write_command();
	void parse_command_and_address();

	emu::scheduler &m_sched;
	static constexpr int m_address_bits = 6, m_data_bits = 16, m_command_address_bits = 6;
	static constexpr bool m_streaming_enabled = false, m_output_on_falling_clock_enabled = false;
	uint16_t m_data[64] = {};
	attotime m_completion_time;
	int m_do_tristate = ASSERT_LINE;
	eeprom_state m_state = STATE_IN_RESET;
	int m_cs_state = CLEAR_LINE;
	attotime m_last_cs_rising_edge_time;
	int m_clk_state = CLEAR_LINE, m_di_state = CLEAR_LINE;
	bool m_locked = true;
	uint32_t m_bits_accum = 0, m_command_address_accum = 0;
	eeprom_command m_command = COMMAND_INVALID;
	uint32_t m_address = 0, m_shift_register = 0;
};

} // namespace stv
