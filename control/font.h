/*
 * ctrlfnt: draw text with the faces of the machine, shaped and bidirectional
 * Refer to the accompanying manual for a description of the interface.
 */
#ifndef _CTRLFNT_H_
#define _CTRLFNT_H_

typedef struct CtrlFontSet CtrlFontSet;

CtrlFontSet *
ctrlfnt_open(
	Display        *display,
	int             screen,
	Visual         *visual,
	Colormap        colormap,
	const char     *fontset_spec,
	double          fontsize,
	double          dpi
);

int
ctrlfnt_draw(
	CtrlFontSet    *fontset,
	Picture         picture,
	Picture         src,
	XRectangle      rect,
	const char     *text,
	int             nbytes
);

int ctrlfnt_width(CtrlFontSet *fontset, const char *text, int nbytes);
int ctrlfnt_height(CtrlFontSet *fontset);
void ctrlfnt_free(CtrlFontSet *fontset);
void ctrlfnt_init(void);

#endif /* _CTRLFNT_H_ */
