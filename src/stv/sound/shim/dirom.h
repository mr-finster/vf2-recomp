// Stand-in for MAME's dirom.h (device_rom_interface), for the SCSP: its 20-bit, 16-bit-wide big-endian space is
// the sound RAM. read_word is the cache's (Width 1: the aligned word); read_byte the byte.
#pragma once
#include "emu.h"

template <int AddrWidth, int DataWidth = 0, int AddrShift = 0, endianness_t Endian = ENDIANNESS_LITTLE>
class device_rom_interface
{
public:
	device_rom_interface(const machine_config &mconfig, device_t &) { m_space.host = mconfig.host; }
	virtual ~device_rom_interface() = default;
	u8 read_byte(offs_t a) { return (*m_space.host->ram)[a & ((1u << AddrWidth) - 1)]; }
	u16 read_word(offs_t a) { return m_space.read_word(a & ((1u << AddrWidth) - 1)); }
	address_space &space(int = 0) { return m_space; }
protected:
	virtual void rom_bank_pre_change() {}
private:
	address_space m_space;
};
