/* Reading pictures without any library: baseline JPEG (what the stores' covers are), PNG (a
 * port's own logo) and PPM (what a converter script writes most easily). Progressive JPEGs and
 * interlaced PNGs are not read: the caller goes on to the next picture it knows of, or none. */
#include "image.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char *slurp(const char *file, long *n)
{
	FILE *f = fopen(file, "rb");
	unsigned char *d = NULL;
	long size;
	if (!f) return NULL;
	if (!fseek(f, 0, SEEK_END) && (size = ftell(f)) > 0 && size < 64L * 1024 * 1024 && !fseek(f, 0, SEEK_SET) && (d = malloc((size_t)size))) {
		if (fread(d, 1, (size_t)size, f) != (size_t)size) { free(d); d = NULL; }
		*n = size;
	}
	fclose(f);
	return d;
}

/* ---- JPEG, baseline (SOF0/SOF1, Huffman, 8 bits, 1 or 3 components) ---- */
typedef struct { unsigned char count[17], sym[256]; } Huff;
typedef struct {
	const unsigned char *p, *end;
	unsigned buf; int bits, marker;
	Huff dc[4], ac[4];
	int q[4][64];
	struct { int h, v, tq, td, ta, pred, pw, ph; unsigned char *plane; } c[3];
	int nc, w, h, restart;
} Jpeg;
static const unsigned char zigzag[64] = { 0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63 };

static int jbit(Jpeg *j)
{
	if (!j->bits) {
		unsigned b = 0;
		if (!j->marker && j->p < j->end) {
			b = *j->p++;
			if (b == 0xFF) { if (j->p < j->end && *j->p == 0) j->p++; else { j->p--; b = 0; j->marker = 1; } }
		}
		j->buf = b; j->bits = 8;
	}
	return (int)(j->buf >> --j->bits) & 1;
}
static int jreceive(Jpeg *j, int n) { int v = 0; while (n-- > 0) v = v << 1 | jbit(j); return v; }
static int jextend(int v, int n) { return n && v < 1 << (n - 1) ? v - (1 << n) + 1 : v; }
static int jdecode(Jpeg *j, const Huff *h)
{
	int code = 0, first = 0, index = 0, len;
	for (len = 1; len <= 16; len++) {
		code |= jbit(j);
		if (code - first < h->count[len]) return h->sym[index + code - first];
		index += h->count[len]; first = (first + h->count[len]) << 1; code <<= 1;
	}
	return -1;
}

static float idctCos[8][8];
static void idct(const int *in, unsigned char *out, int stride)
{
	float t[64];
	int x, y, u;
	for (y = 0; y < 8; y++)                             /* rows */
		for (x = 0; x < 8; x++) { float s = 0; for (u = 0; u < 8; u++) s += in[y * 8 + u] * idctCos[x][u]; t[y * 8 + x] = s; }
	for (x = 0; x < 8; x++)                             /* columns */
		for (y = 0; y < 8; y++) {
			float s = 0; int v;
			for (u = 0; u < 8; u++) s += t[u * 8 + x] * idctCos[y][u];
			v = (int)floorf(s + 128.5f);
			out[y * stride + x] = (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v);
		}
}

static int jblock(Jpeg *j, int ci, unsigned char *out, int stride)
{
	int coef[64] = { 0 }, k, t;
	const int *q = j->q[j->c[ci].tq];
	if ((t = jdecode(j, &j->dc[j->c[ci].td])) < 0 || t > 11) return -1;
	j->c[ci].pred += jextend(jreceive(j, t), t);
	coef[0] = j->c[ci].pred * q[0];
	for (k = 1; k < 64; k++) {
		int rs = jdecode(j, &j->ac[j->c[ci].ta]), r, s;
		if (rs < 0) return -1;
		r = rs >> 4; s = rs & 15;
		if (!s) { if (r != 15) break; k += 15; continue; }
		k += r;
		if (k > 63) return -1;
		coef[zigzag[k]] = jextend(jreceive(j, s), s) * q[k];
	}
	idct(coef, out, stride);
	return 0;
}

static unsigned char *jpegDecode(const unsigned char *d, long n, int *w, int *h)
{
	Jpeg *j = calloc(1, sizeof *j);
	unsigned char *rgb = NULL;
	const unsigned char *p = d + 2, *end = d + n;
	int i, hmax = 1, vmax = 1, mx, my, x, y, sos = 0, mcus, count = 0, u;
	if (!j) return NULL;
	for (x = 0; x < 8; x++) for (u = 0; u < 8; u++) idctCos[x][u] = (float)(cos((2 * x + 1) * u * 3.14159265358979 / 16) * (u ? 0.5 : 0.35355339059327));
	while (!sos && p + 4 <= end) {
		int m, len;
		if (*p != 0xFF) { p++; continue; }
		m = p[1];
		if (m == 0xFF) { p++; continue; }
		if (m == 0xD8 || (m >= 0xD0 && m <= 0xD7) || m == 0x01) { p += 2; continue; }
		len = p[2] << 8 | p[3];
		if (len < 2 || p + 2 + len > end) goto out;
		{
			const unsigned char *s = p + 4, *e = p + 2 + len;
			if (m == 0xDB) {
				while (s < e) {
					int pq = *s >> 4, tq = *s & 15; s++;
					if (tq > 3 || s + (pq ? 128 : 64) > e) goto out;
					for (i = 0; i < 64; i++) { j->q[tq][i] = pq ? s[0] << 8 | s[1] : s[0]; s += pq ? 2 : 1; }
				}
			} else if (m == 0xC4) {
				while (s + 17 <= e) {
					int tc = *s >> 4, th = *s & 15, total = 0;
					Huff *t;
					if (tc > 1 || th > 3) goto out;
					t = tc ? &j->ac[th] : &j->dc[th];
					for (i = 1; i <= 16; i++) { t->count[i] = s[i]; total += s[i]; }
					s += 17;
					if (total > 256 || s + total > e) goto out;
					memcpy(t->sym, s, (size_t)total); s += total;
				}
			} else if (m == 0xC0 || m == 0xC1) {
				if (len < 8 || s[0] != 8) goto out;
				j->h = s[1] << 8 | s[2]; j->w = s[3] << 8 | s[4]; j->nc = s[5];
				if ((j->nc != 1 && j->nc != 3) || len < 8 + 3 * j->nc || j->w < 1 || j->h < 1 || j->w > 8192 || j->h > 8192) goto out;
				for (i = 0; i < j->nc; i++) {
					j->c[i].h = s[7 + 3 * i] >> 4; j->c[i].v = s[7 + 3 * i] & 15; j->c[i].tq = s[8 + 3 * i] & 3;
					if (j->c[i].h < 1 || j->c[i].h > 4 || j->c[i].v < 1 || j->c[i].v > 4) goto out;
					if (j->c[i].h > hmax) hmax = j->c[i].h;
					if (j->c[i].v > vmax) vmax = j->c[i].v;
				}
			} else if (m >= 0xC2 && m <= 0xCF && m != 0xC8 && m != 0xCC) goto out;   /* progressive, lossless, arithmetic */
			else if (m == 0xDD) { if (len >= 4) j->restart = s[0] << 8 | s[1]; }
			else if (m == 0xDA) {
				if (!j->nc || len < 6 + 2 * j->nc || s[0] != j->nc) goto out;
				for (i = 0; i < j->nc; i++) { j->c[i].td = s[2 + 2 * i] >> 4 & 3; j->c[i].ta = s[2 + 2 * i] & 3; }
				sos = 1;
			}
		}
		p += 2 + len;
	}
	if (!sos) goto out;
	if (j->nc == 1) { j->c[0].h = j->c[0].v = 1; hmax = vmax = 1; }
	mx = (j->w + 8 * hmax - 1) / (8 * hmax); my = (j->h + 8 * vmax - 1) / (8 * vmax);
	for (i = 0; i < j->nc; i++) {
		j->c[i].pw = mx * j->c[i].h * 8; j->c[i].ph = my * j->c[i].v * 8;
		if (!(j->c[i].plane = malloc((size_t)j->c[i].pw * j->c[i].ph))) goto out;
	}
	j->p = p; j->end = end;
	mcus = mx * my;
	for (i = 0; i < mcus; i++) {
		int ci, bx, by;
		if (j->restart && count == j->restart) {        /* to the RSTn marker, and start afresh */
			while (j->p + 1 < j->end && !(j->p[0] == 0xFF && j->p[1] >= 0xD0 && j->p[1] <= 0xD7)) j->p++;
			j->p += 2; j->bits = 0; j->marker = 0; count = 0;
			for (ci = 0; ci < j->nc; ci++) j->c[ci].pred = 0;
		}
		for (ci = 0; ci < j->nc; ci++)
			for (by = 0; by < j->c[ci].v; by++)
				for (bx = 0; bx < j->c[ci].h; bx++) {
					int px = ((i % mx) * j->c[ci].h + bx) * 8, py = ((i / mx) * j->c[ci].v + by) * 8;
					if (jblock(j, ci, j->c[ci].plane + (size_t)py * j->c[ci].pw + px, j->c[ci].pw)) goto out;
				}
		count++;
	}
	if (!(rgb = malloc((size_t)j->w * j->h * 3))) goto out;
	for (y = 0; y < j->h; y++)
		for (x = 0; x < j->w; x++) {
			unsigned char *o = rgb + ((size_t)y * j->w + x) * 3;
			int v[3];
			for (i = 0; i < j->nc; i++) v[i] = j->c[i].plane[(size_t)(y * j->c[i].v / vmax) * j->c[i].pw + x * j->c[i].h / hmax];
			if (j->nc == 1) o[0] = o[1] = o[2] = (unsigned char)v[0];
			else {
				float Y = (float)v[0], cb = (float)v[1] - 128, cr = (float)v[2] - 128;
				int r = (int)(Y + 1.402f * cr + 0.5f), g = (int)(Y - 0.344136f * cb - 0.714136f * cr + 0.5f), b = (int)(Y + 1.772f * cb + 0.5f);
				o[0] = (unsigned char)(r < 0 ? 0 : r > 255 ? 255 : r); o[1] = (unsigned char)(g < 0 ? 0 : g > 255 ? 255 : g); o[2] = (unsigned char)(b < 0 ? 0 : b > 255 ? 255 : b);
			}
		}
	*w = j->w; *h = j->h;
out:
	for (i = 0; i < 3; i++) free(j->c[i].plane);
	free(j);
	return rgb;
}

/* ---- inflate (zlib streams, for PNG) ---- */
typedef struct { const unsigned char *p, *end; unsigned long buf; int bits; unsigned char *out; size_t n, cap; int bad; } Inf;
typedef struct { unsigned short count[16], sym[288]; } Code;
static unsigned ibits(Inf *s, int n)
{
	unsigned v;
	while (s->bits < n) { if (s->p >= s->end) { s->bad = 1; return 0; } s->buf |= (unsigned long)*s->p++ << s->bits; s->bits += 8; }
	v = (unsigned)(s->buf & ((1UL << n) - 1));
	s->buf >>= n; s->bits -= n;
	return v;
}
static void codeMake(Code *c, const unsigned char *len, int n)
{
	unsigned short offs[16];
	int i;
	memset(c->count, 0, sizeof c->count);
	for (i = 0; i < n; i++) c->count[len[i]]++;
	c->count[0] = 0;
	offs[1] = 0;
	for (i = 1; i < 15; i++) offs[i + 1] = (unsigned short)(offs[i] + c->count[i]);
	for (i = 0; i < n; i++) if (len[i]) c->sym[offs[len[i]]++] = (unsigned short)i;
}
static int codeRead(Inf *s, const Code *c)
{
	int code = 0, first = 0, index = 0, len;
	for (len = 1; len <= 15; len++) {
		code |= (int)ibits(s, 1);
		if (s->bad) return -1;
		if (code - first < c->count[len]) return c->sym[index + code - first];
		index += c->count[len]; first = (first + c->count[len]) << 1; code <<= 1;
	}
	return -1;
}
static void iput(Inf *s, unsigned char b) { if (s->n < s->cap) s->out[s->n++] = b; else s->bad = 1; }
static int inflateInto(const unsigned char *d, size_t n, unsigned char *out, size_t cap)
{
	static const unsigned short lbase[] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
	static const unsigned char lext[] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
	static const unsigned short dbase[] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
	static const unsigned char dext[] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
	static const unsigned char order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
	Inf s;
	int last;
	if (n < 6) return -1;
	memset(&s, 0, sizeof s);
	s.p = d + 2; s.end = d + n; s.out = out; s.cap = cap;
	do {
		int type;
		Code lc, dc;
		unsigned char len[320];
		last = (int)ibits(&s, 1); type = (int)ibits(&s, 2);
		if (type == 0) {
			unsigned k;
			s.buf = 0; s.bits = 0;
			if (s.p + 4 > s.end) return -1;
			k = s.p[0] | (unsigned)s.p[1] << 8; s.p += 4;
			if (s.p + k > s.end || s.n + k > s.cap) return -1;
			memcpy(s.out + s.n, s.p, k); s.n += k; s.p += k;
			continue;
		}
		if (type == 1) {
			int i;
			for (i = 0; i < 144; i++) len[i] = 8;
			for (; i < 256; i++) len[i] = 9;
			for (; i < 280; i++) len[i] = 7;
			for (; i < 288; i++) len[i] = 8;
			codeMake(&lc, len, 288);
			for (i = 0; i < 30; i++) len[i] = 5;
			codeMake(&dc, len, 30);
		} else if (type == 2) {
			int nl = (int)ibits(&s, 5) + 257, nd = (int)ibits(&s, 5) + 1, nc = (int)ibits(&s, 4) + 4, i;
			unsigned char cl[19] = { 0 };
			Code cc;
			if (nl > 286 || nd > 30) return -1;
			for (i = 0; i < nc; i++) cl[order[i]] = (unsigned char)ibits(&s, 3);
			codeMake(&cc, cl, 19);
			for (i = 0; i < nl + nd; ) {
				int sym = codeRead(&s, &cc), rep = 0, val = 0;
				if (sym < 0) return -1;
				if (sym < 16) { len[i++] = (unsigned char)sym; continue; }
				if (sym == 16) { if (!i) return -1; val = len[i - 1]; rep = 3 + (int)ibits(&s, 2); }
				else if (sym == 17) rep = 3 + (int)ibits(&s, 3);
				else rep = 11 + (int)ibits(&s, 7);
				if (i + rep > nl + nd) return -1;
				while (rep--) len[i++] = (unsigned char)val;
			}
			codeMake(&lc, len, nl);
			codeMake(&dc, len + nl, nd);
		} else return -1;
		for (;;) {
			int sym = codeRead(&s, &lc);
			if (sym < 0 || s.bad) return -1;
			if (sym < 256) { iput(&s, (unsigned char)sym); continue; }
			if (sym == 256) break;
			sym -= 257;
			if (sym >= 29) return -1;
			{
				unsigned l = lbase[sym] + ibits(&s, lext[sym]), dist;
				int ds = codeRead(&s, &dc);
				if (ds < 0 || ds >= 30) return -1;
				dist = dbase[ds] + ibits(&s, dext[ds]);
				if (dist > s.n || s.n + l > s.cap) return -1;
				while (l--) { s.out[s.n] = s.out[s.n - dist]; s.n++; }
			}
		}
	} while (!last && !s.bad);
	return s.bad || s.n != cap ? -1 : 0;
}

/* ---- PNG: 8 or 16 bits a channel, or a palette; not interlaced. Transparent parts go grey. ---- */
static unsigned long be32(const unsigned char *p) { return (unsigned long)p[0] << 24 | (unsigned long)p[1] << 16 | (unsigned long)p[2] << 8 | p[3]; }
static unsigned char *pngDecode(const unsigned char *d, long n, int *w, int *h)
{
	const unsigned char *p = d + 8, *end = d + n;
	unsigned char *z = NULL, *raw = NULL, *rgb = NULL, pal[256][3], trns[256];
	size_t zn = 0, rawLen, stride;
	int W = 0, H = 0, depth = 0, type = 0, chans, bpp, x, y, i, npal = 0;
	memset(trns, 255, sizeof trns); memset(pal, 0, sizeof pal);
	if (!(z = malloc((size_t)n))) return NULL;
	while (p + 12 <= end) {
		unsigned long len = be32(p);
		if (len > (unsigned long)(end - p - 12)) break;
		if (!memcmp(p + 4, "IHDR", 4) && len >= 13) {
			W = (int)be32(p + 8); H = (int)be32(p + 12); depth = p[16]; type = p[17];
			if (p[20] || W < 1 || H < 1 || W > 8192 || H > 8192) goto out;      /* interlaced: not read */
		} else if (!memcmp(p + 4, "PLTE", 4)) { npal = (int)(len / 3); if (npal > 256) npal = 256; memcpy(pal, p + 8, (size_t)npal * 3); }
		else if (!memcmp(p + 4, "tRNS", 4) && type == 3) memcpy(trns, p + 8, len > 256 ? 256 : len);
		else if (!memcmp(p + 4, "IDAT", 4)) { memcpy(z + zn, p + 8, len); zn += len; }
		else if (!memcmp(p + 4, "IEND", 4)) break;
		p += 12 + len;
	}
	chans = type == 0 ? 1 : type == 2 ? 3 : type == 3 ? 1 : type == 4 ? 2 : type == 6 ? 4 : 0;
	if (!W || !chans || (depth != 8 && depth != 16 && !(depth < 8 && (type == 0 || type == 3))) || (type == 3 && depth == 16)) goto out;
	bpp = chans * depth / 8; if (bpp < 1) bpp = 1;
	stride = ((size_t)W * chans * depth + 7) / 8;
	rawLen = (stride + 1) * (size_t)H;
	if (!(raw = malloc(rawLen)) || inflateInto(z, zn, raw, rawLen)) goto out;
	for (y = 0; y < H; y++) {                           /* the row filters */
		unsigned char *r = raw + (stride + 1) * y + 1, *up = y ? r - stride - 1 : NULL;
		int f = r[-1];
		for (x = 0; x < (int)stride; x++) {
			int a = x >= bpp ? r[x - bpp] : 0, b = up ? up[x] : 0, c = up && x >= bpp ? up[x - bpp] : 0, v = r[x];
			if (f == 1) v += a;
			else if (f == 2) v += b;
			else if (f == 3) v += (a + b) / 2;
			else if (f == 4) { int pa = abs(b - c), pb = abs(a - c), pc = abs(a + b - 2 * c); v += pa <= pb && pa <= pc ? a : pb <= pc ? b : c; }
			else if (f) goto out;
			r[x] = (unsigned char)v;
		}
	}
	if (!(rgb = malloc((size_t)W * H * 3))) goto out;
	for (y = 0; y < H; y++) {
		const unsigned char *r = raw + (stride + 1) * y + 1;
		for (x = 0; x < W; x++) {
			unsigned char *o = rgb + ((size_t)y * W + x) * 3;
			int s[4] = { 0, 0, 0, 255 }, alpha = 255;
			if (depth < 8) { int v = r[x * depth / 8] >> (8 - depth - x * depth % 8) & ((1 << depth) - 1); s[0] = type == 3 ? v : v * 255 / ((1 << depth) - 1); }
			else for (i = 0; i < chans; i++) s[i] = r[(x * chans + i) * (depth / 8)];
			if (type == 3) { alpha = trns[s[0]]; o[0] = pal[s[0]][0]; o[1] = pal[s[0]][1]; o[2] = pal[s[0]][2]; }
			else if (type == 0 || type == 4) { o[0] = o[1] = o[2] = (unsigned char)s[0]; if (type == 4) alpha = s[1]; }
			else { o[0] = (unsigned char)s[0]; o[1] = (unsigned char)s[1]; o[2] = (unsigned char)s[2]; if (type == 6) alpha = s[3]; }
			if (alpha < 255) for (i = 0; i < 3; i++) o[i] = (unsigned char)((o[i] * alpha + 0x95 * (255 - alpha)) / 255);
		}
	}
	*w = W; *h = H;
out:
	free(z); free(raw);
	return rgb;
}

/* ---- PPM (P6, 255) ---- */
static unsigned char *ppmDecode(const unsigned char *d, long n, int *w, int *h)
{
	int W = 0, H = 0, max = 0, used = 0, field = 0;
	long i = 2;
	unsigned char *rgb;
	while (field < 3 && i < n) {                        /* three numbers, comments allowed between */
		int v = 0, any = 0;
		while (i < n && (d[i] == ' ' || d[i] == '\n' || d[i] == '\r' || d[i] == '\t')) i++;
		if (i < n && d[i] == '#') { while (i < n && d[i] != '\n') i++; continue; }
		while (i < n && d[i] >= '0' && d[i] <= '9') { v = v * 10 + d[i++] - '0'; any = 1; if (v > 100000) return NULL; }
		if (!any) return NULL;
		if (field == 0) W = v; else if (field == 1) H = v; else max = v;
		field++;
	}
	used = (int)i + 1;
	if (field < 3 || max != 255 || W < 1 || H < 1 || W > 8192 || H > 8192 || used + (long)W * H * 3 > n) return NULL;
	if (!(rgb = malloc((size_t)W * H * 3))) return NULL;
	memcpy(rgb, d + used, (size_t)W * H * 3);
	*w = W; *h = H;
	return rgb;
}

unsigned char *imageLoad(const char *file, int *w, int *h)
{
	long n = 0;
	unsigned char *d = slurp(file, &n), *rgb = NULL;
	if (!d) return NULL;
	if (n > 4 && d[0] == 0xFF && d[1] == 0xD8) rgb = jpegDecode(d, n, w, h);
	else if (n > 8 && !memcmp(d, "\x89PNG\r\n\x1a\n", 8)) rgb = pngDecode(d, n, w, h);
	else if (n > 8 && d[0] == 'P' && d[1] == '6') rgb = ppmDecode(d, n, w, h);
	free(d);
	return rgb;
}

/* Smaller, by averaging the pixels each new one covers; a picture that fits is copied. */
unsigned char *imageFit(const unsigned char *rgb, int w, int h, int maxW, int maxH, int *ow, int *oh)
{
	int W = w, H = h, x, y;
	unsigned char *o;
	if (W > maxW) { H = (int)((double)h * maxW / w + 0.5); W = maxW; }
	if (H > maxH) { W = (int)((double)w * maxH / h + 0.5); H = maxH; }
	if (W < 1) W = 1;
	if (H < 1) H = 1;
	if (!(o = malloc((size_t)W * H * 3))) return NULL;
	for (y = 0; y < H; y++) {
		int y0 = (int)((long)y * h / H), y1 = (int)((long)(y + 1) * h / H);
		if (y1 <= y0) y1 = y0 + 1;
		for (x = 0; x < W; x++) {
			int x0 = (int)((long)x * w / W), x1 = (int)((long)(x + 1) * w / W), sx, sy, c;
			unsigned long sum[3] = { 0, 0, 0 }, cnt;
			if (x1 <= x0) x1 = x0 + 1;
			for (sy = y0; sy < y1; sy++) for (sx = x0; sx < x1; sx++) for (c = 0; c < 3; c++) sum[c] += rgb[((size_t)sy * w + sx) * 3 + c];
			cnt = (unsigned long)(x1 - x0) * (unsigned long)(y1 - y0);
			for (c = 0; c < 3; c++) o[((size_t)y * W + x) * 3 + c] = (unsigned char)((sum[c] + cnt / 2) / cnt);
		}
	}
	*ow = W; *oh = H;
	return o;
}
