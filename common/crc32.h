#ifndef CRC32_H
#define CRC32_H
#include <stdint.h>
uint32_t crc32Add(uint32_t crc, const void *p, unsigned long n);   /* start with 0 */
#endif
