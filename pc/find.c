/* find: see find.h. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "find.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

/* ---- directories ---- */
#ifdef _WIN32
int dirEach(const char *dir, DirFn fn, void *ctx)
{
	char pat[FIND_PATH];
	WIN32_FIND_DATAA d;
	HANDLE h;
	snprintf(pat, sizeof pat, "%s/*", dir);
	if ((h = FindFirstFileA(pat, &d)) == INVALID_HANDLE_VALUE) return -1;
	do {
		if (!strcmp(d.cFileName, ".") || !strcmp(d.cFileName, "..")) continue;
		if (fn(d.cFileName, (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, ctx)) break;
	} while (FindNextFileA(h, &d));
	FindClose(h);
	return 0;
}
int isDirectory(const char *p) { DWORD a = GetFileAttributesA(p); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
int isFile(const char *p, double *size)
{
	WIN32_FILE_ATTRIBUTE_DATA d;
	if (!GetFileAttributesExA(p, GetFileExInfoStandard, &d) || (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return 0;
	if (size) *size = (double)d.nFileSizeHigh * 4294967296.0 + d.nFileSizeLow;
	return 1;
}
const char *homeDir(void) { const char *h = getenv("USERPROFILE"); return h ? h : "C:/"; }
#else
int dirEach(const char *dir, DirFn fn, void *ctx)
{
	DIR *d = opendir(dir);
	struct dirent *e;
	char p[FIND_PATH];
	if (!d) return -1;
	while ((e = readdir(d))) {
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
		snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
		if (fn(e->d_name, isDirectory(p), ctx)) break;
	}
	closedir(d);
	return 0;
}
int isDirectory(const char *p) { struct stat s; return !stat(p, &s) && S_ISDIR(s.st_mode); }
int isFile(const char *p, double *size) { struct stat s; if (stat(p, &s) || !S_ISREG(s.st_mode)) return 0; if (size) *size = (double)s.st_size; return 1; }
const char *homeDir(void) { const char *h = getenv("HOME"); return h ? h : "/"; }
#endif

/* ---- names in any letter case (GOG has "Data", Steam "DATA", the help says "data") ---- */
typedef struct { const char *want; char got[256]; } Match;
static int matchName(const char *name, int isDir, void *ctx)
{
	Match *m = ctx;
	(void)isDir;
	if (strlen(name) == strlen(m->want)) {
		size_t i;
		for (i = 0; name[i] && tolower((unsigned char)name[i]) == tolower((unsigned char)m->want[i]); i++) ;
		if (!name[i]) { snprintf(m->got, sizeof m->got, "%s", name); return 1; }
	}
	return 0;
}

int resolveCase(const char *base, const char *rel, char *out, int n)
{
	char cur[FIND_PATH], part[256];
	const char *s = rel;
	snprintf(cur, sizeof cur, "%s", base);
	while (*s) {
		Match m;
		size_t k = strcspn(s, "/\\");
		if (k >= sizeof part) return -1;
		memcpy(part, s, k); part[k] = 0;
		s += k; while (*s == '/' || *s == '\\') s++;
		if (!k) continue;
		m.want = part; m.got[0] = 0;
		if (dirEach(cur, matchName, &m) < 0 || !m.got[0]) return -1;
		{ size_t l = strlen(cur); snprintf(cur + l, sizeof cur - l, "/%s", m.got); }
	}
	snprintf(out, (size_t)n, "%s", cur);
	return 0;
}

int gameHere(const Manifest *m, const char *dir)
{
	int i;
	char p[FIND_PATH];
	if (!isDirectory(dir)) return 0;
	for (i = 0; i < m->nneed; i++) if (resolveCase(dir, m->need[i], p, sizeof p)) return 0;
	return 1;
}

/* ---- the manifest ---- */
static char *trim(char *s)
{
	char *e;
	while (*s == ' ' || *s == '\t') s++;
	e = s + strlen(s);
	while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
	return s;
}

int manifestRead(const char *file, Manifest *m, char *why, int wn)
{
	FILE *f = fopen(file, "r");
	char line[512];
	int ln = 0;
	memset(m, 0, sizeof *m);
	if (!f) { snprintf(why, (size_t)wn, "cannot read %s", file); return -1; }
	while (fgets(line, sizeof line, f)) {
		char *k = trim(line), *v;
		ln++;
		if (!*k || *k == '#') continue;
		v = k + strcspn(k, " \t");
		if (*v) *v++ = 0;
		v = trim(v);
#define ADD(arr, n) do { if (m->n < (int)(sizeof m->arr / sizeof *m->arr)) snprintf(m->arr[m->n++], sizeof m->arr[0], "%s", v); } while (0)
		if (!strcmp(k, "title")) snprintf(m->title, sizeof m->title, "%s", v);
		else if (!strcmp(k, "dest")) snprintf(m->dest, sizeof m->dest, "%s", v);
		else if (!strcmp(k, "need")) ADD(need, nneed);
		else if (!strcmp(k, "folder")) ADD(folder, nfolder);
		else if (!strcmp(k, "steam")) ADD(steam, nsteam);
		else if (!strcmp(k, "gog")) ADD(gog, ngog);
		else if (!strcmp(k, "banner")) snprintf(m->banner, sizeof m->banner, "%s", v);
		else if (!strcmp(k, "prepare")) snprintf(m->prepare, sizeof m->prepare, "%s", v);
		else if (!strcmp(k, "prepare-if") && m->nprepIf < 16) {   /* prepare-if NAME ARGS... */
			int used = 0;
			if (sscanf(v, "%31s %n", m->prepIf[m->nprepIf].name, &used) < 1 || !v[used]) { snprintf(why, (size_t)wn, "%s line %d: prepare-if NAME ARGUMENTS", file, ln); fclose(f); return -1; }
			snprintf(m->prepIf[m->nprepIf].args, sizeof m->prepIf[0].args, "%s", v + used);
			m->nprepIf++;
		}
		else if (!strcmp(k, "copy") && m->nitem < 64) { snprintf(m->item[m->nitem].path, sizeof m->item[0].path, "%s", v); m->nitem++; }
		else if (!strcmp(k, "option") && m->nitem < 64) {   /* option NAME PATH about... */
			char name[32] = "", path[256] = "";
			int used = 0;
			if (sscanf(v, "%31s %255s %n", name, path, &used) < 2) { snprintf(why, (size_t)wn, "%s line %d: option NAME PATH WORDS", file, ln); fclose(f); return -1; }
			m->item[m->nitem].isOption = 1;
			snprintf(m->item[m->nitem].name, sizeof m->item[0].name, "%s", name);
			snprintf(m->item[m->nitem].path, sizeof m->item[0].path, "%s", path);
			snprintf(m->item[m->nitem].about, sizeof m->item[0].about, "%s", trim(v + used));
			m->nitem++;
		} else { snprintf(why, (size_t)wn, "%s line %d: what is \"%s\"?", file, ln, k); fclose(f); return -1; }
#undef ADD
	}
	fclose(f);
	if (!m->title[0] || !m->dest[0] || !m->nneed) { snprintf(why, (size_t)wn, "%s: it needs title, dest and need", file); return -1; }
	if (m->nprepIf && !m->prepare[0]) { snprintf(why, (size_t)wn, "%s: prepare-if without prepare", file); return -1; }
	{                                                   /* its folder, for {here} */
		const char *s = strrchr(file, '/'), *b = strrchr(file, '\\');
		if (b > s) s = b;
		if (s) snprintf(m->here, sizeof m->here, "%.*s", (int)(s - file), file); else snprintf(m->here, sizeof m->here, ".");
	}
	return 0;
}

/* ---- the stores ---- */
typedef struct { const Manifest *m; Found *out; int n, max; } Hits;

static void hit(Hits *h, const char *dir, const char *store)
{
	int i;
	char real[FIND_PATH];
	if (h->n >= h->max || !gameHere(h->m, dir)) return;
#ifdef _WIN32
	if (!GetFullPathNameA(dir, sizeof real, real, NULL)) snprintf(real, sizeof real, "%s", dir);
#else
	{                                                   /* realpath's own buffer: ours is shorter than PATH_MAX */
		char *r = realpath(dir, NULL);
		snprintf(real, sizeof real, "%s", r ? r : dir);
		free(r);
	}
#endif
	for (i = 0; i < h->n; i++) if (!strcmp(h->out[i].path, real)) return;
	snprintf(h->out[h->n].path, FIND_PATH, "%s", real);
	snprintf(h->out[h->n].store, sizeof h->out[0].store, "%s", store);
	h->n++;
}

/* A value in a Valve key-value file: the text after "key" on the same line, between quotes. */
static int vdfValue(const char *line, const char *key, char *out, int n)
{
	char k[64];
	const char *p, *q;
	snprintf(k, sizeof k, "\"%s\"", key);
	if (!(p = strstr(line, k))) return 0;
	p += strlen(k);
	if (!(p = strchr(p, '"')) || !(q = strchr(p + 1, '"'))) return 0;
	snprintf(out, (size_t)n, "%.*s", (int)(q - p - 1), p + 1);
	{ char *s, *d; for (s = d = out; *s; s++) { if (*s == '\\' && s[1] == '\\') s++; *d++ = *s; } *d = 0; }   /* Windows paths come with doubled \ */
	return 1;
}

static void steamLibrary(Hits *h, const char *lib)
{
	int i;
	char p[FIND_PATH], line[1024], dir[512];
	for (i = 0; i < h->m->nsteam; i++) {
		FILE *f;
		snprintf(p, sizeof p, "%s/steamapps/appmanifest_%s.acf", lib, h->m->steam[i]);
		if (!(f = fopen(p, "r"))) continue;
		while (fgets(line, sizeof line, f))
			if (vdfValue(line, "installdir", dir, sizeof dir)) { snprintf(p, sizeof p, "%s/steamapps/common/%s", lib, dir); hit(h, p, "Steam"); }
		fclose(f);
	}
}

static void steamRoot(Hits *h, const char *root)
{
	char p[FIND_PATH], line[1024], lib[FIND_PATH];
	FILE *f;
	if (!isDirectory(root)) return;
	steamLibrary(h, root);
	snprintf(p, sizeof p, "%s/steamapps/libraryfolders.vdf", root);
	if (!(f = fopen(p, "r"))) return;
	while (fgets(line, sizeof line, f)) if (vdfValue(line, "path", lib, sizeof lib)) steamLibrary(h, lib);
	fclose(f);
}

/* Under a folder of installed games: the manifest's folder names. */
static void gamesIn(Hits *h, const char *dir, const char *store)
{
	int i;
	char p[FIND_PATH];
	for (i = 0; i < h->m->nfolder; i++) { snprintf(p, sizeof p, "%s/%s", dir, h->m->folder[i]); hit(h, p, store); }
}

#ifdef _WIN32
static int regPath(HKEY root, const char *key, const char *value, char *out, DWORD n)
{
	return RegGetValueA(root, key, value, RRF_RT_REG_SZ, NULL, out, &n) == ERROR_SUCCESS;
}
#endif

/* The GOG ones: a folder of the manifest's names that holds goggame-ID.info, or the need files. */
static void gogDirs(Hits *h)
{
	const char *home = homeDir();
	char p[FIND_PATH];
#ifdef _WIN32
	int i;
	static const char *const roots[] = { "C:/GOG Games", "C:/Program Files (x86)/GOG Galaxy/Games", "C:/Program Files/GOG Galaxy/Games", "D:/GOG Games", "D:/GOG Galaxy/Games" };
	for (i = 0; i < h->m->ngog; i++) {
		char key[128], path[FIND_PATH];
		snprintf(key, sizeof key, "SOFTWARE\\WOW6432Node\\GOG.com\\Games\\%s", h->m->gog[i]);
		if (regPath(HKEY_LOCAL_MACHINE, key, "path", path, sizeof path)) hit(h, path, "GOG");
		snprintf(key, sizeof key, "SOFTWARE\\GOG.com\\Games\\%s", h->m->gog[i]);
		if (regPath(HKEY_LOCAL_MACHINE, key, "path", path, sizeof path)) hit(h, path, "GOG");
	}
	for (i = 0; i < (int)(sizeof roots / sizeof *roots); i++) gamesIn(h, roots[i], "GOG");
	snprintf(p, sizeof p, "%s/GOG Games", home); gamesIn(h, p, "GOG");
#elif defined(__APPLE__)
	snprintf(p, sizeof p, "%s/GOG Games", home); gamesIn(h, p, "GOG");
	snprintf(p, sizeof p, "%s/Applications", home); gamesIn(h, p, "GOG");
	gamesIn(h, "/Applications", "GOG");
#else
	snprintf(p, sizeof p, "%s/GOG Games", home); gamesIn(h, p, "GOG");
	snprintf(p, sizeof p, "%s/Games/Heroic", home); gamesIn(h, p, "GOG (Heroic)");
	snprintf(p, sizeof p, "%s/Games", home); gamesIn(h, p, "GOG");
	{                                                   /* Heroic's own list of what it installed */
		FILE *f;
		char line[2048], dir[FIND_PATH];
		snprintf(p, sizeof p, "%s/.config/heroic/gog_store/installed.json", home);
		if ((f = fopen(p, "r"))) {
			while (fgets(line, sizeof line, f)) if (vdfValue(line, "install_path", dir, sizeof dir)) hit(h, dir, "GOG (Heroic)");
			fclose(f);
		}
	}
#endif
}

/* Wine prefixes, bottles and Lutris games: each DIR/x/drive_c/... (not on Windows: there they are the system) */
#ifndef _WIN32
typedef struct { Hits *h; const char *dir, *store; } Bottles;
static int bottle(const char *name, int isDir, void *ctx)
{
	static const char *const in[] = { "drive_c/GOG Games", "drive_c/Program Files (x86)/GOG Galaxy/Games", "drive_c/Program Files/GOG Galaxy/Games", "drive_c/Games" };
	Bottles *b = ctx;
	char p[FIND_PATH], root[FIND_PATH];
	unsigned i;
	if (!isDir) return 0;
	for (i = 0; i < sizeof in / sizeof *in; i++) { snprintf(p, sizeof p, "%s/%s/%s", b->dir, name, in[i]); gamesIn(b->h, p, b->store); }
	snprintf(root, sizeof root, "%s/%s/drive_c/Program Files (x86)/Steam", b->dir, name); steamRoot(b->h, root);
	return 0;
}
static void wineDirs(Hits *h)
{
	const char *home = homeDir();
	char p[FIND_PATH];
	Bottles b;
	b.h = h;
#ifdef __APPLE__
	snprintf(p, sizeof p, "%s/Library/Application Support/CrossOver/Bottles", home); b.dir = p; b.store = "CrossOver"; dirEach(p, bottle, &b);
#else
	snprintf(p, sizeof p, "%s/Games", home); b.dir = p; b.store = "Lutris"; dirEach(p, bottle, &b);
	snprintf(p, sizeof p, "%s/.local/share/wineprefixes", home); b.dir = p; b.store = "Wine"; dirEach(p, bottle, &b);
	snprintf(p, sizeof p, "%s/.var/app/com.usebottles.bottles/data/bottles/bottles", home); b.dir = p; b.store = "Bottles"; dirEach(p, bottle, &b);
	b.dir = home; b.store = "Wine"; bottle(".wine", 1, &b);
#endif
}
#else
static void wineDirs(Hits *h) { (void)h; }
#endif

int findGame(const Manifest *m, Found *out, int max)
{
	Hits h;
	char p[FIND_PATH];
	const char *home = homeDir();
	h.m = m; h.out = out; h.n = 0; h.max = max;
	gogDirs(&h);
#ifdef _WIN32
	{
		char steam[FIND_PATH];
		if (regPath(HKEY_CURRENT_USER, "Software\\Valve\\Steam", "SteamPath", steam, sizeof steam)) steamRoot(&h, steam);
		steamRoot(&h, "C:/Program Files (x86)/Steam");
		steamRoot(&h, "C:/Program Files/Steam");
	}
#elif defined(__APPLE__)
	snprintf(p, sizeof p, "%s/Library/Application Support/Steam", home); steamRoot(&h, p);
#else
	snprintf(p, sizeof p, "%s/.local/share/Steam", home); steamRoot(&h, p);
	snprintf(p, sizeof p, "%s/.steam/steam", home); steamRoot(&h, p);
	snprintf(p, sizeof p, "%s/.var/app/com.valvesoftware.Steam/.local/share/Steam", home); steamRoot(&h, p);
#endif
	wineDirs(&h);
	(void)p; (void)home;
	return h.n;
}
