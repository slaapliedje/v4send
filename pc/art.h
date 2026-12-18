/* A picture of the game for v4recv's window: the manifest's own, or the cover the store already
 * keeps on this computer. Nothing is downloaded. */
#ifndef ART_H
#define ART_H
#include "find.h"
/* RGB that fits in maxW x maxH (from malloc), or NULL when there is none it can read. */
unsigned char *artFor(const Manifest *m, const char *workDir, int maxW, int maxH, int *w, int *h, char *from, int fn);
#endif
