/* v4recv's own window on the Amiga: a picture of the game (or the code, while it waits), a few
 * lines of what is happening, a progress bar and a Stop button. Only the Amiga build has it. */
#ifndef V4_GUI_H
#define V4_GUI_H
int  guiOpen(void);                                       /* 0 it is open */
void guiClose(void);
unsigned long guiSignal(void);                            /* the signal its messages come with */
int  guiPoll(void);                                       /* answers its messages; 1 when Stop or the close gadget was used */
void guiSay(const char *text);                            /* text for the lines; '\n' ends one */
void guiCode(const char *code, const char *where);        /* shown large until a picture comes */
int  guiWantsBanner(int *w, int *h);                      /* 1 it can show one, and the room for it */
void guiBanner(unsigned char *rgb, int w, int h);         /* 24-bit RGB; the window keeps and frees it */
void guiProgress(int permille, const char *text);
void guiFinish(int rc, int autoclose);                    /* the button becomes Close; waits for it as needed */
#endif
