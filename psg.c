#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "dat.h"

#define NOISE_TAPPED 0x9

static const short vol_table[16] = {
	8191, 6507, 5168, 4105, 3261, 2590, 2057,
	1642, 1298, 1031, 819, 650, 516, 410, 326, 0
};

static double cyclespersample;
static double cycles;
static uint16_t freqreg[4];
static uint16_t countreg[4];
static uint8_t attn[4];
static bool flipflop[4];
static uint16_t noise;
static bool noiseout;
static bool noiseflip;
static uint8_t curr_reg;
static uint8_t curr_type;
static double hpf_in;
static double hpf_out;

static void
psgreset(void)
{
	memset(freqreg, 0, sizeof(freqreg));
	memset(countreg, 0, sizeof(countreg));
	memset(attn, 0x0f, sizeof(attn));
	memset(flipflop, 0, sizeof(flipflop));
	noise = 0x8000;
	noiseout = false;
	noiseflip = false;
	curr_reg = 0;
	curr_type = 0;
	hpf_in = 0;
	hpf_out = 0;
}

void
psginit(const uint16_t rate, const int clockspd)
{
	cyclespersample = (double)clockspd / (double)PSGDIV/ (double)rate;
	cycles = cyclespersample;
	psgreset();
}

void
psgwrite(const uint8_t data)
{
	bool first = data & 128;
	if(first){
		curr_reg = (data >> 5) & 3;
		curr_type = (data >> 4) & 1;
	}

	if(curr_type){
		attn[curr_reg] = data & 0x0F;
	}else if(curr_reg == 3){
		freqreg[3] = data & 7;
		noise = 0x8000;
	}else{
		if(first)
			freqreg[curr_reg] = (freqreg[curr_reg] & 0x3F0) | (data & 0x0F);
		else
			freqreg[curr_reg] = (freqreg[curr_reg] & 0x0F) | ((data & 0x3F) << 4);
	}
}

static inline uint16_t
parity(uint16_t v)
{
	v ^= v >> 8;
	v ^= v >> 4;
	v ^= v >> 2;
	v ^= v >> 1;
	v &= 1;
	return v;
}

static inline int16_t
vol(uint8_t chn)
{
	if(chn < 3 && freqreg[chn] <= 8)
		return vol_table[attn[chn]] / 2;
	bool on = chn == 3 ? noiseout : flipflop[chn];
	return on ? vol_table[attn[chn]] : 0;
}

static inline void
toneclock(uint8_t chn)
{
	if(countreg[chn] == 0 || --countreg[chn] == 0){
		countreg[chn] = freqreg[chn];
		flipflop[chn] = !flipflop[chn];
	}
}

static inline void
noiseclock(void)
{
	uint8_t nf = freqreg[3] & 3;
	uint8_t fb = (freqreg[3] >> 2) & 1;

	if(countreg[3] == 0 || --countreg[3] == 0){
		countreg[3] = nf == 3 ? freqreg[2] : (0x10 << nf);
		noiseflip = !noiseflip;
		if(noiseflip){
			noiseout = noise & 1;
			noise = (noise >> 1) | ((fb ? parity(noise & NOISE_TAPPED) : noise & 1) << 15);
		}
	}
}

int16_t
psgstep(void)
{
	int sample = 0;
	int steps = 0;

	while(cycles > 0){
		toneclock(0);
		toneclock(1);
		toneclock(2);
		noiseclock();
		sample += vol(0) + vol(1) + vol(2) + vol(3);
		steps++;
		cycles--;
	}

	cycles += cyclespersample;

	if(steps == 0)
		sample = vol(0) + vol(1) + vol(2) + vol(3);
	else
		sample /= steps;

	hpf_out = 0.997159 * (hpf_out + sample - hpf_in);
	hpf_in = sample;
	if(hpf_out > 32767) return 32767;
	if(hpf_out < -32768) return -32768;
	return hpf_out;
}
