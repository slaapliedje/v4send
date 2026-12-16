/* CRC-32 (the zip/PNG one, polynomial 0xEDB88320), eight bytes a step from eight tables ("slicing
 * by 8"). The bytes are put together one by one, so it is the same on a big-endian 68080 and a PC;
 * it was a byte a step before, 6 MB/s on the V4, and the receiver checks every byte it gets. */
#include "crc32.h"

static uint32_t t[8][256];

static void tables(void)
{
	uint32_t i, k, c;
	for (i = 0; i < 256; i++) { for (c = i, k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; t[0][i] = c; }
	for (i = 0; i < 256; i++) for (k = 1; k < 8; k++) t[k][i] = (t[k - 1][i] >> 8) ^ t[0][t[k - 1][i] & 255];
}

uint32_t crc32Add(uint32_t crc, const void *p, unsigned long n)
{
	static int ready;
	const unsigned char *b = p;
	if (!ready) { tables(); ready = 1; }
	crc = ~crc;
	while (n >= 8) {
		uint32_t a = crc ^ ((uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24);
		crc = t[7][a & 255] ^ t[6][(a >> 8) & 255] ^ t[5][(a >> 16) & 255] ^ t[4][a >> 24]
		    ^ t[3][b[4]] ^ t[2][b[5]] ^ t[1][b[6]] ^ t[0][b[7]];
		b += 8; n -= 8;
	}
	while (n--) crc = t[0][(crc ^ *b++) & 255] ^ (crc >> 8);
	return ~crc;
}
