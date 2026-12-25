/*
 * ctrlmenu: pop-up menus drawn with the theme of the caller
 *
 * Refer to the accompanying header for a description of the interface.  What
 * follows are the notes of how it is drawn.
 *
 * The menu is a window of no interest to the window manager, painted from a
 * pixmap as the interface of the program that opened it is: the colours are
 * pictures of a single pixel that repeats, so that painting a row is all it
 * takes, and the writing is drawn with the face of that program, over the
 * colour of the entry it stands on.
 *
 * Nothing here reads events by itself: the caller, which has its loop already,
 * reads them and hands over the ones of the menu window, see
 * ctrlmenu_handle().  The pointer and the keyboard are grabbed, though, so
 * that a menu keeps the input until the user chooses something or gives up.
 */

#include <err.h>
#include <ctype.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include <X11/Xlib.h>
#include <X11/XKBlib.h>
#include <X11/keysym.h>
#include <X11/extensions/Xrender.h>

#include "menu.h"

enum {
	COLOR_NORMALFG,
	COLOR_SELECTFG,
	COLOR_DIMFG,
	COLOR_LAST
};

struct CtrlMenu {
	Display *display;
	int screen;
	unsigned int depth;
	XRenderPictFormat *format;
	pthread_mutex_t *lock;
	Window window;
	Pixmap pix;
	Picture pict;
	Pixmap colorpix[COLOR_LAST];
	Picture color[COLOR_LAST];

	CtrlFontSet *fontset;
	struct ctrlmenu_theme theme;
	const struct ctrlmenu_entry *entries;
	int nentries;

	int rowheight;                    /* height of an entry */
	int textx;                        /* where an entry is written */
	int hintend;                      /* where the hints of entries end */
	int width, height;
	int x, y;
	int current;                      /* entry the user is on, or -1 */
	int pressed;                      /* entry the left button is held on, or -1 */
	int mapped;
	int grabbed;
};

static void
menulock(CtrlMenu *menu)
{
	if (menu->lock != NULL)
		(void)pthread_mutex_lock(menu->lock);
}

static void
menuunlock(CtrlMenu *menu)
{
	if (menu->lock != NULL)
		(void)pthread_mutex_unlock(menu->lock);
}

/*
 * A colour is a picture of one pixel that repeats, so that painting a whole
 * area of it is a single fill.  This is how the interface the menu belongs to
 * keeps its colours.
 */
static Picture
menucolor(CtrlMenu *menu, int which, const XRenderColor *chans)
{
	Pixmap pix;
	Picture pict;

	if ((pix = XCreatePixmap(menu->display, menu->window, 1, 1, menu->depth)) == None)
		return None;
	pict = XRenderCreatePicture(
		menu->display, pix, menu->format, CPRepeat,
		&(XRenderPictureAttributes){ .repeat = RepeatNormal }
	);
	if (pict == None) {
		(void)XFreePixmap(menu->display, pix);
		return None;
	}
	XRenderFillRectangle(
		menu->display, PictOpSrc, pict, chans, 0, 0, 1, 1
	);
	menu->colorpix[which] = pix;
	menu->color[which] = pict;
	return pict;
}

/*
 * The colour of an entry the user cannot choose: the writing sunk halfway
 * into the background, which tells it is written but not offered.
 */
static XRenderColor
dimcolor(const XRenderColor *fg, const XRenderColor *bg)
{
	return (XRenderColor){
		.red   = (unsigned short)((fg->red   + bg->red)   / 2),
		.green = (unsigned short)((fg->green + bg->green) / 2),
		.blue  = (unsigned short)((fg->blue  + bg->blue)  / 2),
		.alpha = 0xFFFF,
	};
}

/* How wide the entries of a menu are, which is the width of the longest of
 * them: an entry with a hint is the writing of it, a gap, and the hint. */
static int
entrieswidth(
	CtrlFontSet                 *fontset,
	const struct ctrlmenu_theme *theme,
	const struct ctrlmenu_entry *entries,
	int                          nentries)
{
	int i, width, entrywidth, gap;

	/*
	 * A gap the eye sees between an entry and its hint: two characters at
	 * the least, so that "open in new window" and "C-c w" read as two
	 * things and not as one line.
	 */
	gap = theme->spacing + 2 * theme->padding;
	if (ctrlfnt_width(fontset, "  ", 2) > gap)
		gap = ctrlfnt_width(fontset, "  ", 2);
	width = 0;
	for (i = 0; i < nentries; i++) {
		if (entries[i].kind == CTRLMENU_SEPARATOR)
			continue;
		entrywidth = ctrlfnt_width(
			fontset, entries[i].text, (int)strlen(entries[i].text)
		);
		if (entries[i].hint != NULL) {
			entrywidth += gap;
			entrywidth += ctrlfnt_width(
				fontset, entries[i].hint, (int)strlen(entries[i].hint)
			);
		}
		if (entrywidth > width)
			width = entrywidth;
	}
	return width;
}

/* Where the top of an entry is. */
static int
entrytop(const struct ctrlmenu_theme *theme, int rowheight, int index)
{
	return theme->linewidth
	     + theme->padding
	     + index * (rowheight + theme->spacing);
}

static void
drawentry(CtrlMenu *menu, int index)
{
	const struct ctrlmenu_entry *entry = &menu->entries[index];
	Picture color;
	int top, width;

	top = entrytop(&menu->theme, menu->rowheight, index);
	if (entry->kind == CTRLMENU_SEPARATOR) {
		/* a hairline in the grey of the grid (#1c1c1c), not the accent */
		static const XRenderColor grid = {
			.red = 0x1C1C, .green = 0x1C1C, .blue = 0x1C1C, .alpha = 0xFFFF
		};

		XRenderFillRectangle(
			menu->display,
			PictOpSrc,
			menu->pict,
			&grid,
			menu->textx,
			top + menu->rowheight / 2,
			menu->width - 2 * menu->textx,
			menu->theme.linewidth
		);
		return;
	}
	if (index == menu->current && entry->kind == CTRLMENU_ITEM) {
		XRenderFillRectangle(
			menu->display,
			PictOpSrc,
			menu->pict,
			&menu->theme.selectbg,
			menu->theme.linewidth,
			top,
			menu->width - 2 * menu->theme.linewidth,
			menu->rowheight
		);
	}
	color = menu->color[
		(entry->kind == CTRLMENU_DISABLED) ? COLOR_DIMFG
		 : (index == menu->current)         ? COLOR_SELECTFG
		                                      : COLOR_NORMALFG
	];
	width = (int)strlen(entry->text);
	ctrlfnt_draw(
		menu->fontset,
		menu->pict,
		color,
		(XRectangle){
			.x = menu->textx,
			.y = top,
			.width = menu->width,
			.height = menu->rowheight,
		},
		entry->text,
		width
	);
	if (entry->hint == NULL)
		return;
	width = ctrlfnt_width(menu->fontset, entry->hint, (int)strlen(entry->hint));
	ctrlfnt_draw(
		menu->fontset,
		menu->pict,
		color,
		(XRectangle){
			.x = menu->hintend - width,
			.y = top,
			.width = menu->width,
			.height = menu->rowheight,
		},
		entry->hint,
		(int)strlen(entry->hint)
	);
}

static void
drawmenu(CtrlMenu *menu)
{
	int i;

	menulock(menu);
	XRenderFillRectangle(
		menu->display,
		PictOpClear,
		menu->pict,
		&(XRenderColor){ 0 },
		0, 0, menu->width, menu->height
	);
	if (menu->theme.opacity != 0xFFFF) {
		/*
		 * A translucent menu is a menu one reads through; the writing
		 * is laid over a ground of the same colour, so that there is
		 * something to read whatever shows behind it.
		 */
		XRenderFillRectangle(
			menu->display,
			PictOpSrc,
			menu->pict,
			&(XRenderColor){ .alpha = 0xFFFF },
			0, 0, menu->width, menu->height
		);
	}
	XRenderFillRectangle(
		menu->display,
		PictOpOver,
		menu->pict,
		&menu->theme.normalbg,
		0, 0, menu->width, menu->height
	);
	XRenderFillRectangle(
		menu->display,
		PictOpSrc,
		menu->pict,
		&menu->theme.accent,
		0, 0, menu->width, menu->theme.linewidth
	);
	XRenderFillRectangle(
		menu->display,
		PictOpSrc,
		menu->pict,
		&menu->theme.accent,
		0, menu->height - menu->theme.linewidth,
		menu->width, menu->theme.linewidth
	);
	XRenderFillRectangle(
		menu->display,
		PictOpSrc,
		menu->pict,
		&menu->theme.accent,
		0, 0, menu->theme.linewidth, menu->height
	);
	XRenderFillRectangle(
		menu->display,
		PictOpSrc,
		menu->pict,
		&menu->theme.accent,
		menu->width - menu->theme.linewidth, 0,
		menu->theme.linewidth, menu->height
	);
	for (i = 0; i < menu->nentries; i++)
		drawentry(menu, i);
	XSetWindowBackgroundPixmap(menu->display, menu->window, menu->pix);
	XClearWindow(menu->display, menu->window);
	XFlush(menu->display);
	menuunlock(menu);
}

void
ctrlmenu_sizeof(
	CtrlFontSet                    *fontset,
	const struct ctrlmenu_theme    *theme,
	const struct ctrlmenu_entry    *entries,
	int                             nentries,
	int                            *width,
	int                            *height)
{
	int frame = 2 * (theme->linewidth + theme->padding);

	if (width != NULL)
		*width = entrieswidth(fontset, theme, entries, nentries) + frame;
	if (height != NULL) {
		*height = nentries * ctrlfnt_height(fontset);
		if (nentries > 1)
			*height += (nentries - 1) * theme->spacing;
		*height += frame;
	}
}

CtrlMenu *
ctrlmenu_open(
	Display                      *display,
	int                           screen,
	Visual                       *visual,
	int                           depth,
	Colormap                      colormap,
	XRenderPictFormat            *format,
	CtrlFontSet                  *fontset,
	const struct ctrlmenu_theme  *theme,
	const struct ctrlmenu_entry   *entries,
	int                           nentries,
	int                           initial,
	pthread_mutex_t               *lock)
{
	CtrlMenu *menu;
	XRenderColor dim;
	int i;

	if (nentries < 1)
		return NULL;
	if ((menu = calloc(1, sizeof(*menu))) == NULL) {
		warn("calloc");
		return NULL;
	}
	*menu = (struct CtrlMenu){
		.display = display,
		.screen = screen,
		.depth = (unsigned int)depth,
		.format = format,
		.lock = lock,
		.fontset = fontset,
		.theme = *theme,
		.entries = entries,
		.nentries = nentries,
		.current = initial,
		.pressed = -1,
	};
	if (menu->theme.linewidth < 1)
		menu->theme.linewidth = 1;
	if (menu->theme.opacity == 0)
		menu->theme.opacity = 0xFFFF;
	menu->rowheight = ctrlfnt_height(fontset);
	if (menu->rowheight < 1)
		menu->rowheight = 1;
	ctrlmenu_sizeof(
		fontset, &menu->theme, entries, nentries,
		&menu->width, &menu->height
	);
	menu->textx = menu->theme.linewidth + menu->theme.padding;
	menu->hintend = menu->width - menu->theme.linewidth - menu->theme.padding;

	menu->window = XCreateWindow(
		display,
		RootWindow(display, screen),
		0, 0, menu->width, menu->height,
		0, menu->depth,
		InputOutput, visual,
		CWOverrideRedirect | CWEventMask | CWColormap |
		CWBackPixel | CWBorderPixel,
		&(XSetWindowAttributes){
			.override_redirect = True,
			.colormap = colormap,
			.background_pixel = 0,
			.border_pixel = 0,
			.event_mask = KeyPressMask | ButtonPressMask |
			               ButtonReleaseMask | PointerMotionMask |
			               ExposureMask,
		}
	);
	if (menu->window == None) {
		warnx("could not create the menu window");
		free(menu);
		return NULL;
	}
	menu->pix = XCreatePixmap(
		display, menu->window, menu->width, menu->height, menu->depth
	);
	menu->pict = XRenderCreatePicture(display, menu->pix, format, 0, NULL);
	if (menu->pix == None || menu->pict == None) {
		warnx("could not create the menu surface");
		ctrlmenu_free(menu);
		return NULL;
	}
	/*
	 * The colours of a menu are laid one over the other, not exchanged for
	 * one another: what shows through is the desktop, and not the window
	 * the menu was called from.
	 */
	menu->theme.normalbg.alpha = menu->theme.opacity;
	menu->theme.selectbg.alpha = 0xFFFF;
	menu->theme.normalfg.alpha = 0xFFFF;
	menu->theme.selectfg.alpha = 0xFFFF;
	menu->theme.accent.alpha = 0xFFFF;
	dim = dimcolor(&menu->theme.normalfg, &menu->theme.normalbg);
	(void)menucolor(menu, COLOR_NORMALFG, &menu->theme.normalfg);
	(void)menucolor(menu, COLOR_SELECTFG, &menu->theme.selectfg);
	(void)menucolor(menu, COLOR_DIMFG, &dim);
	for (i = 0; i < COLOR_LAST; i++) {
		if (menu->color[i] == None) {
			warnx("could not create the menu colours");
			ctrlmenu_free(menu);
			return NULL;
		}
	}
	if (menu->current >= menu->nentries
	    || menu->entries[menu->current].kind != CTRLMENU_ITEM)
		menu->current = -1;
	drawmenu(menu);
	return menu;
}

void
ctrlmenu_geometry(CtrlMenu *menu, int *x, int *y, int *width, int *height)
{
	if (x != NULL)
		*x = menu->x;
	if (y != NULL)
		*y = menu->y;
	if (width != NULL)
		*width = menu->width;
	if (height != NULL)
		*height = menu->height;
}

void
ctrlmenu_move(CtrlMenu *menu, int x, int y)
{
	menu->x = x;
	menu->y = y;
	XMoveWindow(menu->display, menu->window, x, y);
}

int
ctrlmenu_map(CtrlMenu *menu, Time timestamp)
{
	/*
	 * The menu is shown before it takes the input to itself, because a window
	 * that is not on the screen cannot be given a grab; were the grab to be
	 * refused, the menu is taken away again rather than left to be seen and
	 * deaf to the keyboard.
	 */
	XMapRaised(menu->display, menu->window);
	(void)XFlush(menu->display);
	menu->mapped = 1;
	if (XGrabPointer(
		menu->display, menu->window, False,
		ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
		GrabModeAsync, GrabModeAsync, None, None, timestamp
	) != GrabSuccess) {
		warnx("could not grab the pointer for the menu");
		(void)XUnmapWindow(menu->display, menu->window);
		menu->mapped = 0;
		return -1;
	}
	if (XGrabKeyboard(
		menu->display, menu->window, False,
		GrabModeAsync, GrabModeAsync, timestamp
	) != GrabSuccess) {
		warnx("could not grab the keyboard for the menu");
		(void)XUngrabPointer(menu->display, timestamp);
		(void)XUnmapWindow(menu->display, menu->window);
		menu->mapped = 0;
		return -1;
	}
	menu->grabbed = 1;
	return 0;
}

Window
ctrlmenu_window(CtrlMenu *menu)
{
	return menu->window;
}

/* The entry the pointer is over; the entries fill the menu from top to bottom,
 * so that the one under the pointer is told by the space it takes. */
static int
itemat(CtrlMenu *menu, int x, int y)
{
	int i, top;

	if (x < menu->theme.linewidth || x >= menu->width - menu->theme.linewidth)
		return -1;
	for (i = 0; i < menu->nentries; i++) {
		top = entrytop(&menu->theme, menu->rowheight, i);
		if (y >= top && y < top + menu->rowheight + menu->theme.spacing)
			return i;
	}
	return -1;
}

/*
 * The entry after `from` the writing of which begins with `c`, coming back to
 * `from` if it has to; -1 when the menu has no such entry.  This is how a menu
 * is answered from the keyboard without opening it first.
 */
static int
findentry(CtrlMenu *menu, int c, int from)
{
	int i, index;

	if (!isalnum(c))
		return -1;
	for (i = 1; i <= menu->nentries; i++) {
		index = (from + i) % menu->nentries;
		if (menu->entries[index].kind != CTRLMENU_ITEM)
			continue;
		if (tolower((unsigned char)menu->entries[index].text[0]) == c)
			return index;
	}
	return -1;
}

/* The entry after `from` the user can choose, looking all the way round if
 * there is nothing else to choose. */
static int
nextentry(CtrlMenu *menu, int from, int step)
{
	int i, index;

	for (i = 1; i <= menu->nentries; i++) {
		index = from + i * step;
		if (index < 0)
			index += menu->nentries;
		else if (index >= menu->nentries)
			index -= menu->nentries;
		if (menu->entries[index].kind == CTRLMENU_ITEM)
			return index;
	}
	return from;
}

static int
firstentry(CtrlMenu *menu)
{
	int i;

	for (i = 0; i < menu->nentries; i++)
		if (menu->entries[i].kind == CTRLMENU_ITEM)
			return i;
	return -1;
}

static int
lastentry(CtrlMenu *menu)
{
	int i;

	for (i = menu->nentries - 1; i >= 0; i--)
		if (menu->entries[i].kind == CTRLMENU_ITEM)
			return i;
	return -1;
}

int
ctrlmenu_handle(CtrlMenu *menu, XEvent *event)
{
	int index, redraw;
	KeySym ksym;

	switch (event->type) {
	case MotionNotify:
		index = itemat(menu, event->xmotion.x, event->xmotion.y);
		if (index < 0 || index == menu->current
		    || menu->entries[index].kind != CTRLMENU_ITEM)
			return CTRLMENU_PENDING;
		menu->current = index;
		drawmenu(menu);
		return CTRLMENU_PENDING;
	case ButtonPress:
		if (event->xbutton.button == Button4
		    || event->xbutton.button == Button5) {
			index = nextentry(
				menu, menu->current,
				(event->xbutton.button == Button4) ? -1 : +1
			);
			if (index == menu->current)
				return CTRLMENU_PENDING;
			menu->current = index;
			drawmenu(menu);
			return CTRLMENU_PENDING;
		}
		/*
		 * A press beside the menu is the user answering it with the
		 * mouse instead of with the entries it offers.
		 */
		index = itemat(menu, event->xbutton.x, event->xbutton.y);
		if (index < 0)
			return CTRLMENU_CANCELED;
		/*
		 * A menu is often called by a button which is still held down when
		 * it appears, so only the left button is taken for an answer: the
		 * rest are the hand letting go of what opened the menu.
		 */
		if (event->xbutton.button != Button1)
			return CTRLMENU_PENDING;
		menu->pressed = index;
		if (menu->entries[index].kind != CTRLMENU_ITEM)
			return CTRLMENU_PENDING;
		menu->current = index;
		drawmenu(menu);
		return CTRLMENU_PENDING;
	case ButtonRelease:
		if (event->xbutton.button == Button4
		    || event->xbutton.button == Button5)
			return CTRLMENU_PENDING;
		if (event->xbutton.button != Button1 || menu->pressed < 0)
			return CTRLMENU_PENDING;
		index = itemat(menu, event->xbutton.x, event->xbutton.y);
		menu->pressed = -1;
		if (index < 0)
			return CTRLMENU_CANCELED;
		/*
		 * A release over a separator or over an entry that is closed to the
		 * user is a mind changed and not an answer, so the menu keeps itself
		 * for a better one.
		 */
		if (menu->entries[index].kind != CTRLMENU_ITEM)
			return CTRLMENU_PENDING;
		return index;
	case KeyPress:
		redraw = 0;
		if (!XkbLookupKeySym(menu->display, event->xkey.keycode, event->xkey.state,
		                     NULL, &ksym))
			return CTRLMENU_PENDING;
		switch (ksym) {
		case XK_KP_Up:      ksym = XK_Up;      break;
		case XK_KP_Down:    ksym = XK_Down;    break;
		case XK_KP_Left:    ksym = XK_Left;    break;
		case XK_KP_Right:   ksym = XK_Right;   break;
		case XK_KP_Home:    ksym = XK_Home;    break;
		case XK_KP_End:     ksym = XK_End;     break;
		case XK_KP_Prior:   ksym = XK_Prior;   break;
		case XK_KP_Next:    ksym = XK_Next;    break;
		case XK_KP_Enter:   ksym = XK_Return;  break;
		default:                               break;
		}
		switch (ksym) {
		case XK_Up: case XK_k: case XK_Left: case XK_h: case XK_Prior:
			index = nextentry(menu, menu->current, -1);
			redraw = (index != menu->current);
			menu->current = index;
			break;
		case XK_Down: case XK_j: case XK_Right: case XK_l: case XK_Next:
			index = nextentry(menu, menu->current, +1);
			redraw = (index != menu->current);
			menu->current = index;
			break;
		case XK_Home:
			index = firstentry(menu);
			redraw = (index != menu->current);
			menu->current = index;
			break;
		case XK_End:
			index = lastentry(menu);
			redraw = (index != menu->current);
			menu->current = index;
			break;
		case XK_Return:
		case XK_Menu:
			if (menu->current < 0)
				return CTRLMENU_PENDING;
			return menu->current;
		case XK_Escape:
			return CTRLMENU_CANCELED;
		default:
			if (ksym < XK_space || ksym > XK_asciitilde)
				return CTRLMENU_PENDING;
			index = findentry(menu, tolower((unsigned char)ksym), menu->current);
			if (index < 0)
				return CTRLMENU_PENDING;
			menu->current = index;
			redraw = 1;
			break;
		}
		if (redraw)
			drawmenu(menu);
		return CTRLMENU_PENDING;
	}
	return CTRLMENU_PENDING;
}

void
ctrlmenu_close(CtrlMenu *menu, Time timestamp)
{
	if (menu->grabbed) {
		(void)XUngrabKeyboard(menu->display, timestamp);
		(void)XUngrabPointer(menu->display, timestamp);
		menu->grabbed = 0;
	}
	if (menu->mapped) {
		(void)XUnmapWindow(menu->display, menu->window);
		menu->mapped = 0;
	}
	(void)XFlush(menu->display);
}

void
ctrlmenu_free(CtrlMenu *menu)
{
	int i;

	if (menu == NULL)
		return;
	(void)XSync(menu->display, False);
	for (i = 0; i < COLOR_LAST; i++) {
		if (menu->color[i] != None)
			(void)XRenderFreePicture(menu->display, menu->color[i]);
		if (menu->colorpix[i] != None)
			(void)XFreePixmap(menu->display, menu->colorpix[i]);
	}
	if (menu->pict != None)
		(void)XRenderFreePicture(menu->display, menu->pict);
	if (menu->pix != None)
		(void)XFreePixmap(menu->display, menu->pix);
	if (menu->window != None)
		(void)XDestroyWindow(menu->display, menu->window);
	free(menu);
}
