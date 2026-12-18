/* v4recv: receives a game's files from v4send on a PC, into a drawer on this machine.
 *
 * Started on demand (from its icon or the Shell), it shows a code and waits; nothing listens on
 * the network before or after. The PC finds it by a UDP broadcast, connects by TCP, gives the
 * code, then sends the files one by one. Every file goes into a temporary file first and takes
 * its name only when its CRC-32 is right; a file already there with the same size and CRC is
 * kept, so an interrupted copy goes on where it stopped. It writes nowhere but under the drawer:
 * the one given here (DEST), the one the person at the Vampire picks when the PC proposes one
 * (a drawer requester, starting where the PC proposed: Games: for Games:WarWind; the game's own
 * drawer, WarWind, is made in the drawer picked), or, with nobody to ask, the PC's proposal
 * (never on a system volume).
 *
 *   Shell:      v4recv [DEST=drawer] [CODE=n] [NAME=text] [PORT=n] [KEEP] [WINDOW] [ASK] [NOASK]
 *               (WINDOW: its own window, as from Workbench: for an installer that runs it;
 *                ASK: the requester, in a Shell; NOASK: none, take the PC's drawer. It asks
 *                from Workbench and with WINDOW or ASK; not otherwise in a Shell, which may be
 *                a remote one that looks interactive but has nobody at the screen.)
 *   Workbench:  the same as tooltypes in its icon.
 *
 * It also builds on Linux and Mac (POSIX), to test the PC side without a Vampire:
 *               v4recv [--dest DIR] [--code N] [--name TEXT] [--port N] [--keep] [--ask]
 * There a drawer "Vol:Path" from the PC goes to ./Vol/Path, or under --dest; --ask reads the
 * drawer to put the game's drawer in ("Vol:Path", or nothing for the PC's) from the input.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../common/vsock.h"
#include "../common/crc32.h"
#include "../common/proto.h"

#if defined(__amigaos__) || defined(__AMIGA__)
#define AMIGA_OS 1
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/icon.h>
#include <proto/asl.h>
#include <libraries/asl.h>
#include <dos/dos.h>
#include <dos/rdargs.h>
#include <workbench/startup.h>
#include <workbench/workbench.h>
#include <hardware/custom.h>
extern struct WBStartup *_WBenchMsg;
struct Library *IconBase;
#include "gui.h"
static const char version[] __attribute__((used)) = "$VER: v4recv " V4_VERSION " (18.12.2026)";
#else
#include <errno.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <dirent.h>
#include <unistd.h>
#endif

#define CHUNK 262144
#ifdef V4_TIMING                                        /* where a transfer's time goes: -DV4_TIMING */
static clock_t tNet, tCrc, tWrite;
#define TIME(acc, stmt) do { clock_t t_ = clock(); stmt; acc += clock() - t_; } while (0)
#else
#define TIME(acc, stmt) stmt
#endif

static struct { char dest[V4_PATH], code[16], name[64]; int port, keep, fixed, ask, list, autoclose; } opt;
static unsigned char *buf;

/* ---- saying things: the Shell, or a console window when started from Workbench ---- */
#ifdef AMIGA_OS
static BPTR con;
static int gui;                                         /* its own window is open: everything is shown there */
static void conPoll(void)                               /* Stop or the close gadget means stop, like Ctrl-C */
{
	if (gui && guiPoll()) Signal(FindTask(NULL), SIGBREAKF_CTRL_C);
}
#else
#define conPoll()
#endif
static void say(const char *fmt, ...)
{
	char b[1024];
	va_list a;
	int n;
	va_start(a, fmt); n = vsnprintf(b, sizeof b, fmt, a); va_end(a);
	if (n < 0) return;
	if (n >= (int)sizeof b) n = sizeof b - 1;
#ifdef AMIGA_OS
	if (gui) { guiSay(b); return; }
	Write(con ? con : Output(), b, n);
#else
	fwrite(b, 1, (size_t)n, stdout); fflush(stdout);
#endif
}

/* Megabytes with one decimal, from whole numbers: libnix's printf has no floating point. */
static const char *mb(double bytes)
{
	static char b[4][24];
	static int k;
	unsigned long tenths = (unsigned long)(bytes / 104857.6 + 0.5);
	k = (k + 1) & 3;
	snprintf(b[k], sizeof b[k], "%lu.%lu", tenths / 10, tenths % 10);
	return b[k];
}

/* One line, drawn over itself: a bar, how much has come, how fast, how long still. Whole numbers only. */
static void progress(double done, double total, double sent, long secs)
{
	char bar[25];
	int i, fill = total > 0 ? (int)(done * 24 / total) : 24;
	unsigned long pct = total > 0 ? (unsigned long)(done * 100 / total) : 100;
	unsigned long kbs = secs > 0 ? (unsigned long)(sent / 1024 / (double)secs) : 0;
	char left[40] = "";
	if (fill > 24) fill = 24;
	for (i = 0; i < 24; i++) bar[i] = i < fill ? '#' : '-';
	bar[24] = 0;
	if (kbs > 0 && secs >= 3) {
		unsigned long l = (unsigned long)((total - done) / 1024 / (double)kbs);
		if (l >= 90) snprintf(left, sizeof left, "  %lu min left", (l + 30) / 60);
		else snprintf(left, sizeof left, "  %lu s left", l);
	}
#ifdef AMIGA_OS
	if (gui) { char t[96];
		if (sent > 0) snprintf(t, sizeof t, "%s of %s MB   %lu KB/s %s", mb(done), mb(total), kbs, done < total ? left : "");
		else snprintf(t, sizeof t, "%s of %s MB   %s", mb(done), mb(total), done < total ? "checking what is already there" : "all of it was already there");
		guiProgress(total > 0 ? (int)(done * 1000 / total) : 1000, t); return; }
#endif
	say("\r [%s] %3lu%%  %s of %s MB  %lu KB/s%s      ", bar, pct > 100 ? 100 : pct, mb(done), mb(total), kbs, left);
}

/* ---- the file system ---- */
static void join(char *out, size_t n, const char *dest, const char *rel)
{
	size_t k = strlen(dest);
	if (!*rel) snprintf(out, n, "%s", dest);
	else if (k && (dest[k - 1] == ':' || dest[k - 1] == '/')) snprintf(out, n, "%s%s", dest, rel);
	else snprintf(out, n, "%s/%s", dest, rel);
}

#ifdef AMIGA_OS
static int fileSize(const char *p, unsigned long *size)  /* 1 a file, 2 a drawer, 0 nothing */
{
	BPTR l = Lock((CONST_STRPTR)p, ACCESS_READ);
	struct FileInfoBlock *f;
	int r = 0;
	if (!l) return 0;
	if ((f = AllocDosObject(DOS_FIB, NULL))) {
		if (Examine(l, f)) { r = f->fib_DirEntryType > 0 ? 2 : 1; if (size) *size = (unsigned long)f->fib_Size; }
		FreeDosObject(DOS_FIB, f);
	}
	UnLock(l);
	return r;
}
static void drawerIcon(const char *p)                   /* so the drawer shows on Workbench */
{
	char info[V4_PATH + 8];
	struct DiskObject *d;
	snprintf(info, sizeof info, "%s.info", p);
	if (!IconBase || fileSize(info, NULL)) return;
	if ((d = GetDefDiskObject(WBDRAWER))) { PutDiskObject((CONST_STRPTR)p, d); FreeDiskObject(d); }
}
static int makeDir(const char *p)
{
	BPTR l;
	if (fileSize(p, NULL) == 2) return 0;
	if (!(l = CreateDir((CONST_STRPTR)p))) return -1;
	UnLock(l);
	drawerIcon(p);
	return 0;
}
static double freeBytes(const char *p)
{
	BPTR l = Lock((CONST_STRPTR)p, ACCESS_READ);
	struct InfoData *d;
	double r = -1;
	if (!l) return -1;
	if ((d = AllocVec(sizeof *d, MEMF_PUBLIC | MEMF_CLEAR))) {
		if (Info(l, d)) r = ((double)d->id_NumBlocks - (double)d->id_NumBlocksUsed) * (double)d->id_BytesPerBlock;
		FreeVec(d);
	}
	UnLock(l);
	return r;
}
static double treeBytes(const char *p)                  /* the files under a drawer, added up */
{
	BPTR l = Lock((CONST_STRPTR)p, ACCESS_READ);
	struct FileInfoBlock *f;
	double sum = 0;
	if (!l) return 0;
	if ((f = AllocDosObject(DOS_FIB, NULL))) {
		if (Examine(l, f) && f->fib_DirEntryType > 0)
			while (ExNext(l, f)) {
				if (f->fib_DirEntryType > 0) {
					char sub[V4_PATH + 120];
					size_t k = strlen(p);
					snprintf(sub, sizeof sub, "%s%s%s", p, k && (p[k - 1] == ':' || p[k - 1] == '/') ? "" : "/", (char *)f->fib_FileName);
					sum += treeBytes(sub);
				} else sum += (double)(unsigned long)f->fib_Size;
			}
		FreeDosObject(DOS_FIB, f);
	}
	UnLock(l);
	return sum;
}
static int renameFile(const char *from, const char *to)
{
	DeleteFile((CONST_STRPTR)to);
	return Rename((CONST_STRPTR)from, (CONST_STRPTR)to) ? 0 : -1;
}
static void removeFile(const char *p) { DeleteFile((CONST_STRPTR)p); }
static const char *dosWhy(void) { static char b[100]; Fault(IoErr(), NULL, (STRPTR)b, sizeof b); return b; }
#else
static int fileSize(const char *p, unsigned long *size)
{
	struct stat s;
	if (stat(p, &s)) return 0;
	if (size) *size = (unsigned long)s.st_size;
	return S_ISDIR(s.st_mode) ? 2 : 1;
}
static int makeDir(const char *p) { return fileSize(p, NULL) == 2 || !mkdir(p, 0755) ? 0 : -1; }
static double freeBytes(const char *p) { struct statvfs v; if (getenv("V4RECV_TEST_FREE_KB")) return atof(getenv("V4RECV_TEST_FREE_KB")) * 1024;   /* for the tests */
	return statvfs(p, &v) ? -1 : (double)v.f_bavail * (double)v.f_frsize; }
static double treeBytes(const char *p)
{
	DIR *d = opendir(p);
	struct dirent *e;
	double sum = 0;
	if (!d) return 0;
	while ((e = readdir(d))) {
		char sub[V4_PATH + 300];
		struct stat st;
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
		snprintf(sub, sizeof sub, "%s/%s", p, e->d_name);
		if (stat(sub, &st)) continue;
		sum += S_ISDIR(st.st_mode) ? treeBytes(sub) : (double)st.st_size;
	}
	closedir(d);
	return sum;
}
static int renameFile(const char *from, const char *to) { return rename(from, to); }
static void removeFile(const char *p) { remove(p); }
static const char *dosWhy(void) { return strerror(errno); }
#endif

/* Files read and written in whole blocks: through AmigaDOS on the Amiga, where libnix's stdio took
 * 24 s to write what Write() writes in 9 (40 MB to the V4's disk). */
#ifdef AMIGA_OS
typedef BPTR WFile;
#define W_NONE 0
static WFile wOpen(const char *p, int write) { return Open((CONST_STRPTR)p, write ? MODE_NEWFILE : MODE_OLDFILE); }
static long wRead(WFile f, void *b, long n) { return Read(f, b, n); }
static long wWrite(WFile f, const void *b, long n) { return Write(f, (APTR)b, n); }
static int wClose(WFile f) { return Close(f) ? 0 : -1; }
#else
typedef FILE *WFile;
#define W_NONE NULL
static WFile wOpen(const char *p, int write) { return fopen(p, write ? "wb" : "rb"); }
static long wRead(WFile f, void *b, long n) { return (long)fread(b, 1, (size_t)n, f); }
static long wWrite(WFile f, const void *b, long n) { return (long)fwrite(b, 1, (size_t)n, f); }
static int wClose(WFile f) { return fclose(f) ? -1 : 0; }
#endif

static int crcOf(const char *p, uint32_t *crc)          /* the CRC of a file there; -1 unreadable */
{
	WFile f = wOpen(p, 0);
	long k;
	uint32_t c = 0;
	if (f == W_NONE) return -1;
	while ((k = wRead(f, buf, CHUNK)) > 0) { c = crc32Add(c, buf, (unsigned long)k); if (vsStopped()) break; }
	wClose(f);
	*crc = c;
	return 0;
}

/* A path from the PC: names joined by '/', none empty, "." or "..", no ':' or '\', none too long. */
static int safeRel(const char *rel)
{
	const char *p = rel, *s;
	if (!*rel || strlen(rel) >= V4_PATH - 64) return 0;
	for (;;) {
		size_t n;
		s = strchr(p, '/');
		n = s ? (size_t)(s - p) : strlen(p);
		if (!n || n > 107 || (n == 1 && p[0] == '.') || (n == 2 && p[0] == '.' && p[1] == '.')) return 0;
		{ size_t i; for (i = 0; i < n; i++) if (p[i] == ':' || p[i] == '\\' || (unsigned char)p[i] < 32 || p[i] == '"') return 0; }
		if (!s) return 1;
		p = s + 1;
	}
}

/* The drawer and every one above it that is missing (after the volume on the Amiga). */
static int makeAll(const char *p)
{
	char part[V4_PATH];
	const char *s = strchr(p, ':');
	s = s ? s + 1 : p + 1;
	while ((s = strchr(s, '/'))) {
		snprintf(part, sizeof part, "%.*s", (int)(s - p), p);
		if (makeDir(part)) return -1;
		s++;
	}
	return makeDir(p);
}

/* Each drawer on the way to the file, made if missing (with an icon on the Amiga). */
static int makeParents(const char *dest, const char *rel)
{
	char part[V4_PATH], full[V4_PATH + 64];
	const char *s = rel;
	while ((s = strchr(s, '/'))) {
		snprintf(part, sizeof part, "%.*s", (int)(s - rel), rel);
		join(full, sizeof full, dest, part);
		if (makeDir(full)) { say("  cannot make the drawer %s: %s\n", full, dosWhy()); return -1; }
		s++;
	}
	return 0;
}

/* The drawer the PC proposes: Vol:Path. Not a system one; the volume has to be there. */
static int destFromPc(const char *want, char *out, size_t n, char *why, size_t wn)
{
	static const char *const no[] = { "SYS", "SYSTEM", "C", "S", "L", "LIBS", "DEVS", "FONTS", "LOCALE", "ENV", "ENVARC", "T", "RAM", "KICKSTART", "WORKBENCH", "PROGDIR" };
	const char *c = strchr(want, ':');
	char vol[64];
	unsigned i;
	if (!c || c == want || (size_t)(c - want) >= sizeof vol || strchr(c + 1, ':') || (c[1] && !safeRel(c + 1))) { snprintf(why, wn, "%s is not a drawer name like Games:Name", want); return -1; }
	snprintf(vol, sizeof vol, "%.*s", (int)(c - want), want);
	for (i = 0; vol[i]; i++) if (vol[i] >= 'a' && vol[i] <= 'z') vol[i] -= 32;
	for (i = 0; i < sizeof no / sizeof *no; i++) if (!strcmp(vol, no[i])) { snprintf(why, wn, "it will not write to %s: give v4recv DEST= for that", want); return -1; }
#ifdef AMIGA_OS
	snprintf(vol, sizeof vol, "%.*s", (int)(c - want + 1), want);
	if (fileSize(vol, NULL) != 2) { snprintf(why, wn, "there is no volume %s here", vol); return -1; }
	snprintf(out, n, "%s", want);
#else
	{                                                   /* Vol:Path -> BASE/Vol/Path */
		char rel[V4_PATH];
		snprintf(rel, sizeof rel, "%.*s%s%s", (int)(c - want), want, c[1] ? "/" : "", c + 1);
		join(out, n, opt.dest[0] ? opt.dest : ".", rel);
	}
#endif
	return 0;
}

/* The person at this machine picks where the game goes: the drawer to make the PC's last part
 * (WarWind) in, starting where the PC proposed (Games:). 0 picked, 1 cancelled, -1 cannot ask. */
static int askDrawer(const char *game, const char *want, char *out, size_t n)
{
	char parent[V4_PATH], leaf[128], got[V4_PATH];
	const char *c = strrchr(want, '/');
	size_t k;
	if (!c) c = strchr(want, ':');
	if (!c || !c[1]) return -1;                         /* a bare volume: nothing to make in it */
	snprintf(parent, sizeof parent, "%.*s", (int)(c - want + (*c == ':')), want);
	snprintf(leaf, sizeof leaf, "%s", c + 1);
#ifdef AMIGA_OS
	{
		struct Library *AslBase = OpenLibrary((CONST_STRPTR)"asl.library", 37);
		struct FileRequester *fr;
		char title[200];
		int r = -1;
		if (!AslBase) return -1;
		snprintf(title, sizeof title, "Where should %s go? (a drawer %s is made in it)", game[0] ? game : "it", leaf);
		if ((fr = AllocAslRequestTags(ASL_FileRequest, TAG_DONE))) {
			if (AslRequestTags(fr, ASLFR_TitleText, (ULONG)title,
			                   ASLFR_InitialDrawer, (ULONG)(fileSize(parent, NULL) == 2 ? parent : "SYS:"),
			                   ASLFR_DrawersOnly, TRUE, ASLFR_DoSaveMode, TRUE,
			                   ASLFR_PositiveText, (ULONG)"Here", ASLFR_InitialHeight, 300, TAG_DONE)) {
				snprintf(got, sizeof got, "%s", (char *)fr->fr_Drawer);
				r = 0;
			} else r = 1;
			FreeAslRequest(fr);
		}
		CloseLibrary(AslBase);
		if (r) return r;
		if (!strchr(got, ':')) {                        /* a drawer relative to here: give it its full name */
			BPTR l = Lock((CONST_STRPTR)(got[0] ? got : ""), ACCESS_READ);
			if (!l || !NameFromLock(l, (STRPTR)got, sizeof got)) { if (l) UnLock(l); return -1; }
			UnLock(l);
		}
	}
#else
	say("Where should %s go? The drawer %s is made in it [%s]: ", game[0] ? game : "it", leaf, parent);
	if (!fgets(got, sizeof got, stdin)) return 1;
	got[strcspn(got, "\r\n")] = 0;
	if (!got[0]) snprintf(got, sizeof got, "%s", parent);
	{                                                   /* Vol:Path -> BASE/Vol/Path, as from the PC */
		char why[200], mapped[V4_PATH];
		if (destFromPc(got, mapped, sizeof mapped, why, sizeof why) && strcmp(got, parent)) { say("%s\n", why); return 1; }
		if (strcmp(got, parent)) snprintf(got, sizeof got, "%s", mapped);
		else { destFromPc(want, out, n, why, sizeof why); return 0; }
	}
#endif
	k = strlen(got);                                    /* the game's own drawer picked already: not WarWind/WarWind */
	if (k >= strlen(leaf) && !strcasecmp(got + k - strlen(leaf), leaf) && (k == strlen(leaf) || strchr(":/", got[k - strlen(leaf) - 1]))) snprintf(out, n, "%s", got);
	else join(out, n, got, leaf);
	return 0;
}

/* ---- one connection: the code, the drawer, the files ---- */
static int bannerRoom(int *w, int *h)                   /* 1 a picture can be shown, and how large */
{
#ifdef AMIGA_OS
	return gui && guiWantsBanner(w, h);
#else
	if (!getenv("V4RECV_TEST_BANNER")) return 0;        /* the tests: it is written there as a PPM */
	*w = 460; *h = 215;
	return 1;
#endif
}
static void showBanner(unsigned char *rgb, int w, int h)
{
#ifdef AMIGA_OS
	guiBanner(rgb, w, h);
#else
	FILE *f = fopen(getenv("V4RECV_TEST_BANNER"), "wb");
	if (f) { fprintf(f, "P6\n%d %d\n255\n", w, h); fwrite(rgb, 3, (size_t)w * h, f); fclose(f); }
	free(rgb);
#endif
}

/* 1 all of it came; 0 it did not, and the PC may try again; 2 cancelled here; 3 it cannot be done (no room, files not kept) */
static int session(vsock s, const char *peer, int *wrong)
{
	VsReader *r = malloc(sizeof *r);
	char line[V4_LINE], dest[V4_PATH] = "", why[200], game[128] = "", more[16] = "";
	int bw = 0, bh = 0;
	unsigned long nfiles = 0, got = 0, kept = 0, kb = 0, nbad = 0;
	double bytes = 0, done = 0, sent = 0, room = -1;
	time_t t0 = time(NULL), ts = 0, shown = 0;
	int ok = 0, drawn = 0;
	char noRoom[160] = "";
	if (!r) return 0;
	vsReader(r, s);
	vsPrintf(s, "V4RECV %d %s", V4_PROTO, opt.name);
	if (vsLine(r, line, sizeof line, 20000) <= 0) { say("%s went away: %s\n", peer, vsWhy()); goto out; }
	{
		int v; char code[32] = "";
		if (sscanf(line, "HELLO %d %31s %15s", &v, code, more) < 2 || v != V4_PROTO) { vsPrintf(s, "NO this is v4recv protocol %d", V4_PROTO); say("%s spoke another protocol: %.60s\n", peer, line); goto out; }
		if (strcmp(code, opt.code)) { vsPrintf(s, "NO wrong code"); say("%s gave a wrong code.\n", peer); (*wrong)++; goto out; }
	}
	if (!strcmp(more, "banner") && bannerRoom(&bw, &bh)) vsPrintf(s, "OK banner %d %d", bw, bh);   /* a picture of the game may come */
	else vsPrintf(s, "OK");
	say("%s is connected.\n", peer);
	for (;;) {                                          /* GAME and DEST, any order, then TOTAL */
		if (vsLine(r, line, sizeof line, V4_WAIT) <= 0) { say("lost the PC: %s\n", vsWhy()); goto out; }
		if (!strncmp(line, "GAME ", 5)) snprintf(game, sizeof game, "%s", line + 5);
		else if (!strncmp(line, "BANNER ", 7)) {        /* W H, then W*H*3 bytes of RGB */
			int w = 0, h = 0; long n, k = 0;
			unsigned char *p;
			if (sscanf(line + 7, "%d %d", &w, &h) != 2 || w < 1 || h < 1 || w > bw || h > bh) { vsPrintf(s, "NO a picture of %d x %d was not asked for", w, h); goto out; }
			n = (long)w * h * 3;
			if (!(p = malloc((size_t)n))) { vsPrintf(s, "NO out of memory"); goto out; }
			while (k < n) { long g = vsBytes(r, p + k, n - k, V4_WAIT); if (g <= 0) { free(p); say("lost the PC: %s\n", vsWhy()); goto out; } k += g; }
			showBanner(p, w, h);
		}
		else if (!strncmp(line, "DEST ", 5)) {
			int a = 1;
			if (opt.fixed) snprintf(dest, sizeof dest, "%s", opt.dest);
			else if (opt.ask) {
				say("Choose where %s goes, in the requester.\n", game[0] ? game : "it");
				vsPrintf(s, "ASKING");                  /* the PC waits for the person here */
				a = askDrawer(game, line + 5, dest, sizeof dest);
				if (a == 1) { vsPrintf(s, "NO cancelled on the Vampire"); say("Cancelled.\n"); ok = 2; goto out; }
			}
			if (!opt.fixed && a && destFromPc(line + 5, dest, sizeof dest, why, sizeof why)) { vsPrintf(s, "NO %s", why); say("Not sent: %s\n", why); goto out; }
			if (makeAll(dest)) { vsPrintf(s, "NO cannot make the drawer %s: %s", dest, dosWhy()); say("Cannot make the drawer %s: %s\n", dest, dosWhy()); goto out; }
			{ double fr = room = freeBytes(dest); vsPrintf(s, "DEST %ld %s", fr < 0 ? -1L : (long)(fr / 1024 > 2147483647.0 ? 2147483647.0 : fr / 1024), dest); }   /* in KB */
		} else if (sscanf(line, "TOTAL %lu %lu", &nfiles, &kb) == 2) {   /* the size in KB */
			bytes = (double)kb * 1024;
			if (!dest[0]) { vsPrintf(s, "NO DEST first"); goto out; }
			if (room >= 0 && room < bytes) {            /* what is there already is not sent again: count it as room */
				double there = treeBytes(dest);
				if (room + there < bytes) snprintf(noRoom, sizeof noRoom, "not enough room in %.60s: %s MB more are needed", dest, mb(bytes - room - there));
			}
			break;
		}
		else { vsPrintf(s, "NO what is \"%.40s\"?", line); goto out; }
	}
	say("Receiving %s: %lu files, %s MB into %s\n", game[0] ? game : "files", nfiles, mb(bytes), dest);
	for (;;) {
		unsigned long size, have, left;
		unsigned int want;
		char path[V4_PATH + 64], tmp[V4_PATH + 64], rel[V4_PATH];
		uint32_t c = 0;
		WFile f;
		int bad = 0;
		if (vsLine(r, line, sizeof line, V4_WAIT) <= 0) { say("lost the PC: %s\n", vsWhy()); goto out; }
		if (noRoom[0]) { vsPrintf(s, "NO %s", noRoom); say("Not sent: %s.\n", noRoom); ok = 3; goto out; }
		if (!strcmp(line, "END")) break;
		if (sscanf(line, "FILE %lu %x %511[^\n]", &size, &want, rel) != 3) { vsPrintf(s, "NO what is \"%.40s\"?", line); goto out; }
		if (!safeRel(rel)) { vsPrintf(s, "NO not a path it will write: %.200s", rel); say("Refused the path %s\n", rel); goto out; }
		join(path, sizeof path, dest, rel);
		if (fileSize(path, &have) == 1 && have == size && !crcOf(path, &c) && c == want) {
			vsPrintf(s, "HAVE"); kept++; done += size;
			conPoll();
			if (time(NULL) != shown) { shown = time(NULL); progress(done, bytes, sent, ts ? (long)(shown - ts) : 0); drawn = 1; }   /* checking a copy takes time too */
			continue;
		}
		if (makeParents(dest, rel)) { vsPrintf(s, "NO cannot make a drawer for %s", rel); goto out; }
		join(tmp, sizeof tmp, dest, "v4recv.part");
		vsPrintf(s, "SEND");
		if (opt.list) say("%s  %s (%s MB)\n", drawn ? "\n" : "", rel, mb((double)size));
		drawn = 0;
		if (!ts) ts = time(NULL);
		f = wOpen(tmp, 1);
		if (f == W_NONE) { bad = 1; snprintf(why, sizeof why, "cannot write %s: %s", tmp, dosWhy()); }
		c = 0;
		for (left = size; left > 0; ) {                 /* all of it is read even after a failure: the stream stays in step */
			long want = left > CHUNK ? CHUNK : (long)left, k = 0;
			while (k < want) {                          /* a whole block, then one write: the disk likes big ones */
				long n;
				TIME(tNet, n = vsBytes(r, buf + k, want - k, V4_WAIT));
				if (n <= 0) { say("lost the PC: %s\n", vsWhy()); if (f != W_NONE) wClose(f); removeFile(tmp); goto out; }
				k += n;
			}
			TIME(tCrc, c = crc32Add(c, buf, (unsigned long)k));
			{ long w_ = 0; if (f != W_NONE && !bad) TIME(tWrite, w_ = wWrite(f, buf, k)); if (f != W_NONE && !bad && w_ != k) { bad = 1; snprintf(why, sizeof why, "writing %s failed (disk full?)", rel); } }
			left -= (unsigned long)k; done += k; sent += k;
			conPoll();
			if (time(NULL) != shown) { shown = time(NULL); progress(done, bytes, sent, (long)(shown - ts)); drawn = 1; }
		}
		if (f != W_NONE && wClose(f) && !bad) { bad = 1; snprintf(why, sizeof why, "writing %s failed (disk full?)", rel); }
		if (!bad && c != want) { bad = 1; snprintf(why, sizeof why, "%s came wrong (CRC %08lx, not %08x)", rel, (unsigned long)c, want); }
		if (!bad && renameFile(tmp, path)) { bad = 1; snprintf(why, sizeof why, "cannot name it %s: %s", path, dosWhy()); }
		if (bad) { removeFile(tmp); vsPrintf(s, "BAD %s", why); say("%s  %s\n", drawn ? "\n" : "", why); drawn = 0; nbad++; continue; }
		vsPrintf(s, "DONE");
		got++;
	}
	{
		long secs = (long)(time(NULL) - t0);
		vsPrintf(s, "BYE %lu %lu", got, kept);
		if (got || drawn) { progress(nbad ? done : bytes, bytes, sent, ts ? (long)(time(NULL) - ts) : 0); say("\n"); }
		if (nbad) say("%lu files were not kept: send again.\n", nbad);
		say("Done: %lu files written, %lu already there, %s MB in %ld s.\n", got, kept, mb(done), secs);
		if (secs > 0) say("(%lu KB a second)\n", (unsigned long)(done / 1024.0 / (double)secs));
#ifdef V4_TIMING
		say("time: network %lu ms, CRC %lu ms, writing %lu ms (clock %lu a second)\n", (unsigned long)(tNet * 1000 / CLOCKS_PER_SEC), (unsigned long)(tCrc * 1000 / CLOCKS_PER_SEC), (unsigned long)(tWrite * 1000 / CLOCKS_PER_SEC), (unsigned long)CLOCKS_PER_SEC);
#endif
	}
	ok = nbad ? 3 : 1;
out:
	free(r);
	return ok;
}

static void makeCode(void)
{
	unsigned long x = (unsigned long)time(NULL);
#ifdef AMIGA_OS
	struct DateStamp d;
	DateStamp(&d);
	x ^= (unsigned long)d.ds_Tick * 2654435761u ^ (unsigned long)FindTask(NULL) ^ (unsigned long)*(volatile UWORD *)0xDFF006 << 16;
#else
	FILE *f = fopen("/dev/urandom", "rb");
	if (f) { if (fread(&x, sizeof x, 1, f) != 1) x ^= (unsigned long)getpid(); fclose(f); }
#endif
	x = x * 1103515245u + 12345u;
	snprintf(opt.code, sizeof opt.code, "%06lu", (x >> 3) % 1000000ul);
}

#ifdef AMIGA_OS
#define CON_STAYS "CON:20/30/600/220/v4recv: game files from a PC/AUTO/CLOSE/WAIT"
#define CON_GOES  "CON:20/30/600/220/v4recv: game files from a PC/AUTO/CLOSE"   /* AUTOCLOSE: it shuts when v4recv ends */
static void openWindow(void)                            /* its own window; a console if that will not open */
{
	if (!guiOpen()) { gui = 1; vsExtraSig = guiSignal(); vsExtraFn = conPoll; return; }
	con = Open((CONST_STRPTR)(opt.autoclose ? CON_GOES : CON_STAYS), MODE_NEWFILE);
}
static void readOptions(int argc, char **argv)
{
	(void)argv;
	if (argc == 0 && _WBenchMsg) {                      /* Workbench: tooltypes, and a window to talk in */
		struct WBArg *a = _WBenchMsg->sm_ArgList;
		BPTR old = CurrentDir(a->wa_Lock);
		struct DiskObject *d = IconBase ? GetDiskObject(a->wa_Name) : NULL;
		if (d) {
			STRPTR v;
			if ((v = FindToolType((CONST_STRPTR *)d->do_ToolTypes, (CONST_STRPTR)"DEST"))) { snprintf(opt.dest, sizeof opt.dest, "%s", v); opt.fixed = 1; }
			if ((v = FindToolType((CONST_STRPTR *)d->do_ToolTypes, (CONST_STRPTR)"CODE"))) snprintf(opt.code, sizeof opt.code, "%s", v);
			if ((v = FindToolType((CONST_STRPTR *)d->do_ToolTypes, (CONST_STRPTR)"NAME"))) snprintf(opt.name, sizeof opt.name, "%s", v);
			if ((v = FindToolType((CONST_STRPTR *)d->do_ToolTypes, (CONST_STRPTR)"PORT"))) opt.port = atoi((char *)v);
			if (FindToolType((CONST_STRPTR *)d->do_ToolTypes, (CONST_STRPTR)"KEEP")) opt.keep = 1;
			if (FindToolType((CONST_STRPTR *)d->do_ToolTypes, (CONST_STRPTR)"NOASK")) opt.ask = -1;
			if (FindToolType((CONST_STRPTR *)d->do_ToolTypes, (CONST_STRPTR)"LIST")) opt.list = 1;
			if (FindToolType((CONST_STRPTR *)d->do_ToolTypes, (CONST_STRPTR)"AUTOCLOSE")) opt.autoclose = 1;
			FreeDiskObject(d);
		}
		CurrentDir(old);
		openWindow();
		opt.ask = opt.ask < 0 ? 0 : 1;                  /* someone double-clicked it: ask them */
	} else {
		LONG a[10] = { 0 };
		struct RDArgs *rd = ReadArgs((CONST_STRPTR)"DEST,CODE/K,NAME/K,PORT/N/K,KEEP/S,WINDOW/S,NOASK/S,ASK/S,LIST/S,AUTOCLOSE/S", a, NULL);
		if (!rd) { PrintFault(IoErr(), (CONST_STRPTR)"v4recv"); exit(20); }
		if (a[0]) { snprintf(opt.dest, sizeof opt.dest, "%s", (char *)a[0]); opt.fixed = 1; }
		if (a[1]) snprintf(opt.code, sizeof opt.code, "%s", (char *)a[1]);
		if (a[2]) snprintf(opt.name, sizeof opt.name, "%s", (char *)a[2]);
		if (a[3]) opt.port = (int)*(LONG *)a[3];
		opt.keep = a[4] != 0;
		opt.list = a[8] != 0; opt.autoclose = a[9] != 0;
		if (a[5]) openWindow();
		opt.ask = !a[6] && (a[5] || a[7]);              /* not IsInteractive(): over rsh it says yes */
		FreeArgs(rd);
	}
}
#else
static void readOptions(int argc, char **argv)
{
	int i;
	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--dest") && i + 1 < argc) { snprintf(opt.dest, sizeof opt.dest, "%s", argv[++i]); }
		else if (!strcmp(argv[i], "--fixed")) opt.fixed = 1;
		else if (!strcmp(argv[i], "--code") && i + 1 < argc) snprintf(opt.code, sizeof opt.code, "%s", argv[++i]);
		else if (!strcmp(argv[i], "--name") && i + 1 < argc) snprintf(opt.name, sizeof opt.name, "%s", argv[++i]);
		else if (!strcmp(argv[i], "--port") && i + 1 < argc) opt.port = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--keep")) opt.keep = 1;
		else if (!strcmp(argv[i], "--ask")) opt.ask = 1;
		else if (!strcmp(argv[i], "--list")) opt.list = 1;
		else { fprintf(stderr, "usage: v4recv [--dest DIR [--fixed]] [--code N] [--name TEXT] [--port N] [--keep] [--ask] [--list]\n"); exit(2); }
	}
}
#endif

int main(int argc, char **argv)
{
	vsock tcp, udp;
	int wrong = 0, rc = 0;
	uint32_t me;
	opt.port = V4_PORT;
	snprintf(opt.name, sizeof opt.name, "Vampire");
#ifdef AMIGA_OS
	IconBase = OpenLibrary((CONST_STRPTR)"icon.library", 36);
#endif
	readOptions(argc, argv);
	if (!opt.code[0]) makeCode();
	if (!(buf = malloc(CHUNK))) { say("out of memory\n"); return 20; }
	if (vsInit()) { say("v4recv: %s\n", vsWhy()); rc = 20; goto end; }
	if ((tcp = vsListen(opt.port)) == VS_BAD) { say("v4recv: %s\n", vsWhy()); rc = 20; goto end; }
	udp = vsUdp(opt.port);                              /* without it the PC has to be given this machine's address */
	me = vsMyAddr();
#ifdef AMIGA_OS
	if (gui) {
		char w[96] = "";
		if (me) snprintf(w, sizeof w, "This machine is %s, port %d.", vsAddr(me), opt.port);
		guiCode(opt.code, w);
		say("v4recv %s: waiting for v4send on a PC.\n", V4_VERSION);
	} else
#endif
	{
	say("v4recv %s: waiting for v4send on a PC.\n\n", V4_VERSION);
	say("    The code is:  %s\n\n", opt.code);
	if (me) say("This machine is %s, port %d.\n", vsAddr(me), opt.port);
	}
	if (opt.fixed) say("Files go into %s.\n", opt.dest);
	else if (opt.ask) say("You will be asked where the game goes.\n");
#ifdef AMIGA_OS
	if (!gui)
#endif
	say("Press Ctrl-C to stop.\n\n");
	for (;;) {
		int w;
		conPoll();
		w = vsWait(tcp, udp, 1000);
		if (w < 0) { say("Stopped.\n"); rc = 5; break; }
		if (w == 2) {                                   /* "who is waiting?" */
			char m[64]; uint32_t from; int port, n = vsRecvFrom(udp, m, sizeof m - 1, &from, &port);
			if (n > 0) { m[n] = 0; if (!strncmp(m, V4_ASK, strlen(V4_ASK))) { char a[160]; int k = snprintf(a, sizeof a, "%s %d %s", V4_ANSWER, opt.port, opt.name); vsSendTo(udp, a, k, from, port); } }
		}
		if (w == 1) {
			char peer[32];
			vsock s = vsAccept(tcp, peer, sizeof peer);
			if (s == VS_BAD) continue;
			int r = session(s, peer, &wrong);
			vsClose(s);
			if (r == 2) { rc = 5; break; }
			if (r == 3) { rc = 20; break; }
			if (r == 1 && !opt.keep) break;
			if (wrong >= 3) { say("Three wrong codes: stopped.\n"); rc = 20; break; }
			if (vsStopped()) { say("Stopped.\n"); rc = 5; break; }
		}
	}
	vsClose(udp); vsClose(tcp);
end:
	free(buf);
#ifdef AMIGA_OS
	if (gui) { guiFinish(rc, opt.autoclose); gui = 0; guiClose(); }
	if (con && opt.autoclose) {                         /* the window goes with us: leave time to read it */
		if (rc == 20) { char b[8]; say("\nPress Return to close this window.\n"); Read(con, b, sizeof b); }
		else if (rc == 0) Delay(100);
	}
	if (con) Close(con);
	if (IconBase) CloseLibrary(IconBase);
#endif
	return rc;
}
