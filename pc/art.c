#include "art.h"
#include "image.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif

/* ---- SHA-256: Heroic names a cached picture by the hash of its address ---- */
static uint32_t rotr(uint32_t x, int n) { return x >> n | x << (32 - n); }
static void sha256(const unsigned char *d, size_t n, char hex[65])
{
	static const uint32_t k[64] = {
		0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
		0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
		0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
		0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2 };
	uint32_t h[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
	unsigned char block[64];
	size_t off = 0, total = n + 1 + 8, blocks = (total + 63) / 64, b;
	int i;
	for (b = 0; b < blocks; b++) {
		uint32_t w[64], a[8], t1, t2;
		for (i = 0; i < 64; i++, off++) {
			if (off < n) block[i] = d[off];
			else if (off == n) block[i] = 0x80;
			else if (off >= blocks * 64 - 8) block[i] = (unsigned char)(((uint64_t)n * 8) >> ((blocks * 64 - 1 - off) * 8));
			else block[i] = 0;
		}
		for (i = 0; i < 16; i++) w[i] = (uint32_t)block[i * 4] << 24 | (uint32_t)block[i * 4 + 1] << 16 | (uint32_t)block[i * 4 + 2] << 8 | block[i * 4 + 3];
		for (; i < 64; i++) w[i] = w[i - 16] + (rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 7] + (rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ w[i - 2] >> 10);
		memcpy(a, h, sizeof a);
		for (i = 0; i < 64; i++) {
			t1 = a[7] + (rotr(a[4], 6) ^ rotr(a[4], 11) ^ rotr(a[4], 25)) + ((a[4] & a[5]) ^ (~a[4] & a[6])) + k[i] + w[i];
			t2 = (rotr(a[0], 2) ^ rotr(a[0], 13) ^ rotr(a[0], 22)) + ((a[0] & a[1]) ^ (a[0] & a[2]) ^ (a[1] & a[2]));
			a[7] = a[6]; a[6] = a[5]; a[5] = a[4]; a[4] = a[3] + t1; a[3] = a[2]; a[2] = a[1]; a[1] = a[0]; a[0] = t1 + t2;
		}
		for (i = 0; i < 8; i++) h[i] += a[i];
	}
	for (i = 0; i < 8; i++) snprintf(hex + i * 8, 9, "%08x", (unsigned)h[i]);
}

typedef struct { const Manifest *m; int maxW, maxH, *w, *h; char *from; int fn; } Want;

static unsigned char *try(const Want *a, const char *file, const char *what)
{
	int w, h;
	unsigned char *rgb, *fit;
	if (!isFile(file, NULL) || !(rgb = imageLoad(file, &w, &h))) return NULL;
	fit = imageFit(rgb, w, h, a->maxW, a->maxH, a->w, a->h);
	free(rgb);
	if (fit) snprintf(a->from, (size_t)a->fn, "%s", what);
	return fit;
}

/* Steam keeps each game's pictures under appcache/librarycache: ID/header.jpg, or ID_header.jpg in older clients. */
static unsigned char *steamArt(const Want *a, const char *root)
{
	static const char *names[] = { "%s/appcache/librarycache/%s/header.jpg", "%s/appcache/librarycache/%s_header.jpg", "%s/appcache/librarycache/%s/library_600x900.jpg", "%s/appcache/librarycache/%s_library_600x900.jpg" };
	char p[FIND_PATH];
	unsigned char *r;
	int i, k;
	for (i = 0; i < a->m->nsteam; i++)
		for (k = 0; k < 4; k++) { snprintf(p, sizeof p, names[k], root, a->m->steam[i]); if ((r = try(a, p, "Steam's cover"))) return r; }
	return NULL;
}

/* Heroic: its library files give each game's "art_cover" (wide) and "art_square" (the box) addresses; a picture
 * it has shown is in images-cache, named by the SHA-256 of its address. Which file names the cached ones varies. */
static unsigned char *heroicFile(const Want *a, const char *dir, const char *json)
{
	static const char *keys[] = { "\"art_cover\"", "\"art_square\"" };
	char p[FIND_PATH], key[64], hex[65];
	FILE *f;
	long n;
	char *t;
	unsigned char *r = NULL;
	int i, k;
	snprintf(p, sizeof p, "%s/%s", dir, json);
	if (!(f = fopen(p, "rb"))) return NULL;
	if (fseek(f, 0, SEEK_END) || (n = ftell(f)) <= 0 || n > 256L * 1024 * 1024 || fseek(f, 0, SEEK_SET) || !(t = malloc((size_t)n + 1))) { fclose(f); return NULL; }
	n = (long)fread(t, 1, (size_t)n, f); t[n] = 0;
	fclose(f);
	for (i = 0; i < a->m->ngog && !r; i++) {
		char *g, *s, *e, *q;
		snprintf(key, sizeof key, "\"%s\"", a->m->gog[i]);
		for (g = t; (g = strstr(g, "\"app_name\"")) && !r; g += 10) {
			s = g + 10 + strspn(g + 10, " \t:");
			if (strncmp(s, key, strlen(key))) continue;
			for (k = 0; k < 2 && !r; k++) {
				if (!(s = strstr(g, keys[k])) || s - g > 4000) continue;
				s += strlen(keys[k]); s += strspn(s, " \t:");
				if (*s != '"' || !(e = strchr(s + 1, '"'))) continue;
				for (q = s + 1; q < e; q++) if (*q == '\\') break;          /* an escaped address: not one of GOG's */
				if (q < e) continue;
				sha256((unsigned char *)s + 1, (size_t)(e - s - 1), hex);
				snprintf(p, sizeof p, "%s/images-cache/%s", dir, hex);
				r = try(a, p, "the GOG cover Heroic keeps");
			}
		}
	}
	free(t);
	return r;
}
static unsigned char *heroicArt(const Want *a, const char *dir)
{
	unsigned char *r = heroicFile(a, dir, "store_cache/gog_library.json");
	return r ? r : heroicFile(a, dir, "gog_store/library.json");
}

unsigned char *artFor(const Manifest *m, const char *workDir, int maxW, int maxH, int *w, int *h, char *from, int fn)
{
	Want a;
	char p[FIND_PATH];
	const char *home = homeDir();
	unsigned char *r;
	a.m = m; a.maxW = maxW; a.maxH = maxH; a.w = w; a.h = h; a.from = from; a.fn = fn;
	if (m->banner[0]) {                                 /* the port's own: beside the manifest ({here}) or made by its converter ({out}) */
		const char *b = m->banner;
		if (!strncmp(b, "{here}", 6)) snprintf(p, sizeof p, "%s%s", m->here, b + 6);
		else if (!strncmp(b, "{out}", 5)) snprintf(p, sizeof p, "%s%s", workDir ? workDir : ".", b + 5);
		else snprintf(p, sizeof p, "%s/%s", m->here, b);
		if ((r = try(&a, p, "the manifest's picture"))) return r;
	}
#ifdef _WIN32
	{
		char steam[FIND_PATH]; DWORD n = sizeof steam;
		if (RegGetValueA(HKEY_CURRENT_USER, "Software\\Valve\\Steam", "SteamPath", RRF_RT_REG_SZ, NULL, steam, &n) == ERROR_SUCCESS && (r = steamArt(&a, steam))) return r;
		if ((r = steamArt(&a, "C:/Program Files (x86)/Steam")) || (r = steamArt(&a, "C:/Program Files/Steam"))) return r;
		if (getenv("APPDATA")) { snprintf(p, sizeof p, "%s/heroic", getenv("APPDATA")); if ((r = heroicArt(&a, p))) return r; }
	}
#elif defined(__APPLE__)
	snprintf(p, sizeof p, "%s/Library/Application Support/Steam", home); if ((r = steamArt(&a, p))) return r;
	snprintf(p, sizeof p, "%s/Library/Application Support/heroic", home); if ((r = heroicArt(&a, p))) return r;
#else
	snprintf(p, sizeof p, "%s/.local/share/Steam", home); if ((r = steamArt(&a, p))) return r;
	snprintf(p, sizeof p, "%s/.steam/steam", home); if ((r = steamArt(&a, p))) return r;
	snprintf(p, sizeof p, "%s/.var/app/com.valvesoftware.Steam/.local/share/Steam", home); if ((r = steamArt(&a, p))) return r;
	snprintf(p, sizeof p, "%s/.config/heroic", home); if ((r = heroicArt(&a, p))) return r;
	snprintf(p, sizeof p, "%s/.var/app/com.heroicgameslauncher.hgl/config/heroic", home); if ((r = heroicArt(&a, p))) return r;
#endif
	(void)home;
	return NULL;
}
