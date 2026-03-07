#include <stdint.h>
#include <stdio.h>
#include "dat.h"
#include "fns.h"

extern uint8_t *pic;

uint8_t vdpcode, vdpstat = 0;
uint16_t vdpaddr;
uint8_t vdpbuf;
int vdpx = 0, vdpyy, frame, intla;
int first = 1;
uint16_t hctr;
static int xmax, xdisp;
enum { ymax = 262 };
int vdpy = ymax-1;
static uint8_t scrollx;
static int scrolly;

static void
irqupdate(void)
{
	z80irq = 0;
	if((irq & INTHOR) != 0 && (reg[MODE1] & IE1) != 0)
		z80irq = 1;
	if((irq & INTVBL) != 0 && (reg[MODE2] & IE0) != 0)
		z80irq = 1;
}

void
vdpmode(void)
{
	xmax = 320;
	xdisp = 256;
	hctr = reg[HORCTR];
}

static void
pixeldraw(int x, int y, uint32_t v)
{
	((uint32_t *)pic)[x + y * 320] = v;
}

static void
planes(void)
{
	int ext224 = ((reg[MODE1] & 0x06) == 0x06) && ((reg[MODE2] & 0x18) == 0x10);
	uint16_t screenmap = (reg[PANT] & (ext224 ? 0x0c : 0x0e)) << 10;
	if(ext224)
		screenmap |= 0x700;

	if((reg[MODE1] & 1 << 5) && vdpx < 8){
		int c = (reg[BGCOL] & 0x0f) + 16;
		pixeldraw(vdpx, vdpy, cramc[c]);
		return;
	}

	int y = vdpy;
	if(!((reg[MODE1] & 1 << 7) && vdpx >= 192))
		y += scrolly;
	if(ext224)
		y &= 0xff;
	else if(y >= 224)
		y -= 224;
	int ty = y >> 3;
	int tyoff = y & 7;

	uint8_t hscr = ((reg[MODE1] & 1 << 6) && vdpy < 16) ? 0 : scrollx;
	uint8_t x = vdpx - hscr;
	int tx = x >> 3;
	int txoff = x & 7;

	uint16_t taddr = screenmap + (((ty << 5) + tx) << 1);
	uint16_t tidx = vram[taddr];
	uint8_t info = vram[taddr + 1];

	if ((info & 1) != 0)
		tidx = (tidx | 0x100) & 0x1ff;

	uint8_t hflip = (info & 1 << 1) != 0;
	uint8_t vflip = (info & 1 << 2) != 0;
	uint8_t paloff = (info & 1 << 3) != 0 ? 16 : 0;

	int data = (tidx << 5) + ((vflip ? 7 - tyoff : tyoff) << 2);
	int xx = hflip ? txoff : 7 - txoff;

	int c = ((vram[data] >> xx) & 1) +
			(((vram[data + 1] >> xx) & 1) << 1) +
			(((vram[data + 2] >> xx) & 1) << 2) +
			(((vram[data + 3] >> xx) & 1) << 3);

	pixeldraw(vdpx, vdpy, cramc[c + paloff]);
}

int sprlst[64] = {-1};

static void
spritesinit(void)
{
	uint16_t t1 = (reg[SPRTAB] << 7 & 0x3f00);
	uint16_t t2 = t1 + 0x80;
	int disph = ((reg[MODE1] & 0x06) == 0x06) && ((reg[MODE2] & 0x18) == 0x10) ? 224 : 192;

	int bufidx = 0;
	for(int i = bufidx; i < 8; i++)
		sprlst[i] = -1;

	for(int i = 0; i < 64; i++){
		int spridx = t1 + i;

		if(vram[spridx] == 0xd0)
			break;

		int y = vram[spridx] + 1;
		int h = (reg[MODE2] & 1 << 1) != 0 ? 16 : 8;

		if(vdpy >= y && vdpy < y+h && y > 1){
			if(bufidx >= 8){
				if(vdpy < disph)
					vdpstat |= STATOVR;
				break;
			}

			sprlst[bufidx] = i;
			bufidx++;
		}
	}
}

static void
sprites(void)
{
	uint16_t t1 = (reg[SPRTAB] << 7 & 0x3f00);
	uint16_t t2 = t1 + 0x80;
	uint16_t t3 = (reg[SPRADDR] << 11) & 0x2000;

	for(int i = 7; i >= 0; i--){
		if(sprlst[i] < 0) continue;

		int spr = sprlst[i];
		int spridx = t1 + spr;
		int y = vram[spridx] + 1;
		uint16_t info = t2 + (spr << 1);
		int x = vram[info];
		int h = (reg[MODE2] & 1 << 1) != 0 ? 16 : 8;

		int t = vram[info + 1];
		t &= (reg[MODE2] & 1 << 1) != 0 ? 0xfe : 0xff;
		int taddr = t3 + (t << 5) +  ((vdpy - y) << 2);

		for(int xx = 0; xx < 8; xx++){
			int c = ((vram[taddr] >> (7 - xx)) & 0x01) +
					(((vram[taddr + 1] >> (7 - xx)) & 0x01) << 1) +
					(((vram[taddr + 2] >> (7 - xx)) & 0x01) << 2) +
					(((vram[taddr + 3] >> (7 - xx)) & 0x01) << 3);

			if(c > 0) pixeldraw(x+xx, vdpy, cramc[c + 16]);
		}
	}
}

void
vdpctrl(uint8_t v)
{
	// printf("	vdp write to control port %x\n", v);

	if(first){
		// printf("first\n");
		first = 0;
		vdpaddr = (vdpaddr & 0xff00) | v;
		return;
	}

	vdpcode = (v >> 6) & 0x03;
	vdpaddr = (vdpaddr & 0x00ff) | ((v & 0x3f) << 8);

	// printf("vdp code and address %x %x\n", vdpcode, vdpaddr);
	first = 1;

	switch(vdpcode){
		case 0:
			vdpbuf = vram[vdpaddr];
			vdpaddr++;
			vdpaddr &= 0x3fff;
			break;
		case 2:
			reg[v & 0x0f] = (vdpaddr & 0x00ff);
			if((v & 0x0f) == MODE1 && (reg[MODE1] & IE1) == 0)
				irq &= ~INTHOR;
			if((v & 0x0f) == MODE2 && (reg[MODE2] & IE0) == 0)
				irq &= ~INTVBL;
			irqupdate();
			break;
	}
}

void
vdpdata(uint8_t v)
{
	// printf("	vdp (code: %x) write to data port %x\n", vdpcode, v);
	first = 1;
	vdpbuf = v;
	switch(vdpcode){
		case 0: case 1: case 2:
			vram[vdpaddr] = v;
			// printf("vramwrite %x %x\n", vdpaddr, v);
		break;
		case 3: cramwrite(vdpaddr, v); break;
	}
	vdpaddr++;
	vdpaddr &= 0x3fff;
}

uint8_t
vdpdataport(void)
{
	uint8_t v = vdpbuf;
	vdpbuf = vram[vdpaddr];
	vdpaddr++;
	vdpaddr &= 0x3fff;
	// printf("    vdp read from data port %x\n", v);
	first = 1;
	return v;
}

uint8_t
vdpstatus(void)
{
	uint8_t v = vdpstat | 0x1f;
	vdpstat = 0;
	irq = 0;
	irqupdate();
	// printf("    vdp read status flags %x\n", v);
	first = 1;
	return v;
}

uint8_t
vdphcounter(void)
{
	// printf("    vdp read hcounter %x\n", vdpx);
	return vdpx;
}

uint8_t
vdpvcounter(void)
{
	int disph = ((reg[MODE1] & 0x06) == 0x06) && ((reg[MODE2] & 0x18) == 0x10) ? 224 : 192;
	int wrap = disph == 224 ? 0xea : 0xda;

	// printf("    vdp read hcounter %y\n", vdpy);
	if (vdpy > wrap)
		return vdpy - 0x06;
	return vdpy;
}

void
vdpstep(void)
{
	int disph = ((reg[MODE1] & 0x06) == 0x06) && ((reg[MODE2] & 0x18) == 0x10) ? 224 : 192;

	if(vdpx == 0)
		spritesinit();
	if(vdpx == 0){
		scrollx = reg[HORSCR];
		if(vdpy == 0)
			scrolly = reg[VERSCR];
	}

	if(vdpx < xdisp && vdpy < disph){
		planes();
		if(vdpx == xdisp - 1) sprites();
	}
	if(++vdpx >= xmax){
		vdpx = 0;
		if(++vdpy >= ymax){
			vdpy = 0;
			scrolly = reg[VERSCR];
			flush();
		}
		if(intla)
			vdpyy = vdpy << 1 | frame;
		if(vdpy <= disph){
			if(hctr-- == 0){
				irq |= INTHOR;
				irqupdate();
				hctr = reg[HORCTR];
			}
		}else
			hctr = reg[HORCTR];
		if(vdpy == disph + 1){
			vdpstat |= STATINT;
			frame ^= 1;
			irq |= INTVBL;
			irqupdate();
		}
		}
	}
