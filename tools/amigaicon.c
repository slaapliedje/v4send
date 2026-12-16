#include "amigaicon.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint8_t *b; size_t n, cap; int bad; } Buf;

static void put(Buf *o, const void *p, size_t n)
{
	if (o->n + n > o->cap) {
		size_t c = o->cap ? o->cap * 2 : 4096;
		uint8_t *q;
		while (c < o->n + n) c *= 2;
		if (!(q = realloc(o->b, c))) { o->bad = 1; return; }
		o->b = q; o->cap = c;
	}
	memcpy(o->b + o->n, p, n); o->n += n;
}
static void u8(Buf *o, unsigned v) { uint8_t b = (uint8_t)v; put(o, &b, 1); }
static void u16(Buf *o, unsigned v) { u8(o, v >> 8); u8(o, v); }
static void u32(Buf *o, unsigned long v) { u16(o, (unsigned)(v >> 16) & 0xffff); u16(o, (unsigned)v & 0xffff); }
static void set32(Buf *o, size_t at, unsigned long v) { o->b[at] = (uint8_t)(v >> 24); o->b[at + 1] = (uint8_t)(v >> 16); o->b[at + 2] = (uint8_t)(v >> 8); o->b[at + 3] = (uint8_t)v; }

/* Bits, most significant first, for the colour icon's run-length code. */
typedef struct { Buf *o; unsigned acc; int nbits; size_t count; } Bits;
static void bits(Bits *s, unsigned v, int n)
{
	while (n--) {
		s->acc = s->acc << 1 | ((v >> n) & 1);
		if (++s->nbits == 8) { u8(s->o, s->acc & 0xff); s->acc = 0; s->nbits = 0; s->count++; }
	}
}
static void bitsEnd(Bits *s) { if (s->nbits) { bits(s, 0, 8 - s->nbits); } }

/* The run-length code of OS 3.5 icons: a control byte (0-127: that many + 1 values follow;
 * 129-255: the next value 257 - it times), each value `depth` bits, all in one stream of bits. */
static size_t rle(Buf *o, const uint8_t *v, size_t n, int depth)
{
	Bits s = { o, 0, 0, 0 };
	size_t i = 0;
	while (i < n) {
		size_t run = 1, lit;
		while (i + run < n && run < 128 && v[i + run] == v[i]) run++;
		if (run >= 2) { bits(&s, 257 - (unsigned)run, 8); bits(&s, v[i], depth); i += run; continue; }
		lit = 1;                                        /* values up to the next run of 3 */
		while (i + lit < n && lit < 128 && !(i + lit + 2 < n && v[i + lit] == v[i + lit + 1] && v[i + lit] == v[i + lit + 2])) lit++;
		bits(&s, (unsigned)(lit - 1), 8);
		while (lit--) bits(&s, v[i++], depth);
	}
	bitsEnd(&s);
	return s.count;
}

int amigaIconWrite(const char *path, int type, const uint8_t *px, int w, int h, const uint8_t *rgb, const uint8_t *rgbSel, int colours, long stack)
{
	return amigaIconWriteTypes(path, type, px, w, h, rgb, rgbSel, colours, stack, NULL);
}

int amigaIconWriteTypes(const char *path, int type, const uint8_t *px, int w, int h, const uint8_t *rgb, const uint8_t *rgbSel, int colours, long stack, const char *const *toolTypes)
{
	Buf o = { NULL, 0, 0, 0 };
	FILE *f;
	int x, y, p, depth, rowBytes = (w + 15) / 16 * 2;
	size_t form, imag, at;
	if (w < 1 || h < 1 || w > 256 || h > 256 || colours < 2 || colours > 256) return -1;
	/* struct DiskObject */
	u16(&o, 0xE310); u16(&o, 1);                         /* magic, version */
	u32(&o, 0); u16(&o, 0); u16(&o, 0); u16(&o, (unsigned)w); u16(&o, (unsigned)h + 1);   /* its gadget: next, left, top, width, height */
	u16(&o, 0x0004); u16(&o, 0x0003); u16(&o, 0x0001);   /* flags: an image; activation; a boolean gadget */
	u32(&o, 1); u32(&o, 0); u32(&o, 0); u32(&o, 0); u32(&o, 0); u16(&o, 0);   /* render (an image follows), select, text, exclude, special, id */
	u32(&o, 1);                                          /* user data: revision 1 (OS 2 and on) */
	u8(&o, (unsigned)type); u8(&o, 0);
	u32(&o, 0); u32(&o, toolTypes && toolTypes[0] ? 1 : 0);   /* no default tool; tool types after the image, if any */
	u32(&o, 0x80000000UL); u32(&o, 0x80000000UL);        /* no place: the Workbench puts it */
	u32(&o, type == AMIGAICON_DRAWER ? 1 : 0); u32(&o, 0);   /* drawer data follows; tool window */
	u32(&o, (unsigned long)(type == AMIGAICON_TOOL ? stack : 0));
	if (type == AMIGAICON_DRAWER) {                      /* struct DrawerData: its window (a NewWindow) and scroll */
		u16(&o, 50); u16(&o, 50); u16(&o, 400); u16(&o, 100); u8(&o, 0xff); u8(&o, 0xff);
		u32(&o, 0); u32(&o, 0x0240027fUL); u32(&o, 0); u32(&o, 0); u32(&o, 0); u32(&o, 0); u32(&o, 0);
		u16(&o, 90); u16(&o, 40); u16(&o, 0xffff); u16(&o, 0xffff); u16(&o, 1);
		u32(&o, 0); u32(&o, 0);
	}
	/* struct Image: two planes in the Workbench's first four colours (grey, black, white, blue) */
	u16(&o, 0); u16(&o, 0); u16(&o, (unsigned)w); u16(&o, (unsigned)h); u16(&o, 2); u32(&o, 1); u8(&o, 3); u8(&o, 0); u32(&o, 0);
	for (p = 0; p < 2; p++)
		for (y = 0; y < h; y++)
			for (x = 0; x < rowBytes * 8; x += 8) {
				unsigned b = 0; int k;
				for (k = 0; k < 8; k++) {
					int c = 0, xx = x + k;
					if (xx < w && px[y * w + xx]) {
						const uint8_t *q = rgb + 3 * px[y * w + xx];
						int l = (q[0] * 3 + q[1] * 6 + q[2]) / 10;
						c = q[2] > q[0] + 40 && q[2] > q[1] + 40 ? 3 : l < 96 ? 1 : l > 170 ? 2 : (l < 133 ? 1 : 2);
					}
					b = b << 1 | ((unsigned)c >> p & 1);
				}
				u8(&o, b);
			}
	if (toolTypes && toolTypes[0]) {                     /* the tool types: 4 x (count + 1), then each as length (with its 0) and text */
		int n;
		for (n = 0; toolTypes[n]; n++) {}
		u32(&o, (unsigned long)(n + 1) * 4);
		for (p = 0; p < n; p++) { size_t k = strlen(toolTypes[p]) + 1; u32(&o, (unsigned long)k); put(&o, toolTypes[p], k); }
	}
	if (type == AMIGAICON_DRAWER) { u32(&o, 0); u16(&o, 0); }   /* struct DrawerData2 (revision 1): flags, view mode */
	/* FORM ICON: FACE, IMAG */
	for (depth = 1; (1 << depth) < colours; depth++) {}
	form = o.n; put(&o, "FORM", 4); u32(&o, 0); put(&o, "ICON", 4);
	put(&o, "FACE", 4); u32(&o, 6);
	u8(&o, (unsigned)w - 1); u8(&o, (unsigned)h - 1); u8(&o, 1); u8(&o, 0x11); u16(&o, (unsigned)colours * 3 - 1);   /* frameless, square pixels */
	for (p = 0; p < (rgbSel ? 2 : 1); p++) {           /* the image, then the selected one with its own colours */
		imag = o.n; put(&o, "IMAG", 4); u32(&o, 0);
		u8(&o, 0); u8(&o, (unsigned)colours - 1); u8(&o, 3); u8(&o, 1); u8(&o, 0); u8(&o, (unsigned)depth);   /* clear 0; colours; clear + palette; run-length; palette plain; bits */
		at = o.n; u16(&o, 0); u16(&o, (unsigned)colours * 3 - 1);
		{
			size_t n = rle(&o, px, (size_t)w * (size_t)h, depth);
			if (n < 1 || n > 65536) { free(o.b); return -1; }
			o.b[at] = (uint8_t)((n - 1) >> 8); o.b[at + 1] = (uint8_t)(n - 1);
		}
		put(&o, p ? rgbSel : rgb, (size_t)colours * 3);
		set32(&o, imag + 4, (unsigned long)(o.n - imag - 8));
		if ((o.n - imag) & 1) u8(&o, 0);
	}
	set32(&o, form + 4, (unsigned long)(o.n - form - 8));
	if (o.bad || !(f = fopen(path, "wb"))) { free(o.b); return -1; }
	if (fwrite(o.b, 1, o.n, f) != o.n) { fclose(f); free(o.b); return -1; }
	free(o.b);
	return fclose(f) ? -1 : 0;
}
