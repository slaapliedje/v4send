/* v4recv's window: plain Intuition and GadTools, so it opens on any Workbench from 2.04 on. The
 * picture is drawn with cybergraphics.library when the screen has more than 256 colours; on a
 * palette screen the room for it is left out and the code is shown in the lines instead. */
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/gadtools.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <libraries/gadtools.h>
#include <graphics/gfx.h>
#include <graphics/text.h>
#include <inline/macros.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "gui.h"

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;
struct Library *GadToolsBase;
static struct Library *Cgx;                             /* cybergraphics.library, called by hand: this compiler has no headers for it */
#define CgxWritePixelArray(src, sx, sy, mod, rp, dx, dy, w, h, fmt) \
	LP10(0x7e, ULONG, CgxWritePixelArray, APTR, src, a0, UWORD, sx, d0, UWORD, sy, d1, UWORD, mod, d2, struct RastPort *, rp, a1, UWORD, dx, d3, UWORD, dy, d4, UWORD, w, d5, UWORD, h, d6, UBYTE, fmt, d7, , Cgx)

#define INNER_W 480
#define PIC_W   460
#define PIC_H   215
#define LINES   4
#define MARGIN  10

static struct Screen *scr;
static struct Window *win;
static struct DrawInfo *dri;
static APTR vi;
static struct Gadget *glist, *button;
static int th, picH, yPic, yLines, yBar, yText, yButton, barH, stopAsked;
static char lines[LINES][96], cur[96], code[16], where[96], ptext[96];
static int permille = -1;
static unsigned char *pic;
static int picW, picHt;

static int ox(void) { return win->BorderLeft; }
static int oy(void) { return win->BorderTop; }

static void centre(const char *s, int y, int bold)
{
	struct RastPort *rp = win->RPort;
	int n = (int)strlen(s), w;
	SetSoftStyle(rp, bold ? FSF_BOLD : 0, FSF_BOLD);
	w = TextLength(rp, (STRPTR)s, n);
	Move(rp, ox() + (INNER_W - w) / 2, y + rp->TxBaseline);
	Text(rp, (STRPTR)s, n);
	SetSoftStyle(rp, 0, FSF_BOLD);
}

static void drawPic(void)
{
	struct RastPort *rp = win->RPort;
	if (!picH) return;
	SetAPen(rp, dri->dri_Pens[BACKGROUNDPEN]);
	RectFill(rp, ox() + MARGIN, oy() + yPic, ox() + MARGIN + PIC_W - 1, oy() + yPic + picH - 1);
	if (pic) {
		CgxWritePixelArray(pic, 0, 0, picW * 3, rp, ox() + (INNER_W - picW) / 2, oy() + yPic + (picH - picHt) / 2, picW, picHt, 0 /* RECTFMT_RGB */);
		return;
	}
	SetAPen(rp, dri->dri_Pens[TEXTPEN]); SetBPen(rp, dri->dri_Pens[BACKGROUNDPEN]); SetDrMd(rp, JAM2);
	if (code[0]) {
		int y = oy() + yPic + picH / 2 - 2 * th;
		char spaced[40];
		int i, k = 0;
		for (i = 0; code[i] && k < 36; i++) { spaced[k++] = code[i]; spaced[k++] = ' '; }
		spaced[k ? k - 1 : 0] = 0;
		centre("On the PC, v4send asks for this code:", y, 0);
		centre(spaced, y + 2 * th, 1);
		if (where[0]) centre(where, y + 4 * th, 0);
	}
}

static void drawLines(void)
{
	struct RastPort *rp = win->RPort;
	int i;
	SetAPen(rp, dri->dri_Pens[BACKGROUNDPEN]);
	RectFill(rp, ox() + MARGIN, oy() + yLines, ox() + INNER_W - MARGIN - 1, oy() + yLines + LINES * th - 1);
	SetAPen(rp, dri->dri_Pens[TEXTPEN]); SetBPen(rp, dri->dri_Pens[BACKGROUNDPEN]); SetDrMd(rp, JAM2);
	for (i = 0; i < LINES; i++) {
		struct TextExtent te;
		int n = (int)strlen(lines[i]);
		if (!n) continue;
		n = (int)TextFit(rp, (STRPTR)lines[i], n, &te, NULL, 1, INNER_W - 2 * MARGIN, th + 4);
		Move(rp, ox() + MARGIN, oy() + yLines + i * th + rp->TxBaseline);
		Text(rp, (STRPTR)lines[i], n);
	}
}

static void drawBar(void)
{
	struct RastPort *rp = win->RPort;
	int x = ox() + MARGIN, y = oy() + yBar, w = INNER_W - 2 * MARGIN, fill;
	struct TagItem tags[] = { { GT_VisualInfo, (ULONG)vi }, { GTBB_Recessed, TRUE }, { TAG_DONE, 0 } };
	DrawBevelBoxA(rp, x, y, w, barH, tags);
	fill = permille < 0 ? 0 : (w - 4) * (permille > 1000 ? 1000 : permille) / 1000;
	if (fill > 0) { SetAPen(rp, dri->dri_Pens[FILLPEN]); RectFill(rp, x + 2, y + 1, x + 1 + fill, y + barH - 2); }
	if (fill < w - 4) { SetAPen(rp, dri->dri_Pens[BACKGROUNDPEN]); RectFill(rp, x + 2 + fill, y + 1, x + w - 3, y + barH - 2); }
	SetAPen(rp, dri->dri_Pens[BACKGROUNDPEN]);
	RectFill(rp, x, oy() + yText, x + w - 1, oy() + yText + th - 1);
	SetAPen(rp, dri->dri_Pens[TEXTPEN]); SetBPen(rp, dri->dri_Pens[BACKGROUNDPEN]); SetDrMd(rp, JAM2);
	if (ptext[0]) centre(ptext, oy() + yText, 0);
}

static void redraw(void) { drawPic(); drawLines(); drawBar(); }

static int makeButton(const char *label)
{
	struct NewGadget ng;
	struct Gadget *g;
	if (glist) { RemoveGList(win, glist, -1); FreeGadgets(glist); glist = NULL; }
	if (!(g = CreateContext(&glist))) return -1;
	memset(&ng, 0, sizeof ng);
	ng.ng_Width = 100; ng.ng_Height = th + 6;
	ng.ng_LeftEdge = ox() + (INNER_W - ng.ng_Width) / 2; ng.ng_TopEdge = oy() + yButton;
	ng.ng_GadgetText = (UBYTE *)label; ng.ng_TextAttr = scr->Font; ng.ng_VisualInfo = vi; ng.ng_Flags = PLACETEXT_IN;
	if (!(button = CreateGadgetA(BUTTON_KIND, g, &ng, NULL))) return -1;
	SetAPen(win->RPort, dri->dri_Pens[BACKGROUNDPEN]);
	RectFill(win->RPort, ox() + MARGIN, oy() + yButton, ox() + INNER_W - MARGIN - 1, oy() + yButton + th + 5);
	AddGList(win, glist, -1, -1, NULL);
	RefreshGList(glist, win, NULL, -1);
	GT_RefreshWindow(win, NULL);
	return 0;
}

int guiOpen(void)
{
	int innerH, deep = 0;
	IntuitionBase = (struct IntuitionBase *)OpenLibrary((CONST_STRPTR)"intuition.library", 37);
	GfxBase = (struct GfxBase *)OpenLibrary((CONST_STRPTR)"graphics.library", 37);
	GadToolsBase = OpenLibrary((CONST_STRPTR)"gadtools.library", 37);
	if (!IntuitionBase || !GfxBase || !GadToolsBase) { guiClose(); return -1; }
	if (!(scr = LockPubScreen(NULL))) { guiClose(); return -1; }
	if (!(vi = GetVisualInfoA(scr, NULL)) || !(dri = GetScreenDrawInfo(scr))) { guiClose(); return -1; }
	Cgx = OpenLibrary((CONST_STRPTR)"cybergraphics.library", 40);
	if (GfxBase->LibNode.lib_Version >= 39) deep = GetBitMapAttr(scr->RastPort.BitMap, BMA_DEPTH) > 8;
	th = scr->Font->ta_YSize + 2;
	barH = th + 2;
	picH = PIC_H;                                       /* the picture's room, as much of it as the screen has */
	yPic = 8;
	for (;;) {
		yLines = yPic + picH + (picH ? 8 : 0);
		yBar = yLines + LINES * th + 6;
		yText = yBar + barH + 3;
		yButton = yText + th + 6;
		innerH = yButton + th + 6 + 8;
		if (!picH || innerH + scr->WBorTop + scr->Font->ta_YSize + 1 + scr->WBorBottom + scr->BarHeight + 2 <= scr->Height) break;
		picH = picH > 5 * th + 40 ? 5 * th + 8 : 0;     /* then only the code's room, then none */
	}
	if (scr->Width < INNER_W + 20) { guiClose(); return -1; }
	{
		struct TagItem t[] = {
			{ WA_InnerWidth, INNER_W }, { WA_InnerHeight, innerH },
			{ WA_Left, (scr->Width - INNER_W) / 2 }, { WA_Top, scr->BarHeight + 4 },
			{ WA_Title, (ULONG)"v4recv: game files from a PC" }, { WA_PubScreen, (ULONG)scr },
			{ WA_DragBar, TRUE }, { WA_DepthGadget, TRUE }, { WA_CloseGadget, TRUE }, { WA_Activate, TRUE }, { WA_SmartRefresh, TRUE },
			{ WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW | BUTTONIDCMP }, { TAG_DONE, 0 } };
		if (!(win = OpenWindowTagList(NULL, t))) { guiClose(); return -1; }
	}
	if (!(Cgx && deep)) { if (Cgx) CloseLibrary(Cgx); Cgx = NULL; }
	SetFont(win->RPort, dri->dri_Font);
	if (makeButton("Stop")) { guiClose(); return -1; }
	redraw();
	return 0;
}

void guiClose(void)
{
	if (win) { if (glist) RemoveGList(win, glist, -1); CloseWindow(win); win = NULL; }
	if (glist) { FreeGadgets(glist); glist = NULL; }
	if (dri) { FreeScreenDrawInfo(scr, dri); dri = NULL; }
	if (vi) { FreeVisualInfo(vi); vi = NULL; }
	if (scr) { UnlockPubScreen(NULL, scr); scr = NULL; }
	if (pic) { free(pic); pic = NULL; }
	if (Cgx) { CloseLibrary(Cgx); Cgx = NULL; }
	if (GadToolsBase) { CloseLibrary(GadToolsBase); GadToolsBase = NULL; }
	if (GfxBase) { CloseLibrary((struct Library *)GfxBase); GfxBase = NULL; }
	if (IntuitionBase) { CloseLibrary((struct Library *)IntuitionBase); IntuitionBase = NULL; }
}

unsigned long guiSignal(void) { return win ? 1UL << win->UserPort->mp_SigBit : 0; }

int guiPoll(void)
{
	struct IntuiMessage *m;
	if (!win) return 0;
	while ((m = GT_GetIMsg(win->UserPort))) {
		ULONG cl = m->Class;
		GT_ReplyIMsg(m);
		if (cl == IDCMP_CLOSEWINDOW || cl == IDCMP_GADGETUP) stopAsked = 1;
		else if (cl == IDCMP_REFRESHWINDOW) { GT_BeginRefresh(win); redraw(); GT_EndRefresh(win, TRUE); }
	}
	return stopAsked;
}

void guiSay(const char *text)
{
	int changed = 0;
	if (!win) return;
	for (; *text; text++) {
		size_t k = strlen(cur);
		if (*text == '\r') continue;
		if (*text != '\n') { if (k + 1 < sizeof cur) { cur[k] = *text; cur[k + 1] = 0; } continue; }
		if (!cur[0]) continue;                          /* empty lines are for consoles */
		memmove(lines[0], lines[1], sizeof lines[0] * (LINES - 1));
		snprintf(lines[LINES - 1], sizeof lines[0], "%s", cur[0] == ' ' ? cur + strspn(cur, " ") : cur);
		cur[0] = 0; changed = 1;
	}
	if (changed) drawLines();
}

void guiCode(const char *c, const char *w)
{
	snprintf(code, sizeof code, "%s", c);
	snprintf(where, sizeof where, "%s", w ? w : "");
	if (win && picH) drawPic();
	else if (win) { char b[96]; snprintf(b, sizeof b, "On the PC, v4send asks for this code:  %s\n", c); guiSay(b); if (where[0]) { guiSay(where); guiSay("\n"); } }
}

int guiWantsBanner(int *w, int *h)
{
	if (!win || !Cgx || picH < PIC_H) return 0;
	*w = PIC_W; *h = PIC_H;
	return 1;
}

void guiBanner(unsigned char *rgb, int w, int h)
{
	if (!win || !Cgx || w < 1 || h < 1 || w > PIC_W || h > picH) { free(rgb); return; }
	if (pic) free(pic);
	pic = rgb; picW = w; picHt = h;
	drawPic();
}

void guiProgress(int pm, const char *text)
{
	if (!win) return;
	permille = pm;
	snprintf(ptext, sizeof ptext, "%s", text ? text : "");
	drawBar();
}

void guiFinish(int rc, int autoclose)
{
	if (!win || rc == 5) return;                        /* stopped by the person: nothing to read */
	if (rc == 0 && autoclose) { Delay(100); return; }
	stopAsked = 0;
	if (makeButton("Close")) return;
	while (!guiPoll()) {
		ULONG s = Wait(guiSignal() | SIGBREAKF_CTRL_C);
		if (s & SIGBREAKF_CTRL_C) break;
	}
}
