// license:BSD-3-Clause
// copyright-holders:ElSemi, R. Belmont
#ifndef MAME_SOUND_SCSPDSP_H
#define MAME_SOUND_SCSPDSP_H

#pragma once

//the DSP Context
struct SCSPDSP
{
//Config
	address_space *space;
	u32 RBP; //Ring buf pointer
	u32 RBL; //Delay ram (Ring buffer) size in words

//context

	s16 COEF[64];     //16 bit signed
	u16 MADRS[32];   //offsets (in words), 16 bit
	u16 MPRO[128*4]; //128 steps 64 bit
	s32 TEMP[128];    //TEMP regs,24 bit signed
	s32 MEMS[32]; //MEMS regs,24 bit signed
	u32 DEC;

//input
	s32 MIXS[16]; //MIXS, 24 bit signed
	s16 EXTS[2];  //External inputs (CDDA)    16 bit signed

//output
	s16 EFREG[16];    //EFREG, 16 bit signed

	bool Stopped;
	int LastStep;

	// Not MAME's: the step as the hardware is understood to run it (StepHW, in scspdsp.cpp: saturn-recomp's, MIT),
	// on with STV_SCSP_DSP_HW=1. Its registers, which last from one step to the next and from sample to sample
	struct hw_regs {
		s32 acc, frc, yreg;   // acc: the shifter's input, 26 bits
		u32 adrs;
		s32 inputs;           // (IRA 0x32-0x3F leave it as it was)
		s32 read;             // the last value read from sound RAM, for IWT
		u32 addr;             // the word of sound RAM the step before asked for
		u8 reading;           // 1: a float to unpack, 2: NOFL
		bool writing;
		u16 value;
	} HW;

	void Init();
	void SetSample(s32 sample, s32 SEL, s32 MXL);
	void Step();
	void StepHW();
	void Start();
};

#endif // MAME_SOUND_SCSPDSP_H
