/* v4send: sends a game's files from this computer's Steam or GOG install to a Vampire running v4recv.
 *
 *   v4send [options] GAME             GAME: a manifest's name (warwind) or a .manifest file
 *     --to ADDRESS     the Vampire (else: asks the network who is waiting)
 *     --code N         the code v4recv shows (else: asked for)
 *     --from DIR       the game's folder (else: found in Steam and GOG installs)
 *     --dest DRAWER    where it goes on the Vampire (else: the manifest's, e.g. Games:WarWind)
 *     --with NAME      take an optional part too (the manifest lists them, e.g. films)
 *     --list           the games this computer has, and stop
 *     --dry-run        the files it would send, and stop
 *     --port N         v4recv's port (47320)
 *     --manifests DIR  where the .manifest files are
 *     --no-banner      send no picture of the game for v4recv's window
 *
 * A manifest with "prepare" has a command run here first (the port's own converter, given the
 * game's folder and a working folder kept between runs); what it leaves in the working folder is
 * what is sent. A manifest is like a program: use the ones that come with the ports you trust.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "find.h"
#include "art.h"
#include "../common/vsock.h"
#include "../common/crc32.h"
#include "../common/proto.h"

#ifdef _WIN32
#include <windows.h>
#define strcasecmp _stricmp
#define strncasecmp _strnicmp
#include <io.h>
#define ISATTY(fd) _isatty(fd)
#else
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#define ISATTY(fd) isatty(fd)
#endif

#define CHUNK 65536

typedef struct { char local[FIND_PATH], remote[V4_PATH]; double size; } File;
static File *files;
static int nfiles, capfiles;
static double totalBytes;

static struct { const char *to, *code, *from, *dest, *mdir; const char *with[16]; int nwith, list, dry, port, noBanner; } opt;
static const char *bannerDir;                           /* the converter's working folder, for a manifest's {out} picture */

static void die(const char *fmt, ...)
{
	va_list a;
	fprintf(stderr, "v4send: ");
	va_start(a, fmt); vfprintf(stderr, fmt, a); va_end(a);
	fprintf(stderr, "\n");
	exit(1);
}

/* ---- the manifests: --manifests, next to the program, in ./manifests, or here ---- */
static char exeDir[FIND_PATH];

static int manifestPath(const char *game, char *out, int n)
{
	const char *dirs[5];
	char a[FIND_PATH], b[FIND_PATH];
	int i, k = 0;
	if (strstr(game, ".manifest") && isFile(game, NULL)) { snprintf(out, (size_t)n, "%s", game); return 0; }
	if (opt.mdir) dirs[k++] = opt.mdir;
	snprintf(a, sizeof a, "%s/manifests", exeDir); dirs[k++] = a;
	snprintf(b, sizeof b, "%s/../manifests", exeDir); dirs[k++] = b;
	dirs[k++] = "manifests";
	dirs[k++] = ".";                                     /* a port's PC drawer: run from there */
	for (i = 0; i < k; i++) { snprintf(out, (size_t)n, "%s/%s.manifest", dirs[i], game); if (isFile(out, NULL)) return 0; }
	return -1;
}

typedef struct { char names[64][64]; int n; } Names;
static int addManifest(const char *name, int isDir, void *ctx)
{
	Names *l = ctx;
	size_t k = strlen(name);
	if (!isDir && k > 9 && !strcmp(name + k - 9, ".manifest") && l->n < 64) {
		int i;
		snprintf(l->names[l->n], sizeof l->names[0], "%.*s", (int)(k - 9), name);
		for (i = 0; i < l->n; i++) if (!strcmp(l->names[i], l->names[l->n])) return 0;
		l->n++;
	}
	return 0;
}

static void allManifests(Names *l)                      /* every manifest it can see, by name */
{
	char a[FIND_PATH], b[FIND_PATH];
	l->n = 0;
	if (opt.mdir) dirEach(opt.mdir, addManifest, l);
	snprintf(a, sizeof a, "%s/manifests", exeDir); dirEach(a, addManifest, l);
	snprintf(b, sizeof b, "%s/../manifests", exeDir); dirEach(b, addManifest, l);
	dirEach("manifests", addManifest, l);
	dirEach(".", addManifest, l);
	qsort(l->names, (size_t)l->n, sizeof l->names[0], (int (*)(const void *, const void *))strcmp);
}

/* ---- the files: each 'copy' entry under the game's folder, the options left out unless asked for ---- */
static int optionWanted(const char *name)
{
	int i;
	for (i = 0; i < opt.nwith; i++) if (!strcasecmp(opt.with[i], name) || !strcmp(opt.with[i], "all")) return 1;
	return 0;
}

static int excluded(const Manifest *m, const char *rel)    /* under an option not asked for */
{
	int i;
	for (i = 0; i < m->nitem; i++) {
		size_t k = strlen(m->item[i].path);
		if (!m->item[i].isOption || optionWanted(m->item[i].name)) continue;
		if (!strncasecmp(rel, m->item[i].path, k) && (rel[k] == 0 || rel[k] == '/')) return 1;
	}
	return 0;
}

static void addFile(const char *local, const char *remote, double size)
{
	if (nfiles == capfiles) { capfiles = capfiles ? capfiles * 2 : 256; if (!(files = realloc(files, sizeof *files * (size_t)capfiles))) die("out of memory"); }
	snprintf(files[nfiles].local, FIND_PATH, "%s", local);
	snprintf(files[nfiles].remote, V4_PATH, "%s", remote);
	files[nfiles].size = size;
	totalBytes += size;
	nfiles++;
}

typedef struct { const Manifest *m; char local[FIND_PATH], remote[V4_PATH]; } Walk;
static void walk(const Manifest *m, const char *local, const char *remote);
static int walkOne(const char *name, int isDir, void *ctx)
{
	Walk *w = ctx;
	char l[FIND_PATH], r[V4_PATH];
	snprintf(l, sizeof l, "%s/%s", w->local, name);
	snprintf(r, sizeof r, "%s/%s", w->remote, name);
	(void)isDir;
	walk(w->m, l, r);
	return 0;
}
static void walk(const Manifest *m, const char *local, const char *remote)
{
	double size;
	if (excluded(m, remote)) return;
	if (isDirectory(local)) { Walk w; w.m = m; snprintf(w.local, sizeof w.local, "%s", local); snprintf(w.remote, sizeof w.remote, "%s", remote); dirEach(local, walkOne, &w); }
	else if (isFile(local, &size)) {
		if (size >= 4294967295.0) die("%s is over 4 GB: too big for an Amiga file", local);
		addFile(local, remote, size);
	}
}

static int byRemote(const void *a, const void *b) { return strcasecmp(((const File *)a)->remote, ((const File *)b)->remote); }

static void listFiles(const Manifest *m, const char *dir)
{
	int i;
	for (i = 0; i < m->nitem; i++) {
		char local[FIND_PATH], rel[V4_PATH];
		const char *s;
		if (m->item[i].isOption) continue;
		if (resolveCase(dir, m->item[i].path, local, sizeof local)) { fprintf(stderr, "  (no %s there: left out)\n", m->item[i].path); continue; }
		s = local + strlen(dir);                         /* its real spelling, from the folder down */
		while (*s == '/' || *s == '\\') s++;
		snprintf(rel, sizeof rel, "%s", s);
		walk(m, local, rel);
	}
	for (i = 0; i < m->nitem; i++) {                     /* options asked for that lie outside every copy entry */
		char local[FIND_PATH];
		const char *s;
		int j, inside = 0;
		if (!m->item[i].isOption || !optionWanted(m->item[i].name)) continue;
		for (j = 0; j < m->nitem; j++) { size_t k = strlen(m->item[j].path); if (!m->item[j].isOption && !strncasecmp(m->item[i].path, m->item[j].path, k) && (m->item[i].path[k] == '/' || !m->item[i].path[k])) inside = 1; }
		if (inside || resolveCase(dir, m->item[i].path, local, sizeof local)) continue;
		s = local + strlen(dir); while (*s == '/') s++;
		walk(m, local, s);
	}
	qsort(files, (size_t)nfiles, sizeof *files, byRemote);
}

static int pauseAtEnd, menuUsed;                        /* started from the menu; and its window shuts with it (Windows) */
static int crcFile(const char *p, uint32_t *crc, unsigned char *buf)
{
	FILE *f = fopen(p, "rb");
	size_t k;
	uint32_t c = 0;
	if (!f) return -1;
	while ((k = fread(buf, 1, CHUNK, f)) > 0) c = crc32Add(c, buf, k);
	fclose(f);
	*crc = c;
	return 0;
}

/* ---- finding the Vampire: a broadcast "who is waiting?", answers for 2 s ---- */
static int discover(char *host, int hn, int *port)
{
	vsock u = vsUdp(0);
	char ans[16][200];
	uint32_t from[16];
	int n = 0, round;
	if (u == VS_BAD) { fprintf(stderr, "v4send: cannot ask the network: %s\n", vsWhy()); return -1; }
	{ static int said; if (!said++) printf("Looking for a Vampire running v4recv ...\n"); fflush(stdout); }
	for (round = 0; round < 4 && !n; round++) {
		clock_t t0;
		vsSendTo(u, V4_ASK, (int)strlen(V4_ASK), 0xffffffffu, opt.port);
		t0 = clock();
		for (;;) {
			int w = vsWait(u, VS_BAD, 500);
			if (w == 1 && n < 16) {
				char m[200]; uint32_t ip; int k = vsRecvFrom(u, m, sizeof m - 1, &ip, NULL), j, dup = 0;
				if (k <= 0) continue;
				m[k] = 0;
				if (strncmp(m, V4_ANSWER, strlen(V4_ANSWER))) continue;
				for (j = 0; j < n; j++) if (from[j] == ip) dup = 1;
				if (!dup) { from[n] = ip; snprintf(ans[n], sizeof ans[0], "%s", m + strlen(V4_ANSWER)); n++; }
			}
			if (w <= 0 || (double)(clock() - t0) / CLOCKS_PER_SEC > 0.5) break;
		}
	}
	vsClose(u);
	if (!n) return -1;
	if (n > 1) {
		int i;
		printf("More than one is waiting; say which with --to:\n");
		for (i = 0; i < n; i++) printf("  %s %s\n", vsAddr(from[i]), ans[i]);
		exit(1);
	}
	{
		int p = 0; char name[100] = "";
		sscanf(ans[0], " %d %99[^\n]", &p, name);
		if (p > 0) *port = p;
		snprintf(host, (size_t)hn, "%s", vsAddr(from[0]));
		printf("Found %s at %s.\n", name[0] ? name : "a Vampire", host);
	}
	return 0;
}

static void progress(double done, double total, double secs, const char *name)
{
	double rate = secs > 0.5 ? done / secs : 0;
	int left = rate > 0 ? (int)((total - done) / rate) : -1;
	char eta[16] = "--:--";
	if (left >= 0) snprintf(eta, sizeof eta, "%d:%02d", left / 60, left % 60);
	printf("\r[%3d%%] %7.1f of %.1f MB  %5.2f MB/s  %s left  %-28.28s", total > 0 ? (int)(done * 100 / total) : 100, done / 1048576, total / 1048576, rate / 1048576, eta, name);
	fflush(stdout);
}

static int sendGame(const Manifest *m)
{
	char host[64], line[V4_LINE], code[32];
	int port = opt.port, i, sent = 0, have = 0, bad = 0;
	double done = 0, freeSpace = -1;
	unsigned char *buf = malloc(CHUNK);
	VsReader *r = malloc(sizeof *r);
	vsock s;
	time_t t0;
	if (!buf || !r) die("out of memory");
	if (opt.to) snprintf(host, sizeof host, "%s", opt.to);
	else {                                              /* from the menu it keeps looking: v4recv may not be started yet */
		int tries = pauseAtEnd || menuUsed ? 150 : 1;
		while (discover(host, sizeof host, &port)) if (--tries <= 0) die("no Vampire answered. Start v4recv on it, or give its address with --to.");
	}
	{ char *c = strchr(host, ':'); if (c) { port = atoi(c + 1); *c = 0; } }
	if ((s = vsConnect(host, port, 10000)) == VS_BAD) die("%s", vsWhy());
	vsReader(r, s);
	if (vsLine(r, line, sizeof line, 10000) <= 0 || strncmp(line, "V4RECV ", 7)) die("%s:%d is not v4recv", host, port);
	if (atoi(line + 7) != V4_PROTO) die("v4recv there speaks protocol %d, this v4send %d: use the same version on both", atoi(line + 7), V4_PROTO);
	if (opt.code) snprintf(code, sizeof code, "%s", opt.code);
	else {
		printf("The code v4recv shows on the Vampire: "); fflush(stdout);
		if (!fgets(code, sizeof code, stdin)) die("no code");
		code[strcspn(code, "\r\n ")] = 0;
	}
	vsPrintf(s, "HELLO %d %s banner", V4_PROTO, code);  /* "banner": a picture can be sent, if v4recv has a window for it */
	if (vsLine(r, line, sizeof line, 10000) <= 0) die("%s", vsWhy());
	if (strcmp(line, "OK") && strncmp(line, "OK ", 3)) die("the Vampire said: %s", !strncmp(line, "NO ", 3) ? line + 3 : line);
	vsPrintf(s, "GAME %s", m->title);
	{
		int bw = 0, bh = 0, w, h;
		char from[64];
		unsigned char *art;
		if (!opt.noBanner && sscanf(line, "OK banner %d %d", &bw, &bh) == 2 && bw > 0 && bh > 0 && (art = artFor(m, bannerDir, bw, bh, &w, &h, from, sizeof from))) {
			vsPrintf(s, "BANNER %d %d", w, h);
			if (vsSendAll(s, art, (long)w * h * 3)) die("%s", vsWhy());
			printf("Showing %s on the Vampire.\n", from);
			free(art);
		}
	}
	vsPrintf(s, "DEST %s", opt.dest ? opt.dest : m->dest);
	if (vsLine(r, line, sizeof line, 30000) <= 0) die("%s", vsWhy());
	if (!strcmp(line, "ASKING")) {                      /* someone at the Vampire picks the drawer */
		printf("On the Vampire, choose where %s goes...\n", m->title);
		fflush(stdout);
		if (vsLine(r, line, sizeof line, 30 * 60000) <= 0) die("%s", vsWhy());
	}
	if (!strncmp(line, "NO ", 3)) die("the Vampire said: %s", line + 3);
	{
		int used = 0;
		if (sscanf(line, "DEST %lf %n", &freeSpace, &used) < 1 || !used) die("the Vampire said: %s", line);
		if (freeSpace >= 0) freeSpace *= 1024;      /* it says KB */
		printf("Sending %s: %d files, %.1f MB, into %s on the Vampire", m->title, nfiles, totalBytes / 1048576, line + used);
		if (freeSpace >= 0) printf(" (%.1f MB free there)", freeSpace / 1048576);
		printf(".\n");
		if (freeSpace >= 0 && freeSpace < totalBytes) printf("Warning: that may not fit. Files already there are not sent again.\n");
	}
	vsPrintf(s, "TOTAL %d %.0f", nfiles, totalBytes / 1024 + 1);   /* KB, rounded up */
	t0 = time(NULL);
	for (i = 0; i < nfiles; i++) {
		File *f = &files[i];
		uint32_t crc;
		FILE *in;
		double left;
		if (crcFile(f->local, &crc, buf)) die("cannot read %s", f->local);
		vsPrintf(s, "FILE %.0f %08lx %s", f->size, (unsigned long)crc, f->remote);
		if (vsLine(r, line, sizeof line, V4_WAIT * 5) <= 0) die("\nlost the Vampire: %s", vsWhy());   /* it reads an old copy to check it: give it time */
		if (!strcmp(line, "HAVE")) { have++; done += f->size; progress(done, totalBytes, difftime(time(NULL), t0), f->remote); continue; }
		if (strcmp(line, "SEND")) die("\nthe Vampire said: %s", !strncmp(line, "NO ", 3) ? line + 3 : line);
		if (!(in = fopen(f->local, "rb"))) die("cannot read %s", f->local);
		for (left = f->size; left > 0; ) {
			size_t k = fread(buf, 1, left > CHUNK ? CHUNK : (size_t)left, in);
			if (!k) die("\n%s got shorter while it was sent", f->local);
			if (vsSendAll(s, buf, (long)k)) die("\nstopped: v4recv on the Vampire went away (stopped there, or the network dropped). Sending again goes on from here.");
			left -= (double)k; done += (double)k;
			progress(done, totalBytes, difftime(time(NULL), t0), f->remote);
		}
		fclose(in);
		if (vsLine(r, line, sizeof line, V4_WAIT) <= 0) die("\nstopped: v4recv on the Vampire went away (stopped there, or the network dropped). Sending again goes on from here.");
		if (!strcmp(line, "DONE")) sent++;
		else { printf("\n%s: %s\n", f->remote, !strncmp(line, "BAD ", 4) ? line + 4 : line); if (++bad >= 3 || strstr(line, "disk full")) die("stopped"); }
	}
	vsPrintf(s, "END");
	vsLine(r, line, sizeof line, 10000);
	{
		double secs = difftime(time(NULL), t0);
		printf("\nDone: %d sent, %d already there%s", sent, have, bad ? "" : ".");
		if (bad) printf(", %d failed.", bad);
		if (secs > 0) printf(" %.1f MB in %.0f s.", totalBytes / 1048576, secs);
		printf("\n");
	}
	vsClose(s);
	free(buf); free(r);
	return bad ? 1 : 0;
}

/* ---- prepare: the port's converter, run here before sending ---- */
static void quoteInto(char *out, size_t n, const char *s)    /* s added to out as one shell argument */
{
	size_t k = strlen(out);
#ifdef _WIN32
	snprintf(out + k, n - k, "\"%s\"", s);                /* Windows paths hold no double quotes */
#else
	if (k + 3 > n) return;
	out[k++] = '\'';                                    /* '...', with each ' as '\'' */
	for (; *s && k + 6 < n; s++) {
		if (*s == '\'') { memcpy(out + k, "'\\''", 4); k += 4; }
		else out[k++] = *s;
	}
	out[k++] = '\''; out[k] = 0;
#endif
}

static int makeDirs(const char *p)
{
	char part[FIND_PATH];
	size_t i, k = strlen(p);
	for (i = 1; i <= k; i++) {
		if (p[i] != '/' && p[i] != '\\' && p[i]) continue;
		if (i == 2 && p[1] == ':') continue;               /* C: */
		snprintf(part, sizeof part, "%.*s", (int)i, p);
		if (isDirectory(part)) continue;
#ifdef _WIN32
		if (!CreateDirectoryA(part, NULL)) return -1;
#else
		if (mkdir(part, 0755)) return -1;
#endif
	}
	return 0;
}

static void workDir(const char *manifest, char *out, size_t n)   /* the cache folder, per manifest */
{
	const char *base = NULL, *e, *name = manifest, *s;
	char tmp[FIND_PATH];
#ifdef _WIN32
	base = getenv("LOCALAPPDATA");
	snprintf(tmp, sizeof tmp, "%s\\v4send", base ? base : ".");
#elif defined(__APPLE__)
	base = getenv("XDG_CACHE_HOME");                    /* set on purpose: used here too */
	if (base && *base) snprintf(tmp, sizeof tmp, "%s/v4send", base); else snprintf(tmp, sizeof tmp, "%s/Library/Caches/v4send", homeDir());
#else
	base = getenv("XDG_CACHE_HOME");
	if (base && *base) snprintf(tmp, sizeof tmp, "%s/v4send", base); else snprintf(tmp, sizeof tmp, "%s/.cache/v4send", homeDir());
#endif
	if ((s = strrchr(name, '/'))) name = s + 1;
	if ((s = strrchr(name, '\\'))) name = s + 1;
	e = strstr(name, ".manifest");
	snprintf(out, n, "%s/%.*s", tmp, (int)(e ? e - name : (long)strlen(name)), name);
}

static void prepareCommand(const Manifest *m, const char *game, const char *out, char *cmd, size_t n)
{
	const char *p = m->prepare;
	int i;
	cmd[0] = 0;
	while (*p && strlen(cmd) + 8 < n) {
		const char *with = !strncmp(p, "{game}", 6) ? game : !strncmp(p, "{out}", 5) ? out : !strncmp(p, "{here}", 6) ? m->here : NULL;
		if (with) {                                     /* {here}/script: the whole word quoted */
			char word[FIND_PATH * 2];
			size_t len = p[1] == 'o' ? 5 : 6, w;
			snprintf(word, sizeof word, "%s", with);
			w = strcspn(p + len, " \t");
			snprintf(word + strlen(word), sizeof word - strlen(word), "%.*s", (int)w, p + len);
			quoteInto(cmd, n, word);
			p += len + w;
		} else { size_t k = strlen(cmd); cmd[k] = *p++; cmd[k + 1] = 0; }
	}
	for (i = 0; i < m->nprepIf; i++)
		if (optionWanted(m->prepIf[i].name)) snprintf(cmd + strlen(cmd), n - strlen(cmd), " %s", m->prepIf[i].args);
}

/* Started without a game, by someone at the keyboard: the games found here, and the questions
 * the options would have answered. Double-clicked on Windows its window would shut at the end
 * before anything could be read, so there it waits for Enter. */
static void pauseNow(void)
{
	char b[8];
	if (!pauseAtEnd) return;
	printf("\nPress Enter to close.");
	fflush(stdout);
	if (!fgets(b, sizeof b, stdin)) return;
}
static const char *menu(void)
{
	static Names l;
	static char withBuf[16][32];
	static Manifest m;
	int have[64], n = 0, i, pick = 0;
	char path[FIND_PATH], why[256], line[64];
	Found f[FIND_MAX];
#ifdef _WIN32
	{ DWORD ids[2]; if (GetConsoleProcessList(ids, 2) == 1) pauseAtEnd = 1; }   /* the console is ours alone: double-clicked */
#endif
	atexit(pauseNow);
	menuUsed = 1;
	printf("v4send %s: game files from this computer to a Vampire running v4recv.\n\n", V4_VERSION);
	allManifests(&l);
	if (!l.n) die("no .manifest files here. Start v4send in the folder of the port's PC download (it has a 'manifests' folder), or see v4send --help.");
	for (i = 0; i < l.n; i++) {
		if (manifestPath(l.names[i], path, sizeof path) || manifestRead(path, &m, why, sizeof why)) continue;
		if (findGame(&m, f, FIND_MAX) < 1) { printf("     %s: not found on this computer\n", m.title); continue; }
		have[n++] = i;
		printf(" %2d  %s   (%s: %s)\n", n, m.title, f[0].store, f[0].path);
	}
	if (!n) die("none of these games is installed here as far as it can see. Give a game's folder: v4send --from FOLDER GAME");
	while (pick < 1 || pick > n) {
		if (n == 1) { pick = 1; break; }
		printf("\nWhich one (1-%d)? ", n); fflush(stdout);
		if (!fgets(line, sizeof line, stdin)) exit(1);
		pick = atoi(line);
	}
	manifestPath(l.names[have[pick - 1]], path, sizeof path);
	manifestRead(path, &m, why, sizeof why);
	printf("\n%s.\n", m.title);
	for (i = 0; i < m.nitem; i++) if (m.item[i].isOption && opt.nwith < 16) {
		printf("Also send %s? (y/N) ", m.item[i].about[0] ? m.item[i].about : m.item[i].name); fflush(stdout);
		if (!fgets(line, sizeof line, stdin)) exit(1);
		if (line[0] == 'y' || line[0] == 'Y') { snprintf(withBuf[opt.nwith], sizeof withBuf[0], "%s", m.item[i].name); opt.with[opt.nwith] = withBuf[opt.nwith]; opt.nwith++; }
	}
	printf("\nOn the Vampire, start v4recv now (its icon, or the port's installer). It shows a code.\n\n");
	return l.names[have[pick - 1]];
}

static void usage(void)
{
	fprintf(stderr, "usage: v4send [--to ADDRESS] [--code N] [--from DIR] [--dest DRAWER] [--with OPTION] [--dry-run] GAME\n"
	                "       v4send --list\n");
	exit(2);
}

int main(int argc, char **argv)
{
	int i;
	const char *game = NULL;
	Manifest m;
	Found found[FIND_MAX];
	char path[FIND_PATH], why[300];
	setvbuf(stdout, NULL, _IOLBF, 0);
	opt.port = V4_PORT;
	snprintf(exeDir, sizeof exeDir, "%s", argv[0]);
	{ char *s = strrchr(exeDir, '/'), *b = strrchr(exeDir, '\\'); if (b > s) s = b; if (s) *s = 0; else snprintf(exeDir, sizeof exeDir, "."); }
	for (i = 1; i < argc; i++) {
		const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
		if (!strcmp(a, "--to") && v) { opt.to = v; i++; }
		else if (!strcmp(a, "--code") && v) { opt.code = v; i++; }
		else if (!strcmp(a, "--from") && v) { opt.from = v; i++; }
		else if (!strcmp(a, "--dest") && v) { opt.dest = v; i++; }
		else if (!strcmp(a, "--with") && v && opt.nwith < 16) { opt.with[opt.nwith++] = v; i++; }
		else if (!strcmp(a, "--port") && v) { opt.port = atoi(v); i++; }
		else if (!strcmp(a, "--manifests") && v) { opt.mdir = v; i++; }
		else if (!strcmp(a, "--list")) opt.list = 1;
		else if (!strcmp(a, "--dry-run")) opt.dry = 1;
		else if (!strcmp(a, "--no-banner")) opt.noBanner = 1;
		else if (a[0] == '-') usage();
		else game = a;
	}
	if (opt.list) {                                      /* every manifest, and where each game is on this computer */
		Names l;
		allManifests(&l);
		if (!l.n) die("no .manifest files found (--manifests DIR)");
		for (i = 0; i < l.n; i++) {
			int n, j;
			if (manifestPath(l.names[i], path, sizeof path) || manifestRead(path, &m, why, sizeof why)) { printf("%-12s %s\n", l.names[i], why); continue; }
			n = findGame(&m, found, FIND_MAX);
			printf("%-12s %s: %s\n", l.names[i], m.title, n ? "" : "not found on this computer");
			for (j = 0; j < n; j++) printf("             %-14s %s\n", found[j].store, found[j].path);
		}
		return 0;
	}
	if (!game) {                                         /* started with nothing (double-clicked): a menu */
		if (!ISATTY(0)) usage();
		game = menu();
	}
	if (manifestPath(game, path, sizeof path)) die("no manifest for %s (v4send --list shows the games)", game);
	if (manifestRead(path, &m, why, sizeof why)) die("%s", why);
	if (opt.from) {
		if (!gameHere(&m, opt.from)) die("%s does not hold %s (it needs %s)", opt.from, m.title, m.need[0]);
		snprintf(found[0].path, FIND_PATH, "%s", opt.from);
		snprintf(found[0].store, sizeof found[0].store, "the folder given");
	} else {
		int n = findGame(&m, found, FIND_MAX);
		if (!n) die("%s is not installed here as far as it can see: give its folder with --from", m.title);
		if (n > 1) printf("%s is here %d times; using the first (--from picks another):\n", m.title, n);
		for (i = 0; i < n && n > 1; i++) printf("  %-14s %s\n", found[i].store, found[i].path);
	}
	printf("%s: %s (%s)\n", m.title, found[0].path, found[0].store);
	if (m.prepare[0]) {                                  /* the port's converter first; then its output is sent */
		static char out[FIND_PATH];
		char cmd[4096];
		workDir(path, out, sizeof out);
		bannerDir = out;
		prepareCommand(&m, found[0].path, out, cmd, sizeof cmd);
		printf("Preparing it here first, into %s:\n  %s\n", out, cmd);
		if (opt.dry) { printf("(not run: --dry-run)\n"); return 0; }
		if (makeDirs(out)) die("cannot make %s", out);
		fflush(stdout);
		if ((i = system(cmd)) != 0) die("preparing %s failed (%d): nothing sent", m.title, i);
		listFiles(&m, out);
	} else
		listFiles(&m, found[0].path);
	if (!nfiles) die("nothing to send");
	{
		int any = 0;
		for (i = 0; i < m.nitem; i++) if (m.item[i].isOption) {
			if (!any++) printf("Options:\n");
			printf("  --with %-8s %s%s\n", m.item[i].name, m.item[i].about, optionWanted(m.item[i].name) ? " (taken)" : "");
		}
	}
	if (opt.dry) {
		for (i = 0; i < nfiles; i++) printf("  %10.0f  %s\n", files[i].size, files[i].remote);
		printf("%d files, %.1f MB, to %s\n", nfiles, totalBytes / 1048576, opt.dest ? opt.dest : m.dest);
		{
			int w, h; char from[64]; unsigned char *art = opt.noBanner ? NULL : artFor(&m, bannerDir, 460, 215, &w, &h, from, sizeof from);
			if (art) printf("Picture for v4recv's window: %s (%d x %d)\n", from, w, h); else printf("Picture for v4recv's window: none found\n");
			free(art);
		}
		return 0;
	}
	if (vsInit()) die("%s", vsWhy());
	return sendGame(&m);
}
