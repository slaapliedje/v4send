/* mkicon: v4recv's own Amiga icon: an arrow coming down into a drawer, with the tool types it reads
 * (all off, in brackets, until someone takes the brackets away).  mkicon OUT.info [TOOLTYPE ...]
 * Tool types given here replace those (a test icon with CODE=... switched on).
 *   mkicon OUT.info --drawer    the same picture as a drawer icon, for the archive's drawer */
#include "amigaicon.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 48
#define H 48

int main(int argc, char **argv)
{
	/* 1 outline, 2 back, 3 drawer, 4 drawer light, 5 drawer dark, 6 arrow, 7 arrow light */
	static const uint8_t rgb[8 * 3] = { 0,0,0, 16,16,24, 44,52,72, 150,110,60, 205,160,95, 95,65,35, 40,170,90, 140,230,170 };
	static const uint8_t sel[8 * 3] = { 0,0,0, 16,16,24, 70,82,110, 175,135,80, 230,190,120, 120,85,50, 70,210,120, 190,255,210 };
	static const char *const types[] = { "(DEST=Games:Name)", "(CODE=123456)", "(NAME=Vampire)", "(PORT=47320)", "(KEEP)", NULL };
	uint8_t px[W * H] = { 0 };
	int x, y;
	if (argc < 2) { fprintf(stderr, "usage: mkicon OUT.info [TOOLTYPE ...]\n"); return 2; }
	for (y = 2; y < H - 2; y++)                       /* a dark rounded back */
		for (x = 2; x < W - 2; x++) {
			int edge = x == 2 || y == 2 || x == W - 3 || y == H - 3;
			if ((x < 4 || x > W - 5) && (y < 4 || y > H - 5)) continue;
			px[y * W + x] = edge ? 1 : 2;
		}
	for (y = 28; y < 42; y++)                         /* the drawer: a box with a lighter top and a handle */
		for (x = 9; x < 39; x++) {
			int edge = x == 9 || x == 38 || y == 41;
			px[y * W + x] = edge ? 1 : y < 31 ? 4 : y > 38 ? 5 : 3;
		}
	for (x = 20; x < 28; x++) { px[34 * W + x] = 1; px[35 * W + x] = 5; }
	for (y = 6; y < 24; y++)                          /* the arrow's shaft */
		for (x = 21; x < 27; x++) px[y * W + x] = x == 21 ? 7 : x == 26 ? 1 : 6;
	for (y = 18; y < 29; y++) {                       /* its head, down into the drawer */
		int half = 28 - y;
		for (x = 24 - half; x <= 23 + half; x++) px[y * W + x] = (x == 24 - half || x == 23 + half) ? 1 : (x < 23 ? 7 : 6);
	}
	if (getenv("MKICON_PPM")) {                       /* a picture of it, to look at */
		FILE *f = fopen(getenv("MKICON_PPM"), "wb");
		int k;
		if (f) { fprintf(f, "P6 %d %d 255\n", W, H); for (k = 0; k < W * H; k++) fwrite(&rgb[px[k] * 3], 3, 1, f); fclose(f); }
	}
	if (argc == 3 && !strcmp(argv[2], "--drawer") ? amigaIconWrite(argv[1], AMIGAICON_DRAWER, px, W, H, rgb, sel, 8, 0)
	    : amigaIconWriteTypes(argv[1], AMIGAICON_TOOL, px, W, H, rgb, sel, 8, 16384, argc > 2 ? (const char *const *)argv + 2 : types)) { fprintf(stderr, "mkicon: cannot write %s\n", argv[1]); return 1; }
	return 0;
}
