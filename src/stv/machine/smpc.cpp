// license:BSD-3-Clause
// copyright-holders:Angelo Salese
// See smpc.h. Each function is MAME 0.289's smpc_hle_device one, minus logging and the Saturn-only paths.
#include "smpc.h"
#include <cstring>

namespace stv {

void smpc::device_start()
{
	m_cmd_timer = m_sched.timer_alloc([this](int32_t p) { handle_command(p); }, "smpc cmd");
	m_rtc_timer = m_sched.timer_alloc([this](int32_t p) { handle_rtc_increment(p); }, "smpc rtc");
	m_intback_timer = m_sched.timer_alloc([this](int32_t p) { intback_continue_request(p); }, "smpc intback");
	m_sndres_timer = m_sched.timer_alloc([this](int32_t p) { sound_reset(p); }, "smpc sndres");
}

void smpc::device_reset()
{
	m_sr = 0x40;
	m_sf = false;
	m_cd_sf = false;
	m_ddr1 = 0;
	m_ddr2 = 0;
	m_pdr1_readback = 0;
	m_pdr2_readback = 0;
	std::memset(m_ireg, 0, 7);
	std::memset(m_oreg, 0, 32);
	m_cmd_timer->reset();
	m_intback_timer->reset();
	m_sndres_timer->reset();
	m_comreg = 0xff;
	m_command_in_progress = false;
	m_NMI_reset = false;
	m_cur_dotsel = false;
	m_rtc_timer->adjust(attotime::zero, 0, attotime::from_seconds(1));
}

void smpc::rtc_clock_updated(int year, int month, int day, int day_of_week, int hour, int minute, int second)
{
	m_rtc_data[0] = uint8_t(DectoBCD(year / 100));
	m_rtc_data[1] = uint8_t(DectoBCD(year % 100));
	m_rtc_data[2] = uint8_t(((day_of_week - 1) << 4) | month);
	m_rtc_data[3] = uint8_t(DectoBCD(day));
	m_rtc_data[4] = uint8_t(DectoBCD(hour));
	m_rtc_data[5] = uint8_t(DectoBCD(minute));
	m_rtc_data[6] = uint8_t(DectoBCD(second));
}

// io_map: every offset reads open bus (odd 0x00, even 0xFF) unless mapped below
uint8_t smpc::read(uint32_t offset)
{
	offset &= 0x7f;
	if (offset >= 0x20 && offset <= 0x5f) return oreg_r(offset - 0x20);
	switch (offset)
	{
	case 0x61: return status_register_r();
	case 0x63: return status_flag_r();
	case 0x75: return pdr1_r();
	case 0x77: return pdr2_r();
	}
	return (offset & 1) ? 0x00 : 0xff;
}

void smpc::write(uint32_t offset, uint8_t data)
{
	offset &= 0x7f;
	if (offset <= 0x0d) { ireg_w(offset, data); return; }
	switch (offset)
	{
	case 0x1f: command_register_w(data); break;
	case 0x63: status_flag_w(data); break;
	case 0x75: pdr1_w(data); break;
	case 0x77: pdr2_w(data); break;
	case 0x79: ddr1_w(data); break;
	case 0x7b: ddr2_w(data); break;
	case 0x7d: iosel_w(data); break;
	case 0x7f: exle_w(data); break;
	}
}

void smpc::ireg_w(uint32_t offset, uint8_t data)
{
	if (!(offset & 1)) return;
	m_ireg[offset >> 1] = data;
	if (offset == 1)
	{
		if (m_intback_stage)
		{
			if (data & 0x40)
			{
				sr_ack();
				m_intback_stage = 0;
			}
			else if (data & 0x80)
			{
				m_intback_timer->adjust(attotime::from_usec(700));
				m_oreg[31] = 0x10;
				sf_set();
			}
		}
	}
}

uint8_t smpc::oreg_r(uint32_t offset)
{
	if (!(offset & 1)) return 0xff;
	return m_oreg[offset >> 1];
}

void smpc::status_flag_w(uint8_t data)
{
	m_sf = data & 1;
	m_cd_sf = false;
}

uint8_t smpc::pdr1_r() { return uint8_t(((pdr1_read ? pdr1_read() : 0xff) & ~m_ddr1) | m_pdr1_readback); }
uint8_t smpc::pdr2_r() { return uint8_t(((pdr2_read ? pdr2_read() : 0xff) & ~m_ddr2) | m_pdr2_readback); }

void smpc::pdr1_w(uint8_t data)
{
	m_pdr1_readback = (data & m_ddr1);
	m_pdr1_readback &= 0x7f;
	if (pdr1_write) pdr1_write(m_pdr1_readback);
	m_pdr1_readback |= data & 0x80;
}

void smpc::pdr2_w(uint8_t data)
{
	m_pdr2_readback = (data & m_ddr2);
	m_pdr2_readback &= 0x7f;
	if (pdr2_write) pdr2_write(m_pdr2_readback);
	m_pdr2_readback |= data & 0x80;
}

void smpc::command_register_w(uint8_t data)
{
	if (m_command_in_progress == true) return;
	m_comreg = data & 0x1f;
	m_command_in_progress = true;
	if (m_comreg == 0x0e || m_comreg == 0x0f)
	{
		if (syshalt) syshalt(1);
		m_cmd_timer->adjust(m_screen.time_until_pos(m_screen.visible_area().max_y, 0));
	}
	else if (m_comreg == 0x10)
	{
		for (int i = 0; i < 3; i++) m_intback_buf[i] = m_ireg[i];
		int timing = 8;
		if (m_ireg[0] != 0) timing += 8;
		if (m_ireg[1] & 8) timing += 700;
		m_cmd_timer->adjust(attotime::from_usec(timing));
	}
	else
		m_cmd_timer->adjust(attotime::from_usec(m_cmd_table_timing[m_comreg]));
}

void smpc::handle_command(int32_t)
{
	switch (m_comreg)
	{
	case 0x00: // MSHON
		if (mshres) mshres(m_comreg & 1);
		break;
	case 0x02: // SSHON
	case 0x03: // SSHOFF
		if (sshres) sshres(m_comreg & 1);
		break;
	case 0x06: // SNDON
	case 0x07: // SNDOFF
		if (sndres) sndres(m_comreg & 1);
		break;
	case 0x08: // CDON
	case 0x09: // CDOFF
		m_command_in_progress = false;
		m_oreg[31] = m_comreg;
		sf_ack(true);
		return;
	case 0x0a: // NETLINKON
	case 0x0b: // NETLINKOFF
		break;
	case 0x0d: // SYSRES
		if (sysres) { sysres(1); sysres(0); }
		if (mshres) { mshres(1); mshres(0); }
		break;
	case 0x0e: // CKCHG352
	case 0x0f: // CKCHG320
		if (dotsel) dotsel(m_comreg & 1);
		if (sshres) sshres(1);
		if (syshalt) syshalt(0);
		m_cur_dotsel = (m_comreg & 1) ^ 1;
		master_sh2_nmi();
		break;
	case 0x10: // INTBACK
		resolve_intback();
		return;
	case 0x16: // SETTIME
		for (int i = 0; i < 7; i++) m_rtc_data[i] = m_ireg[i];
		break;
	case 0x17: // SETSMEM
		for (int i = 0; i < 4; i++) m_smem[i] = m_ireg[i];
		m_smem[4] = 0xff;
		break;
	case 0x18: // NMIREQ
		master_sh2_nmi();
		break;
	case 0x19: // RESENAB
	case 0x1a: // RESDISA
		m_NMI_reset = m_comreg & 1;
		break;
	default:   // MAME: "unemulated command", and the command stays in progress
		return;
	}
	m_command_in_progress = false;
	m_oreg[31] = m_comreg;
	sf_ack(false);
}

void smpc::sound_reset(int32_t)
{
	if (sndres) { sndres(1); sndres(0); }
}

void smpc::resolve_intback()
{
	m_command_in_progress = false;
	if (m_intback_buf[0] != 0)
	{
		m_oreg[0] = uint8_t((m_smem[4] & 0x80) | ((m_NMI_reset & 1) << 6));
		for (int i = 0; i < 7; i++) m_oreg[1 + i] = m_rtc_data[i];
		m_oreg[8] = 0;
		m_oreg[9] = m_region_code;
		m_oreg[10] = uint8_t(0 << 7 | m_cur_dotsel << 6 | 1 << 5 | 1 << 4 | 0 << 3 | 1 << 2 | 0 << 1 | 0 << 0);
		m_oreg[11] = 0 << 6;
		for (int i = 0; i < 4; i++) m_oreg[12 + i] = m_smem[i];
		for (int i = 0; i < 15; i++) m_oreg[16 + i] = 0xff;
		m_intback_stage = (m_intback_buf[1] & 8) >> 3;
		sr_set(uint8_t(0x40 | (m_intback_stage << 5)));
		m_pmode = m_intback_buf[0] >> 4;
		irq_request();
		m_oreg[31] = 0x10;
		sf_ack(false);
	}
	else if (m_intback_buf[1] & 8)
	{
		m_intback_stage = (m_intback_buf[1] & 8) >> 3;
		sr_set(0x40);
		m_oreg[31] = 0x10;
		intback_continue_request(0);
	}
	else
	{
		m_oreg[31] = 0x10;
		sf_ack(false);
	}
}

void smpc::intback_continue_request(int32_t)
{
	// m_has_ctrl_ports is false on the ST-V: no Saturn pads are read
	if (m_intback_stage == 2)
	{
		sr_set(uint8_t(0x80 | m_pmode));
		m_intback_stage = 0;
	}
	else
	{
		sr_set(uint8_t(0xc0 | m_pmode));
		m_intback_stage++;
	}
	irq_request();
	m_oreg[31] = 0x10;
	sf_ack(false);
}

int smpc::DectoBCD(int num)
{
	int i, cnt = 0, tmp, res = 0;
	while (num > 0)
	{
		tmp = num;
		while (tmp >= 10) tmp %= 10;
		for (i = 0; i < cnt; i++) tmp *= 16;
		res += tmp;
		cnt++;
		num /= 10;
	}
	return res;
}

void smpc::handle_rtc_increment(int32_t)
{
	const uint8_t dpm[12] = { 0x31, 0x28, 0x31, 0x30, 0x31, 0x30, 0x31, 0x31, 0x30, 0x31, 0x30, 0x31 };
	int year_num, year_count;
	m_rtc_data[6]++;
	if ((m_rtc_data[6] & 0x0f) >= 0x0a) { m_rtc_data[6] += 0x10; m_rtc_data[6] &= 0xf0; }
	if ((m_rtc_data[6] & 0xf0) >= 0x60) { m_rtc_data[5]++; m_rtc_data[6] = 0; }
	if ((m_rtc_data[5] & 0x0f) >= 0x0a) { m_rtc_data[5] += 0x10; m_rtc_data[5] &= 0xf0; }
	if ((m_rtc_data[5] & 0xf0) >= 0x60) { m_rtc_data[4]++; m_rtc_data[5] = 0; }
	if ((m_rtc_data[4] & 0x0f) >= 0x0a) { m_rtc_data[4] += 0x10; m_rtc_data[4] &= 0xf0; }
	if ((m_rtc_data[4] & 0xff) >= 0x24) { m_rtc_data[3]++; m_rtc_data[2] += 0x10; m_rtc_data[4] = 0; }
	if ((m_rtc_data[2] & 0xf0) >= 0x70) { m_rtc_data[2] &= 0x0f; }
	if ((m_rtc_data[3] & 0x0f) >= 0x0a) { m_rtc_data[3] += 0x10; m_rtc_data[3] &= 0xf0; }
	{
		year_num = (m_rtc_data[1] & 0xf);
		for (year_count = 0; year_count < (m_rtc_data[1] & 0xf0); year_count += 0x10) year_num += 0xa;
		year_num += (m_rtc_data[0] & 0xf) * 0x64;
		for (year_count = 0; year_count < (m_rtc_data[0] & 0xf0); year_count += 0x10) year_num += 0x3e8;
	}
	if (((year_num % 4) == 0) && (m_rtc_data[2] & 0xf) == 2)
	{
		if ((m_rtc_data[3] & 0xff) >= dpm[(m_rtc_data[2] & 0xf) - 1] + 1 + 1) { m_rtc_data[2]++; m_rtc_data[3] = 0x01; }
	}
	else if ((m_rtc_data[3] & 0xff) >= dpm[(m_rtc_data[2] & 0xf) - 1] + 1) { m_rtc_data[2]++; m_rtc_data[3] = 0x01; }
	if ((m_rtc_data[2] & 0x0f) > 12) { m_rtc_data[1]++; m_rtc_data[2] = (m_rtc_data[2] & 0xf0) | 0x01; }
	if ((m_rtc_data[1] & 0x0f) >= 0x0a) { m_rtc_data[1] += 0x10; m_rtc_data[1] &= 0xf0; }
	if ((m_rtc_data[1] & 0xf0) >= 0xa0) { m_rtc_data[0]++; m_rtc_data[1] = 0; }
}

} // namespace stv
