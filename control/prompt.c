/*
 * ctrlprompt: a line of writing asked from the user, drawn with the theme of
 * the caller
 *
 * Refer to the accompanying header for a description of the interface.  What
 * follows are the notes of how it works.
 *
 * The line is kept in a growable buffer, with the cursor a byte offset into it.
 * The cursor and the writing are moved about by the width of what precedes the
 * cursor, measured with the face the line is drawn in, so that a line longer
 * than the field is scrolled by whole characters and never cut in the middle of
 * one.
 *
 * The field is drawn through a clip of its own, for a line that overflows the
 * field is a line that has to be scrolled and not a line that is written over
 * the border of the window.
 */

#include <dirent.h>
#include <err.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/XKBlib.h>
#include <X11/keysym.h>
#include <X11/extensions/Xrender.h>

#include "prompt.h"

enum {
	COLOR_FG,
	COLOR_ACCENT,
	COLOR_SELECTBG,
	COLOR_LAST
};

#define CURSORWIDTH 2               /* the bar that marks where writing goes */

struct CtrlPrompt {
	Display *display;
	int screen;
	unsigned int depth;
	XRenderPictFormat *format;
	pthread_mutex_t *lock;

	Window window;
	Window parent;                  /* the window the prompt is part of */
	Window focus;                   /* where the keys arrive at; see below */
	int embedded;                   /* whether it is drawn inside `parent` */
	Visual *visual;
	Pixmap pix;
	Picture pict;
	Pixmap colorpix[COLOR_LAST];
	Picture color[COLOR_LAST];

	CtrlFontSet *fontset;
	struct ctrlprompt_theme theme;
	char *label;
	XIM xim;                        /* the input method, so that a compose key
	                                 * or an input method of the machine can
	                                 * be used for writing the line */
	XIC xic;
	int ownxim;                     /* whether the input method is ours to close */

	char *buf;                      /* what the user wrote, in UTF-8 */
	size_t len;                     /* length of the writing, in bytes */
	size_t cap;                     /* capacity of the buffer */
	size_t cursor;                  /* where the next character goes */
	int xoff;                       /* how much of the line is scrolled off */

	int rowheight;
	int fieldx;                     /* where the field of writing begins */
	int fieldw;                     /* how wide that field is */
	int width, height;
	int x, y;
	int mapped;
	int grabbed;
};

static int
maxint(int x, int y)
{
	return (x > y) ? x : y;
}

static void
promptlock(CtrlPrompt *prompt)
{
	if (prompt->lock != NULL)
		(void)pthread_mutex_lock(prompt->lock);
}

static void
promptunlock(CtrlPrompt *prompt)
{
	if (prompt->lock != NULL)
		(void)pthread_mutex_unlock(prompt->lock);
}

static Picture
promptcolor(CtrlPrompt *prompt, int which, const XRenderColor *chans)
{
	Pixmap pix;
	Picture pict;

	if ((pix = XCreatePixmap(prompt->display, prompt->window, 1, 1, prompt->depth)) == None)
		return None;
	pict = XRenderCreatePicture(
		prompt->display, pix, prompt->format, CPRepeat,
		&(XRenderPictureAttributes){ .repeat = RepeatNormal }
	);
	if (pict == None) {
		(void)XFreePixmap(prompt->display, pix);
		return None;
	}
	XRenderFillRectangle(
		prompt->display, PictOpSrc, pict, chans, 0, 0, 1, 1
	);
	prompt->colorpix[which] = pix;
	prompt->color[which] = pict;
	return pict;
}

/*
 * Index, in bytes, of the character before `n`; 0 if there is none.  The bytes
 * that continue a character of more than one byte all start with the bits 10,
 * so that the beginning of a character is easy to tell.
 */
static size_t
prevchar(const char *buf, size_t n)
{
	if (n == 0)
		return 0;
	do
		n--;
	while (n > 0 && ((unsigned char)buf[n] & 0xC0) == 0x80);
	return n;
}

static size_t
nextchar(const char *buf, size_t len, size_t n)
{
	if (n >= len)
		return len;
	do
		n++;
	while (n < len && ((unsigned char)buf[n] & 0xC0) == 0x80);
	return n;
}

/* How far from the beginning of the line the writing up to `n` reaches. */
static int
linex(CtrlPrompt *prompt, size_t n)
{
	return ctrlfnt_width(prompt->fontset, prompt->buf, (int)n);
}

/*
 * Scroll the line, if it has to be, so that the cursor is inside the field.
 */
static void
keepcursor(CtrlPrompt *prompt)
{
	int cursorx = linex(prompt, prompt->cursor);

	if (cursorx < prompt->xoff)
		prompt->xoff = cursorx;
	if (cursorx - prompt->xoff > prompt->fieldw - CURSORWIDTH)
		prompt->xoff = cursorx - prompt->fieldw + CURSORWIDTH;
	if (prompt->xoff < 0)
		prompt->xoff = 0;
}

static void
drawprompt(CtrlPrompt *prompt)
{
	Region clip;
	XRectangle field = {
		.x = prompt->fieldx,
		.y = prompt->theme.linewidth,
		.width = (unsigned short)prompt->fieldw,
		.height = (unsigned short)(prompt->height
		                           - 2 * prompt->theme.linewidth),
	};
	int cursorx;

	promptlock(prompt);
	XRenderFillRectangle(
		prompt->display,
		PictOpClear,
		prompt->pict,
		&(XRenderColor){ 0 },
		0, 0, prompt->width, prompt->height
	);
	XRenderFillRectangle(
		prompt->display,
		PictOpOver,
		prompt->pict,
		&prompt->theme.normalbg,
		0, 0, prompt->width, prompt->height
	);
	/*
	 * A bar inside a window is told from the icons under it by a line of the
	 * colour of the selection along its bottom edge, which is where the bar
	 * ends and the window begins.
	 */
	if (prompt->embedded) {
		XRenderFillRectangle(
			prompt->display,
			PictOpSrc,
			prompt->pict,
			&prompt->theme.selectbg,
			0, prompt->height - prompt->theme.linewidth,
			prompt->width, prompt->theme.linewidth
		);
	}
	/* the rule under the field tells an empty field from no field at all */
	XRenderFillRectangle(
		prompt->display,
		PictOpSrc,
		prompt->pict,
		&prompt->theme.accent,
		prompt->fieldx, prompt->height - 2 * prompt->theme.linewidth
		    - (prompt->embedded ? prompt->theme.linewidth : 0),
		prompt->fieldw, prompt->theme.linewidth
	);
	if (prompt->label != NULL) {
		(void)ctrlfnt_draw(
			prompt->fontset,
			prompt->pict,
			prompt->color[COLOR_ACCENT],
			(XRectangle){
				.x = prompt->theme.linewidth + prompt->theme.padding,
				.y = prompt->theme.linewidth + prompt->theme.padding,
				.width = prompt->width,
				.height = prompt->rowheight,
			},
			prompt->label,
			(int)strlen(prompt->label)
		);
	}
	/*
	 * The clip reaches from one border of the window to the other, because the
	 * writing is laid out over the whole of that height and a clip as tall as a
	 * single line cuts the feet off the letters; what the clip is for is the
	 * width, so that a line longer than the field is scrolled and not written
	 * over the border.
	 */
	clip = XCreateRegion();
	XUnionRectWithRegion(&field, clip, clip);
	XRenderSetPictureClipRegion(prompt->display, prompt->pict, clip);
	(void)XDestroyRegion(clip);
	if (prompt->len != 0) {
		ctrlfnt_draw(
			prompt->fontset,
			prompt->pict,
			prompt->color[COLOR_FG],
			(XRectangle){
				.x = prompt->fieldx - prompt->xoff,
				.y = prompt->theme.linewidth + prompt->theme.padding,
				.width = prompt->width,
				.height = prompt->rowheight,
			},
			prompt->buf,
			(int)prompt->len
		);
	}
	cursorx = prompt->fieldx + linex(prompt, prompt->cursor) - prompt->xoff;
	XRenderFillRectangle(
		prompt->display,
		PictOpSrc,
		prompt->pict,
		&prompt->theme.accent,
		cursorx, prompt->theme.linewidth + prompt->theme.padding,
		CURSORWIDTH, prompt->rowheight
	);
	/*
	 * The clip is given back whole: an empty list of rectangles is an empty
	 * clip, which would swallow the painting of the background that erases
	 * what was written before, and the letters of the last time would shine
	 * through the letters of this.
	 */
	clip = XCreateRegion();
	XUnionRectWithRegion(
		&(XRectangle){ 0, 0, (unsigned short)prompt->width,
		               (unsigned short)prompt->height },
		clip, clip
	);
	XRenderSetPictureClipRegion(prompt->display, prompt->pict, clip);
	(void)XDestroyRegion(clip);
	XSetWindowBackgroundPixmap(prompt->display, prompt->window, prompt->pix);
	XClearWindow(prompt->display, prompt->window);
	XFlush(prompt->display);
	promptunlock(prompt);
}

static void
settext(CtrlPrompt *prompt, const char *text)
{
	size_t len = strlen(text);

	free(prompt->buf);
	prompt->cap = len + 1;
	if ((prompt->buf = malloc(prompt->cap)) == NULL) {
		warn("malloc");
		prompt->buf = NULL;
		prompt->cap = 0;
		prompt->len = prompt->cursor = 0;
		return;
	}
	memcpy(prompt->buf, text, len + 1);
	prompt->len = len;
	prompt->cursor = len;
	prompt->xoff = 0;
	keepcursor(prompt);
}

static void
grow(CtrlPrompt *prompt, size_t more)
{
	char *buf;
	size_t cap;

	if (prompt->len + more + 1 <= prompt->cap)
		return;
	cap = prompt->cap + more + PATH_MAX;
	if ((buf = realloc(prompt->buf, cap)) == NULL) {
		warn("realloc");
		return;
	}
	prompt->buf = buf;
	prompt->cap = cap;
}

/* Write `text` where the cursor is, and move the cursor after it. */
static void
insert(CtrlPrompt *prompt, const char *text, size_t size)
{
	unsigned char filtered[PATH_MAX];
	size_t i, n = 0;

	/* control characters are not written, but a space is */
	for (i = 0; i < size && n < sizeof(filtered); i++) {
		unsigned char c = (unsigned char)text[i];
		if (c >= ' ' || (c & 0xC0) == 0xC0)
			filtered[n++] = c;
	}
	if (n == 0)
		return;
	grow(prompt, n);
	if (prompt->len + n + 1 > prompt->cap)
		return;
	memmove(prompt->buf + prompt->cursor + n,
	    prompt->buf + prompt->cursor,
	    prompt->len - prompt->cursor);
	memcpy(prompt->buf + prompt->cursor, filtered, n);
	prompt->len += n;
	prompt->cursor += n;
	prompt->buf[prompt->len] = '\0';
	keepcursor(prompt);
}

static void
removechars(CtrlPrompt *prompt, size_t from, size_t to)
{
	if (from > prompt->len)
		return;
	if (to > prompt->len)
		to = prompt->len;
	memmove(prompt->buf + from, prompt->buf + to, prompt->len - to + 1);
	prompt->len -= to - from;
	if (prompt->cursor > prompt->len)
		prompt->cursor = prompt->len;
	keepcursor(prompt);
}

/*
 * Take away the letter before the cursor, which is what Backspace is for.
 */
static void
erasebefore(CtrlPrompt *prompt)
{
	if (prompt->cursor == 0)
		return;
	removechars(prompt, prevchar(prompt->buf, prompt->cursor), prompt->cursor);
}

/*
 * Take away the word before the cursor, with the spaces that stand before it.
 */
static void
killword(CtrlPrompt *prompt)
{
	size_t from = prevchar(prompt->buf, prompt->cursor);

	while (from > 0 && prompt->buf[from - 1] == ' ')
		from--;
	while (from > 0 && prompt->buf[from - 1] != ' ')
		from = prevchar(prompt->buf, from - 1);
	removechars(prompt, from, prompt->cursor);
}

/*
 * Write where the cursor is whatever the input method makes of a key press,
 * which is a character for the keys that write and nothing at all for the keys
 * that only mean something.
 */
static void
writetext(CtrlPrompt *prompt, XEvent *event)
{
	char text[64];
	KeySym ksym;
	int n;

	if (prompt->xic != NULL) {
		n = Xutf8LookupString(
			prompt->xic, &event->xkey,
			text, sizeof(text) - 1, &ksym, NULL
		);
	} else {
		n = XLookupString(&event->xkey, text, sizeof(text) - 1, &ksym, NULL);
	}
	if (n <= 0)
		return;
	text[n] = '\0';
	/*
	 * A control character is what a keystroke with the control key held means
	 * where no input method is open to say otherwise; such a character has no
	 * business in the name of a file, and the field is where names are written.
	 */
	if ((unsigned char)text[0] < ' ' || (unsigned char)text[0] == 0x7f)
		return;
	insert(prompt, text, (size_t)n);
}

/*
 * Complete the path the cursor is at the end of, the way a shell does: the
 * component the user is writing is grown as far as it grows on its own, and
 * left as it is where two names differ.
 */
static void
complete(CtrlPrompt *prompt)
{
	char line[PATH_MAX];
	char dir[PATH_MAX];
	char full[PATH_MAX];
	char matched[NAME_MAX + 1];
	char completion[PATH_MAX];
	char const *prefix;
	char *slash;
	DIR *dp;
	struct dirent *entry;
	struct stat sb;
	size_t i, prefixlen, common, matchlen, len;
	int nmatches;

	if (prompt->cursor > prompt->len)
		return;
	(void)snprintf(line, sizeof(line), "%.*s", (int)prompt->cursor, prompt->buf);
	if ((slash = strrchr(line, '/')) == NULL) {
		(void)snprintf(dir, sizeof(dir), ".");
		prefix = line;
	} else {
		*slash = '\0';
		(void)snprintf(dir, sizeof(dir), "%s", (line[0] != '\0') ? line : "/");
		prefix = slash + 1;
	}
	/* a tilde names the home directory, as it does in a shell */
	if (dir[0] == '~' && (dir[1] == '\0' || dir[1] == '/')) {
		const char *home = getenv("HOME");
		if (home != NULL) {
			char expanded[PATH_MAX];
			(void)snprintf(expanded, sizeof(expanded), "%s%s", home, dir + 1);
			(void)snprintf(dir, sizeof(dir), "%s", expanded);
		}
	}
	prefixlen = strlen(prefix);
	nmatches = 0;
	common = 0;
	matched[0] = '\0';
	if ((dp = opendir(dir)) == NULL)
		return;
	while ((entry = readdir(dp)) != NULL) {
		if (prefix[0] != '.' && entry->d_name[0] == '.')
			continue;
		if (strncmp(entry->d_name, prefix, prefixlen) != 0)
			continue;
		if (nmatches == 0) {
			/*
			 * The name of the first match is kept, for the entries that
			 * come after it are written over it as they are read, and the
			 * name they agree on has to be measured against it.
			 */
			(void)snprintf(matched, sizeof(matched), "%s", entry->d_name);
			common = strlen(matched);
		} else {
			for (i = 0; i < common && matched[i] == entry->d_name[i]; i++)
				;
			common = i;
		}
		nmatches++;
	}
	(void)closedir(dp);
	if (nmatches < 1)
		return;
	matchlen = (nmatches == 1) ? strlen(matched) : common;
	if (matchlen <= prefixlen)
		return;
	len = matchlen - prefixlen;
	if (len >= sizeof(completion))
		len = sizeof(completion) - 1;
	memcpy(completion, matched + prefixlen, len);
	completion[len] = '\0';
	if (nmatches == 1) {
		/* the one name there is is closed with a slash if it is a directory */
		size_t dirlen = strlen(dir);
		size_t namelen = strlen(matched);
		if (dirlen + namelen + 2 < sizeof(full)) {
			memcpy(full, dir, dirlen);
			full[dirlen] = '/';
			memcpy(full + dirlen + 1, matched, namelen + 1);
			if (stat(full, &sb) == 0 && S_ISDIR(sb.st_mode)) {
				completion[len] = '/';
				completion[len + 1] = '\0';
			}
		}
	}
	insert(prompt, completion, strlen(completion));
}

void
ctrlprompt_sizeof(
	CtrlFontSet                     *fontset,
	const struct ctrlprompt_theme   *theme,
	const char                      *label,
	int                              width,
	int                             *widthout,
	int                             *heightout)
{
	int frame = 2 * (theme->linewidth + theme->padding);
	int labelwidth = 0;

	if (label != NULL)
		labelwidth = ctrlfnt_width(fontset, label, (int)strlen(label)) + theme->spacing;
	if (widthout != NULL)
		*widthout = maxint(width, labelwidth + frame + CURSORWIDTH);
	if (heightout != NULL)
		*heightout = ctrlfnt_height(fontset) + frame;
}

CtrlPrompt *
ctrlprompt_open(
	Display                         *display,
	int                              screen,
	Visual                          *visual,
	int                              depth,
	Colormap                         colormap,
	XRenderPictFormat               *format,
	CtrlFontSet                      *fontset,
	const struct ctrlprompt_theme    *theme,
	const char                       *label,
	const char                       *initial,
	int                              width,
	Window                           parent,
	XIM                              xim,
	pthread_mutex_t                  *lock)
{
	CtrlPrompt *prompt;
	int i, labelwidth = 0, frame;

	if ((prompt = calloc(1, sizeof(*prompt))) == NULL) {
		warn("calloc");
		return NULL;
	}
	*prompt = (struct CtrlPrompt){
		.display = display,
		.screen = screen,
		.depth = (unsigned int)depth,
		.format = format,
		.lock = lock,
		.fontset = fontset,
		.theme = *theme,
		.visual = visual,
	};
	/*
	 * A prompt that is given a window to belong to is drawn inside it, as a
	 * bar across its top: it moves and goes away with that window, the window
	 * manager has nothing to say about it, and it never floats over another
	 * program, which a window of its own on the root does as soon as the
	 * window it was asked for is moved, iconified, or left on another desk.
	 */
	if (parent == None)
		parent = RootWindow(display, screen);
	prompt->parent = parent;
	prompt->embedded = (parent != RootWindow(display, screen));
	prompt->focus = prompt->embedded ? parent : None;
	if (prompt->theme.linewidth < 1)
		prompt->theme.linewidth = 1;
	if (prompt->theme.opacity == 0)
		prompt->theme.opacity = 0xFFFF;
	if (label != NULL && (prompt->label = strdup(label)) == NULL)
		warn("strdup");
	frame = 2 * (prompt->theme.linewidth + prompt->theme.padding);
	prompt->rowheight = ctrlfnt_height(fontset);
	if (prompt->rowheight < 1)
		prompt->rowheight = 1;
	if (prompt->label != NULL)
		labelwidth = ctrlfnt_width(fontset, prompt->label,
		    (int)strlen(prompt->label)) + prompt->theme.spacing;
	prompt->width = maxint(width, labelwidth + frame + CURSORWIDTH);
	prompt->height = prompt->rowheight + frame;
	prompt->fieldx = prompt->theme.linewidth + prompt->theme.padding + labelwidth;
	prompt->fieldw = prompt->width - prompt->fieldx
	               - prompt->theme.linewidth - prompt->theme.padding;
	prompt->window = XCreateWindow(
		display,
		parent,
		0, 0, prompt->width, prompt->height,
		0, prompt->depth,
		InputOutput, visual,
		CWOverrideRedirect | CWEventMask | CWColormap |
		CWBackPixel | CWBorderPixel,
		&(XSetWindowAttributes){
			/*
			 * Override-redirect inside a window too: a window that
			 * redirects the structure of its children, as one that
			 * embeds other programs does, would otherwise take the
			 * prompt for a program to embed.
			 */
			.override_redirect = True,
			.colormap = colormap,
			.background_pixel = 0,
			.border_pixel = 0,
			.event_mask = KeyPressMask | ButtonPressMask |
			               ButtonReleaseMask | ExposureMask |
			               StructureNotifyMask,
		}
	);
	if (prompt->window == None) {
		warnx("could not create the prompt window");
		ctrlprompt_free(prompt);
		return NULL;
	}
	prompt->pix = XCreatePixmap(
		display, prompt->window, prompt->width, prompt->height, prompt->depth
	);
	prompt->pict = XRenderCreatePicture(display, prompt->pix, format, 0, NULL);
	if (prompt->pix == None || prompt->pict == None) {
		warnx("could not create the prompt surface");
		ctrlprompt_free(prompt);
		return NULL;
	}
	prompt->theme.normalbg.alpha = prompt->theme.opacity;
	prompt->theme.normalfg.alpha = 0xFFFF;
	prompt->theme.accent.alpha = 0xFFFF;
	prompt->theme.selectbg.alpha = 0xFFFF;
	(void)promptcolor(prompt, COLOR_FG, &prompt->theme.normalfg);
	(void)promptcolor(prompt, COLOR_ACCENT, &prompt->theme.accent);
	(void)promptcolor(prompt, COLOR_SELECTBG, &prompt->theme.selectbg);
	for (i = 0; i < COLOR_LAST; i++) {
		if (prompt->color[i] == None) {
			warnx("could not create the prompt colours");
			ctrlprompt_free(prompt);
			return NULL;
		}
	}
	settext(prompt, (initial != NULL) ? initial : "");
	if (prompt->buf == NULL) {
		ctrlprompt_free(prompt);
		return NULL;
	}
	/*
	 * The input method of the machine is asked for, so that a compose key,
	 * or a face of the language the user writes in, works in the field as it
	 * works in the rest of the desktop.  Where there is none, the keys answer
	 * by themselves, which is enough for the names of files.
	 */
	if (xim != NULL) {
		prompt->xim = xim;
	} else {
		(void)XSetLocaleModifiers("");
		prompt->xim = XOpenIM(display, NULL, NULL, NULL);
		prompt->ownxim = (prompt->xim != NULL);
	}
	if (prompt->xim != NULL) {
		prompt->xic = XCreateIC(
			prompt->xim,
			XNInputStyle, XIMPreeditNothing | XIMStatusNothing,
			XNClientWindow, prompt->window,
			XNFocusWindow, prompt->embedded ? prompt->focus : prompt->window,
			NULL
		);
		if (prompt->xic == NULL)
			warnx("could not open an input context for the prompt");
	}
	drawprompt(prompt);
	return prompt;
}

void
ctrlprompt_move(CtrlPrompt *prompt, int x, int y)
{
	prompt->x = x;
	prompt->y = y;
	XMoveWindow(prompt->display, prompt->window, x, y);
}

void
ctrlprompt_geometry(CtrlPrompt *prompt, int *x, int *y, int *width, int *height)
{
	if (x != NULL)
		*x = prompt->x;
	if (y != NULL)
		*y = prompt->y;
	if (width != NULL)
		*width = prompt->width;
	if (height != NULL)
		*height = prompt->height;
}

int
ctrlprompt_map(CtrlPrompt *prompt, Time timestamp)
{
	XMapRaised(prompt->display, prompt->window);
	(void)XFlush(prompt->display);
	prompt->mapped = 1;
	if (prompt->xic != NULL)
		XSetICFocus(prompt->xic);
	/*
	 * A prompt inside a window is given the keys of that window, which the
	 * caller hands over; the keyboard is not taken from the rest of the
	 * desktop, so that switching to another window while the prompt is open
	 * works as it works everywhere else.
	 */
	if (prompt->embedded)
		return 0;
	if (XGrabKeyboard(
		prompt->display, prompt->window, False,
		GrabModeAsync, GrabModeAsync, timestamp
	) != GrabSuccess) {
		warnx("could not grab the keyboard for the prompt");
		return -1;
	}
	prompt->grabbed = 1;
	return 0;
}

void
ctrlprompt_resize(CtrlPrompt *prompt, int width)
{
	Pixmap pix;
	Picture pict;
	int labelwidth = 0, frame;

	frame = 2 * (prompt->theme.linewidth + prompt->theme.padding);
	if (prompt->label != NULL)
		labelwidth = ctrlfnt_width(prompt->fontset, prompt->label,
		    (int)strlen(prompt->label)) + prompt->theme.spacing;
	width = maxint(width, labelwidth + frame + CURSORWIDTH);
	if (width == prompt->width)
		return;
	promptlock(prompt);
	pix = XCreatePixmap(
		prompt->display, prompt->window, width, prompt->height, prompt->depth
	);
	pict = (pix == None) ? None :
	    XRenderCreatePicture(prompt->display, pix, prompt->format, 0, NULL);
	if (pict == None) {
		if (pix != None)
			XFreePixmap(prompt->display, pix);
		promptunlock(prompt);
		return;
	}
	XRenderFreePicture(prompt->display, prompt->pict);
	XFreePixmap(prompt->display, prompt->pix);
	prompt->pix = pix;
	prompt->pict = pict;
	prompt->width = width;
	prompt->fieldw = prompt->width - prompt->fieldx
	               - prompt->theme.linewidth - prompt->theme.padding;
	XResizeWindow(prompt->display, prompt->window, width, prompt->height);
	promptunlock(prompt);
	keepcursor(prompt);
	drawprompt(prompt);
}

Window
ctrlprompt_window(CtrlPrompt *prompt)
{
	return prompt->window;
}

const char *
ctrlprompt_text(CtrlPrompt *prompt)
{
	return prompt->buf;
}

int
ctrlprompt_empty(CtrlPrompt *prompt)
{
	return prompt->len == 0;
}

void
ctrlprompt_paste(CtrlPrompt *prompt, const char *text, size_t size)
{
	insert(prompt, text, size);
	keepcursor(prompt);
	drawprompt(prompt);
}

/* What the control key asks of the line of writing. */
enum {
	ACT_NONE,
	ACT_BEGIN,
	ACT_END,
	ACT_LEFT,
	ACT_RIGHT,
	ACT_DELETE,
	ACT_BACKSPACE,
	ACT_KILLWORD,
	ACT_KILLBEGINNING,
	ACT_KILLEND,
};

/*
 * The commands of a line editor, which are the ones of a shell and are held,
 * as there, with the control key.
 *
 * They are held and not merely pressed: what is written in a field like this one
 * is a name, and the names of files are written with the very letters that these
 * commands are named after.  A field that obeyed the letters could not be given
 * the word "beach".
 */
static int
controlkey(XEvent *event, KeySym ksym)
{
	if (!(event->xkey.state & ControlMask))
		return ACT_NONE;
	switch (ksym) {
	case XK_a: return ACT_BEGIN;
	case XK_b: return ACT_LEFT;
	case XK_d: return ACT_DELETE;
	case XK_e: return ACT_END;
	case XK_f: return ACT_RIGHT;
	case XK_h: return ACT_BACKSPACE;
	case XK_w: return ACT_KILLWORD;
	case XK_u: return ACT_KILLBEGINNING;
	case XK_k: return ACT_KILLEND;
	default:   return ACT_NONE;
	}
}

int
ctrlprompt_handle(CtrlPrompt *prompt, XEvent *event)
{
	KeySym ksym;
	unsigned int state;

	switch (event->type) {
	case ButtonPress:
		/*
		 * A click beside the prompt is the user answering it with
		 * the mouse instead of with the line it asks for.
		 */
		if (event->xbutton.window != prompt->window)
			return CTRLPROMPT_CANCELED;
		/*
		 * The middle button writes what is selected somewhere else, as
		 * it writes it in a terminal.  What is selected is not for the
		 * field to know, so the caller is asked to hand it over.
		 */
		if (event->xbutton.button == Button2)
			return CTRLPROMPT_PASTE;
		return CTRLPROMPT_PENDING;
	case ButtonRelease:
		return CTRLPROMPT_PENDING;
	case KeyRelease:
		(void)XFilterEvent(event, None);
		return CTRLPROMPT_PENDING;
	case KeyPress:
		if (XFilterEvent(event, None))
			return CTRLPROMPT_PENDING;
		if (!XkbLookupKeySym(
			prompt->display, event->xkey.keycode, event->xkey.state,
			&state, &ksym
		))
			return CTRLPROMPT_PENDING;
		switch (ksym) {
		case XK_KP_Enter:  ksym = XK_Return;  break;
		case XK_KP_Home:   ksym = XK_Home;    break;
		case XK_KP_End:    ksym = XK_End;     break;
		case XK_KP_Left:   ksym = XK_Left;    break;
		case XK_KP_Right:  ksym = XK_Right;   break;
		case XK_KP_Delete: ksym = XK_Delete;  break;
		default:                              break;
		}
		switch (controlkey(event, ksym)) {
		case ACT_BEGIN:
			prompt->cursor = 0;
			break;
		case ACT_END:
			prompt->cursor = prompt->len;
			break;
		case ACT_LEFT:
			prompt->cursor = prevchar(prompt->buf, prompt->cursor);
			break;
		case ACT_RIGHT:
			prompt->cursor = nextchar(prompt->buf, prompt->len, prompt->cursor);
			break;
		case ACT_DELETE:
			if (prompt->cursor >= prompt->len)
				return CTRLPROMPT_PENDING;
			removechars(prompt, prompt->cursor,
			    nextchar(prompt->buf, prompt->len, prompt->cursor));
			break;
		case ACT_BACKSPACE:
			erasebefore(prompt);
			break;
		case ACT_KILLWORD:
			killword(prompt);
			break;
		case ACT_KILLBEGINNING:
			removechars(prompt, 0, prompt->cursor);
			prompt->cursor = 0;
			break;
		case ACT_KILLEND:
			removechars(prompt, prompt->cursor, prompt->len);
			break;
		default:
			switch (ksym) {
			case XK_Return:
				return CTRLPROMPT_ACCEPTED;
			case XK_Escape:
				return CTRLPROMPT_CANCELED;
			case XK_BackSpace:
				erasebefore(prompt);
				break;
			case XK_Delete:
				if (prompt->cursor >= prompt->len)
					return CTRLPROMPT_PENDING;
				removechars(prompt, prompt->cursor,
				    nextchar(prompt->buf, prompt->len, prompt->cursor));
				break;
			case XK_Left:
				prompt->cursor = prevchar(prompt->buf, prompt->cursor);
				break;
			case XK_Right:
				prompt->cursor = nextchar(prompt->buf, prompt->len,
				    prompt->cursor);
				break;
			case XK_Home:
				prompt->cursor = 0;
				break;
			case XK_End:
				prompt->cursor = prompt->len;
				break;
			case XK_Tab:
				complete(prompt);
				break;
			default:
				writetext(prompt, event);
				break;
			}
			break;
		}
		keepcursor(prompt);
		drawprompt(prompt);
		return CTRLPROMPT_PENDING;
	}
	return CTRLPROMPT_PENDING;
}

void
ctrlprompt_close(CtrlPrompt *prompt, Time timestamp)
{
	if (prompt->grabbed) {
		(void)XUngrabKeyboard(prompt->display, timestamp);
		prompt->grabbed = 0;
	}
	if (prompt->xic != NULL)
		XUnsetICFocus(prompt->xic);
	if (prompt->mapped) {
		(void)XUnmapWindow(prompt->display, prompt->window);
		prompt->mapped = 0;
	}
	(void)XFlush(prompt->display);
}

void
ctrlprompt_free(CtrlPrompt *prompt)
{
	int i;

	if (prompt == NULL)
		return;
	(void)XSync(prompt->display, False);
	if (prompt->xic != NULL)
		(void)XDestroyIC(prompt->xic);
	if (prompt->xim != NULL && prompt->ownxim)
		(void)XCloseIM(prompt->xim);
	for (i = 0; i < COLOR_LAST; i++) {
		if (prompt->color[i] != None)
			(void)XRenderFreePicture(prompt->display, prompt->color[i]);
		if (prompt->colorpix[i] != None)
			(void)XFreePixmap(prompt->display, prompt->colorpix[i]);
	}
	if (prompt->pict != None)
		(void)XRenderFreePicture(prompt->display, prompt->pict);
	if (prompt->pix != None)
		(void)XFreePixmap(prompt->display, prompt->pix);
	if (prompt->window != None)
		(void)XDestroyWindow(prompt->display, prompt->window);
	free(prompt->label);
	free(prompt->buf);
	free(prompt);
}
