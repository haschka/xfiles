/*
 * ctrlprompt: a line of writing asked from the user, drawn with the theme of
 * the caller
 *
 * A prompt is an override-redirect window with a label and a field, where the
 * user writes a line of text and answers with Return or gives up with Escape.
 * It is given the face and the colours it draws itself with, so that it looks
 * like a part of the program that asked for the writing, and not like a program
 * of its own.
 *
 * Like the menu, the prompt does not read events by itself: the caller reads
 * them and hands over the ones of the prompt window, see ctrlprompt_handle().
 *
 * What the user writes is kept as it was typed, in the encoding of the face it
 * is drawn in, which is UTF-8 wherever the program set the locale as X
 * programs do.
 */
#ifndef _CTRLPROMPT_H_
#define _CTRLPROMPT_H_

#include <stddef.h>
#include <pthread.h>
#include <X11/Xlib.h>
#include <X11/extensions/Xrender.h>

#include <control/font.h>

enum {
	CTRLPROMPT_PASTE = -3,    /* the middle button asked for a selection */
	CTRLPROMPT_PENDING = -2,    /* the event changed nothing of the answer */
	CTRLPROMPT_CANCELED = -1,   /* the user gave up */
	CTRLPROMPT_ACCEPTED = 0,    /* the user answered with the line */
};

/* Colours and measures a prompt is drawn in, as a menu is. */
struct ctrlprompt_theme {
	XRenderColor normalbg;
	XRenderColor normalfg;
	XRenderColor selectbg;
	XRenderColor selectfg;
	XRenderColor accent;      /* the label and the rule around the field */
	unsigned short opacity;
	int linewidth;
	int padding;
	int spacing;
};

typedef struct CtrlPrompt CtrlPrompt;

/*
 * Measure a prompt, so that the caller may place it on the screen without
 * letting it hang out of it.  `width` is the width the caller asks the field
 * to have; the height follows from the face the writing is drawn in.
 */
void ctrlprompt_sizeof(
	CtrlFontSet                   *fontset,
	const struct ctrlprompt_theme *theme,
	const char                    *label,
	int                            width,
	int                           *widthout,
	int                           *heightout
);

/*
 * Create a prompt with the given label, filled with `initial` and with the
 * cursor after it.  `width` is the width of the whole prompt, in pixels.
 * Nothing is shown until ctrlprompt_map() is called.
 *
 * `parent` is the window the prompt is drawn in, as a bar inside of it, and the
 * position given to ctrlprompt_move() is then relative to that window.  The
 * keyboard is not grabbed in that case: the caller hands the prompt the key
 * events of `parent`, which has to have the focus for the user to write.  With
 * a `parent` of None the prompt is a window of its own over the root window,
 * and grabs the keyboard when it is mapped.
 *
 * `xim` is the input method the prompt writes through, which belongs to the
 * caller and outlives the prompt; with NULL, the prompt opens one of its own.
 * Opening one is a conversation with the input method server, which a caller
 * that asks for many prompts over a long time had better have only once.
 *
 * `lock` is the lock the caller takes around every drawing it does; it may be
 * NULL.  Returns NULL if the prompt could not be created.
 */
CtrlPrompt *ctrlprompt_open(
	Display                       *display,
	int                            screen,
	Visual                        *visual,
	int                            depth,
	Colormap                       colormap,
	XRenderPictFormat             *format,
	CtrlFontSet                    *fontset,
	const struct ctrlprompt_theme  *theme,
	const char                     *label,
	const char                     *initial,
	int                            width,
	Window                         parent,
	XIM                            xim,
	pthread_mutex_t                *lock
);

/* Give the prompt another width, as when the window it is in was resized. */
void ctrlprompt_resize(CtrlPrompt *prompt, int width);

/* Move the prompt before it is mapped. */
void ctrlprompt_move(CtrlPrompt *prompt, int x, int y);

/* Where the prompt is, and how big it is. */
void ctrlprompt_geometry(CtrlPrompt *prompt, int *x, int *y, int *width, int *height);

/*
 * Show the prompt and grab the pointer and the keyboard.  Returns 0 when the
 * prompt has the input, and -1 when it could not be given it.
 */
int ctrlprompt_map(CtrlPrompt *prompt, Time timestamp);

/* The window the prompt draws itself on. */
Window ctrlprompt_window(CtrlPrompt *prompt);

/*
 * Give the prompt an event of its own window; see the answer of
 * ctrlmenu_handle(), of which only CTRLPROMPT_ACCEPTED and
 * CTRLPROMPT_CANCELED are of interest, for a prompt has no entries to choose.
 *
 * CTRLPROMPT_PASTE is the one exception to the answer of no interest: the
 * middle button was pressed on the field, which asks for what is selected in
 * the desktop.  The prompt cannot know what that is, so the caller is to read
 * it and to write it with ctrlprompt_paste(); the prompt stays open.
 */
int ctrlprompt_handle(CtrlPrompt *prompt, XEvent *event);

/*
 * Write `size` bytes of `text` where the cursor is, as though they had been
 * typed: what cannot be part of a name, a newline for one, is left out.  The
 * prompt is drawn again.
 */
void ctrlprompt_paste(CtrlPrompt *prompt, const char *text, size_t size);

/*
 * What the user wrote, which is only worth reading once the prompt was
 * answered with CTRLPROMPT_ACCEPTED.  The writing belongs to the prompt, and
 * lives as long as it does.
 */
const char *ctrlprompt_text(CtrlPrompt *prompt);

/* Whether the user has written anything at all. */
int ctrlprompt_empty(CtrlPrompt *prompt);

/* Stop showing the prompt and give back the pointer and the keyboard. */
void ctrlprompt_close(CtrlPrompt *prompt, Time timestamp);

/* Throw the prompt away. */
void ctrlprompt_free(CtrlPrompt *prompt);

#endif
