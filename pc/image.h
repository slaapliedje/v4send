/* Pictures for the banner v4recv shows: reading a JPEG (baseline), PNG or PPM and making it fit. */
#ifndef IMAGE_H
#define IMAGE_H
unsigned char *imageLoad(const char *file, int *w, int *h);     /* 24-bit RGB from malloc, or NULL */
unsigned char *imageFit(const unsigned char *rgb, int w, int h, int maxW, int maxH, int *ow, int *oh);   /* made smaller to fit, never larger */
#endif
