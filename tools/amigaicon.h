/* (From RTSigh's src/amigaicon.c, with tool types added.)
 * An Amiga icon (.info) from a picture: a classic icon (struct DiskObject with a 4-colour,
 * 2-plane image, for systems without colour icons) followed by an OS 3.5 colour icon (IFF FORM
 * ICON: FACE, then IMAG with the picture run-length coded and its palette). Written byte by byte,
 * big-endian, on any machine. */
#ifndef AMIGAICON_H
#define AMIGAICON_H
#include <stdint.h>

enum { AMIGAICON_DRAWER = 2, AMIGAICON_TOOL = 3 };

/* px: w x h palette indices, 0 clear; rgb: 3 bytes for each of `colours` entries (entry 0
 * unused). rgbSel: the colours of a second, selected image of the same pixels (NULL: none, the
 * Workbench darkens the first). stack: a tool's stack size. 0 on success. */
int amigaIconWrite(const char *path, int type, const uint8_t *px, int w, int h, const uint8_t *rgb, const uint8_t *rgbSel, int colours, long stack);
/* The same with tool types for a tool: NULL-ended strings ("DEST=Games:X", "(KEEP)"), NULL none. */
int amigaIconWriteTypes(const char *path, int type, const uint8_t *px, int w, int h, const uint8_t *rgb, const uint8_t *rgbSel, int colours, long stack, const char *const *toolTypes);
#endif
