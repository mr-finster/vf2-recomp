// license:BSD-3-Clause
// copyright-holders:ElSemi, R. Belmont
//
// Not MAME's: SCSPDSP::StepHW at the end of this file, the DSP's step as the hardware is understood to run it, off
// unless STV_SCSP_DSP_HW=1 (Step is MAME's, unchanged, otherwise). It is adapted from saturn-recomp's dsp_step,
// dsp_access, dsp_pack and dsp_unpack (runtime/src/sound/scsp.cpp), which are partly derived from this file (MAME's,
// BSD-3-Clause, above), under this licence:
//
//   MIT License
//
//   Copyright (c) 2026 Samuele Voltan
//   Copyright (c) 2026 Callum Jenkins
//
//   Permission is hereby granted, free of charge, to any person obtaining a copy
//   of this software and associated documentation files (the "Software"), to deal
//   in the Software without restriction, including without limitation the rights
//   to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
//   copies of the Software, and to permit persons to whom the Software is
//   furnished to do so, subject to the following conditions:
//
//   The above copyright notice and this permission notice shall be included in all
//   copies or substantial portions of the Software.
//
//   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
//   IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
//   FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
//   AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
//   LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
//   OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
//   SOFTWARE.
#include "emu.h"
#include "scspdsp.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>


namespace {

u16 PACK(s32 val)
{
	int const sign = BIT(val, 23);
	u32 temp = (val ^ (val << 1)) & 0xFFFFFF;
	int exponent = 0;
	for (int k = 0; k < 12; k++)
	{
		if (temp & 0x800000)
			break;
		temp <<= 1;
		exponent += 1;
	}
	if (exponent < 12)
		val = (val << exponent) & 0x3FFFFF;
	else
		val <<= 11;
	val >>= 11;
	val &= 0x7FF;
	val |= sign << 15;
	val |= exponent << 11;

	return u16(val);
}

static s32 UNPACK(u16 val)
{
	int const sign = BIT(val, 15);
	int exponent = (val >> 11) & 0xF;
	int const mantissa = val & 0x7FF;
	s32 uval = mantissa << 11;
	if (exponent > 11)
	{
		exponent = 11;
		uval |= sign << 22;
	}
	else
	{
		uval |= (sign ^ 1) << 22;
	}
	uval |= sign << 23;
	uval <<= 8;
	uval >>= 8;
	uval >>= exponent;

	return uval;
}

} // anonymous namespace


void SCSPDSP::Init()
{
	std::memset(this, 0, sizeof(*this));
	RBL = (8*1024); // Initial RBL is 0
	Stopped = true;
}

void SCSPDSP::Step()
{
	if (Stopped)
		return;
	static const bool hw = [] { const char *e = std::getenv("STV_SCSP_DSP_HW"); return e && *e && *e != '0'; }();
	if (hw)
	{
		StepHW();
		return;
	}

	std::fill(std::begin(EFREG), std::end(EFREG), 0);

#if 0
	int dump=0;
	FILE *f=nullptr;
	if(dump)
		f=fopen("dsp.txt","wt");
#endif

	s32 ACC = 0;    //26 bit
	s32 MEMVAL = 0;
	s32 FRC_REG = 0;    //13 bit
	s32 Y_REG = 0;      //24 bit
	u32 ADRS_REG = 0;  //13 bit

	for (int step = 0; step < /*128*/LastStep; ++step)
	{
		u16 *const IPtr = MPRO + (step * 4);

		//if (!IPtr[0] && !IPtr[1] && !IPtr[2] && !IPtr[3])
			//break;

		u32 const TRA   = (IPtr[0] >>  8) & 0x7f;
		u32 const TWT   = (IPtr[0] >>  7) & 0x01;
		u32 const TWA   = (IPtr[0] >>  0) & 0x7f;

		u32 const XSEL  = (IPtr[1] >> 15) & 0x01;
		u32 const YSEL  = (IPtr[1] >> 13) & 0x03;
		u32 const IRA   = (IPtr[1] >>  6) & 0x3f;
		u32 const IWT   = (IPtr[1] >>  5) & 0x01;
		u32 const IWA   = (IPtr[1] >>  0) & 0x1f;

		u32 const TABLE = (IPtr[2] >> 15) & 0x01;
		u32 const MWT   = (IPtr[2] >> 14) & 0x01;
		u32 const MRD   = (IPtr[2] >> 13) & 0x01;
		u32 const EWT   = (IPtr[2] >> 12) & 0x01;
		u32 const EWA   = (IPtr[2] >>  8) & 0x0f;
		u32 const ADRL  = (IPtr[2] >>  7) & 0x01;
		u32 const FRCL  = (IPtr[2] >>  6) & 0x01;
		u32 const SHIFT = (IPtr[2] >>  4) & 0x03;
		u32 const YRL   = (IPtr[2] >>  3) & 0x01;
		u32 const NEGB  = (IPtr[2] >>  2) & 0x01;
		u32 const ZERO  = (IPtr[2] >>  1) & 0x01;
		u32 const BSEL  = (IPtr[2] >>  0) & 0x01;

		u32 const NOFL  = (IPtr[3] >> 15) & 0x01;  //????
		u32 const COEF  = (IPtr[3] >>  9) & 0x3f;

		u32 const MASA  = (IPtr[3] >>  2) & 0x1f;  //???
		u32 const ADREB = (IPtr[3] >>  1) & 0x01;
		u32 const NXADR = (IPtr[3] >>  0) & 0x01;

		//operations are done at 24 bit precision
#if 0
		if (MASA)
			int a=1;
		if (NOFL)
			int a=1;

		//int dump=0;

		if (f)
		{
#define DUMP(v) fprintf(f, " " #v ": %04X", v);
			fprintf(f, "%d: ", step);
			DUMP(ACC);
			DUMP(SHIFTED);
			DUMP(X);
			DUMP(Y);
			DUMP(B);
			DUMP(INPUTS);
			DUMP(MEMVAL);
			DUMP(FRC_REG);
			DUMP(Y_REG);
			DUMP(ADDR);
			DUMP(ADRS_REG);
			fprintf(f, "\n");
#undef DUMP
		}
#endif

		//INPUTS RW
		// colmns97 hits this
		//assert(IRA < 0x32);
		s32 INPUTS; // 24-bit
		if (IRA <= 0x1f)
			INPUTS = MEMS[IRA];
		else if (IRA <= 0x2F)
			INPUTS = MIXS[IRA - 0x20] << 4;  //MIXS is 20 bit
		else if (IRA <= 0x31)
			INPUTS = EXTS[IRA - 0x30] << 8;  //EXTS is 16 bit
		else
			return;

		INPUTS = util::sext(INPUTS, 24);

		if (IWT)
		{
			MEMS[IWA] = MEMVAL;  // MEMVAL was selected in previous MRD
			if (IRA == IWA)
				INPUTS = MEMVAL;
		}

		//Operand sel
		s32 B; // 26-bit
		if (!ZERO)
		{
			if (BSEL)
				B = ACC;
			else
				B = util::sext(TEMP[(TRA + DEC) & 0x7f], 24);
			if (NEGB)
				B = 0 - B;
		}
		else
			B = 0;

		s32 X; // 24-bit
		if (XSEL)
			X = INPUTS;
		else
			X = util::sext(TEMP[(TRA + DEC) & 0x7f], 24);

		s32 Y = 0;  //13 bit
		if (YSEL == 0)
			Y = FRC_REG;
		else if (YSEL == 1)
			Y = this->COEF[COEF] >> 3;   //COEF is 16 bits
		else if (YSEL == 2)
			Y = (Y_REG >> 11) & 0x1fff;
		else if (YSEL == 3)
			Y = (Y_REG >> 4) & 0x0fff;

		if (YRL)
			Y_REG = INPUTS;

		//Shifter
		s32 SHIFTED = 0;    //24 bit
		if (SHIFT == 0)
			SHIFTED = std::clamp<s32>(ACC, -0x00800000, 0x007fffff);
		else if (SHIFT == 1)
			SHIFTED = std::clamp<s32>(ACC * 2, -0x00800000, 0x007fffff);
		else if (SHIFT == 2)
			SHIFTED = util::sext(ACC * 2, 24);
		else if (SHIFT == 3)
			SHIFTED = util::sext(ACC, 24);

		//ACCUM
		Y = util::sext(Y, 13);

		s64 const v = (s64(X) * s64(Y)) >> 12;
		ACC = int(v + B);

		if (TWT)
			TEMP[(TWA + DEC) & 0x7f] = SHIFTED;

		if (FRCL)
		{
			if (SHIFT == 3)
				FRC_REG = SHIFTED & 0x0fff;
			else
				FRC_REG = (SHIFTED >> 11) & 0x1fff;
		}

		if (MRD || MWT)
		//if (0)
		{
			u32 ADDR = MADRS[MASA];
			if (!TABLE)
				ADDR += DEC;
			if (ADREB)
				ADDR += ADRS_REG & 0x0FFF;
			if (NXADR)
				ADDR++;
			if (!TABLE)
				ADDR &= RBL - 1;
			else
				ADDR &= 0xffff;
			ADDR += RBP << 12;
			ADDR <<= 1;
			if (MRD && (step & 1)) //memory only allowed on odd? DoA inserts NOPs on even
			{
				if (NOFL)
					MEMVAL = space->read_word(ADDR) << 8;
				else
					MEMVAL = UNPACK(space->read_word(ADDR));
			}
			if (MWT && (step & 1))
			{
				if (NOFL)
					space->write_word(ADDR, SHIFTED >> 8);
				else
					space->write_word(ADDR, PACK(SHIFTED));
			}
		}

		if (ADRL)
		{
			if (SHIFT == 3)
				ADRS_REG = (SHIFTED >> 12) & 0xfff;
			else
				ADRS_REG = INPUTS >> 16;
		}

		if (EWT)
			EFREG[EWA] += SHIFTED >> 8;
	}
	--DEC;
	std::fill(std::begin(MIXS), std::end(MIXS), 0);
	//if (f)
		//fclose(f);
}

void SCSPDSP::SetSample(s32 sample, int SEL, int MXL)
{
	//MIXS[SEL] += sample << (MXL + 1)/*7*/;
	MIXS[SEL] += sample;
	//if (MXL)
		//int a = 1;
}

void SCSPDSP::Start()
{
	Stopped = false;
	int i;
	for (i = 127; i >= 0; --i)
	{
		u16 const *const IPtr = MPRO + (i * 4);
		if (IPtr[0] || IPtr[1] || IPtr[2] || IPtr[3])
			break;
	}
	LastStep = i + 1;
}

// The DSP's step as the hardware is understood to run it (saturn-recomp's dsp_step, MIT: the notice at the top), where
// MAME's Step differs: NOFL is bit 8 of a step's last word (MAME's bit 15); any step can read or write sound RAM, the
// access done a step later (MAME's only on odd steps, a read at once); ACC, FRC, Y, ADRS and the last value read last
// from one sample to the next (MAME's start at 0 each sample); ADRS is signed, 12 bits (MAME's unsigned); EFREG keeps
// what was last written to it (MAME's starts at 0 each sample and is added to); IRA 0x32-0x3F leave INPUTS as it was
// (MAME's ends the sample's program there). The steps of 0s after the last one all do the same, and the first of them
// does the access the step before asked for, so it stands for them all.
void SCSPDSP::StepHW()
{
	auto sext = [](s32 v, int bits) { return s32(u32(v) << (32 - bits)) >> (32 - bits); };
	hw_regs &c = HW;
	auto access = [&] {   // the read or write the step before asked for (a word past sound RAM's 512 KB: 0, lost)
		const u32 at = c.addr << 1;
		if (c.reading)
		{
			const u16 w = at < 0x80000 ? space->read_word(at) : 0;
			c.read = c.reading == 2 ? s32(s16(w)) << 8 : UNPACK(w);
			c.reading = 0;
		}
		else if (c.writing)
		{
			if (at < 0x80000) space->write_word(at, c.value);
			c.writing = false;
		}
	};
	const int steps = std::min(LastStep + 1, 128);
	for (int step = 0; step < steps; ++step)
	{
		u16 const *const ip = MPRO + step * 4;
		u32 const TRA = ip[0] >> 8 & 0x7f, TWT = ip[0] >> 7 & 1, TWA = ip[0] & 0x7f;
		u32 const XSEL = ip[1] >> 15 & 1, YSEL = ip[1] >> 13 & 3, IRA = ip[1] >> 6 & 0x3f, IWT = ip[1] >> 5 & 1, IWA = ip[1] & 0x1f;
		u32 const TABLE = ip[2] >> 15 & 1, MWT = ip[2] >> 14 & 1, MRD = ip[2] >> 13 & 1, EWT = ip[2] >> 12 & 1, EWA = ip[2] >> 8 & 0xf;
		u32 const ADRL = ip[2] >> 7 & 1, FRCL = ip[2] >> 6 & 1, SHIFT = ip[2] >> 4 & 3, YRL = ip[2] >> 3 & 1;
		u32 const NEGB = ip[2] >> 2 & 1, ZERO = ip[2] >> 1 & 1, BSEL = ip[2] & 1;
		u32 const NOFL = ip[3] >> 8 & 1, COEFI = ip[3] >> 9 & 0x3f, MASA = ip[3] >> 2 & 0x1f, ADREB = ip[3] >> 1 & 1, NXADR = ip[3] & 1;

		if (IRA <= 0x1f) c.inputs = sext(MEMS[IRA], 24);
		else if (IRA <= 0x2f) c.inputs = sext(MIXS[IRA - 0x20] << 4, 24);
		else if (IRA <= 0x31) c.inputs = sext(EXTS[IRA - 0x30] << 8, 24);
		const s32 in = c.inputs, acc = c.acc;
		s32 b = 0;
		if (!ZERO)
		{
			b = BSEL ? acc : sext(TEMP[(TRA + DEC) & 0x7f], 24);
			if (NEGB) b = -b;
		}
		const s32 x = XSEL ? in : sext(TEMP[(TRA + DEC) & 0x7f], 24);
		const s32 y = YSEL == 0 ? c.frc : YSEL == 1 ? COEF[COEFI] >> 3 : YSEL == 2 ? (c.yreg >> 11) & 0x1fff : (c.yreg >> 4) & 0x0fff;
		if (YRL) c.yreg = in;
		const s32 shifted = SHIFT == 0 ? std::clamp<s32>(acc, -0x800000, 0x7fffff)
		                  : SHIFT == 1 ? std::clamp<s32>(acc * 2, -0x800000, 0x7fffff)
		                  : SHIFT == 2 ? sext(acc * 2, 24) : sext(acc, 24);
		c.acc = sext(s32((s64(x) * s64(sext(y, 13))) >> 12) + b, 26);
		if (TWT) TEMP[(TWA + DEC) & 0x7f] = shifted;
		if (FRCL) c.frc = SHIFT == 3 ? shifted & 0x0fff : (shifted >> 11) & 0x1fff;
		if (EWT) EFREG[EWA] = s16(shifted >> 8);
		if (IWT) MEMS[IWA] = c.read;
		access();
		u32 addr = (u32(MADRS[MASA]) + NXADR + (ADREB ? u32(sext(s32(c.adrs), 12)) : 0)) & 0xffff;
		if (!TABLE) addr = (addr + DEC) & (RBL - 1);
		c.addr = (addr + (RBP << 12)) & 0x7ffff;   // (every step's, so a write left waiting goes to the next one's)
		if (MRD) c.reading = NOFL ? 2 : 1;
		if (MWT) { c.writing = true; c.value = NOFL ? u16(shifted >> 8) : PACK(shifted); }
		if (ADRL) c.adrs = SHIFT == 3 ? (shifted >> 12) & 0xfff : u32(in >> 16) & 0xfff;
	}
	--DEC;
	std::fill(std::begin(MIXS), std::end(MIXS), 0);
}
