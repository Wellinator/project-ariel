#include "utility.h"
#include <limits.h>

int Max(int a, int b) { return a > b ? a : b; }
int Min(int a, int b) { return a > b ? b : a; }

unsigned int BitReverse32(unsigned int value, int bitCount)
{
	value = ((value & 0xaaaaaaaa) >> 1) | ((value & 0x55555555) << 1);
	value = ((value & 0xcccccccc) >> 2) | ((value & 0x33333333) << 2);
	value = ((value & 0xf0f0f0f0) >> 4) | ((value & 0x0f0f0f0f) << 4);
	value = ((value & 0xff00ff00) >> 8) | ((value & 0x00ff00ff) << 8);
	value = (value >> 16) | (value << 16);
	/* Ariel guard 5 (2026-12-08): a count of 0 (GenerateShuffleTable(0)) shifted by 32, which C
	   leaves undefined; 0 bits reversed are 0. */
#if ATRAC9_GUARD_MUTATION != 5
	if (bitCount <= 0)
	{
		return 0;
	}
#endif
	return value >> (32 - bitCount);
}

int SignExtend32(int value, int bits)
{
	/* Ariel guard 6 (2026-12-22): upstream moved the field to the top of a signed int and back, and a left
	   shift that overflows a signed int is undefined in C. Here nothing is shifted but the sign bit's own
	   weight: the field's low bits, the sign bit flipped, less its weight (S. E. Anderson, "Bit Twiddling
	   Hacks", public domain: sign extension from a variable width). bits is 1 to 32: the callers pass
	   2 to 7 (a codebook's ValueBits) and 2 to 16 (a precision, at most 15, plus 1). */
	const unsigned int sign = 1u << (bits - 1);
	const unsigned int field = (unsigned int)value & (sign | (sign - 1));
#if ATRAC9_GUARD_MUTATION == 6
	return (int)field;
#else
	return (int)((field ^ sign) - sign);
#endif
}

short Clamp16(int value)
{
	if (value > SHRT_MAX)
		return SHRT_MAX;
	if (value < SHRT_MIN)
		return SHRT_MIN;
	return (short)value;
}

int Round(double x)
{
	x += 0.5;
	return (int)x - (x < (int)x);
}
