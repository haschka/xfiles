/*
 * ctrlmenu: pop-up menus drawn with the theme of the caller
 *
 * A menu is an override-redirect window that lists entries, is navigated with
 * the pointer and the keyboard, and returns which entry the user chose.  It is
 * given the face and the colours it draws itself with, so that it looks like a
 * part of the program that opened it, and not like a program of its own.
 *
 * The caller drives the loop: it feeds the menu the events it reads, and the
 * menu answers which entry, if any, the user chose.  See ctrlmenu_handle().
 */
#ifndef _CTRLMENU_H_
#define _CTRLMENU_H_

#include <pthread.h>
#include <X11/Xlib.h>
#include <X11/extensions/Xrender.h>

#include <control/font.h>

enum {
	/*
	 * What ctrlmenu_handle() answers to an event that changed nothing,
	 * and to the user giving up on the menu.  Any other answer is the
	 * index of the entry the user chose.
	 */
	CTRLMENU_PENDING = -2,
	CTRLMENU_CANCELED = -1,
};

enum ctrlmenu_kind {
	CTRLMENU_ITEM,            /* an entry the user can choose */
	CTRLMENU_DISABLED,        /* an entry that is written but not choosable */
	CTRLMENU_SEPARATOR,       /* a rule, drawn between unrelated entries */
};

struct ctrlmenu_entry {
	const char *text;         /* what is written on the entry */
	const char *hint;         /* what is written at the right, if anything */
	enum ctrlmenu_kind kind;
};

/*
 * Colours a menu is drawn in.  The background of the highlighted entry is
 * blended over the background of the menu with the given opacity, as the
 * highlight of a list is; the rest is drawn opaque.
 */
struct ctrlmenu_theme {
	XRenderColor normalbg;
	XRenderColor normalfg;
	XRenderColor selectbg;
	XRenderColor selectfg;
	XRenderColor accent;      /* the rule around the menu */
	unsigned short opacity;   /* opacity of the menu's background */
	int linewidth;            /* thickness of that rule, in pixels */
	int padding;              /* space between the rule and the entries */
	int spacing;              /* space between two entries */
};

typedef struct CtrlMenu CtrlMenu;

/*
 * Measure a menu of `nentries` entries, so that the caller may place it on the
 * screen without letting it hang out of it.  Nothing is created here.
 */
void ctrlmenu_sizeof(
	CtrlFontSet          *fontset,
	const struct ctrlmenu_theme *theme,
	const struct ctrlmenu_entry   *entries,
	int                    nentries,
	int                   *width,
	int                   *height
);

/*
 * Open a menu at (x, y) of `parent`, which is usually the root window, and
 * grab the pointer and the keyboard.  The menu is not mapped until
 * ctrlmenu_map() is called, so that the caller may still move it.
 *
 * `lock` is the lock the caller takes around every drawing it does, for a
 * menu is drawn while other threads may be drawing too; it may be NULL.
 *
 * Returns NULL if the menu could not be created.
 */
CtrlMenu *ctrlmenu_open(
	Display              *display,
	int                   screen,
	Visual               *visual,
	int                   depth,
	Colormap              colormap,
	XRenderPictFormat    *format,
	CtrlFontSet          *fontset,
	const struct ctrlmenu_theme *theme,
	const struct ctrlmenu_entry   *entries,
	int                   nentries,
	int                   initial,
	pthread_mutex_t      *lock
);

/* Where the menu was placed, and how big it is. */
void ctrlmenu_geometry(CtrlMenu *menu, int *x, int *y, int *width, int *height);

/* Move the menu before it is mapped. */
void ctrlmenu_move(CtrlMenu *menu, int x, int y);

/*
 * Show the menu and grab the pointer and the keyboard.  Returns 0 when the
 * menu has the input, and -1 when it could not be given it, in which case it
 * is as good as canceled.
 */
int ctrlmenu_map(CtrlMenu *menu, Time timestamp);

/* The window the menu draws itself on; the events of the loop are asked for it. */
Window ctrlmenu_window(CtrlMenu *menu);

/*
 * Give the menu an event of its own window.  Returns the index of the entry
 * the user chose, CTRLMENU_CANCELED if the user gave up, or CTRLMENU_PENDING
 * if the event only changed what the menu looks like.  An event that is not
 * the menu's is never given here, and so is never answered with an entry.
 */
int ctrlmenu_handle(CtrlMenu *menu, XEvent *event);

/* Stop showing the menu and give back the pointer and the keyboard. */
void ctrlmenu_close(CtrlMenu *menu, Time timestamp);

/* Throw the menu away. */
void ctrlmenu_free(CtrlMenu *menu);

#endif
