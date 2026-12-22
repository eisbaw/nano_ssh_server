/*
 * plat.c - stand-ins for the three platform functions, so that the image
 * links.  Not a network stack: only the sizes of the images matter.
 */
#include <stdint.h>

volatile uint8_t sink;

int net_read(uint8_t *b, unsigned n)
{
	(void)n;
	*b = sink;
	return 1;
}

int net_write(const uint8_t *b, unsigned n)
{
	sink = *b;
	return (int)n;
}

void rng_bytes(uint8_t *b, unsigned n)
{
	while (n--)
		*b++ = sink;
}
