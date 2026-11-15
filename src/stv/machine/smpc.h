// license:BSD-3-Clause
// copyright-holders:Angelo Salese
// The SMPC (HLE): MAME 0.289's smpc_hle_device (mame/sega/smpc.cpp), ported. The register handlers, the command
// timing table and the command, INTBACK and clock code are MAME's; its device callbacks (devcb) are std::functions
// the board sets. Only what the ST-V uses: no Saturn pads, no CD.
#pragma once
#include "../emu/screen.h"
#include <cstdint>
#include <functional>

namespace stv {

class smpc
{
public:
	smpc(emu::scheduler &s, emu::screen &scr) : m_sched(s), m_screen(scr) {}

	void device_start();
	void device_reset();
	uint8_t read(uint32_t offset);             // io_map, offset 0x00-0x7F
	void write(uint32_t offset, uint8_t data);

	void set_region_code(uint8_t rgn) { m_region_code = rgn; }
	// rtc_clock_updated: the reference pins the clock (tools/ref patch) to 1996-01-01 12:00, a Monday
	void rtc_clock_updated(int year, int month, int day, int day_of_week, int hour, int minute, int second);

	// devcb lines (MAME: m_mshres, m_mshnmi, m_sshres, m_sndres, m_sysres, m_syshalt, m_dotsel, m_irq_line) and ports
	std::function<void(int)> mshres, mshnmi, sshres, sndres, sysres, syshalt, dotsel, irq_line;
	std::function<uint8_t()> pdr1_read, pdr2_read;
	std::function<void(uint8_t)> pdr1_write, pdr2_write;

	uint8_t m_smem[5] = {};     // the SMEM nvram (5 bytes, all 0 on a fresh start)

private:
	void ireg_w(uint32_t offset, uint8_t data);
	uint8_t oreg_r(uint32_t offset);
	uint8_t status_register_r() { return m_sr; }
	uint8_t status_flag_r() { return uint8_t((m_sf << 0) | (m_cd_sf << 3)); }
	void status_flag_w(uint8_t data);
	uint8_t pdr1_r();
	uint8_t pdr2_r();
	void pdr1_w(uint8_t data);
	void pdr2_w(uint8_t data);
	void ddr1_w(uint8_t data) { m_ddr1 = data & 0x7f; }
	void ddr2_w(uint8_t data) { m_ddr2 = data & 0x7f; }
	void iosel_w(uint8_t data) { m_iosel1 = data & 1; m_iosel2 = (data >> 1) & 1; }
	void exle_w(uint8_t data) { m_exle1 = data & 1; m_exle2 = (data >> 1) & 1; }
	void command_register_w(uint8_t data);
	void handle_command(int32_t);
	void resolve_intback();
	void intback_continue_request(int32_t);
	void handle_rtc_increment(int32_t);
	void sound_reset(int32_t);
public:
	void m68k_reset_trigger() { m_sndres_timer->adjust(attotime::from_usec(100)); }   // smpc_hle_device::m68k_reset_trigger
private:
	void sr_ack() { m_sr &= 0x0f; }
	void sr_set(uint8_t data) { m_sr = data; }
	void sf_ack(bool cd_enable) { m_sf = false; m_cd_sf = cd_enable; }
	void sf_set() { m_sf = true; }
	void master_sh2_nmi() { if (mshnmi) { mshnmi(1); mshnmi(0); } }
	void irq_request() { if (irq_line) { irq_line(1); irq_line(0); } }
	static int DectoBCD(int num);

	emu::scheduler &m_sched;
	emu::screen &m_screen;
	emu::timer *m_cmd_timer = nullptr, *m_rtc_timer = nullptr, *m_intback_timer = nullptr, *m_sndres_timer = nullptr;
	bool m_sf = false, m_cd_sf = false;
	uint8_t m_sr = 0, m_ddr1 = 0, m_ddr2 = 0, m_pdr1_readback = 0, m_pdr2_readback = 0;
	bool m_iosel1 = false, m_iosel2 = false, m_exle1 = false, m_exle2 = false;
	uint8_t m_ireg[7] = {}, m_intback_buf[3] = {}, m_oreg[32] = {}, m_rtc_data[7] = {};
	uint8_t m_comreg = 0;
	static constexpr uint32_t m_cmd_table_timing[0x20] = {
		30, 30, 30, 30, 10, 10, 30, 30, 40, 40, 30, 30, 30,
		100 * 1000, 100 * 1000, 100 * 1000,
		320 * 1000,
		30, 30, 30, 30, 30,
		70, 40, 30, 30, 30,
		30, 30, 30, 30 };
	bool m_command_in_progress = false, m_NMI_reset = false, m_cur_dotsel = false;
	int m_intback_stage = 0, m_pmode = 0;
	uint8_t m_region_code = 0;
};

} // namespace stv
