/* Finding a game's install on this computer: Steam, GOG (Galaxy, Heroic, Lutris, CrossOver), or a folder. */
#ifndef FIND_H
#define FIND_H

#define FIND_PATH 1024
#define FIND_MAX 16

typedef struct {
	char title[128], dest[256], need[8][128], folder[8][128], steam[8][16], gog[8][16];
	int nneed, nfolder, nsteam, ngog;
	struct { char path[256]; int isOption; char name[32], about[160]; } item[64];
	int nitem;
	char banner[256];                                   /* a picture for v4recv's window: {here}/logo.png, {out}/banner.ppm */
	char prepare[512], here[FIND_PATH];                  /* a command run on this computer first; the manifest's folder */
	struct { char name[32], args[256]; } prepIf[16];     /* arguments added to it when an option is taken */
	int nprepIf;
} Manifest;

typedef struct { char path[FIND_PATH], store[32]; } Found;

int manifestRead(const char *file, Manifest *m, char *why, int wn);
int findGame(const Manifest *m, Found *out, int max);                  /* how many found, best first */
int gameHere(const Manifest *m, const char *dir);                      /* 1 every 'need' file is in dir */
int resolveCase(const char *base, const char *rel, char *out, int n);   /* rel under base, any letter case: 0 found */

/* Directories, the same on every system. */
typedef int (*DirFn)(const char *name, int isDir, void *ctx);          /* return non-zero to stop */
int dirEach(const char *dir, DirFn fn, void *ctx);                     /* -1 no such directory */
int isDirectory(const char *p);
int isFile(const char *p, double *size);
const char *homeDir(void);

#endif
