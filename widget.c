#include <ctype.h>
#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <locale.h>
#include <poll.h>
#include <stdio.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/Xresource.h>
#include <X11/Xutil.h>
#include <X11/XKBlib.h>
#include <X11/cursorfont.h>
#include <X11/Xcursor/Xcursor.h>
#include <X11/extensions/Xrender.h>
#include <X11/extensions/shape.h>

#include <control/selection.h>
#include <control/dragndrop.h>
#include <control/font.h>
#include <control/menu.h>
#include <control/prompt.h>

#include "icons.h"
#include "render.h"
#include "util.h"
#include "widget.h"

#define ATOMS                                   \
	X(TEXT, NULL)                           \
	X(TEXT_URI_LIST, "text/uri-list")       \
	X(UTF8_STRING, NULL)                    \
	X(WM_PROTOCOLS, NULL)                   \
	X(WM_DELETE_WINDOW, NULL)               \
	X(_NET_WM_ICON, NULL)                   \
	X(_NET_WM_NAME, NULL)                   \
	X(_NET_WM_PID, NULL)                    \
	X(_NET_WM_WINDOW_TYPE, NULL)            \
	X(_NET_WM_WINDOW_TYPE_DND, NULL)        \
	X(_NET_WM_WINDOW_TYPE_NORMAL, NULL)     \
	X(_NET_WM_WINDOW_OPACITY, NULL)         \
	X(_XEMBED, NULL)                        \
	X(_CONTROL_STATUS, NULL)                \
	X(_CONTROL_CWD, NULL)                   \
	X(_CONTROL_GOTO, NULL)                  \
	X(_NET_WM_USER_TIME, NULL)              \
	X(_XFILES_SPRING_CHILD, NULL)

#define RESOURCES                                             \
	/*            CLASS               NAME             */ \
	X(GEOMETRY,  "Geometry",         "geometry")          \
	X(FACE_NAME, "FaceName",         "faceName")          \
	X(FACE_SIZE, "FaceSize",         "faceSize")          \
	X(LABEL_SIZE,"LabelSize",       "labelSize")          \
	X(DPI,       "Dpi",              "dpi")               \
	X(ICON_SIZE, "IconSize",         "iconSize")          \
	X(ICONS,     "FileIcons",        "fileIcons")         \
	X(ICONCOLORS,"IconColors",       "iconColors")        \
	X(NORMAL_BG, "Background",       "background")        \
	X(NORMAL_FG, "Foreground",       "foreground")        \
	X(SELECT_BG, "ActiveBackground", "activeBackground")  \
	X(SELECT_FG, "ActiveForeground", "activeForeground")  \
	X(ACCENT,    "AccentColor",      "accentColor")       \
	X(ICONCOLOR, "IconColor",        "iconColor")         \
	X(DIRCOLOR,  "DirColor",         "dirColor")          \
	X(EXECCOLOR, "ExecColor",        "execColor")         \
	X(MEDIACOLOR,"MediaColor",       "mediaColor")        \
	X(ALERTCOLOR,"AlertColor",       "alertColor")        \
	X(SCIENCECOLOR,"ScienceColor",   "scienceColor")      \
	X(STATUSBAR, "StatusBarEnable",  "statusBarEnable")   \
	X(BARSTATUS, "EnableStatusBar",  "enableStatusBar")   \
	X(SPATIAL,   "SpatialBrowse",    "spatialBrowse")     \
	X(OPACITY,   "Opacity",          "opacity")           \
	X(SPRINGDELAY,"SpringDelay",     "springDelay")       \
	X(SPRINGKEEP,"SpringKeepOpen",   "springKeepOpen")

/*
 * The face written when the resources name none.  We name one of ours rather
 * than the portable sans-serif alias, whose meaning the font configuration of
 * the machine decides: it is a typewriter face on some of them, and a face
 * that cannot join letters or write from the right on others.
 */
#define DEFAULT_FACENAME "xft:DejaVu Sans"

#define STATUSBAR_HEIGHT(w) ((w)->fonth * 2)
#define STATUSBAR_MARGIN(w) ((w)->fonth / 2)

enum {
	XEMBED_EMBEDDED_NOTIFY,
	XEMBED_WINDOW_ACTIVATE,
	XEMBED_WINDOW_DEACTIVATE,
	XEMBED_REQUEST_FOCUS,
	XEMBED_FOCUS_IN,
	XEMBED_FOCUS_OUT,
	XEMBED_FOCUS_NEXT,
	XEMBED_FOCUS_PREV,
	XEMBED_GRAB_KEY,
	XEMBED_UNGRAB_KEY,
	XEMBED_MODALITY_ON,
	XEMBED_MODALITY_OFF,
	XEMBED_REGISTER_ACCELERATOR,
	XEMBED_UNREGISTER_ACCELERATOR,
	XEMBED_ACTIVATE_ACCELERATOR,
};

enum {
	XEMBED_FOCUS_CURRENT,
	XEMBED_FOCUS_FIRST,
	XEMBED_FOCUS_LAST,
};

enum {
	/*
	 * Sizes of the interface, in pixels, as they were designed.
	 * Everything that has a size is scaled from them at runtime, so
	 * that the interface takes the same physical space on a screen of
	 * any resolution; see setscale().
	 */
	DESIGN_DPI      = 96,                   /* resolution this was designed for */
	DESIGN_ICON     = 64,                   /* size of an icon or of a thumbnail */
	DESIGN_ITEM     = 160,                  /* width of an item (icon + margins) */
	DESIGN_MARGIN   = 16,                   /* margin above the first row */
	DESIGN_LABELPAD = 8,                    /* space left beside a label */
	DESIGN_SCROLLER = 32,                   /* size of the scroller */
	DESIGN_HANDLE   = 4,                    /* inset of the scroller handle */
	DESIGN_WIDTH    = 600,                  /* default width of the window */
	DESIGN_HEIGHT   = 460,                  /* default height of the window */

	/* there is no height for items, for it also depends on the font */

	/* draw up to NLINES lines of label; each one up to .labelwidth long */
	NLINES          = 2,                    /* change it for more lines below icons */

	/* times in milliseconds */
	DOUBLECLICK     = 250,                  /* time of a doubleclick, in milliseconds */
	SCROLL_TIME     = 128,
	DND_TICK        = 30,                   /* how often a drag looks at the clock */
	SPRING_DELAY    = 750,                  /* hovering that springs a folder open */
	SPRING_TICK     = 60,                   /* how often a sprung window looks around */
	SPRING_LEAVE    = 5,                    /* ticks outside before it closes */
	SPRING_RELEASE  = 3,                    /* ticks without a button before it closes */

	/* scrolling */
	SCROLLER_MIN    = 16,                   /* min lines to scroll for the scroller to change */

	/* resolution the screen is assumed to have when it reports nothing */
	MINIMUM_DPI     = 64,
	MAXIMUM_DPI     = 480,
};

/* Opacity of the colour laid over the selected items. */
#define SELECTION_ALPHA 0x4800

/*
 * The fraction of its design the interface is drawn in: an icon is drawn
 * UI_SCALE of DESIGN_ICON pixels wide on a screen of DESIGN_DPI dots per inch,
 * and everything else that has a size is a fraction of an icon.  The sizes
 * above are kept as they were designed, so that this changes the size of the
 * interface and none of its proportions; a size asked for with the iconSize
 * resource is meant for the screen and is therefore taken as it is.
 */
#define UI_SCALE 0.75

enum {
	SELECT_NOT,
	SELECT_YES,
	SELECT_LAST,
};

enum {
	COLOR_BG,
	COLOR_FG,
	COLOR_ACCENT,
	COLOR_LAST,
};

enum Layer {
	LAYER_CANVAS,
	LAYER_ICONS,
	LAYER_SELALPHA,
	LAYER_RECTALPHA,
	LAYER_SCROLLER,
	LAYER_STATUSBAR,
	LAYER_LAST,
};

enum Atom {
#define X(atom, name) atom,
	ATOMS
	NATOMS
#undef  X
};

enum Resource {
#define X(res, class, name) res,
	RESOURCES
	NRESOURCES
#undef  X
};

struct Icon {
	Pixmap pix, mask;
	Picture pict;                           /* the icon, with its transparency */
};

struct Thumb {
	struct Thumb *next;
	int w, h;
	XImage *img;
};

struct Selection {
	struct Selection *prev, *next;
	int index;
};

struct Widget {
	Bool start, isset, error;
	int redraw;
	int selchanged;             /* the count of selected items is to be redrawn */
	int rescaled;               /* the density of the screen changed */

	/* X11 stuff */
	Display *display;
	GC gc;
	Cursor busycursor;
	Window window, root, child;
	struct {
		XRenderColor chans;
		Pixmap pix;
		Picture pict;
	} colors[SELECT_LAST][COLOR_LAST];
	XRenderColor tints[TINT_LAST];          /* colours of the icon set */
	XRenderColor *iconcolors;             /* colour of an icon, when it is
	                                       * not the colour of its family */
	XRenderPictFormat *format, *alpha_format;
	Visual *visual;
	Colormap colormap;
	int fd;
	int screen;
	unsigned int depth;
	unsigned short opacity;

	CtrlFontSet *fontset;
	CtrlFontSet *labelfontset;      /* the face the names are written in */

	struct {
		XrmClass class;
		XrmName name;
	} application, resources[NRESOURCES];
	const char **cliresources;

	char *gototext;
	char *droptext;                 /* content of the last drop, see mainmode */
	char ksymbuf[64];               /* buffer where the name of a pressed keysym is held */
	const char *facename;           /* font family, as given by the resources */
	double facesize;                /* font size, in points */
	double labelsize;               /* size of the face of the names, in points */

	struct {
		Pixmap pix;
		Picture pict;
	} layers[LAYER_LAST];

	Pixmap namepix;                 /* temporary pixmap for the labels */
	Picture namepict;

	/*
	 * The window that follows the pointer while dragging items shows a
	 * pixmap of its own as its background; that pixmap has to outlive the
	 * window, so it is kept here until the drag is over.
	 */
	Pixmap dragpix;

	struct clipboard {
		unsigned char *buf;
		size_t size;
		FILE *stream;
		Bool filled;
	} plainclip, uriclip;           /* streams for X Selection content */

	/*
	 * Lock used for synchronizing the thumbnail and the main threads.
	 */
	pthread_mutex_t lock;

	/*
	 * Items to be displayed
	 */
	Item *items;
	int nitems;                     /* number of items */
	int *linelen;                   /* for each item, the lengths of its largest label line */
	int *nlines;                    /* for each item, the number of label lines */

	/*
	 * Items can be selected with the mouse and the Control and Shift modifiers.
	 *
	 * We keep track of selections in a list of selections, which is
	 * essentially a doubly-linked list of indices.  It's kept as a
	 * doubly-linked list for easily adding and removing any
	 * element.
	 *
	 * We also maintain an array of pointers to selections, so we
	 * can easily access a selection in the list, and remove it for
	 * example, given the index of an item.
	 */
	struct Selection *sel;          /* list of selections */
	struct Selection *rectsel;      /* list of selections by rectsel */
	struct Selection **issel;       /* array of pointers to Selections */
	Time seltime;

	/*
	 * We keep track of thumbnails in a list of thumbnails, which is
	 * essentially a singly-linked list of XImages.  It's kept as a
	 * singly-linked list just so we can traverse them one-by-one at
	 * the end for freeing them.
	 *
	 * We also maintain an array of pointers to thumbnails, so we
	 * can easily access a thumbnail in the list, given the index
	 * of an item.
	 */
	struct Thumb *thumbhead;
	struct Thumb **thumbs;

	/*
	 * Geometry of the window and its contents.
	 *
	 * WARNING:
	 * - .nrows is the number of rows in the pixmap, which is
	 *   approximately the number of rows visible in the window
	 *   (that is, those that are not hidden by scrolling) plus 2.
	 * - .ncols is also the number of rows in the pixmap, which is
	 *   exactly the number of columns visible in the window.
	 *
	 * I call "screenful" what is being visible at a given time on
	 * the window.
	 */
	int w, h;                       /* icon area size */
	int winw, winh;                 /* window size */
	int dfltwinw, dfltwinh;         /* window size we asked for ourselves */
	int pixw, pixh;                 /* pixmap size */
	int itemw, itemh;               /* size of a item (margin + icon + label) */
	int ydiff;                      /* how much the pixmap is scrolled up */
	int ncols, nrows;               /* number of columns and rows visible at a time */
	int nscreens;                   /* maximum number of screenfuls we can scroll */
	int row;                        /* index of first row visible in the current screenful */
	int fonth;                      /* font height */
	int labelh;                     /* height of a line of a name */
	int x0;                         /* position of first column after the left margin */
	int ellipsisw;                  /* width of the ellipsis we draw on long labels */

	/*
	 * Size of everything we draw.
	 *
	 * The interface is designed for a screen of DESIGN_DPI dots per inch;
	 * the sizes below are that design scaled to the resolution of the
	 * screen we are drawn on, so that the same window is just as readable
	 * on a projector as on a screen of a phone.
	 */
	int dpi;                        /* resolution, in dots per inch */
	int userdpi;                    /* resolution asked for by the user, if any */
	int usericonsize;               /* size asked for by the user, if any */
	int iconsize;                   /* size of an icon or of a thumbnail */
	int iconmargin;                 /* margin around the icon of an item */
	int margin;                     /* margin above the first row of items */
	int labelwidth;                 /* maximum width of a line of a label */
	int linewidth;                  /* thickness of the lines we draw */
	int scrollersize;               /* size of the scroller popup */
	int handlemaxsize;              /* maximum size of the scroller handle */
	int scrollstep;                 /* pixels scrolled by a notch of the wheel */
	int dragthreshold;              /* pointer movement that starts a drag */
	int sizehint;                   /* size and position given by the user */

	/*
	 * We use icons for items that do not have a thumbnail.
	 */
	struct Icon *icons;             /* array of icons set by the user */
	int nicons;

	/* Strings used to build the title bar. */
	const char *title;
	const char *class;

	/*
	 * Index of highlighted item (usually the last item clicked by
	 * the user); or -1 if none.
	 */
	int highlight;

	/*
	 * The scroller how this code calls the widget that replaces the
	 * scrollbar.  It is a little pop-up window that appears after a
	 * middle-click.  It can be either controlled as a scrollbar, by
	 * dragging its inner manipulable object (called the "handler"),
	 * or by moving the pointer up and down the scroller itself.
	 *
	 * The scroller is based on a Firefox's hidden feature called
	 * autoScroll.
	 *
	 * TIP: To enable this feature in Firefox, set the option
	 * "general.autoScroll" to True in about:config.
	 */
	Window scroller;                /* the scroller popup window */

	/*
	 * The bar a line of writing is asked in, while it is open; it is part
	 * of the window and is resized with it.
	 */
	CtrlPrompt *prompt;
	XIM xim;                        /* input method of the prompts, opened once */

	/*
	 * The panel that tells how far a long operation on files has gone,
	 * while it is shown; see widget_progress().
	 */
	struct {
		Window win;
		Pixmap pix;
		Picture pict;
		int x, y, w, h;
		int cancelx;            /* clicks right of this ask to cancel */
		struct timespec epoch;  /* when it was opened, for the sweep */
	} progress;
	int handlew;                    /* size of scroller handle */

	/*
	 * Statusbar describing highlighted item.
	 */
	Bool status_enable;

	/*
	 * Whether opening a directory shows it in a window of its own
	 * rather than in the window we are at; see the SpatialBrowse
	 * resource.
	 */
	Bool spatial_browse;

	/*
	 * Spring-loaded folders.
	 *
	 * Files dragged over a folder and held there for a moment open that
	 * folder in a window of its own, right under the pointer, so that the
	 * drag can go on into it and further down, as deep as the files are to
	 * go, without letting go of them.  The windows that were sprung open
	 * on the way close by themselves once the pointer leaves them or the
	 * drag is over; the one the files are dropped into stays.
	 *
	 * Opening a window is a matter of starting a program, which is the
	 * business of whoever uses this widget: it is told by springfn.
	 */
	struct {
		int index;                  /* folder the drag is over, or -1 */
		int fired;                  /* folder already sprung open, or -1 */
		struct timespec since;      /* when the drag came over it */
		double progress;            /* how close it is to springing, 0 to 1 */
		Bool flash;                 /* drawn lit, while it blinks */
	} spring;
	int springdelay;                /* milliseconds of hovering; 0 for never */
	Bool springkeep;                /* a sprung window that was dropped into stays */
	void (*springfn)(void *, int, unsigned long, int, int, int, int);
	void *springarg;
	Bool dragging;                  /* the drag going on is ours */

	/* when this window is itself one that was sprung open */
	Bool springloaded;              /* it closes when the drag leaves it */
	Bool springdropped;             /* it was sprung open and dropped into */
	Window springparent;            /* the window that sprung it open */
	XRectangle springorigin;        /* the folder it sprung out of, on the root */
	int springout;                  /* ticks the pointer was out of it */
	Bool springarmed;               /* the pointer moved since it was opened */
	int armx, army;                 /* where the pointer was when it opened */
	int springidle;                 /* ticks no button was held */
};

struct Options {
	const char *class;
	const char *name;
	int argc;
	char **argv;
};

static Atom atoms[NATOMS];

/* ellipsis has two dots rather than three; the third comes from the extension */
static char const *ELLIPSIS = "..";

/* defined below, with the icons that are drawn from it */
static void setwminicon(Widget *widget);

static int
error_handler(Display *display, XErrorEvent *error)
{
	char msg[128], req[128], num[8];

	if (error->error_code == BadWindow)
		return 0;
	(void)XGetErrorText(display, error->error_code, msg, sizeof(msg));
	(void)snprintf(num, sizeof(num), "%d", error->request_code);
	(void)XGetErrorDatabaseText(
		display, "XRequest", num,
		"unknown request", req, sizeof(req)
	);
	errx(EXIT_FAILURE, "xlib: %s: %s", req, msg);
	return 0; /* unreachable */
}

static char const *
getitemstatus(Widget *widget, int index)
{
	static char const *UNKNOWN_STATUS = "<\?\?\?>";
	if (index < 0 || index >= widget->nitems)
		return UNKNOWN_STATUS;
	if (widget->items[index].status == NULL)
		return UNKNOWN_STATUS;
	return widget->items[index].status;
}

static void
resetlayer(Widget *widget, enum Layer layer, int width, int height)
{
	Bool isalpha = (layer == LAYER_SELALPHA || layer == LAYER_RECTALPHA);

	if (widget->layers[layer].pix != None)
		XFreePixmap(widget->display, widget->layers[layer].pix);
	if (widget->layers[layer].pict != None)
		XRenderFreePicture(widget->display, widget->layers[layer].pict);
	widget->layers[layer].pix = XCreatePixmap(
		widget->display,
		widget->window,
		width,
		height,
		isalpha ? 8 : widget->depth
	);
	widget->layers[layer].pict = XRenderCreatePicture(
		widget->display,
		widget->layers[layer].pix,
		isalpha ? widget->alpha_format : widget->format,
		0,
		NULL
	);
	XRenderFillRectangle(
		widget->display,
		PictOpClear,
		widget->layers[layer].pict,
		&(XRenderColor){ 0 },
		0, 0, widget->w, widget->h
	);
}

static CtrlFontSet *
openface(Widget *widget, double size)
{
	/*
	 * Ask for the font in points but have it scaled into pixels by the
	 * resolution we found out ourselves; the Xft library would otherwise
	 * use the resolution of the X Resources database, which need not be
	 * the one we sized the rest of the interface with.
	 *
	 * We name a face of ours rather than the portable sans-serif alias: the
	 * alias means whatever the machine's font configuration says it means,
	 * which on some machines is a typewriter face, and on others a face that
	 * cannot write the scripts our names are written in.
	 */
	return ctrlfnt_open(
		widget->display,
		widget->screen,
		widget->visual,
		widget->colormap,
		widget->facename != NULL ? widget->facename : DEFAULT_FACENAME,
		size,
		widget->dpi
	);
}

static void
setfont(Widget *widget)
{
	CtrlFontSet *fontset, *labelfontset;

	fontset = openface(widget, widget->facesize);
	if (fontset == NULL)
		return;
	/*
	 * The names under the icons are written in the same face but in a size
	 * of their own, for a caption is not written as big as a headline; when
	 * that size cannot be had, they are written in the size of the rest.
	 */
	labelfontset = openface(widget, widget->labelsize);
	if (labelfontset == NULL)
		labelfontset = openface(widget, widget->facesize);
	if (widget->fontset != NULL)
		ctrlfnt_free(widget->fontset);
	if (widget->labelfontset != NULL)
		ctrlfnt_free(widget->labelfontset);
	widget->fontset = fontset;
	widget->labelfontset = labelfontset;
	widget->fonth = ctrlfnt_height(widget->fontset);
	widget->labelh = ctrlfnt_height(widget->labelfontset);
	widget->itemh = widget->iconsize + (NLINES + 1) * widget->labelh;
	widget->ellipsisw = ctrlfnt_width(
		widget->labelfontset, ELLIPSIS, strlen(ELLIPSIS)
	);
	if (widget->namepix != None)
		XFreePixmap(widget->display, widget->namepix);
	if (widget->namepict != None)
		XRenderFreePicture(widget->display, widget->namepict);
	widget->namepix = XCreatePixmap(
		widget->display,
		widget->window,
		widget->labelwidth,
		widget->labelh,
		widget->depth
	);
	widget->namepict = XRenderCreatePicture(
		widget->display,
		widget->namepix,
		widget->format,
		0,
		NULL
	);
}

static void
setcolor(Widget *widget, int scheme, int colornum, const char *colorname)
{
	XColor color;

	if (scheme >= SELECT_LAST || colornum >= COLOR_LAST || colorname == NULL)
		return;
	if (!XParseColor(widget->display, widget->colormap, colorname, &color)) {
		warnx("%s: unknown color name", colorname);
		return;
	}
	widget->colors[scheme][colornum].chans = (XRenderColor){
		.red   = FLAG(color.flags, DoRed)   ? color.red   : 0x0000,
		.green = FLAG(color.flags, DoGreen) ? color.green : 0x0000,
		.blue  = FLAG(color.flags, DoBlue)  ? color.blue  : 0x0000,
		.alpha = 0xFFFF,
	};
	if (widget->colors[scheme][colornum].pict == None) {
		/*
		 * The pictures of the colours are created when the theme is set,
		 * which paints them from the channels we just stored; there is
		 * nothing to paint over until they exist.
		 */
		return;
	}
	XRenderFillRectangle(
		widget->display,
		PictOpSrc,
		widget->colors[scheme][colornum].pict,
		&widget->colors[scheme][colornum].chans,
		0, 0, 1, 1
	);
}

static void
setopacity(Widget *widget, const char *value)
{
	char *endp;
	double d;

	if (value == NULL)
		return;
	d = strtod(value, &endp);
	if (endp == value || *endp != '\0' || d < 0.0 || d > 1.0) {
		warnx("%s: invalid opacity value", value);
		return;
	}
	widget->opacity = d * 0xFFFF;
}

static char *
getresource(XrmDatabase xdb, XrmClass appclass, XrmName appname, XrmClass resclass, XrmName resname)
{
	XrmQuark name[] = { appname, resname, NULLQUARK };
	XrmQuark class[] = { appclass, resclass, NULLQUARK };
	XrmRepresentation tmp;
	XrmValue xval;

	if (XrmQGetResource(xdb, name, class, &tmp, &xval))
		return xval.addr;
	return NULL;
}

static XrmDatabase
loadxdb(Widget *widget, const char *str)
{
	XrmDatabase xdb, tmp;
	int i;

	/*
	 * A display need not have a resource database at all; the string we were
	 * handed and the resources given in the command line or in the environment
	 * are then all we have.
	 */
	xdb = str != NULL ? XrmGetStringDatabase(str) : NULL;
	for (i = 0; widget->cliresources[i] != NULL; i++) {
		tmp = XrmGetStringDatabase(widget->cliresources[i]);
		if (tmp == NULL)
			continue;
		if (xdb == NULL)
			xdb = tmp;
		else
			XrmMergeDatabases(tmp, &xdb);
	}
	return xdb;
}

/*
 * Resolution of the screen, in dots per inch.
 *
 * What the user asked for takes precedence; then the setting of the Xft
 * library, which is what the rest of this desktop is sized with; and
 * finally the physical size of the screen, which the server guesses from
 * the monitor and is often a lie, but is better than assuming that every
 * screen is a 96 dots per inch CRT of last century.
 */
static int
getdpi(Widget *widget, XrmDatabase xdb)
{
	char *repr;
	XrmValue value;
	char *endp;
	long dpi, best;
	int i, px, mm;

	if (widget->userdpi > 0)
		return widget->userdpi;
	if (xdb != NULL
	    && XrmGetResource(xdb, "Xft.dpi", "Xft.Dpi", &repr, &value)
	    && value.addr != NULL) {
		dpi = strtol(value.addr, &endp, 10);
		if (endp != value.addr && dpi > 0)
			return min(dpi, MAXIMUM_DPI);
	}
	best = 0;
	for (i = 0; i < 2; i++) {
		px = i ? DisplayHeight(widget->display, widget->screen)
		       : DisplayWidth(widget->display, widget->screen);
		mm = i ? DisplayHeightMM(widget->display, widget->screen)
		       : DisplayWidthMM(widget->display, widget->screen);
		if (mm <= 0)
			continue;
		/* there are 25.4 millimeters in an inch */
		dpi = ((long)px * 254 + mm * 5) / ((long)mm * 10);
		if (best == 0 || dpi < best)
			best = dpi;
	}
	if (best < MINIMUM_DPI)
		best = MINIMUM_DPI;
	return min(best, MAXIMUM_DPI);
}

/*
 * Sizes of everything we draw.
 *
 * The interface is designed for a screen of DESIGN_DPI dots per inch and
 * icons of DESIGN_ICON pixels, and is drawn at UI_SCALE of that design; the
 * size of an icon is the only knob, for every other size is a fraction of it.
 * Ask the X Resources for it (XFiles.dpi or XFiles.iconSize) to draw the
 * interface bigger or smaller than the screen asks for.
 */
static void
setscale(Widget *widget)
{
	long size;

	size = widget->usericonsize;
	if (size <= 0)
		size = (long)(widget->dpi * DESIGN_ICON * UI_SCALE / DESIGN_DPI);
	widget->iconsize = max(size, (int)(DESIGN_ICON * UI_SCALE / 2));
	widget->itemw = widget->iconsize * DESIGN_ITEM / DESIGN_ICON;
	widget->margin = widget->iconsize * DESIGN_MARGIN / DESIGN_ICON;
	widget->iconmargin = widget->iconsize / 2;
	widget->labelwidth = widget->itemw
	                     - 2 * (widget->iconsize * DESIGN_LABELPAD / DESIGN_ICON);
	widget->linewidth = max(widget->iconsize / DESIGN_ICON, 1);
	widget->scrollersize = widget->iconsize * DESIGN_SCROLLER / DESIGN_ICON;
	widget->handlemaxsize = max(
		widget->scrollersize - widget->iconsize * DESIGN_HANDLE / DESIGN_ICON,
		1
	);
	widget->scrollstep = widget->scrollersize;
	/*
	 * How far the pointer has to move from where it was pressed before a
	 * click becomes a drag; a touchpad moves the pointer a few pixels
	 * while tapping, so this is deliberately generous.
	 */
	widget->dragthreshold = max(widget->iconsize / 4, 8);
}

/*
 * Colour of one of the families of the icon set.
 *
 * The icons are monochromatic and rasterised from their SVG documents, so
 * changing the colour of a family means drawing them again.
 */
static void
settint(Widget *widget, int family, const char *colorname)
{
	XColor color;

	if (family >= TINT_LAST || colorname == NULL)
		return;
	if (!XParseColor(widget->display, widget->colormap, colorname, &color)) {
		warnx("%s: unknown color name", colorname);
		return;
	}
	widget->tints[family] = (XRenderColor){
		.red   = FLAG(color.flags, DoRed)   ? color.red   : 0x0000,
		.green = FLAG(color.flags, DoGreen) ? color.green : 0x0000,
		.blue  = FLAG(color.flags, DoBlue)  ? color.blue  : 0x0000,
		.alpha = 0xFFFF,
	};
}

/*
 * Colour an icon is drawn in: the one the resources gave that icon, or else
 * the colour of the family it belongs to.
 */
static XRenderColor *
iconcolor(Widget *widget, size_t index)
{
	if (widget->iconcolors != NULL && widget->iconcolors[index].alpha != 0)
		return &widget->iconcolors[index];
	return &widget->tints[icon_types[index].tint];
}

/*
 * Colour one icon of the set is drawn in, named as the icons are named in the
 * resources (see the ICONS section of xfiles(1)).  An icon whose name is not
 * known, or whose colour cannot be read, keeps the colour of its family.
 */
static void
seticoncolor(Widget *widget, const char *name, const char *colorname)
{
	XColor color;
	size_t i;

	if (widget->iconcolors == NULL) {
		widget->iconcolors = calloc(nicon_types, sizeof(*widget->iconcolors));
		if (widget->iconcolors == NULL) {
			warn("calloc");
			return;
		}
	}
	for (i = 0; i < nicon_types; i++) {
		if (strcasecmp(icon_types[i].name, name) != 0)
			continue;
		if (!XParseColor(widget->display, widget->colormap, colorname, &color)) {
			warnx("%s: unknown color name", colorname);
			return;
		}
		widget->iconcolors[i] = (XRenderColor){
			.red   = FLAG(color.flags, DoRed)   ? color.red   : 0x0000,
			.green = FLAG(color.flags, DoGreen) ? color.green : 0x0000,
			.blue  = FLAG(color.flags, DoBlue)  ? color.blue  : 0x0000,
			.alpha = 0xFFFF,
		};
		return;
	}
	warnx("%s: unknown icon name", name);
}

/*
 * Colours the icons are drawn in, as the resources give them: pairs of the
 * name of an icon and of the colour it is drawn in, separated from each other
 * by commas or by spaces.
 */
static void
seticoncolors(Widget *widget, const char *value)
{
	char *buf, *s, *end, *sep;
	char saved;

	if ((buf = strdup(value)) == NULL) {
		warn("strdup");
		return;
	}
	for (s = buf; *s != '\0'; s = end) {
		while (*s == ',' || isspace((unsigned char)*s))
			s++;
		if (*s == '\0')
			break;
		end = s + strcspn(s, ", \t\n");
		saved = *end;
		*end = '\0';
		if ((sep = strchr(s, '=')) != NULL) {
			*sep = '\0';
			seticoncolor(widget, s, sep + 1);
		}
		*end = saved;
	}
	free(buf);
}

static void
freeicon(Widget *widget, int index)
{
	if (widget->icons == NULL)
		return;
	if (widget->icons[index].pict != None) {
		XRenderFreePicture(widget->display, widget->icons[index].pict);
		widget->icons[index].pict = None;
	}
	if (widget->icons[index].pix != None) {
		XFreePixmap(widget->display, widget->icons[index].pix);
		widget->icons[index].pix = None;
	}
	if (widget->icons[index].mask != None) {
		XFreePixmap(widget->display, widget->icons[index].mask);
		widget->icons[index].mask = None;
	}
}

/*
 * Upload the shape of an icon to the X server.
 *
 * We need it to give the shape of the icon to the windows that show it
 * while dragging, and to draw the icon over a screen that has no
 * transparency.
 *
 * The bitmap is handed over by hand, because XCreateBitmapFromData reads
 * our lines with a width of its own choosing, which shifts every line of
 * the shape by a few pixels; and because the server keeps the opposite of
 * the bits it is sent, we set the bits of the pixels that are not part of
 * the icon.
 */
static Pixmap
iconmask(Widget *widget, struct Image *image)
{
	Display *display = widget->display;
	int size = image->size;
	/* a line of a bitmap is padded to four bytes, least significant bit first */
	int stride = ((size + 7) / 8 + 3) & ~3;
	char *bits;
	Pixmap mask = None;
	XImage *img;
	GC gc = None;
	int x, y;

	if ((bits = calloc(stride, size)) == NULL) {
		warn("calloc");
		return None;
	}
	for (y = 0; y < size; y++) {
		for (x = 0; x < size; x++) {
			/* halfway through the coverage is enough to be drawn */
			if (image->alpha[y * size + x] < 0x80)
				bits[y * stride + x / 8] |= 1 << (x % 8);
		}
	}
	/* the image takes the bits over and gives them back when it is destroyed */
	if ((img = XCreateImage(display, NULL, 1, XYBitmap, 0, bits, size, size, 32, stride)) == NULL) {
		warnx("could not draw shape of icon");
		free(bits);
		return None;
	}
	img->bitmap_bit_order = img->byte_order = LSBFirst;
	img->bitmap_unit = img->bitmap_pad = 32;
	if ((mask = XCreatePixmap(display, widget->window, size, size, 1)) == None ||
	    (gc = XCreateGC(display, mask, 0, NULL)) == None) {
		warnx("could not upload shape of icon");
		XDestroyImage(img);
		goto failed;
	}
	/* Xlib never says whether it sent the bits or not */
	(void)XPutImage(display, mask, gc, img, 0, 0, 0, 0, size, size);
	XFreeGC(display, gc);
	XDestroyImage(img);
	return mask;
failed:
	if (gc != None)
		XFreeGC(display, gc);
	if (mask != None)
		XFreePixmap(display, mask);
	return None;
}

/*
 * Upload an icon to the X server.
 *
 * Screens with a depth of 32 bits get the icon with its transparency and
 * its halo, which is drawn over the background of the interface; the
 * others get a rectangle of the colour of its family, clipped to the shape
 * of the icon.
 */
static int
uploadicon(Widget *widget, int index, struct Image *image, XRenderColor *color)
{
	Display *display = widget->display;
	int size = image->size;
	XImage *img;
	XColor fill = {
		.flags = DoRed | DoGreen | DoBlue,
		.red = color->red,
		.green = color->green,
		.blue = color->blue,
	};
	GC gc;
	int retval = RETURN_FAILURE;

	widget->icons[index].pix = XCreatePixmap(
		display, widget->window,
		size, size, widget->depth
	);
	if (widget->icons[index].pix == None)
		goto done;
	if (widget->depth >= 32) {
		/*
		 * XCreateImage takes ownership of the pixels of the image,
		 * which are given back to us when the XImage is destroyed.
		 */
		img = XCreateImage(
			display, widget->visual, 32, ZPixmap, 0,
			(char *)image->argb, size, size, 32, 0
		);
		if (img == NULL) {
			warnx("%s: could not allocate XImage", icon_types[index].name);
			goto done;
		}
		image->argb = NULL;
		XPutImage(
			display, widget->icons[index].pix, widget->gc,
			img, 0, 0, 0, 0, size, size
		);
		XDestroyImage(img);
		widget->icons[index].pict = XRenderCreatePicture(
			display, widget->icons[index].pix, widget->format, 0, NULL
		);
		if (widget->icons[index].pict == None)
			goto done;
	} else {
		if (!XAllocColor(display, widget->colormap, &fill)) {
			warnx("%s: could not allocate color", icon_types[index].name);
			goto done;
		}
		gc = XCreateGC(display, widget->icons[index].pix, 0, NULL);
		if (gc == NULL)
			goto done;
		XSetForeground(display, gc, fill.pixel);
		XFillRectangle(display, widget->icons[index].pix, gc, 0, 0, size, size);
		XFreeGC(display, gc);
		/*
		 * The cell we were given for the colour is ours to give back;
		 * were we to keep it, drawing the icons again and again would
		 * fill the colormap with colours we no longer use.
		 */
		(void)XFreeColors(display, widget->colormap, &fill.pixel, 1, 0);
	}
	retval = RETURN_SUCCESS;
done:
	if (retval == RETURN_FAILURE)
		freeicon(widget, index);
	return retval;
}

/*
 * Draw the icon set, at the size and with the colours of the interface.
 *
 * The icons are shipped as SVG documents, which are scalable, so that the
 * interface looks as sharp on a screen of a phone as on a projector; and
 * are tinted with a single colour each, with a halo of the same colour, so
 * that they glow over the dark background of the interface.
 */
static int
loadicons(Widget *widget)
{
	struct Image image;
	struct Tint tint;
	XRenderColor *color;
	int i, retval;

	if (widget->icons == NULL) {
		if ((widget->icons = calloc(nicon_types, sizeof(*widget->icons))) == NULL) {
			warn("calloc");
			return RETURN_FAILURE;
		}
		widget->nicons = nicon_types;
	}
	retval = RETURN_SUCCESS;
	for (i = 0; i < widget->nicons; i++) {
		freeicon(widget, i);
		color = iconcolor(widget, i);
		tint = (struct Tint){
			.red   = color->red >> 8,
			.green = color->green >> 8,
			.blue  = color->blue >> 8,
		};
		if (rendericon(&image, icon_types[i].svg, widget->iconsize, tint, True) == -1) {
			warnx("%s: could not draw icon", icon_types[i].name);
			retval = RETURN_FAILURE;
			continue;
		}
		widget->icons[i].mask = iconmask(widget, &image);
		if (uploadicon(widget, i, &image, color) == RETURN_FAILURE)
			retval = RETURN_FAILURE;
		freeimage(&image);
	}
	setwminicon(widget);
	return retval;
}

/*
 * Icon of the window, for the window manager to draw in its title bar and
 * in its task bar; it is the icon of a directory, drawn at each of the
 * sizes window managers are known to ask for.
 */
static void
setwminicon(Widget *widget)
{
	static int const sizes[] = { 16, 32, 48, 64 };
	struct Image image;
	struct Tint tint;
	unsigned long *data, *icons, *tmp;
	size_t n = 0;          /* number of words of the property */
	size_t capacity = 0;   /* number of words we have room for */
	size_t i, npix;

	tint = (struct Tint){
		.red   = widget->tints[TINT_DIR].red >> 8,
		.green = widget->tints[TINT_DIR].green >> 8,
		.blue  = widget->tints[TINT_DIR].blue >> 8,
	};
	icons = NULL;
	for (i = 0; i < LEN(sizes); i++) {
		if (rendericon(&image, icon_types[icon_for_dir].svg, sizes[i], tint, False) == -1)
			continue;
		/* the pixels of the image are consumed by this call */
		data = imagetowinicon(&image);
		if (data == NULL) {
			freeimage(&image);
			continue;
		}
		npix = (size_t)sizes[i] * sizes[i];
		if (n + 2 + npix > capacity) {
			capacity = n + 2 + npix;
			tmp = realloc(icons, capacity * sizeof(*icons));
			if (tmp == NULL) {
				warn("realloc");
				free(data);
				break;
			}
			icons = tmp;
		}
		icons[n++] = sizes[i];
		icons[n++] = sizes[i];
		memcpy(icons + n, data, npix * sizeof(*data));
		n += npix;
		free(data);
	}
	if (n > 0) {
		(void)XChangeProperty(
			widget->display,
			widget->window,
			atoms[_NET_WM_ICON],
			XA_CARDINAL,
			32,
			PropModeReplace,
			(unsigned char *)icons,
			(int)n
		);
	}
	free(icons);
}

static void
drawstatusbar(Widget *widget)
{
	size_t statuslen, scrolllen;
	int countwid, statuswid, scrollwid, rightwid;
	char const *status;
	char countstr[64];    /* enough for writing number of files */
	char scrollstr[8];    /* enough for writing the percentage */
	int scrollpct, nsel, i;

	if (!widget->status_enable)
		return;

	etlock(&widget->lock);
	widget->redraw = True;

	/* clear previous content */
	XRenderFillRectangle(
		widget->display,
		PictOpClear,
		widget->layers[LAYER_STATUSBAR].pict,
		&(XRenderColor){ 0 },
		0, 0, widget->winw, STATUSBAR_HEIGHT(widget)
	);

	/* draw item counter */
	nsel = 0;
	for (i = 1; widget->issel != NULL && i < widget->nitems; i++)
		if (widget->issel[i] != NULL)
			nsel++;
	if (nsel > 0) {
		(void)snprintf(
			countstr,
			LEN(countstr),
			"[%d/%d \xC2\xB7 %d selected]",
			widget->highlight > 0 ? widget->highlight : 0,
			widget->nitems - 1,
			nsel
		);
	} else {
		(void)snprintf(
			countstr,
			LEN(countstr),
			"[%d/%d]",
			widget->highlight > 0 ? widget->highlight : 0,
			widget->nitems - 1      /* -1 because the first item ".." is not counted */
		);
	}
	countwid = ctrlfnt_draw(
		widget->fontset,
		widget->layers[LAYER_STATUSBAR].pict,
		widget->colors[SELECT_NOT][COLOR_FG].pict,
		(XRectangle){
			.x = STATUSBAR_MARGIN(widget),
			.y = STATUSBAR_MARGIN(widget),
			.width = widget->w,
			.height = widget->fonth,
		},
		countstr,
		strlen(countstr)
	);
	countwid += STATUSBAR_MARGIN(widget);

	/* draw name of highlighted item */
	if (widget->highlight > 0) {
		ctrlfnt_draw(
			widget->fontset,
			widget->layers[LAYER_STATUSBAR].pict,
			widget->colors[SELECT_NOT][COLOR_FG].pict,
			(XRectangle){
				.x = STATUSBAR_MARGIN(widget) + countwid,
				.y = STATUSBAR_MARGIN(widget),
				.width = widget->w,
				.height = widget->fonth,
			},
			widget->items[widget->highlight].name,
			strlen(widget->items[widget->highlight].name)
		);
	}

	/* get percentage */
	scrollpct = 100 * ((double)(widget->row + 1) / widget->nscreens);
	scrollpct = min(scrollpct, 100);
	(void)snprintf(scrollstr, LEN(scrollstr), "[%d%%]", scrollpct);
	scrolllen = strlen(scrollstr);
	scrollwid = ctrlfnt_width(widget->fontset, scrollstr, scrolllen);
	rightwid = STATUSBAR_MARGIN(widget) * 2 + scrollwid;

	/* get metadata */
	if (widget->highlight > 0) {
		status = getitemstatus(widget, widget->highlight);
		statuslen = strlen(status);
		statuswid = ctrlfnt_width(widget->fontset, status, statuslen);
		rightwid += STATUSBAR_MARGIN(widget) + statuswid;
	}

	/* clear content below right side of statusbar */
	XRenderFillRectangle(
		widget->display,
		PictOpClear,
		widget->layers[LAYER_STATUSBAR].pict,
		&(XRenderColor){ 0 },
		widget->winw - rightwid, 0,
		rightwid,
		STATUSBAR_HEIGHT(widget)
	);

	/* draw percentage */
	ctrlfnt_draw(
		widget->fontset,
		widget->layers[LAYER_STATUSBAR].pict,
		widget->colors[SELECT_NOT][COLOR_FG].pict,
		(XRectangle){
			.x = widget->winw - scrollwid - STATUSBAR_MARGIN(widget),
			.y = STATUSBAR_MARGIN(widget),
			.width = scrollwid,
			.height = widget->fonth,
		},
		scrollstr,
		scrolllen
	);

	/* draw metadata for highlighted item */
	if (widget->highlight > 0) {
		ctrlfnt_draw(
			widget->fontset,
			widget->layers[LAYER_STATUSBAR].pict,
			widget->colors[SELECT_NOT][COLOR_FG].pict,
			(XRectangle){
				.x = widget->winw - rightwid + STATUSBAR_MARGIN(widget),
				.y = STATUSBAR_MARGIN(widget),
				.width = statuswid,
				.height = widget->fonth,
			},
			status,
			statuslen
		);
	}

	etunlock(&widget->lock);
}

/*
 * Load the X Resources of the interface.
 *
 * Returns whether the size of anything changed, that is, whether what we
 * have already drawn has to be drawn again.
 */
static Bool
loadresources(Widget *widget, const char *str)
{
	XrmDatabase xdb;
	char *value;
	enum Resource resource;
	char *endp;
	double d;
	int dpi, iconsize;
	Bool rescale = False;
	XRenderColor oldtints[TINT_LAST];
	XRenderColor *oldiconcolors = NULL;

	/*
	 * The icons are drawn again only when their colours change: a merge of
	 * the resources of some other program changes the database as much as
	 * a merge of ours does, and drawing every icon again for it would have
	 * the fonts and the icons thrown away and made again for nothing.
	 */
	memcpy(oldtints, widget->tints, sizeof(oldtints));
	if (widget->iconcolors != NULL &&
	    (oldiconcolors = malloc(nicon_types * sizeof(*oldiconcolors))) != NULL)
		memcpy(oldiconcolors, widget->iconcolors, nicon_types * sizeof(*oldiconcolors));
	xdb = loadxdb(widget, str);
	for (resource = 0; xdb != NULL && resource < NRESOURCES; resource++) {
		value = getresource(
			xdb,
			widget->application.class,
			widget->application.name,
			widget->resources[resource].class,
			widget->resources[resource].name
		);
		if (value == NULL)
			continue;
		switch (resource) {
		case FACE_NAME:
			if (widget->facename == NULL
			    || strcmp(widget->facename, value) != 0) {
				free((char *) widget->facename);
				widget->facename = estrdup(value);
				rescale = True;
			}
			break;
		case FACE_SIZE:
			d = strtod(value, &endp);
			if (value[0] != '\0' && *endp == '\0' && d > 0.0 && d <= 100.0
			    && d != widget->facesize) {
				widget->facesize = d;
				rescale = True;
			}
			break;
		case LABEL_SIZE:
			d = strtod(value, &endp);
			if (value[0] != '\0' && *endp == '\0' && d > 0.0 && d <= 100.0
			    && d != widget->labelsize) {
				widget->labelsize = d;
				rescale = True;
			}
			break;
		case DPI:
			d = strtol(value, &endp, 10);
			if (value[0] != '\0' && *endp == '\0' && d > 0.0
			    && (int)d != widget->userdpi) {
				widget->userdpi = d;
				rescale = True;
			}
			break;
		case ICON_SIZE:
			d = strtol(value, &endp, 10);
			if (value[0] != '\0' && *endp == '\0' && d > 0.0
			    && (int)d != widget->usericonsize) {
				widget->usericonsize = d;
				rescale = True;
			}
			break;
		case NORMAL_BG:
			setcolor(widget, SELECT_NOT, COLOR_BG, value);
			break;
		case NORMAL_FG:
			setcolor(widget, SELECT_NOT, COLOR_FG, value);
			break;
		case SELECT_BG:
			setcolor(widget, SELECT_YES, COLOR_BG, value);
			break;
		case SELECT_FG:
			setcolor(widget, SELECT_YES, COLOR_FG, value);
			break;
		case ACCENT:
			setcolor(widget, SELECT_NOT, COLOR_ACCENT, value);
			break;
		case ICONCOLOR:
			settint(widget, TINT_ICON, value);
			break;
		case ICONCOLORS:
			seticoncolors(widget, value);
			break;
		case DIRCOLOR:
			settint(widget, TINT_DIR, value);
			break;
		case EXECCOLOR:
			settint(widget, TINT_EXEC, value);
			break;
		case MEDIACOLOR:
			settint(widget, TINT_MEDIA, value);
			break;
		case SCIENCECOLOR:
			settint(widget, TINT_SCIENCE, value);
			break;
		case ALERTCOLOR:
			settint(widget, TINT_ALERT, value);
			break;
		case OPACITY:
			setopacity(widget, value);
			break;
		case STATUSBAR:
		case BARSTATUS:
			widget->status_enable =  strcasecmp(value, "on") == 0
			                     || strcasecmp(value, "true") == 0
			                     || strcmp(value, "1") == 0;
			break;
		case SPATIAL:
			widget->spatial_browse = strcasecmp(value, "off") != 0
			                      && strcasecmp(value, "false") != 0
			                      && strcmp(value, "0") != 0;
			break;
		case SPRINGDELAY:
			d = strtol(value, &endp, 10);
			if (value[0] != '\0' && *endp == '\0' && d >= 0.0 && d <= 60000.0)
				widget->springdelay = (int)d;
			break;
		case SPRINGKEEP:
			widget->springkeep = strcasecmp(value, "off") != 0
			                  && strcasecmp(value, "false") != 0
			                  && strcmp(value, "0") != 0;
			break;
		default:
			break;
		}
	}
	if (memcmp(oldtints, widget->tints, sizeof(oldtints)) != 0)
		rescale = True;
	if (widget->iconcolors != NULL && (oldiconcolors == NULL ||
	    memcmp(oldiconcolors, widget->iconcolors,
	           nicon_types * sizeof(*oldiconcolors)) != 0))
		rescale = True;
	free(oldiconcolors);
	dpi = widget->dpi;
	iconsize = widget->iconsize;
	widget->dpi = getdpi(widget, xdb);
	setscale(widget);
	if (dpi != widget->dpi || iconsize != widget->iconsize)
		rescale = True;
	if (xdb != NULL)
		XrmDestroyDatabase(xdb);
	return rescale;
}

static void
embed_resize(Widget *widget)
{
	if (widget->child == None)
		return;
	XMoveResizeWindow(
		widget->display,
		widget->child,
		0, 0,
		widget->winw,
		widget->winh
	);
	XSendEvent(
		widget->display, widget->child, False, StructureNotifyMask,
		&(XEvent){ .xconfigure = {
			.type = ConfigureNotify,
			.display = widget->display,
			.event = widget->child,
			.window = widget->child,
			.x = 0,
			.y = 0,
			.width = widget->winw,
			.height = widget->winh,
			.border_width = 0,
			.above = None,
			.override_redirect = False,
		}}
	);
	XSync(widget->display, False);
}

static int
calcsize(Widget *widget, int w, int h)
{
	int ncols, nrows, ret;
	int nrows_in_window;
	int nrows_in_dir;
	double d;

	ret = False;
	if (widget->winw == w && widget->winh == h)
		return False;
	widget->redraw = True;
	etlock(&widget->lock);
	ncols = widget->ncols;
	nrows = widget->nrows;
	if (w > 0 && h > 0) {
		widget->winw = w;
		widget->winh = h;
		widget->ydiff = 0;
	}
	if (widget->status_enable)
		widget->h = max(widget->winh - STATUSBAR_HEIGHT(widget), widget->itemh);
	else
		widget->h = widget->winh;
	widget->w = widget->winw;
	nrows_in_window = widget->h / widget->itemh;
	widget->ncols = max(widget->w / widget->itemw, 1);
	widget->nrows = max(nrows_in_window + (widget->h % widget->itemh ? 2 : 1), 1);
	nrows_in_dir = widget->nitems / widget->ncols;
	nrows_in_dir += widget->nitems % widget->ncols != 0;    /* extra unfilled row */
	widget->x0 = max((widget->w - widget->ncols * widget->itemw) / 2, 0);
	widget->nscreens = nrows_in_dir - nrows_in_window + 1;
	widget->nscreens = max(widget->nscreens, 1);
	d = (double)widget->nscreens / SCROLLER_MIN;
	d = (d < 1.0 ? 1.0 : d);
	widget->handlew = max(widget->scrollersize / d - 2, 1);
	widget->handlew = min(widget->handlew, widget->handlemaxsize);
	if (widget->handlew == widget->handlemaxsize && nrows_in_dir > nrows_in_window)
		widget->handlew = widget->handlemaxsize - 1;
	if (ncols != widget->ncols || nrows != widget->nrows) {
		widget->pixw = widget->ncols * widget->itemw;
		widget->pixh = widget->nrows * widget->itemh;
		resetlayer(widget, LAYER_ICONS, widget->pixw, widget->pixh);
		resetlayer(widget, LAYER_SELALPHA, widget->pixw, widget->pixh);
		ret = True;
	}
	resetlayer(widget, LAYER_RECTALPHA, widget->w, widget->h);
	resetlayer(widget, LAYER_STATUSBAR, widget->winw, STATUSBAR_HEIGHT(widget));
	resetlayer(widget, LAYER_CANVAS, widget->winw, widget->winh);
	embed_resize(widget);
	etunlock(&widget->lock);
	return ret;
}

static int
isbreakable(char c)
{
	return c == '.' || c == '-' || c == '_';
}

static void
drawtext(Widget *widget, Picture color, int x, const char *text, int len)
{
	ctrlfnt_draw(
		widget->labelfontset,
		widget->namepict,
		color,
		(XRectangle){
			.x = x,
			.y = 0,
			.width = widget->labelwidth,
			.height = widget->labelh,
		},
		text,
		len
	);
}

static void
drawname(Widget *widget, Picture color, int x, const char *text, int len)
{
	XRenderFillRectangle(
		widget->display,
		PictOpClear,
		widget->namepict,
		&(XRenderColor){ 0 },
		0, 0, widget->labelwidth, widget->labelh
	);
	drawtext(widget, color, x, text, len);
}

/*
 * Index, in bytes, of the first character after the one at `n` of `text`.
 * The bytes that continue a character of more than one byte all start with
 * the bits 10, so that the beginning of a character is easy to tell.
 */
static int
nextchar(const char *text, int len, int n)
{
	do
		n++;
	while (n < len && ((unsigned char)text[n] & 0xC0) == 0x80);
	return n;
}

/*
 * Length, in bytes, of the beginning of `text` that is no wider than
 * `width` pixels.  The name is never cut in the middle of a character, for
 * half a character is not a letter but garbage.
 */
static int
fitwidth(Widget *widget, const char *text, int len, int width)
{
	int n = 0, m;

	if (width <= 0)
		return 0;
	if (ctrlfnt_width(widget->labelfontset, text, len) <= width)
		return len;
	for (m = nextchar(text, len, 0); m <= len; m = nextchar(text, len, m)) {
		if (ctrlfnt_width(widget->labelfontset, text, m) > width)
			break;
		n = m;
	}
	return n;
}

/*
 * Where a name is cut into lines.
 *
 * A name is broken on the characters it can be broken on without hurting
 * the eye -- see isbreakable() -- and what does not fit in the last line is
 * left to the ellipsis.  Returns the number of lines, having stored in
 * `offs` where each of them begins in the name, and where the last one
 * ends.
 */
static int
splitlabel(Widget *widget, const char *text, int offs[], int maxlines)
{
	int n = 1;
	int start = 0, len;

	offs[0] = 0;
	for (;;) {
		while (isspace(text[start]))
			start++;
		/* either the name is over, or we ran out of lines */
		if (text[start] == '\0' || n >= maxlines)
			break;
		if (ctrlfnt_width(widget->labelfontset, text + start, strlen(text + start))
		    <= widget->labelwidth)
			break;
		/*
		 * Take as many chunks of the name as fit in a line; a chunk is
		 * a run of spaces, a run of breakable characters, or a word.
		 */
		len = 0;
		for (;;) {
			int next = len;
			while (isspace(text[start + next]))
				next++;
			while (isbreakable(text[start + next]))
				next++;
			while (text[start + next] != '\0'
			       && !isspace(text[start + next])
			       && !isbreakable(text[start + next]))
				next++;
			if (next == len)
				break;
			if (ctrlfnt_width(widget->fontset, text + start, next)
			    > widget->labelwidth)
				break;
			len = next;
			if (text[start + len] == '\0')
				break;
		}
		if (len == 0) {
			/* a single word is wider than a line: cut it anywhere */
			len = fitwidth(
				widget,
				text + start,
				strlen(text + start),
				widget->labelwidth
			);
			if (len == 0)
				break;
		}
		start += len;
		offs[n++] = start;
	}
	offs[n] = strlen(text);
	return n;
}

static void
setrow(Widget *widget, int row)
{
	etlock(&widget->lock);
	widget->row = row;
	etunlock(&widget->lock);
}

static struct Icon *
geticon(Widget *widget, int index)
{
	return &widget->icons[widget->items[index].icon];
}

static void
drawicon(Widget *widget, int index, int x, int y)
{
	struct Icon *icon;
	int size = widget->iconsize;
	int xorigin;

	icon = geticon(widget, index);
	if (widget->thumbs != NULL && widget->thumbs[index] != NULL) {
		/* draw thumbnail */
		XPutImage(
			widget->display,
			widget->layers[LAYER_ICONS].pix,
			widget->gc,
			widget->thumbs[index]->img,
			0, 0,
			x + (widget->itemw - widget->thumbs[index]->w) / 2,
			y + (size - widget->thumbs[index]->h) / 2,
			widget->thumbs[index]->w,
			widget->thumbs[index]->h
		);
	} else if (icon->pict != None) {
		/*
		 * A screen that has transparency draws the icon as it was
		 * drawn, with its halo; we have a picture of it for that.
		 */
		XRenderComposite(
			widget->display,
			PictOpOver,
			icon->pict,
			None,
			widget->layers[LAYER_ICONS].pict,
			0, 0,
			0, 0,
			x + (widget->itemw - size) / 2,
			y,
			size, size
		);
	} else {
		/* draw icon */
		xorigin = x + (widget->itemw - size) / 2;
		XChangeGC(
			widget->display,
			widget->gc,
			GCClipXOrigin | GCClipYOrigin | GCClipMask,
			&(XGCValues){
				.clip_x_origin = xorigin,
				.clip_y_origin = y,
				.clip_mask = icon->mask,
			}
		);
		XCopyArea(
			widget->display,
			icon->pix, widget->layers[LAYER_ICONS].pix,
			widget->gc,
			0, 0,
			size, size,
			xorigin,
			y
		);
		XChangeGC(
			widget->display,
			widget->gc,
			GCClipMask,
			&(XGCValues){ .clip_mask = None }
		);
	}
}


/*
 * Draw the name of an item under its icon.
 *
 * A name is broken into as many lines as fit under an item, and each line
 * that is still too long is cut with an ellipsis that leaves room for the
 * extension of the name, for a name that says nothing but ".." is of no
 * more use than no name at all.
 */
static void
drawlabel(Widget *widget, int index, int x, int y)
{
	int offs[NLINES + 1];
	Picture color;
	int sel, n, i;
	int width;
	int begin, len;
	int x0, w, maxw;
	int prefix, prefixw;
	int extlen, extw;
	char *text, *extension;

	sel = (widget->issel != NULL && widget->issel[index]) ? SELECT_YES : SELECT_NOT;
	color = widget->colors[sel][COLOR_FG].pict;
	text = widget->items[index].name;
	width = widget->labelwidth;

	n = splitlabel(widget, text, offs, NLINES);
	widget->nlines[index] = n;
	widget->linelen[index] = 0;
	maxw = 0;
	for (i = 0; i < n; i++) {
		begin = offs[i];
		len = offs[i + 1] - begin;
		w = ctrlfnt_width(widget->labelfontset, text + begin, len);
		if (w > width) {
			/* leave room for the extension, which is what matters */
			extlen = extw = 0;
			extension = strrchr(text + begin, '.');
			if (extension != NULL && extension > text + begin
			    && extension[1] != '\0') {
				extlen = strlen(extension);
				extw = ctrlfnt_width(widget->labelfontset, extension, extlen);
				if (extw >= width - widget->ellipsisw)
					extlen = extw = 0;
			}
			prefix = fitwidth(
				widget,
				text + begin,
				len,
				width - widget->ellipsisw - extw
			);
			prefixw = ctrlfnt_width(widget->labelfontset, text + begin, prefix);
			x0 = max((width - (prefixw + widget->ellipsisw + extw)) / 2, 0);
			drawname(widget, color, x0, text + begin, prefix);
			drawtext(widget, color, x0 + prefixw, ELLIPSIS, strlen(ELLIPSIS));
			if (extlen > 0) {
				drawtext(
					widget,
					color,
					x0 + prefixw + widget->ellipsisw,
					extension,
					extlen
				);
			}
			w = prefixw + widget->ellipsisw + extw;
		} else {
			x0 = max((width - w) / 2, 0);
			drawname(widget, color, x0, text + begin, len);
		}
		maxw = max(maxw, w);
		widget->linelen[index] = max(widget->linelen[index], w);
		XCopyArea(
			widget->display,
			widget->namepix, widget->layers[LAYER_ICONS].pix,
			widget->gc,
			0, 0,
			width, widget->labelh,
			x + widget->itemw / 2 - width / 2,
			y + widget->itemh - (NLINES - i + 0.5) * widget->labelh
		);
	}
	if (index == widget->highlight) {
		/* underline the item the keyboard is moving over */
		XRenderFillRectangle(
			widget->display,
			PictOpOver,
			widget->layers[LAYER_ICONS].pict,
			&widget->colors[SELECT_NOT][COLOR_ACCENT].chans,
			x + widget->itemw / 2 - maxw / 2.0 - 1,
			y + widget->itemh
			  - (NLINES - n + 0.5) * widget->labelh
			  - widget->linewidth / 2.0,
			maxw + 2,
			widget->linewidth
		);
	}
	if (widget->issel != NULL && widget->issel[index]) {
		/*
		 * Paint the colour of the scheme behind the label, from the top
		 * of its first line down over all of its lines; the lines of the
		 * label start at (NLINES + 0.5) font heights above the bottom of
		 * the item.
		 */
		XRenderFillRectangle(
			widget->display,
			PictOpOverReverse,
			widget->layers[LAYER_ICONS].pict,
			&widget->colors[sel][COLOR_BG].chans,
			x + widget->itemw / 2 - maxw / 2.0 - 1,
			y + widget->itemh - (NLINES + 0.5) * widget->labelh - 1,
			maxw + 2,
			n * widget->labelh + 2
		);
	}
}


static int
firstvisible(Widget *widget)
{
	/* gets index of last visible item */
	return widget->row * widget->ncols;
}

static int
lastvisible(Widget *widget)
{
	/* gets index of last visible item */
	return min(widget->nitems, firstvisible(widget) + widget->nrows * widget->ncols) - 1;
}

static void
drawitem(Widget *widget, int index)
{
	int i, x, y, min, max;

	etlock(&widget->lock);
	min = firstvisible(widget);
	max = lastvisible(widget);
	if (index < min || index > max)
		goto done;
	i = index - min;
	x = i % widget->ncols;
	y = (i / widget->ncols) % widget->nrows;
	x *= widget->itemw;
	y *= widget->itemh;
	XRenderFillRectangle(
		widget->display,
		PictOpClear,
		widget->layers[LAYER_ICONS].pict,
		&(XRenderColor){ 0 },
		x, y,
		widget->itemw, widget->itemh
	);
	XRenderFillRectangle(
		widget->display,
		PictOpClear,
		widget->layers[LAYER_SELALPHA].pict,
		&(XRenderColor){ 0 },
		x, y,
		widget->itemw, widget->itemh
	);
	drawicon(widget, index, x, y);
	drawlabel(widget, index, x, y);
	XRenderFillRectangle(
		widget->display,
		widget->issel[index] ? PictOpSrc : PictOpClear,
		widget->layers[LAYER_SELALPHA].pict,
		&(XRenderColor){
			.red   = 0xFFFF,
			.green = 0xFFFF,
			.blue  = 0xFFFF,

			/* opacity for color layer above selected items */
			.alpha = SELECTION_ALPHA,
		},
		x, y,
		widget->itemw,
		widget->itemh - (NLINES + 1) * widget->labelh
	);
done:
	etunlock(&widget->lock);
	widget->redraw = True;
}

static void
drawitems(Widget *widget)
{
	int i, n;

	XRenderFillRectangle(
		widget->display,
		PictOpClear,
		widget->layers[LAYER_ICONS].pict,
		&(XRenderColor){ 0 },
		0, 0, widget->pixw, widget->pixh
	);
	XRenderFillRectangle(
		widget->display,
		PictOpClear,
		widget->layers[LAYER_SELALPHA].pict,
		&(XRenderColor){ 0 },
		0, 0, widget->pixw, widget->pixh
	);
	n = lastvisible(widget);
	for (i = widget->row * widget->ncols; i <= n; i++) {
		drawitem(widget, i);
	}
}

/*
 * Spring-loaded folders, as they are drawn.
 *
 * A folder that a drag is held over is locked onto: four brackets close in on
 * its icon from around it, and a line of the accent colour is traced around it
 * as the time to spring it open runs, so that one sees both which folder is
 * going to open and when.  When it opens, it blinks.  A window that was itself
 * sprung open is framed, for it is a window that goes away by itself.
 */

/* XRender takes its colours with the opacity already multiplied in */
static XRenderColor
premultiply(XRenderColor color, unsigned short alpha)
{
	return (XRenderColor){
		.red   = (unsigned short)((unsigned long)color.red   * alpha / 0xFFFF),
		.green = (unsigned short)((unsigned long)color.green * alpha / 0xFFFF),
		.blue  = (unsigned short)((unsigned long)color.blue  * alpha / 0xFFFF),
		.alpha = alpha,
	};
}

/* Where the icon of an item is drawn in the window; False if it is not. */
static Bool
iconrect(Widget *widget, int index, XRectangle *rect)
{
	int i, col, row, y;

	if (index < firstvisible(widget) || index > lastvisible(widget))
		return False;
	i = index - firstvisible(widget);
	col = i % widget->ncols;
	row = i / widget->ncols;
	y = row * widget->itemh - widget->ydiff + widget->margin;
	if (y + widget->iconsize <= 0 || y >= widget->h)
		return False;
	*rect = (XRectangle){
		.x = widget->x0 + col * widget->itemw + (widget->itemw - widget->iconsize) / 2,
		.y = y,
		.width = widget->iconsize,
		.height = widget->iconsize,
	};
	return True;
}

static void
fillrect(Widget *widget, XRenderColor *color, int x, int y, int w, int h)
{
	if (w <= 0 || h <= 0)
		return;
	XRenderFillRectangle(
		widget->display, PictOpOver,
		widget->layers[LAYER_CANVAS].pict,
		color, x, y, (unsigned)w, (unsigned)h
	);
}

static void
drawbrackets(Widget *widget, XRenderColor *color, int x, int y, int w, int h, int t, int arm)
{
	arm = max(arm, 2 * t);

	fillrect(widget, color, x, y, arm, t);
	fillrect(widget, color, x, y, t, arm);
	fillrect(widget, color, x + w - arm, y, arm, t);
	fillrect(widget, color, x + w - t, y, t, arm);
	fillrect(widget, color, x, y + h - t, arm, t);
	fillrect(widget, color, x, y + h - arm, t, arm);
	fillrect(widget, color, x + w - arm, y + h - t, arm, t);
	fillrect(widget, color, x + w - t, y + h - arm, t, arm);
}

static void
drawspring(Widget *widget)
{
	XRenderColor lock, charge, glow;
	XRectangle r;
	int pad, t, off, x, y, w, h, len, seg;
	double p;

	t = max(widget->linewidth, 2);
	if (widget->springloaded) {
		/* a window that goes away by itself is framed in light */
		lock = widget->colors[SELECT_YES][COLOR_BG].chans;
		charge = widget->colors[SELECT_NOT][COLOR_ACCENT].chans;
		lock = premultiply(lock, 0xB000);
		fillrect(widget, &lock, 0, 0, widget->winw, t);
		fillrect(widget, &lock, 0, widget->winh - t, widget->winw, t);
		fillrect(widget, &lock, 0, t, t, widget->winh - 2 * t);
		fillrect(widget, &lock, widget->winw - t, t, t, widget->winh - 2 * t);
		drawbrackets(
			widget, &charge, 0, 0, widget->winw, widget->winh,
			t + 1, min(widget->winw, widget->winh) / 12
		);
	}
	if (widget->spring.index < 0)
		return;
	if (!widget->spring.flash) {
		if (widget->spring.fired == widget->spring.index)
			return;
		/* a drag that merely passes over a folder leaves it alone */
		if (widget->spring.progress < 0.12)
			return;
	}
	if (!iconrect(widget, widget->spring.index, &r))
		return;
	pad = max(widget->iconsize / 10, 2 * widget->linewidth);
	x = r.x - pad;
	y = r.y - pad;
	w = r.width + 2 * pad;
	h = r.height + 2 * pad;
	lock = widget->colors[SELECT_YES][COLOR_BG].chans;
	charge = widget->colors[SELECT_NOT][COLOR_ACCENT].chans;
	if (widget->spring.flash) {
		glow = premultiply(charge, 0x5800);
		fillrect(widget, &glow, x, y, w, h);
		drawbrackets(widget, &charge, x, y, w, h, t, w / 4);
		return;
	}
	p = (widget->spring.progress - 0.12) / 0.88;
	p = p < 0.0 ? 0.0 : p > 1.0 ? 1.0 : p;

	/* a faint glow that grows with the charge */
	glow = premultiply(lock, (unsigned short)(0x1800 + 0x2000 * p));
	fillrect(widget, &glow, x, y, w, h);

	/* the brackets close in on the folder */
	off = (int)((1.0 - p) * pad * 1.5);
	drawbrackets(widget, &lock, x - off, y - off, w + 2 * off, h + 2 * off, t, w / 4);

	/* the charge runs around it, clockwise from the top left corner */
	len = (int)(p * 2 * (w + h));
	seg = min(len, w);
	fillrect(widget, &charge, x, y, seg, t);
	len -= seg;
	seg = min(len, h);
	fillrect(widget, &charge, x + w - t, y, t, seg);
	len -= seg;
	seg = min(len, w);
	fillrect(widget, &charge, x + w - seg, y + h - t, seg, t);
	len -= seg;
	seg = min(len, h);
	fillrect(widget, &charge, x, y + h - seg, t, seg);
}

static void
commitdraw(Widget *widget)
{
	XRenderColor color = {
		.red   = widget->colors[SELECT_NOT][COLOR_BG].chans.red,
		.green = widget->colors[SELECT_NOT][COLOR_BG].chans.green,
		.blue  = widget->colors[SELECT_NOT][COLOR_BG].chans.blue,
		.alpha = widget->opacity,
	};

	etlock(&widget->lock);
	XRenderFillRectangle(
		widget->display,
		PictOpClear,
		widget->layers[LAYER_CANVAS].pict,
		&(XRenderColor){ 0 },
		0, 0, widget->winw, widget->winh
	);
	XRenderComposite(
		widget->display,
		PictOpOver,
		widget->layers[LAYER_ICONS].pict,
		None,
		widget->layers[LAYER_CANVAS].pict,
		0, widget->ydiff - widget->margin,
		0, 0,
		widget->x0, 0,
		widget->w, widget->h
	);
	XRenderComposite(
		widget->display,
		PictOpAtop,
		widget->colors[SELECT_YES][COLOR_BG].pict,
		widget->layers[LAYER_SELALPHA].pict,
		widget->layers[LAYER_CANVAS].pict,
		0, 0,
		0, widget->ydiff - widget->margin,
		widget->x0, 0,
		widget->w, widget->h
	);
	XRenderComposite(
		widget->display,
		PictOpOver,
		widget->colors[SELECT_YES][COLOR_BG].pict,
		widget->layers[LAYER_RECTALPHA].pict,
		widget->layers[LAYER_CANVAS].pict,
		0, 0,
		0, 0,
		0, 0,
		widget->w, widget->h
	);
	if (widget->status_enable) {
		XRenderComposite(
			widget->display,
			PictOpOver,
			widget->layers[LAYER_STATUSBAR].pict,
			None,
			widget->layers[LAYER_CANVAS].pict,
			0, 0,
			0, 0,
			0, widget->h,
			widget->winw, STATUSBAR_HEIGHT(widget)
		);
		XRenderFillRectangle(
			widget->display,
			PictOpOver,
			widget->layers[LAYER_CANVAS].pict,
			&widget->colors[SELECT_NOT][COLOR_ACCENT].chans,
			0, widget->h,
			widget->winw, widget->linewidth
		);
	}
	drawspring(widget);
	XRenderFillRectangle(
		widget->display,
		PictOpOverReverse,
		widget->layers[LAYER_CANVAS].pict,
		&color,
		0, 0,
		widget->winw, widget->winh
	);
	XSetWindowBackgroundPixmap(
		widget->display,
		widget->window,
		widget->layers[LAYER_CANVAS].pix
	);
	XClearWindow(widget->display, widget->window);
	XFlush(widget->display);
	etunlock(&widget->lock);
}

/*
 * Draw the whole interface again at the size the screen asks for.
 *
 * The resolution of a screen does not change while a program runs, but the
 * X Resources do: the user may point the interface at another screen, or
 * simply grow tired of the size of the icons.
 *
 * The faces, the layers and the icons are thrown away here and drawn over
 * again, while the thread that draws the thumbnails may be drawing with them,
 * so they are exchanged under the lock that keeps the thread out.  The measures
 * of the interface are not taken under it, for the functions that measure and
 * draw take that very same lock themselves.
 */
static void
rescale(Widget *widget)
{
	etlock(&widget->lock);
	setscale(widget);
	setfont(widget);
	XResizeWindow(
		widget->display,
		widget->scroller,
		widget->scrollersize,
		widget->scrollersize
	);
	resetlayer(
		widget,
		LAYER_SCROLLER,
		widget->scrollersize,
		widget->scrollersize
	);
	etunlock(&widget->lock);
	if (widget->dfltwinw != 0
	    && widget->winw == widget->dfltwinw
	    && widget->winh == widget->dfltwinh) {
		/*
		 * The window is still the size we asked for ourselves, so it is
		 * ours to change; a size the user chose instead is left alone.
		 */
		widget->dfltwinw = widget->iconsize * DESIGN_WIDTH / DESIGN_ICON;
		widget->dfltwinh = widget->iconsize * DESIGN_HEIGHT / DESIGN_ICON;
		XResizeWindow(
			widget->display,
			widget->window,
			widget->dfltwinw,
			widget->dfltwinh
		);
	}
	/* what we measured is no longer what we have; measure it again */
	(void)calcsize(widget, -1, -1);
	if (widget->isset)
		drawitems(widget);
	etlock(&widget->lock);
	if (loadicons(widget) == RETURN_FAILURE)
		warnx("could not draw the icons");
	etunlock(&widget->lock);
	widget->redraw = True;
}

static void
settitle(Widget *widget)
{
	struct {
		Atom prop, type;
	} titleprops[] = {
		/*
		 * There are two properties for the window title (aka
		 * window name): the newer UTF8-aware _NET_WM_NAME;
		 * and the older WM_NAME.
		 */
		{
			.prop = atoms[_NET_WM_NAME],
			.type = atoms[UTF8_STRING],
		},
		{
			.prop = XA_WM_NAME,
			.type = XA_STRING,
		}
	};
	const char *titlesegmnt[] = {
		/* title segments */
		widget->title,
		" - ",
		widget->class
	};
	size_t i, j;

	for (i = 0; i < LEN(titleprops); i++) {
		for (j = 0; j < LEN(titlesegmnt); j++) {
			XChangeProperty(
				widget->display,
				widget->window,
				titleprops[i].prop,
				titleprops[i].type,
				8,
				j == 0 ? PropModeReplace : PropModeAppend,
				(unsigned char *)titlesegmnt[j],
				strlen(titlesegmnt[j])
			);
		}
	}
}

static int
gethandlepos(Widget *widget)
{
	int retval;

	retval = widget->handlemaxsize - widget->handlew;
	retval *= ((double)widget->row + 1) / widget->nscreens;
	return retval;
}

static void
drawscroller(Widget *widget, int y)
{
	XRenderFillRectangle(
		widget->display,
		PictOpSrc,
		widget->layers[LAYER_SCROLLER].pict,
		&widget->colors[SELECT_NOT][COLOR_FG].chans,
		0, 0,
		widget->scrollersize,
		widget->scrollersize
	);
	XRenderFillRectangle(
		widget->display,
		PictOpSrc,
		widget->layers[LAYER_SCROLLER].pict,
		&widget->colors[SELECT_NOT][COLOR_BG].chans,
		widget->linewidth, widget->linewidth,
		widget->scrollersize - 2 * widget->linewidth,
		widget->scrollersize - 2 * widget->linewidth
	);
	XRenderFillRectangle(
		widget->display,
		PictOpSrc,
		widget->layers[LAYER_SCROLLER].pict,
		&widget->colors[SELECT_NOT][COLOR_FG].chans,
		2 * widget->linewidth, y + 2 * widget->linewidth,
		widget->handlemaxsize,
		widget->handlew
	);
	XSetWindowBackgroundPixmap(
		widget->display,
		widget->scroller,
		widget->layers[LAYER_SCROLLER].pix
	);
	XClearWindow(widget->display, widget->scroller);
}

static Bool
scroll(Widget *widget, int y)
{
	int prevhand, newhand;          /* position of the scroller handle */
	int prevrow, newrow;
	int prevdiff;

	if (y == 0)
		return False;
	if (y > 0 && widget->row + 1 >= widget->nscreens)
		return False;
	if (y < 0 && widget->row == 0 && widget->ydiff == 0)
		return False;
	widget->redraw = True;
	prevhand = gethandlepos(widget);
	prevdiff = widget->ydiff;
	newrow = prevrow = widget->row;
	widget->ydiff += y;
	if (widget->ydiff < 0) {
		newrow += widget->ydiff / widget->itemh - 1;
		widget->ydiff = widget->ydiff % widget->itemh + widget->itemh;
	} else {
		newrow += widget->ydiff / widget->itemh;
		widget->ydiff %= widget->itemh;
	}
	if (newrow > widget->nscreens) {
		widget->ydiff = 0;
		newrow = widget->nscreens - 1;
	} else if (newrow < 0) {
		widget->ydiff = 0;
		newrow = 0;
	}
	setrow(widget, newrow);
	newhand = gethandlepos(widget);
	if (prevhand != newhand) {
		drawscroller(widget, newhand);
	}
	if (prevrow != newrow) {
		drawstatusbar(widget);
		drawitems(widget);
		return True;
	}
	if (newrow == widget->nscreens-1)
		return False;
	return prevdiff != widget->ydiff;
}

static int
readsize(FILE *fp)
{
	int size, c, n, i;

	size = 0;
	for (i = 0; i < 3; i++) {
		c = fgetc(fp);
		if (c == EOF)
			return -1;
		if (c < '0' || c > '9')
			break;
		n = c - '0';
		size *= 10;
		size += n;
	}
	/*
	 * The delimiter of the number is read away together with it, so that the
	 * header that follows can be compared as a whole.  A third digit is only
	 * allowed when it is the last one: no icon is a thousand pixels wide.
	 */
	if (i == 0)
		return -1;
	if (i == 3) {
		c = fgetc(fp);
		if (c == EOF)
			return -1;
		if (c >= '0' && c <= '9')
			return -1;
	}
	return size;
}

static int
getitem(Widget *widget, int row, int ydiff, int *x, int *y)
{
	int i, w, h;

	*y -= widget->margin;
	*y += ydiff;
	*x -= widget->x0;
	if (*x < 0 || *x >= widget->ncols * widget->itemw)
		return -1;
	if (*y < 0 || *y >= widget->h + ydiff)
		return -1;
	w = *x / widget->itemw;
	h = *y / widget->itemh;
	row *= widget->ncols;
	i = row + h * widget->ncols + w;
	if (i < row)
		return -1;
	*x -= w * widget->itemw;
	*y -= h * widget->itemh;
	return i;
}

static int
getitemundercursor(Widget *widget, int x, int y)
{
	int iconx, textx, texty, i;

	if ((i = getitem(widget, widget->row, widget->ydiff, &x, &y)) < 0)
		return -1;
	if (i < 0 || i >= widget->nitems)
		return -1;
	iconx = (widget->itemw - widget->iconsize) / 2;
	if (x >= iconx && x < iconx + widget->iconsize && y >= 0 && y < widget->iconsize + widget->labelh / 2)
		return i;
	if (widget->linelen == NULL)
		return -1;
	textx = (widget->itemw - widget->linelen[i]) / 2;
	texty = widget->itemh - (NLINES + 0.5) * widget->labelh;
	if (x >= textx && x < textx + widget->linelen[i] &&
	    y >= texty && y < texty + widget->nlines[i] * widget->labelh) {
		return i;
	}
	return -1;
}

static void
disownprimary(Widget *widget)
{
	widget->seltime = 0;
}

static void
writeuri(FILE *stream, unsigned char *s)
{
#define UNRESERVED \
	"ABCDEFGHIJKLMNOPQRSTUVWXYZ" \
	"abcdefghijklmnopqrstuvwxyz" \
	"0123456789" "-._~" "/"

	(void)fprintf(stream, "file://");
	for (; *s != '\0'; s++) {
		if (strchr(UNRESERVED, *s) != NULL)
			(void)fprintf(stream, "%c", *s);
		else
			(void)fprintf(stream, "%%%02X", *s);
	}
	(void)fprintf(stream, "\r\n");
}

static ssize_t
fillclipboard(Widget *widget, unsigned char **bufp, Bool uriformat)
{
	struct Selection *sel;
	struct clipboard *clip;
	char const *delim = "\n";

	if (widget->sel == NULL)
		return -1;
	clip = uriformat ? &widget->uriclip : &widget->plainclip;
	if (clip->filled)
		goto done;
	if (fflush(clip->stream) == EOF)
		goto done;
	if (fseek(clip->stream, 0L, SEEK_SET) == -1)
		goto done;
	if (widget->sel != NULL && widget->sel->next == NULL) {
		/* only one item selected; do not add trailling newline */
		delim = "";
	}
	for (sel = widget->sel; sel != NULL; sel = sel->next) {
		char *name = widget->items[sel->index].fullname;

		if (!uriformat)
			(void)fprintf(clip->stream, "%s%s", name, delim);
		else
			writeuri(clip->stream, (unsigned char *)name);
	}
	clip->filled = True;
done:
	fflush(clip->stream);
	*bufp = clip->buf;
	return ferror(clip->stream) ? -1 : ftello(clip->stream);
}

static ssize_t
convertcallback(void *arg, Atom target, unsigned char **pbuf)
{
	Widget *widget = arg;

	if (widget->sel == NULL) {
		*pbuf = (unsigned char *)"";
		return 0;
	}
	if (target == XA_STRING || target == atoms[UTF8_STRING])
		return fillclipboard(widget, pbuf, False);
	if (target == atoms[TEXT_URI_LIST])
		return fillclipboard(widget, pbuf, True);
	return -1;
}

static void
sendprimary(Widget *widget, XEvent *event)
{
	int error;

	if (widget->seltime == 0)
		return;
	error = ctrlsel_answer(
		event, widget->seltime,
		(Atom[]){
			XA_STRING,
			atoms[UTF8_STRING],
			atoms[TEXT_URI_LIST]
		}, 3,
		convertcallback, widget
	);
	if (error == ENOMEM) {
		warnx("could not send selection (no memory)");
	}
}

static void
ownprimary(Widget *widget, Time time)
{
	widget->seltime = ctrlsel_own(
		widget->display, widget->window, time, XA_PRIMARY
	);
}

static void
resetclipboard(Widget *widget)
{
	widget->plainclip.filled = widget->uriclip.filled = False;
}

static void
cleanwidget(Widget *widget)
{
	struct Thumb *thumb;
	struct Selection *sel;

	if (!widget->isset)
		return;
	resetclipboard(widget);
	thumb = widget->thumbhead;
	widget->thumbhead = NULL;
	while (thumb != NULL) {
		struct Thumb *tmp = thumb;
		thumb = thumb->next;
		if (tmp->img != NULL)
			(void)XDestroyImage(tmp->img);
		free(tmp);
	}
	sel = widget->sel;
	while (sel != NULL) {
		struct Selection *tmp = sel;
		sel = sel->next;
		free(tmp);
	}
	/*
	 * The items a rectangular selection has not handed to the regular
	 * list yet live on a list of their own; they are as selected as the
	 * others, and freeing only the first list would leave issel[] and
	 * this list pointing at memory we have given back.
	 */
	sel = widget->rectsel;
	while (sel != NULL) {
		struct Selection *tmp = sel;
		sel = sel->next;
		free(tmp);
	}
	widget->sel = NULL;
	widget->rectsel = NULL;
#define FREE(x) (free(x), x = NULL)
	FREE(widget->gototext);
	FREE(widget->thumbs);
	FREE(widget->linelen);
	FREE(widget->nlines);
	FREE(widget->issel);
#undef  FREE
	disownprimary(widget);
	(void)XChangeProperty(
		widget->display,
		widget->window,
		atoms[_CONTROL_STATUS],
		atoms[UTF8_STRING],
		8,
		PropModeReplace,
		(unsigned char *)"",
		0
	);
}

static void
selectitem(Widget *widget, int index, int select, int rectsel)
{
	struct Selection *sel;
	struct Selection **header;

	resetclipboard(widget);
	if (widget->issel == NULL || index <= 0 || index >= widget->nitems)
		return;
	/*
	 * We have two lists of selections: the global list (widget->sel),
	 * and the list used by rectangular selection (widget->rectsel).
	 */
	header = rectsel ? &widget->rectsel : &widget->sel;
	if (select && widget->issel[index] == NULL) {
		if ((sel = malloc(sizeof(*sel))) == NULL)
			return;
		*sel = (struct Selection){
			.next = *header,
			.prev = NULL,
			.index = (rectsel ? -1 : 1) * index,
		};
		if (*header != NULL)
			(*header)->prev = sel;
		*header = sel;
		widget->issel[index] = sel;
	} else if (!select && widget->issel[index] != NULL) {
		sel = widget->issel[index];
		if (sel->next != NULL)
			sel->next->prev = sel->prev;
		if (sel->prev != NULL)
			sel->prev->next = sel->next;
		/*
		 * An item remembers only that it is selected, not on which of
		 * the two lists it is, and the caller's flag says only how the
		 * request was made.  Look at both heads, or the head of the list
		 * the caller did not name is left pointing at freed memory.
		 */
		if (widget->sel == sel)
			widget->sel = sel->next;
		if (widget->rectsel == sel)
			widget->rectsel = sel->next;
		free(sel);
		widget->issel[index] = NULL;
	} else {
		return;
	}
	widget->selchanged = True;
	drawitem(widget, index);
}

static void
highlight(Widget *widget, int index)
{
	int prevhili;
	char const *status;

	if (widget->highlight == index || index < 0 || index >= widget->nitems)
		return;
	prevhili = widget->highlight;
	widget->highlight = index;
	if (index != 0)
		drawitem(widget, index);
	/* we still have to redraw the previous entry */
	drawitem(widget, prevhili);
	drawstatusbar(widget);
	if (widget->highlight > 0) {
		status = getitemstatus(widget, widget->highlight);
		(void)XChangeProperty(
			widget->display,
			widget->window,
			atoms[_CONTROL_STATUS],
			atoms[UTF8_STRING],
			8,
			PropModeReplace,
			(unsigned char *)widget->items[widget->highlight].name,
			strlen(widget->items[widget->highlight].name)
		);
		(void)XChangeProperty(
			widget->display,
			widget->window,
			atoms[_CONTROL_STATUS],
			atoms[UTF8_STRING],
			8,
			PropModeAppend,
			(unsigned char *)" - ",
			3
		);
		(void)XChangeProperty(
			widget->display,
			widget->window,
			atoms[_CONTROL_STATUS],
			atoms[UTF8_STRING],
			8,
			PropModeAppend,
			(unsigned char *)status,
			strlen(status)
		);
	} else {
		(void)XChangeProperty(
			widget->display,
			widget->window,
			atoms[_CONTROL_STATUS],
			atoms[UTF8_STRING],
			8,
			PropModeReplace,
			(unsigned char *)"",
			0
		);
	}
}

static void
selectitems(Widget *widget, int a, int b)
{
	int i, min, max;

	if (a < 0 || b < 0 || a >= widget->nitems || b >= widget->nitems)
		return;
	if (a < b) {
		min = a;
		max = b;
	} else {
		min = b;
		max = a;
	}
	for (i = min; i <= max; i++) {
		selectitem(widget, i, True, 0);
	}
}

static void
unselectitems(Widget *widget)
{
	int i;

	if (widget->issel == NULL)
		return;
	/*
	 * Walk the items, not the list: a selection may sit on either list,
	 * and the list we start from need not lose its head, which would
	 * leave us asking for the same item forever.
	 */
	for (i = 1; i < widget->nitems; i++)
		if (widget->issel[i] != NULL)
			selectitem(widget, i, False, widget->issel[i]->index < 0);
}

/*
 * Select every item of the window but the one of the parent directory, which is
 * a way out of here and not a file that is here.
 */
static void
selectall(Widget *widget, Time time)
{
	int i;

	if (widget->issel == NULL || widget->nitems < 2)
		return;
	for (i = 1; i < widget->nitems; i++)
		selectitem(widget, i, True, False);
	ownprimary(widget, time);
	drawstatusbar(widget);
}

static void
invertselection(Widget *widget, Time time)
{
	int i;

	if (widget->issel == NULL || widget->nitems < 2)
		return;
	for (i = 1; i < widget->nitems; i++) {
		if (widget->issel[i] != NULL)
			selectitem(widget, i, False, widget->issel[i]->index < 0);
		else
			selectitem(widget, i, True, False);
	}
	if (widget->sel != NULL)
		ownprimary(widget, time);
	drawstatusbar(widget);
}

static int
mouse1click(Widget *widget, XButtonPressedEvent *ev)
{
	int prevhili, index;

	index = getitemundercursor(widget, ev->x, ev->y);
	if (index > 0 && widget->issel[index] != NULL)
		return index;
	if (!(ev->state & (ControlMask | ShiftMask)))
		unselectitems(widget);
	if (index < 0)
		return index;
	prevhili = widget->highlight;
	highlight(widget, index);
	if (prevhili != -1 && ev->state & ShiftMask)
		selectitems(widget, widget->highlight, prevhili);
	else
		selectitem(widget, widget->highlight, ((ev->state & ControlMask) ? widget->issel[widget->highlight] == NULL : True), False);
	ownprimary(widget, ev->time);
	return index;
}

static int
mouse3click(Widget *widget, int x, int y)
{
	int index;

	index = getitemundercursor(widget, x, y);
	if (index != -1) {
		highlight(widget, index);
		if (widget->issel[index] == NULL) {
			unselectitems(widget);
			selectitem(widget, index, True, False);
		}
	}
	return index;
}

static void
rectclear(Widget *widget)
{
	XRenderFillRectangle(
		widget->display,
		PictOpClear,
		widget->layers[LAYER_RECTALPHA].pict,
		&(XRenderColor){ 0 },
		0, 0, widget->w, widget->h
	);
}

static void
rectdraw(Widget *widget, int row, int ydiff, int x0, int y0, int x, int y)
{
	int w, h;

	rectclear(widget);
	if (row < widget->row) {
		y0 -= min(widget->row - row, widget->nrows) * widget->itemh;
	} else if (row > widget->row) {
		y0 += min(row - widget->row, widget->nrows) * widget->itemh;
	}
	y0 += ydiff - widget->ydiff;
	w = (x0 > x) ? x0 - x : x - x0;
	h = (y0 > y) ? y0 - y : y - y0;
	x = min(x0, x);
	y = min(y0, y);
	XRenderFillRectangle(
		widget->display,
		PictOpSrc,
		widget->layers[LAYER_RECTALPHA].pict,
		&(XRenderColor){
			.red   = 0xFFFF,
			.green = 0xFFFF,
			.blue  = 0xFFFF,
			.alpha = 0xFFFF,
		},
		x, y,
		w + 1, h + 1
	);
	XRenderFillRectangle(
		widget->display,
		PictOpSrc,
		widget->layers[LAYER_RECTALPHA].pict,
		&(XRenderColor){
			.red   = 0xFFFF,
			.green = 0xFFFF,
			.blue  = 0xFFFF,

			/* opacity for color layer above rectangular selection */
			.alpha = 0x4000,
		},
		x + 1,
		y + 1,
		max(w - 1, 0),
		max(h - 1, 0)
	);
	widget->redraw = True;
}

static void
pixelstocolrow(Widget *widget, int visrow, int x, int y, int *col, int *row)
{
	int i, w, h;

	/* get column and row given position in pixels */
	w = x / widget->itemw;
	h = y / widget->itemh;
	visrow *= widget->ncols;
	i = visrow + h * widget->ncols + w;
	*col = i % widget->ncols;
	*row = i / widget->ncols;
}

static Bool
rectselect(Widget *widget, int srcrow, int srcydiff, int x0, int y0, int x1, int y1)
{
	Bool changed = False;
	Bool sel;
	int row, col, tmp, i;
	int col0, col1, row0, row1;

	/* normalize source and destination points to geometry of icon area */
	x0 -= widget->x0;
	x1 -= widget->x0;
	y0 += srcydiff - widget->margin;
	y1 += widget->ydiff - widget->margin;
	x0 = min(widget->itemw * widget->ncols - 1, max(0, x0));
	x1 = min(widget->itemw * widget->ncols - 1, max(0, x1));
	y0 = min(widget->itemh * widget->nrows - 1, max(0, y0));
	y1 = min(widget->itemh * widget->nrows - 1, max(0, y1));

	/* convert position in pixels into column and row */
	pixelstocolrow(widget, srcrow, x0, y0, &col0, &row0);
	pixelstocolrow(widget, widget->row, x1, y1, &col1, &row1);

	/* make x0,y0 the top-left and x1,y1 the bottom-right values */
	if (x0 > x1) {
		tmp = x0, x0 = x1, x1 = tmp;
		tmp = col0, col0 = col1, col1 = tmp;
	}
	if (y0 > y1) {
		tmp = y0, y0 = y1, y1 = tmp;
		tmp = row0, row0 = row1, row1 = tmp;
	}

	/* make position relative to window be relative to item bounding box */
	x0 %= widget->itemw;
	x1 %= widget->itemw;
	y0 %= widget->itemh;
	y1 %= widget->itemh;

	/* select (unselect) items inside (outside) rectangle */
	for (i = firstvisible(widget); i <= lastvisible(widget); i++) {
		sel = True;
		row = i / widget->ncols;
		col = i % widget->ncols;
		if (col < col0 || col > col1 || row < row0 || row > row1) {
			/* item is out of selection */
			sel = False;
		} else if ((col == col0 && x0 > widget->itemw - widget->iconmargin) ||
		           (col == col1 && x1 < widget->iconmargin)) {
			/* item is on a column at edge of selection */
			sel = False;
		} else if ((row == row0 && y0 > widget->iconsize) ||
		           (row == row1 && y1 < 0)) {
			/* item is on a row at edge of selection */
			sel = False;
		}
		if (!sel && (widget->issel[i] == NULL || widget->issel[i]->index > 0))
			continue;
		if (sel && widget->issel[i] != NULL && widget->issel[i]->index > 0)
			selectitem(widget, i, False, False);
		selectitem(widget, i, sel, True);
		changed = True;
	}
	return changed;
}

static void
commitrectsel(Widget *widget)
{
	struct Selection *sel, *next;

	/*
	 * We keep the items selected by rectangular selection on a
	 * temporary list.  Move them to the regular list.
	 */
	while (widget->rectsel != NULL) {
		next = widget->rectsel->next;
		sel = widget->rectsel;
		sel->next = widget->sel;
		sel->prev = NULL;
		if (sel->index < 0)
			sel->index *= -1;
		if (widget->sel != NULL)
			widget->sel->prev = sel;
		widget->sel = sel;
		widget->rectsel = next;
	}
}

static void
endevent(Widget *widget)
{
	if (widget->selchanged) {
		widget->selchanged = False;
		drawstatusbar(widget);
	}
	if (widget->redraw) {
		commitdraw(widget);
	}
}

static void
scrollerset(Widget *widget, int pos)
{
	int prevrow, newrow, maxpos;

	maxpos = widget->handlemaxsize - widget->handlew;
	if (maxpos <= 0) {
		/* all files are visible, there's nothing to scroll */
		return;
	}
	pos = max(pos, 0);
	pos = min(pos, maxpos);
	newrow = pos * widget->nscreens / maxpos;
	newrow = max(newrow, 0);
	newrow = min(newrow, widget->nscreens);
	if (newrow >= widget->nscreens) {
		widget->ydiff = 0;
		newrow = widget->nscreens - 1;
	} else {
		widget->ydiff = 0;
	}
	prevrow = widget->row;
	setrow(widget, newrow);
	drawscroller(widget, pos);
	if (prevrow != newrow) {
		drawstatusbar(widget);
		drawitems(widget);
	}
}

static int
checkheader(FILE *fp, unsigned char const *header, size_t size)
{
	char buf[8];    /* enough for a .PPM header field */

	if (fread(buf, 1, size, fp) != size)
		return RETURN_FAILURE;
	if (memcmp(buf, header, size) != 0)
		return RETURN_FAILURE;
	return RETURN_SUCCESS;
}

static int
fillselitems(Widget *widget, int *selitems)
{
	int i, nitems;

	nitems = 0;
	if (widget->issel == NULL)
		return 0;
	for (i = 0; i < widget->nitems; i++)
		if (widget->issel[i] != NULL)
			selitems[nitems++] = i;
	return nitems;
}

static char *
gettextprop(Widget *widget, Window window, Atom prop, Bool delete)
{
	char *text;
	unsigned char *p;
	unsigned long len;
	unsigned long dl;               /* dummy variable */
	int format, status;
	Atom type;

	text = NULL;
	status = XGetWindowProperty(
		widget->display,
		window,
		prop,
		0L,
		0x1FFFFFFF,
		delete,
		AnyPropertyType,
		&type, &format,
		&len, &dl,
		&p
	);
	if (status != Success || len == 0 || p == NULL) {
		goto done;
	}
	if ((text = emalloc(len + 1)) == NULL) {
		goto done;
	}
	memcpy(text, p, len);
	text[len] = '\0';
done:
	XFree(p);
	return text;
}

static int
getgeometry(Widget *widget, XRectangle *rect)
{
	unsigned int width, height;
	int x, y, flags, retval;
	XrmDatabase xdb;
	char *str, *geometry;

	/*
	 * The size the interface was designed for, scaled to the resolution of
	 * the screen; it is what we ask the window manager for, and what we ask
	 * it again for when the resolution changes under our feet.
	 */
	widget->dfltwinw = widget->iconsize * DESIGN_WIDTH / DESIGN_ICON;
	widget->dfltwinh = widget->iconsize * DESIGN_HEIGHT / DESIGN_ICON;
	*rect = (XRectangle){
		.x = 0, .y = 0,
		.width = widget->dfltwinw, .height = widget->dfltwinh
	};
	retval = 0;
	str = XResourceManagerString(widget->display);
	if ((xdb = loadxdb(widget, str)) == NULL)
		return 0;
	geometry = getresource(
		xdb,
		widget->application.class,
		widget->application.name,
		widget->resources[GEOMETRY].class,
		widget->resources[GEOMETRY].name
	);
	if (geometry == NULL)
		goto done;
	flags = XParseGeometry(geometry, &x, &y, &width, &height);
	if (FLAG(flags, WidthValue) && width > (unsigned int)widget->iconsize) {
		rect->width = width;
		retval |= USSize;
	}
	if (FLAG(flags, HeightValue) && height > (unsigned int)widget->iconsize) {
		rect->height = height;
		retval |= USSize;
	}
	if (FLAG(flags, XValue)) {
		if (FLAG(flags, XNegative)) {
			x += DisplayWidth(widget->display, widget->screen);
			x -= rect->width;
		}
		rect->x = x;
		retval |= USPosition;
	}
	if (FLAG(flags, YValue)) {
		if (FLAG(flags, YNegative)) {
			y += DisplayHeight(widget->display, widget->screen);
			y -= rect->height;
		}
		rect->y = y;
		retval |= USPosition;
	}
done:
	XrmDestroyDatabase(xdb);
	return retval;
}

static Window
createwindow(Widget *widget, Window parent, XRectangle rect, long eventmask, Bool override)
{
	return XCreateWindow(
		widget->display,
		parent,
		rect.x,
		rect.y,
		rect.width,
		rect.height,
		0,
		widget->depth,
		InputOutput,
		widget->visual,
		CWOverrideRedirect | CWEventMask | CWColormap |
		CWBackPixel | CWBorderPixel,
		&(XSetWindowAttributes){
			.border_pixel = 0,
			.background_pixel = 0,
			.colormap = widget->colormap,
			.event_mask = eventmask,
			.override_redirect = override,
		}
	);
}

static Window
create_dragwin(Widget *widget, int index)
{
	Pixmap pix, shape, background;
	Window dndicon;
	struct Icon *icon;
	unsigned int width, height;

	if (index < 1)
		return None;
	widget->dragpix = None;
	pix = None;
	dndicon = None;
	if (widget->thumbs[index] != NULL) {
		width = widget->thumbs[index]->w;
		height = widget->thumbs[index]->h;
		pix = XCreatePixmap(
			widget->display, widget->window,
			width, height, widget->depth
		);
		if (pix == None)
			goto error;
		(void)XPutImage(
			widget->display, pix,
			widget->gc,
			widget->thumbs[index]->img,
			0, 0, 0, 0, width, height
		);
		background = pix;
		shape = None;
	} else if ((icon = geticon(widget, index)) != NULL) {
		width = widget->iconsize;
		height = widget->iconsize;
		background = icon->pix;
		shape = icon->mask;
	} else {
		goto error;
	}
	dndicon = createwindow(
		widget, widget->root,
		(XRectangle){0, 0, width, height}, 0, True
	);
	if (dndicon == None)
		goto error;
	(void)XSetWindowBackgroundPixmap(widget->display, dndicon, background);
	if (shape != None) {
		/* cut the window to the shape of the icon it shows */
		XShapeCombineMask(
			widget->display, dndicon, ShapeBounding,
			0, 0, shape, ShapeSet
		);
	}
	if (pix != None) {
		/*
		 * The window shows this pixmap as its background, and paints it
		 * again every time it moves; it has to outlive the window, so it
		 * is given back once the drag is over.
		 */
		widget->dragpix = pix;
	}
	return dndicon;
error:
	if (pix != None)
		XFreePixmap(widget->display, pix);
	if (dndicon != None)
		(void)XDestroyWindow(widget->display, dndicon);
	return None;
}

static void
embed_message(Widget *widget, Time time, long msg, long d0, long d1, long d2)
{
	XSendEvent(
		widget->display, widget->child, False, NoEventMask,
		&(XEvent){ .xclient = {
			.type = ClientMessage,
			.display = widget->display,
			.window = widget->child,
			.message_type = atoms[_XEMBED],
			.format = 32,
			.data.l[0] = time,
			.data.l[1] = msg,
			.data.l[2] = d0,
			.data.l[3] = d1,
			.data.l[4] = d2,
		}}
	);
}

static void
embed_focus(Widget *widget, Time time)
{
	Window focused;

	if (widget->child == None)
		return;
	(void)XGetInputFocus(widget->display, &focused, (int[]){0});
	if (focused == widget->child)
		return;
	if (focused != widget->window)
		return;
	(void)XSetInputFocus(
		widget->display,
		widget->child,
		RevertToParent,
		CurrentTime
	);
	embed_message(widget, time, XEMBED_WINDOW_ACTIVATE, 0, 0, 0);
	embed_message(widget, time, XEMBED_FOCUS_IN, XEMBED_FOCUS_CURRENT, 0, 0);
}

static void
embed_unfocus(Widget *widget, Time time)
{
	if(widget->child == None)
		return;
	embed_message(widget, time, XEMBED_FOCUS_OUT, 0, 0, 0);
}

static void
embed_set(Widget *widget, Time time, Window window)
{
	if (window == None)
		return;
	if (widget->child != None)
		return; /* we already have an embedded window */
	if (window == widget->window)
		return; /* we should not embed our own window */
	if (window == widget->scroller)
		return;
	/*
	 * We do not check whether the embedded client speaks the XEmbed
	 * protocol, because some applications (like st), does not set
	 * the _XEMBED_INFO property to inform they are XEmbed-aware.
	 * We just unconditionally embed any child window we get that we
	 * have not created.
	 */
	widget->child = window;
	XWithdrawWindow(widget->display, widget->child, widget->screen);
	XReparentWindow(widget->display, widget->child, widget->window, 0, 0);
	XSetWindowBorderWidth(widget->display, widget->child, 0);
	XMapRaised(widget->display, widget->child);
	XSync(widget->display, False);
	embed_message(widget, time, XEMBED_EMBEDDED_NOTIFY, 0, widget->window, 0);
	embed_focus(widget, time);
}

static void
embed_close(Widget *widget, Time time)
{
	XSendEvent(
		widget->display, widget->child, False, NoEventMask,
		&(XEvent) { .xclient = {
			.type = ClientMessage,
			.display = widget->display,
			.window = widget->child,
			.message_type = atoms[WM_PROTOCOLS],
			.format = 32,
			.data.l[0] = atoms[WM_DELETE_WINDOW],
			.data.l[1] = time,
		}}
	);
}

static Bool
is_timed_out(struct timespec *start, int timeout)
{
	struct timespec stop;
	long elapsed;

	if (timeout == 0)
		return False;
	if (clock_gettime(CLOCK_MONOTONIC, &stop) == -1)
		return False;
	elapsed = (stop.tv_sec - start->tv_sec) * 1000;
	elapsed += stop.tv_nsec / 1000000;
	elapsed -= start->tv_nsec / 1000000;
	if (elapsed < timeout)
		return False;
	*start = stop;
	return True;
}

/*
 * event filters
 */

enum events {
	/*
	 * The .type field in XEvent(3) structures start from 2 because
	 * 0 and 1 are reserved by the X11 protocol for errors and
	 * replies.  XNextEvent(3) and related functions never return
	 * an error or reply (or so it is expected).  So we use those
	 * two values for our own purposes.
	 */
	CloseNotify     = 0,
	TimeoutNotify   = 1,
};

static WidgetEvent
keypress(Widget *widget, XKeyEvent *xev, int *selitems, int *nitems, char **text)
{
	KeySym ksym;
	unsigned int state;
	int row[2];
	int redrawall, previtem, index, newrow, i;
	char *kstr;

	if (!XkbLookupKeySym(widget->display, xev->keycode, xev->state, &state, &ksym))
		return WIDGET_NONE;
	switch (ksym) {
	case XK_KP_Enter:       ksym = XK_Return;       break;
	case XK_KP_Space:       ksym = XK_space;        break;
	case XK_KP_Home:        ksym = XK_Home;         break;
	case XK_KP_End:         ksym = XK_End;          break;
	case XK_KP_Left:        ksym = XK_Left;         break;
	case XK_KP_Right:       ksym = XK_Right;        break;
	case XK_KP_Up:          ksym = XK_Up;           break;
	case XK_KP_Down:        ksym = XK_Down;         break;
	case XK_KP_Prior:       ksym = XK_Prior;        break;
	case XK_KP_Next:        ksym = XK_Next;         break;
	default:                                        break;
	}
	/*
	 * Control+A takes every file of the window, Control+Shift+A lets them
	 * all go, and Control+I takes the ones that were not taken and lets go
	 * of the ones that were.  They are answered here rather than by the
	 * program, for a selection is the business of the window.
	 */
	if (FLAG(xev->state, ControlMask)) {
		switch (ksym) {
		case XK_a:
		case XK_A:
			if (FLAG(xev->state, ShiftMask))
				unselectitems(widget);
			else
				selectall(widget, xev->time);
			return WIDGET_NONE;
		case XK_i:
		case XK_I:
			invertselection(widget, xev->time);
			return WIDGET_NONE;
		default:
			break;
		}
	}
	switch (ksym) {
	case XK_Escape:
		if (widget->sel == NULL)
			break;
		unselectitems(widget);
		break;
	case XK_Return:
		if (widget->highlight == -1)
			break;
		selitems[0] = widget->highlight;
		*nitems = 1;
		return WIDGET_OPEN;
	case XK_Menu:
		*nitems = fillselitems(widget, selitems);
		return WIDGET_CONTEXT;
	case XK_space:
		if (widget->highlight != -1) {
			selectitem(
				widget,
				widget->highlight,
				widget->issel[widget->highlight] == NULL,
				False
			);
		}
		highlight(widget, widget->highlight + 1);
		break;
	case XK_Prior:
	case XK_Next:
		/* scroll half page up or down */
		if (scroll(widget, (ksym == XK_Prior ? -1 : 1) * widget->h/2)) {
			index = widget->row * widget->ncols;
			if (widget->ydiff != 0 && index + 1 < widget->nitems)
				index += widget->ncols;
			highlight(widget, index);
		}
		break;
	case XK_Home:
	case XK_End:
	case XK_Up:
	case XK_Down:
	case XK_Left:
	case XK_Right:
hjkl:
		redrawall = True;
		if (ksym == XK_Home) {
			index = 0;
			widget->ydiff = 0;
			setrow(widget, 0);
			goto draw;
		}
		if (ksym == XK_End) {
			index = widget->nitems - 1;
			widget->ydiff = 0;
			setrow(widget, widget->nscreens - 1);
			goto draw;
		}
		if (widget->highlight == -1) {
			widget->highlight = 0;
			setrow(widget, 0);
		}
		if (ksym == XK_Up || ksym == XK_k) {
			index = widget->highlight - widget->ncols;
		} else if (ksym == XK_Down || ksym == XK_j) {
			if (widget->highlight / widget->ncols >= widget->nitems / widget->ncols)
				break;
			index = min(widget->nitems - 1, widget->highlight + widget->ncols);
		} else if (ksym == XK_Left || ksym == XK_h) {
			index = widget->highlight - 1;
		} else {
			index = widget->highlight + 1;
		}
		if (index == widget->highlight || index < 0 || index >= widget->nitems)
			break;
		row[0] = widget->highlight / widget->ncols;
		row[1] = index / widget->ncols;
		newrow = widget->row;
		for (i = 0; i < 2; i++) {
			int nrows_in_window = widget->h / widget->itemh;

			/*
			 * Try to make both previously highlighted item
			 * and new highlighted item visible.
			 */
			if (row[i] < newrow) {
				newrow = row[i];
			} else if (row[i] >= newrow + nrows_in_window) {
				newrow = row[i] - nrows_in_window + 1;
			}
		}
		if (widget->row != newrow) {
			widget->ydiff = 0;
			setrow(widget, newrow);
			redrawall = True;
		} else if (widget->row == index / widget->ncols) {
			widget->ydiff = 0;
			widget->redraw = True;
		}
draw:
		previtem = widget->highlight;
		highlight(widget, index);
		if (xev->state & ShiftMask)
			selectitems(widget, index, previtem);
		else if (xev->state & ControlMask)
			selectitem(widget, index, True, 0);
		if (redrawall)
			drawitems(widget);
		break;
	default:
		/*
		 * Check if the key symbol is a printable ASCII symbol.
		 * If they are, fallthrough if they are modified by
		 * Control.
		 *
		 * We're using some implementational knowledge here.
		 *
		 * The range of ASCII printable characters goes from
		 * 0x20 (space) to 0x7E (tilde).  Keysyms for ASCII
		 * symbols are thankfully encoded the same as their
		 * ASCII counterparts!
		 *
		 * That is, XK_A == 'A' == 0x41.
		 */
		if (ksym < XK_space || ksym > XK_asciitilde)
			break;
		if (!FLAG(xev->state, ControlMask)) {
			if (ksym == XK_h || ksym == XK_j || ksym == XK_k || ksym == XK_l)
				goto hjkl;
			break;
		}
		/* FALLTHROUGH */
	case XK_F1: case XK_F2: case XK_F3: case XK_F4: case XK_F5: case XK_F6:
	case XK_F7: case XK_F8: case XK_F9: case XK_F10: case XK_F11: case XK_F12:
	case XK_F13: case XK_Delete: case XK_BackSpace: case XK_Tab:
		/*
		 * User pressed either Control + ASCII Key, an F-key,
		 * Delete, Backspace or Tab.  We inform the calling
		 * module that such key is pressed for it to process
		 * it however wants.
		 */
		kstr = XKeysymToString(ksym);
		(void)snprintf(widget->ksymbuf, sizeof(widget->ksymbuf), "^%s", kstr);
		*text = widget->ksymbuf;
		*nitems = 0;
		if (widget->sel != NULL)
			*nitems = fillselitems(widget, selitems);
		else if ((xev->state & ShiftMask) && widget->highlight > 0)
			selitems[(*nitems)++] = widget->highlight;
		return WIDGET_KEYPRESS;
	}
	return WIDGET_NONE;
}

static void
compress_motion(Display *display, XEvent *event)
{
	XEvent next;

	if (event->type != MotionNotify)
		return;
	while (XPending(display)) {
		XPeekEvent(display, &next);
		if (next.type != MotionNotify)
			break;
		if (next.xmotion.window != event->xmotion.window)
			break;
		if (next.xmotion.subwindow != event->xmotion.subwindow)
			break;
		XNextEvent(display, event);
	}
}

static Bool
filter_event(Widget *widget, XEvent *ev)
{
	XWindowAttributes wattr;
	int newrow;

	widget->redraw = False;
	switch (ev->type) {
	case MotionNotify:
		compress_motion(widget->display, ev);
		return False;
	case CreateNotify:
		if (ev->xcreatewindow.parent != widget->window)
			break;
		if (ev->xcreatewindow.override_redirect)
			break;
		embed_set(widget, CurrentTime, ev->xcreatewindow.window);
		break;
	case ReparentNotify:
		if (ev->xreparent.parent != widget->window)
			break;
		if (ev->xreparent.override_redirect)
			break;
		embed_set(widget, CurrentTime, ev->xreparent.window);
		break;
	case MapRequest:
		if (ev->xmaprequest.parent != widget->window)
			break;
		if (!XGetWindowAttributes(widget->display, ev->xmaprequest.window, &wattr))
			break;
		if (!wattr.override_redirect)
			break;
		embed_set(widget, CurrentTime, ev->xmaprequest.window);
		break;
	case FocusIn:
		if (ev->xfocus.window != widget->window)
			break;
		embed_focus(widget, CurrentTime);
		break;
	case FocusOut:
		if (ev->xfocus.window != widget->window)
			break;
		if (ev->xfocus.detail == NotifyInferior)
			break;
		embed_unfocus(widget, CurrentTime);
		break;
	case MapNotify:
		if (ev->xmap.window != widget->child)
			break;
		embed_resize(widget);
		embed_focus(widget, CurrentTime);
		break;
	case UnmapNotify:
		if (ev->xunmap.window == widget->child)
			widget->child = None;
		break;
	case DestroyNotify:
		if (ev->xdestroywindow.window == widget->child)
			widget->child = None;
		if (ev->xdestroywindow.window != widget->window)
			break;
		widget->error = True;
		goto close;
	case ClientMessage:
		if (ev->xclient.window != widget->window)
			return False;
		if (ev->xclient.message_type != atoms[WM_PROTOCOLS])
			return False;
		if ((Atom)ev->xclient.data.l[0] != atoms[WM_DELETE_WINDOW])
			return False;
close:
		embed_close(widget, ev->xclient.data.l[1]);
		ev->type = CloseNotify;
		return False;
	case ConfigureNotify:
		if (ev->xconfigure.window != widget->window)
			break;
		if (widget->prompt != NULL)
			ctrlprompt_resize(widget->prompt, ev->xconfigure.width);
		if (calcsize(widget, ev->xconfigure.width, ev->xconfigure.height)) {
			if (widget->highlight < 0) {
				setrow(widget, 0);
			} else {
				newrow = widget->highlight / widget->ncols;
				newrow = min(newrow, widget->nscreens - 1);
				setrow(widget, newrow);
			}
			drawitems(widget);
		}
		drawstatusbar(widget);
		break;
	case PropertyNotify:
		if (ev->xproperty.state != PropertyNewValue)
			return False;
		if (ev->xproperty.window == widget->root &&
		    ev->xproperty.atom == XA_RESOURCE_MANAGER) {
			char *str;
			str = gettextprop(
				widget,
				widget->root,
				XA_RESOURCE_MANAGER,
				False
			);
			if (str == NULL)
				break;
			if (loadresources(widget, str)) {
				rescale(widget);
				/* the pictures the app asked for are of the old size */
				widget->rescaled = True;
			} else
				drawitems(widget);
			free(str);
			widget->redraw = True;
			break;
		}
		if (ev->xproperty.window == widget->window &&
		    ev->xproperty.atom == atoms[_CONTROL_GOTO]) {
			free(widget->gototext);
			widget->gototext = gettextprop(
				widget,
				widget->window,
				atoms[_CONTROL_GOTO],
				True
			);
		}
		return False;
	case SelectionRequest:
		if (ev->xselectionrequest.owner != widget->window)
			break;
		if (ev->xselectionrequest.selection == XA_PRIMARY)
			sendprimary(widget, ev);
		break;
	case SelectionClear:
		if (ev->xselectionclear.window != widget->window)
			break;
		if (ev->xselectionclear.selection == XA_PRIMARY)
			disownprimary(widget);
		break;
	default:
		return False;
	}
	endevent(widget);
	return True;
}

/*
 * Spring-loaded folders, as they behave.
 */

static long
msecsince(struct timespec *since)
{
	struct timespec now;

	(void)clock_gettime(CLOCK_MONOTONIC, &now);
	return (now.tv_sec - since->tv_sec) * 1000L
	     + (now.tv_nsec - since->tv_nsec) / 1000000L;
}

static void
napms(long ms)
{
	struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L };

	while (nanosleep(&ts, &ts) == -1 && errno == EINTR)
		;
}

static void
springreset(Widget *widget)
{
	if (widget->spring.index < 0 && widget->spring.fired < 0)
		return;
	widget->spring.index = -1;
	widget->spring.fired = -1;
	widget->spring.progress = 0.0;
	widget->spring.flash = False;
	widget->redraw = True;
}

static Bool
springable(Widget *widget, int index)
{
	if (widget->springdelay <= 0 || widget->springfn == NULL)
		return False;
	/*
	 * The parent directory springs open too, so that a drag can climb up
	 * the tree as well as down it, toward a sibling or a cousin of the
	 * directory it started from.
	 */
	if (index < 0 || index >= widget->nitems)
		return False;
	if ((widget->items[index].mode & MODE_MASK) != MODE_DIR)
		return False;
	/* a folder that is itself being carried is not a place to go into */
	if (widget->dragging && widget->issel != NULL && widget->issel[index] != NULL)
		return False;
	return True;
}

/*
 * Rectangles that zoom from one place of the screen to another, which is how a
 * window that was sprung open comes out of its folder and goes back into it.
 * They are drawn as frames of light in windows of their own, a few of them left
 * behind the newest as a trail; a compositor is not needed for them, but one
 * that is running makes the trail fade.
 */
static void
zoomrects(Widget *widget, XRectangle from, XRectangle to)
{
	/*
	 * Every rectangle is four bars, each a window of its own: a window cut
	 * to the shape of a frame would do with one, but a compositor that does
	 * not follow the shape of a window as it changes paints the whole of it.
	 */
	enum { NTRAIL = 4, NSTEPS = 11, STEPTIME = 13 };
	Window bars[NTRAIL][4];
	XRectangle trail[NTRAIL], r;
	int i, j, k, t, ntrail;
	double p;
	long opacity;

	t = max(widget->linewidth, 2);
	for (i = 0; i < NTRAIL; i++) {
		opacity = (long)(0xFFFFFFFFUL / NTRAIL * (NTRAIL - i));
		for (j = 0; j < 4; j++) {
			bars[i][j] = createwindow(
				widget, widget->root,
				(XRectangle){ 0, 0, 1, 1 }, 0, True
			);
			if (bars[i][j] == None)
				continue;
			XSetWindowBackgroundPixmap(
				widget->display, bars[i][j],
				widget->colors[(i == 0) ? SELECT_NOT : SELECT_YES]
				              [(i == 0) ? COLOR_ACCENT : COLOR_BG].pix
			);
			XChangeProperty(
				widget->display, bars[i][j],
				atoms[_NET_WM_WINDOW_OPACITY], XA_CARDINAL, 32,
				PropModeReplace, (unsigned char *)&opacity, 1
			);
		}
	}
	ntrail = 0;
	for (i = 1; i <= NSTEPS; i++) {
		p = (double)i / NSTEPS;
		p = p * p * (3.0 - 2.0 * p);            /* smooth step */
		r.x = from.x + (int)((to.x - from.x) * p);
		r.y = from.y + (int)((to.y - from.y) * p);
		r.width  = max(from.width  + (int)((to.width  - from.width)  * p), 2 * t + 1);
		r.height = max(from.height + (int)((to.height - from.height) * p), 2 * t + 1);
		/* the newest rectangle first, in the accent colour; then the older */
		memmove(&trail[1], &trail[0], (NTRAIL - 1) * sizeof(*trail));
		trail[0] = r;
		ntrail = min(ntrail + 1, NTRAIL);
		for (k = 0; k < ntrail; k++) {
			XRectangle q = trail[k];
			XRectangle edge[4] = {
				{ q.x, q.y, q.width, t },
				{ q.x, q.y + q.height - t, q.width, t },
				{ q.x, q.y + t, t, q.height - 2 * t },
				{ q.x + q.width - t, q.y + t, t, q.height - 2 * t },
			};
			for (j = 0; j < 4; j++) {
				if (bars[k][j] == None)
					continue;
				XMoveResizeWindow(
					widget->display, bars[k][j],
					edge[j].x, edge[j].y,
					max(edge[j].width, 1), max(edge[j].height, 1)
				);
				XMapRaised(widget->display, bars[k][j]);
			}
		}
		XFlush(widget->display);
		napms(STEPTIME);
	}
	for (i = 0; i < NTRAIL; i++)
		for (j = 0; j < 4; j++)
			if (bars[i][j] != None)
				XDestroyWindow(widget->display, bars[i][j]);
	XFlush(widget->display);
}

/* Where our window is on the screen. */
static XRectangle
windowrect(Widget *widget)
{
	Window child;
	int x = 0, y = 0;

	(void)XTranslateCoordinates(
		widget->display, widget->window, widget->root,
		0, 0, &x, &y, &child
	);
	return (XRectangle){ x, y, widget->winw, widget->winh };
}

/*
 * Spring the folder open: whoever opens windows is told to open one for it,
 * and the folder blinks while that window is being made, which is what a folder
 * that is about to open does.
 */
static void
springfire(Widget *widget, int index)
{
	XRectangle r;
	Window child;
	int x, y, i;

	widget->spring.fired = index;
	if (!iconrect(widget, index, &r))
		return;
	if (!XTranslateCoordinates(
		widget->display, widget->window, widget->root,
		r.x, r.y, &x, &y, &child
	))
		return;
	widget->springfn(
		widget->springarg, index, (unsigned long)widget->window,
		x, y, r.width, r.height
	);
	for (i = 0; i < 4; i++) {
		widget->spring.flash = (i % 2 == 0);
		commitdraw(widget);
		napms(55);
	}
	widget->spring.flash = False;
	widget->spring.progress = 0.0;
	widget->redraw = True;
}

/*
 * The drag is over the item `index` of our window, or over none of them when it
 * is negative; this is told to us every time the drag moves, and every DND_TICK
 * milliseconds while it holds still.
 */
static void
springhover(Widget *widget, int index)
{
	long elapsed;

	if (!springable(widget, index))
		index = -1;
	if (index != widget->spring.index) {
		widget->spring.index = index;
		widget->spring.fired = -1;
		widget->spring.progress = 0.0;
		(void)clock_gettime(CLOCK_MONOTONIC, &widget->spring.since);
		widget->redraw = True;
		return;
	}
	if (index < 0 || widget->spring.fired == index)
		return;
	elapsed = msecsince(&widget->spring.since);
	widget->spring.progress = (double)elapsed / widget->springdelay;
	if (widget->spring.progress > 1.0)
		widget->spring.progress = 1.0;
	widget->redraw = True;
	if (elapsed >= widget->springdelay)
		springfire(widget, index);
}

/* Whether a window that we sprung open is still there. */
static Bool
springchildalive(Widget *widget)
{
	XWindowAttributes wa;
	unsigned char *data = NULL;
	unsigned long n, after;
	Atom type;
	Window child;
	int format;
	Bool alive = False;

	if (XGetWindowProperty(
		widget->display, widget->window,
		atoms[_XFILES_SPRING_CHILD], 0, 1, False, XA_WINDOW,
		&type, &format, &n, &after, &data
	) != Success)
		return False;
	if (data != NULL && n == 1 && format == 32) {
		child = (Window)((unsigned long *)data)[0];
		if (child != None && XGetWindowAttributes(widget->display, child, &wa))
			alive = True;
	}
	if (data != NULL)
		XFree(data);
	return alive;
}

/* Tell the window that sprung us open that we are no longer its to wait for. */
static void
springdetach(Widget *widget)
{
	if (widget->springparent == None)
		return;
	XDeleteProperty(widget->display, widget->springparent, atoms[_XFILES_SPRING_CHILD]);
	XFlush(widget->display);
	widget->springparent = None;
}

/* Close a window that was sprung open: it goes back into its folder. */
static void
springclose(Widget *widget)
{
	XRectangle r;

	r = windowrect(widget);
	springdetach(widget);
	XUnmapWindow(widget->display, widget->window);
	XFlush(widget->display);
	if (widget->springorigin.width > 0)
		zoomrects(widget, r, widget->springorigin);
}

/*
 * Whether a window that was sprung open is done with: the drag is over, or the
 * pointer left it and is not in a window that it sprung open in its turn.  It
 * is looked at every SPRING_TICK milliseconds, and is given a few of them before
 * it is closed, for a drag that slips over an edge for a moment does not mean
 * to leave, and the end of a drag that dropped here is still on its way.
 */
static Bool
springcheck(Widget *widget)
{
	Window rootret, childret;
	XRectangle r;
	unsigned int mask;
	int rx, ry, wx, wy;

	if (!XQueryPointer(
		widget->display, widget->root, &rootret, &childret,
		&rx, &ry, &wx, &wy, &mask
	))
		return False;
	if (XPending(widget->display) > 0)
		return False;           /* the drop may be among them */
	if (!(mask & (Button1Mask | Button2Mask | Button3Mask))) {
		if (++widget->springidle < SPRING_RELEASE)
			return False;
		springclose(widget);
		return True;
	}
	widget->springidle = 0;
	r = windowrect(widget);
	if ((rx >= r.x && rx < r.x + r.width && ry >= r.y && ry < r.y + r.height)
	    || springchildalive(widget)) {
		widget->springout = 0;
		return False;
	}
	if (++widget->springout < SPRING_LEAVE)
		return False;
	springclose(widget);
	return True;
}

/* A drop came into a window that was sprung open: it is a window like any other. */
static void
springsettle(Widget *widget)
{
	if (!widget->springloaded)
		return;
	widget->springloaded = False;
	widget->springdropped = True;
	springdetach(widget);
	widget->redraw = True;
}

static int
dnd_event_handler(XEvent *event, void *arg)
{
	Widget *widget = arg;
	int index, x, y;
	static Time lasttime = 0;

	if (filter_event(widget, event))
		return 0;
	if (event->type == LeaveNotify && event->xcrossing.window == widget->window) {
		springreset(widget);
		endevent(widget);
		return 0;
	}
	if (event->type != MotionNotify)
		return 0;
	if (event->xmotion.window != widget->window) {
		/* the drag went over to another window */
		springreset(widget);
		endevent(widget);
		return 0;
	}
	x = event->xmotion.x;
	y = event->xmotion.y;
	index = getitemundercursor(widget, x, y);
	if (!widget->springarmed &&
	    abs(event->xmotion.x_root - widget->armx) +
	    abs(event->xmotion.y_root - widget->army) > widget->dragthreshold)
		widget->springarmed = True;
	springhover(widget, widget->springarmed ? index : -1);
	if (index < 0)
		index = 0;
	highlight(widget, index);
	if (lasttime + SCROLL_TIME <= event->xmotion.time) {
		if (y < widget->scrollstep)
			scroll(widget, -widget->scrollstep);
		else if (y >= widget->h - widget->scrollstep)
			scroll(widget, +widget->scrollstep);
		lasttime = event->xmotion.time;
	}
	endevent(widget);
	return 0;
}

/*
 * event loops
 */

static int
nextevent(Widget *widget, XEvent *ev, int timeout)
{
	static struct timespec lasttime = { 0 };
	struct pollfd pfd = {
		.fd = widget->fd,
		.events = POLLIN,
	};

	endevent(widget); /* end of previous event */
	for (;;) {
		if (is_timed_out(&lasttime, timeout))
			return TimeoutNotify;
		if (XPending(widget->display) == 0)
			if (poll(&pfd, 1, timeout?timeout:-1) <= 0)
				continue;
		(void)XNextEvent(widget->display, ev);
		if (!filter_event(widget, ev))
			return ev->type;
	}
}

static WidgetEvent
scrollmode(Widget *widget, Time lasttime, int clickx, int clicky)
{
	XEvent ev;
	int grabpos, pos;
	Bool went_out = False;

	drawscroller(widget, gethandlepos(widget));
	XMoveWindow(
		widget->display, widget->scroller,
		clickx - widget->scrollersize / 2 - 1,
		clicky - widget->scrollersize / 2 - 1
	);
	XMapRaised(widget->display, widget->scroller);
	/* grab on scroller; so motion position is relative to it */
	if (XGrabPointer(
		widget->display, widget->scroller, False,
		ButtonReleaseMask | ButtonPressMask | PointerMotionMask,
		GrabModeAsync, GrabModeAsync, None, None, lasttime
	) != GrabSuccess)
		goto done;
	pos = 0;
	for (;;) switch (nextevent(widget, &ev, SCROLL_TIME)) {
	case TimeoutNotify:
		if (pos < 0)
			scroll(widget, pos);
		else if (pos > widget->scrollersize)
			scroll(widget, pos - widget->scrollersize);
		continue;
	case FocusIn:
	case FocusOut:
		goto done;
	case MotionNotify:
		if (ev.xmotion.y < 0)
			pos = ev.xmotion.y;
		else if (ev.xmotion.y > widget->scrollersize)
			pos = ev.xmotion.y - widget->scrollersize;
		else
			continue;
		went_out = True;
		continue;
	case ButtonRelease:
		if (ev.xbutton.button == Button4 || ev.xbutton.button == Button5)
			scroll(widget, (ev.xbutton.button == Button4 ? -widget->scrollstep : +widget->scrollstep));
		if (ev.xbutton.button == Button1 || ev.xbutton.button == Button3)
			goto done;
		if (ev.xbutton.button == Button2 && went_out)
			goto done;
		continue;
	case ButtonPress:
		if (ev.xbutton.button == Button4 || ev.xbutton.button == Button5)
			continue;
		if (ev.xbutton.button != Button1)
			goto done;
		/* return if press is outside scroller */
		if (ev.xbutton.x < 0 || ev.xbutton.x >= widget->scrollersize)
			goto done;
		if (ev.xbutton.y < 0 || ev.xbutton.y >= widget->scrollersize)
			goto done;
		went_out = False;
		grabpos = gethandlepos(widget);
		if (ev.xbutton.y < grabpos || ev.xbutton.y > grabpos + widget->handlew)
			grabpos = widget->handlew / 2;
		else
			grabpos = ev.xbutton.y - grabpos;
		scrollerset(widget, ev.xbutton.y - grabpos);
		while (nextevent(widget, &ev, SCROLL_TIME) != ButtonRelease)
			if (ev.type == MotionNotify)
				scrollerset(widget, ev.xmotion.y - grabpos);
		continue;
	}
done:
	XUngrabPointer(widget->display, lasttime);
	XUnmapWindow(widget->display, widget->scroller);
	return WIDGET_NONE;
}

static WidgetEvent
selmode(Widget *widget, int shift, int clickx, int clicky)
{
	XEvent ev;
	int rectrow, rectydiff, ownsel;
	int x = clickx;
	int y = clicky;

	highlight(widget, 0);
	rectrow = widget->row;
	rectydiff = widget->ydiff;
	ownsel = False;
	if (!shift)
		unselectitems(widget);
	for (;;) switch (nextevent(widget, &ev, SCROLL_TIME)) {
	case CloseNotify:
		return WIDGET_CLOSE;
	case TimeoutNotify:
		if (y >= 0 && y < widget->h)
			continue;
		if (scroll(widget, (y > 0 ? +1 : -1) * widget->scrollersize))
			goto motion;
		continue;
	case ButtonPress:
	case ButtonRelease:
		goto done;
	case MotionNotify:
		x = ev.xmotion.x;
		y = ev.xmotion.y;
motion:
		rectdraw(widget, rectrow, rectydiff, clickx, clicky, x, y);
		if (rectselect(widget, rectrow, rectydiff, clickx, clicky, x, y))
			ownsel = True;
		continue;
	}
done:
	rectclear(widget);
	commitrectsel(widget);
	commitdraw(widget);
	if (ownsel)
		ownprimary(widget, ev.xbutton.time);
	return WIDGET_NONE;
}

static WidgetEvent
dragmode(Widget *widget, Time timestamp, int index, int *selitems, int *nitems)
{
	struct ctrldnd_drop drop;
	unsigned char *plainbuf, *uribuf;
	ssize_t plainsize, urisize;
	Window dragwin;

	if (index < 1 || widget->sel == NULL)
		return WIDGET_NONE;
	plainsize = fillclipboard(widget, &plainbuf, False);
	urisize = fillclipboard(widget, &uribuf, True);
	if (plainsize < 0 || urisize < 0)
		return WIDGET_NONE;
	dragwin = create_dragwin(widget, index),
	widget->dragging = True;
	drop = ctrldnd_drag(
		widget->display, widget->screen, timestamp, dragwin,
		(struct ctrldnd_data[]){
			{
				.data   = uribuf,
				.size   = urisize,
				.target = atoms[TEXT_URI_LIST],
			},
			{
				.data   = plainbuf,
				.size   = plainsize,
				.target = atoms[UTF8_STRING],
			},
			{
				.data   = plainbuf,
				.size   = plainsize,
				.target = XA_STRING,
			},
		},
		3, CTRLDND_ANYACTION, DND_TICK,
		dnd_event_handler, widget
	);
	widget->dragging = False;
	springreset(widget);
	if (dragwin != None)
		(void)XDestroyWindow(widget->display, dragwin);
	if (widget->dragpix != None) {
		/* the window that showed it is gone; the pixmap is ours again */
		(void)XFreePixmap(widget->display, widget->dragpix);
		widget->dragpix = None;
	}
	if (drop.window != widget->window)
		return WIDGET_NONE;
	/* user dropped items on widget's own window */
	index = getitemundercursor(widget, drop.x, drop.y);
	highlight(widget, index);
	if (index < 1 || index >= widget->nitems)
		return WIDGET_NONE;
	if (widget->issel[index] != NULL)
		return WIDGET_NONE;     /* dont drop item on itself */
	/*
	 * First item is the one where user has dropped.
	 * Following items are the ones being dropped.
	 */
	selitems[0] = index;
	*nitems = fillselitems(widget, &selitems[1]);
	(*nitems)++;
	switch (drop.action) {
	case CTRLDND_MOVE: return WIDGET_DROPMOVE;
	case CTRLDND_COPY: return WIDGET_DROPCOPY;
	case CTRLDND_LINK: return WIDGET_DROPLINK;
	default:           return WIDGET_DROPASK;
	}
}

static WidgetEvent
mainmode(Widget *widget, int *selitems, int *nitems, char **text)
{
	XEvent ev;
	Time lasttime = 0;
	int clickx = 0;
	int clicky = 0;
	int clicki = -1;
	Bool dragging = False;
	WidgetEvent event;
	struct ctrldnd_drop drop;

	for (;;) switch (nextevent(widget, &ev, widget->springloaded ? SPRING_TICK : 0)) {
	case CloseNotify:
		return WIDGET_CLOSE;
	case TimeoutNotify:
		if (widget->springloaded && springcheck(widget))
			return WIDGET_CLOSE;
		continue;
	case PropertyNotify:
		if (widget->gototext != NULL) {
			*text = widget->gototext;
			return WIDGET_GOTO;
		}
		if (widget->rescaled) {
			widget->rescaled = False;
			return WIDGET_INTERNAL;
		}
		continue;
	case KeyPress:
		if (ev.xkey.window != widget->window)
			continue;
		event = keypress(widget, &ev.xkey, selitems, nitems, text);
		if (event != WIDGET_NONE)
			return event;
		continue;
	case ButtonPress:
		clickx = ev.xbutton.x;
		clicky = ev.xbutton.y;
		dragging = False;
		if (ev.xbutton.window != widget->window)
			continue;
		if (ev.xbutton.button == Button1) {
			clicki = mouse1click(widget, &ev.xbutton);
		} else if (ev.xbutton.button == Button4 || ev.xbutton.button == Button5) {
			scroll(widget, (ev.xbutton.button == Button4 ? -widget->scrollstep : +widget->scrollstep));
			widget->redraw = True;
		} else if (ev.xbutton.button == Button2) {
			event = scrollmode(widget, ev.xmotion.time, ev.xmotion.x, ev.xmotion.y);
			if (event != WIDGET_NONE)
				return event;
		} else if (ev.xbutton.button == Button3) {
			if (mouse3click(widget, ev.xbutton.x, ev.xbutton.y) > 0)
				*nitems = fillselitems(widget, selitems);
			widget->redraw = True;
			XUngrabPointer(widget->display, ev.xbutton.time);
			XFlush(widget->display);
			return WIDGET_CONTEXT;
		}
		continue;
	case ButtonRelease:
		if (ev.xbutton.window != widget->window)
			continue;
		if (ev.xbutton.button == 8)
			return WIDGET_PREV;
		if (ev.xbutton.button == 9)
			return WIDGET_NEXT;
		if (ev.xbutton.button != Button1)
			continue;
		dragging = False;
		if (clicki < 0 ||
		    (ev.xbutton.state & (ControlMask | ShiftMask)) ||
		    ev.xbutton.time - lasttime > DOUBLECLICK) {
			lasttime = ev.xbutton.time;
			continue;
		}
		highlight(widget, getitemundercursor(widget, ev.xbutton.x, ev.xbutton.y));
		if (widget->highlight >= 0) {
			selitems[0] = widget->highlight;
			*nitems = 1;
		} else {
			*nitems = fillselitems(widget, selitems);
		}
		return WIDGET_OPEN;
	case MotionNotify: {
		int dx = ev.xmotion.x - clickx;
		int dy = ev.xmotion.y - clicky;
		int threshold = widget->dragthreshold;

		if (ev.xmotion.window != widget->window)
			continue;
		if (!(ev.xmotion.state & Button1Mask))
			continue;
		/* the pointer must move away from where it was pressed */
		if (dx * dx + dy * dy < threshold * threshold) {
			dragging = False;
			continue;
		}
		if (clicki == 0)
			continue;
		/*
		 * A finger tapping a touchpad moves the pointer a little, and
		 * once a drag starts the pointer is grabbed: the release of the
		 * button is swallowed and the tap never opens anything.  So take
		 * the pointer away only when it keeps moving away from where it
		 * was pressed, which a drag does and a tap does not.
		 */
		if (!dragging) {
			dragging = True;
			continue;
		}
		if (clicki == -1)
			event = selmode(widget, ev.xmotion.state & (ShiftMask | ControlMask), clickx, clicky);
		else
			event = dragmode(widget, ev.xmotion.time, clicki, selitems, nitems);
		clicki = -1;
		dragging = False;
		if (event != WIDGET_NONE)
			return event;
		continue;
	}
	case ClientMessage: {
		WidgetEvent dropped;

		/*
		 * A drop is read as a list of URIs when the one who drags can
		 * send it that way, for a URI is the only shape in which a name
		 * with a space or a newline in it survives the wire; a drop that
		 * knows no URIs is read as the plain paths XFiles itself writes.
		 */
		drop = ctrldnd_getdrop(
			&ev, &atoms[TEXT_URI_LIST], 2,
			CTRLDND_ANYACTION, DND_TICK,
			dnd_event_handler, widget
		);
		springreset(widget);
		endevent(widget);
		dropped = WIDGET_NONE;
		if (drop.window == widget->window && drop.content.size > 0) {
			*nitems = 1;
			selitems[0] = getitemundercursor(widget, drop.x, drop.y);
			switch (drop.action) {
			case CTRLDND_MOVE: dropped = WIDGET_DROPMOVE; break;
			case CTRLDND_COPY: dropped = WIDGET_DROPCOPY; break;
			case CTRLDND_LINK: dropped = WIDGET_DROPLINK; break;
			default:           dropped = WIDGET_DROPASK; break;
			}
		}
		if (dropped == WIDGET_NONE) {
			XFree(drop.content.data);
			continue;
		}
		springsettle(widget);
		/*
		 * Whoever polls the widget reads the content of the drop after
		 * we return, so keep it around; it is given back when the next
		 * drop replaces it or when the widget is freed.  What comes over
		 * the wire need not end in anything, and the program that reads
		 * it looks for the end of it, so it is kept as a line of writing
		 * of our own.
		 */
		free(widget->droptext);
		widget->droptext = emalloc((size_t)drop.content.size + 1);
		memcpy(widget->droptext, drop.content.data, (size_t)drop.content.size);
		widget->droptext[drop.content.size] = '\0';
		XFree(drop.content.data);
		*text = widget->droptext;
		return dropped;
	}
	}
	return WIDGET_CLOSE;
}

/*
 * widget initializers
 */

static int
initxconn(Widget *widget, struct Options *options)
{
	static char *atom_names[] = {
#define X(atom, name) [atom] = name ? name : #atom,
		ATOMS
#undef  X
	};
	static struct {
		const char *class, *name;
	} resourceids[] = {
#define X(res, s1, s2) [res] = { .class = s1, .name = s2, },
		RESOURCES
#undef  X
	};
	int i;

	(void)options;
	ctrlfnt_init();
	if (!XInitThreads()) {
		warnx("could not initialize support for threads");
		return RETURN_FAILURE;
	}
	if (!setlocale(LC_CTYPE, "") || !XSupportsLocale()) {
		warnx("could not set locale");
	}
	if ((widget->display = XOpenDisplay(NULL)) == NULL) {
		warnx("could not connect to X server");
		return RETURN_FAILURE;
	}
	widget->screen = DefaultScreen(widget->display);
	widget->root = RootWindow(widget->display, widget->screen);
	widget->fd = XConnectionNumber(widget->display);
	if (fcntl(widget->fd, F_SETFD, FD_CLOEXEC) == RETURN_FAILURE) {
		warnx("could not set connection to X server to close on exec");
		return RETURN_FAILURE;
	}
	if (!XInternAtoms(widget->display, atom_names, NATOMS, False, atoms)) {
		warnx("could not intern X atoms");
		return RETURN_FAILURE;
	}
	XrmInitialize();
	widget->application.class = XrmPermStringToQuark(options->class);
	widget->application.name = XrmPermStringToQuark(options->name);
	for (i = 0; i < NRESOURCES; i++) {
		widget->resources[i].class = XrmPermStringToQuark(resourceids[i].class);
		widget->resources[i].name = XrmPermStringToQuark(resourceids[i].name);
	}
	(void)XSetErrorHandler(error_handler);
	return RETURN_SUCCESS;
}

static int
initvisual(Widget *widget, struct Options *options)
{
	XVisualInfo vinfo;
	Colormap colormap;
	int success;

	(void)options;
	success = XMatchVisualInfo(
		widget->display,
		widget->screen,
		32,             /* preferred depth */
		TrueColor,
		&vinfo
	);
	colormap = success ? XCreateColormap(
		widget->display,
		widget->root,
		vinfo.visual,
		AllocNone
	) : None;
	if (success && colormap != None) {
		widget->colormap = colormap;
		widget->visual = vinfo.visual;
		widget->depth = vinfo.depth;
	} else {
		widget->colormap = DefaultColormap(
			widget->display,
			widget->screen
		);
		widget->visual = DefaultVisual(
			widget->display,
			widget->screen
		);
		widget->depth = DefaultDepth(
			widget->display,
			widget->screen
		);
	}
	widget->format = XRenderFindVisualFormat(
		widget->display,
		widget->visual
	);
	if (widget->format == NULL)
		goto error;
	widget->alpha_format = XRenderFindStandardFormat(
		widget->display,
		PictStandardA8
	);
	if (widget->alpha_format == NULL)
		goto error;
	return RETURN_SUCCESS;
error:
	warnx("could not find XRender visual format");
	return RETURN_FAILURE;
}

static int
initscale(Widget *widget, struct Options *options)
{
	/*
	 * The sizes of the interface are needed before the window exists, for
	 * the window itself has one of them; the resources are read again once
	 * the theme is set, which is when the colours have pictures to be
	 * drawn with.
	 */
	(void)options;
	(void)loadresources(widget, XResourceManagerString(widget->display));
	return RETURN_SUCCESS;
}

static int
initwindow(Widget *widget, struct Options *options)
{
	XRectangle geometry;
	pid_t pid = getpid();
	int sizehints;
	char buf[16]; /* 16: enough for digits in 32-bit number + final '\0' */

	sizehints = getgeometry(widget, &geometry);
	widget->winw = geometry.width;
	widget->winh = geometry.height;
	/* a size the user asked for is a size we leave alone forever */
	if (FLAG(sizehints, USSize))
		widget->dfltwinw = widget->dfltwinh = 0;
	widget->window = createwindow(
		widget,
		widget->root,
		geometry,
		SubstructureRedirectMask | SubstructureNotifyMask |
		StructureNotifyMask | PropertyChangeMask | FocusChangeMask |
		KeyPressMask | KeyReleaseMask |
		PointerMotionMask | ButtonReleaseMask | ButtonPressMask,
		False
	);
	if (widget->window == None) {
		warnx("could not create window");
		return RETURN_FAILURE;
	}
	widget->scroller = createwindow(
		widget,
		widget->window,
		(XRectangle){.width = widget->scrollersize, .height = widget->scrollersize},
		ButtonReleaseMask | ButtonPressMask | PointerMotionMask,
		True
	);
	if (widget->scroller == None) {
		warnx("could not create window");
		return RETURN_FAILURE;
	}
	widget->gc = XCreateGC(widget->display, widget->window, 0, NULL);
	if (widget->gc == NULL) {
		warnx("could not create graphics context");
		return RETURN_FAILURE;
	}
	(void)XSetWMProtocols(
		widget->display,
		widget->window,
		&atoms[WM_DELETE_WINDOW],
		1
	);
	(void)XmbSetWMProperties(
		widget->display,
		widget->window,
		options->class,
		options->class,
		options->argv,
		options->argc,
		&(XSizeHints){ .flags = sizehints },
		NULL,
		&(XClassHint){
			.res_class = (char *)options->class,
			.res_name = (char *)options->name,
		}
	);
	(void)XChangeProperty(
		widget->display,
		widget->window,
		atoms[_NET_WM_NAME],
		atoms[UTF8_STRING],
		8,
		PropModeReplace,
		(unsigned char *)options->class,
		strlen(options->class)
	);
	(void)XChangeProperty(
		widget->display,
		widget->window,
		atoms[_NET_WM_WINDOW_TYPE],
		XA_ATOM,
		32,
		PropModeReplace,
		(unsigned char *)&atoms[_NET_WM_WINDOW_TYPE_NORMAL],
		1
	);
	(void)XChangeProperty(
		widget->display,
		widget->window,
		atoms[_NET_WM_PID],
		XA_CARDINAL,
		32,
		PropModeReplace,
		(unsigned char *)&pid,
		1
	);
	(void)snprintf(buf, LEN(buf), "%lu", (unsigned long)widget->window);
	if (setenv("WINDOWID", buf, True) == RETURN_FAILURE)
		warn("setenv");
	ctrldnd_announce(widget->display, widget->window);
	return RETURN_SUCCESS;
}

static int
inittheme(Widget *widget, struct Options *options)
{
	int i, j;

	(void)options;
	resetlayer(
		widget,
		LAYER_SCROLLER,
		widget->scrollersize,
		widget->scrollersize
	);
	for (i = 0; i < SELECT_LAST; i++) {
		for (j = 0; j < COLOR_LAST; j++) {
			widget->colors[i][j].pix = XCreatePixmap(
				widget->display,
				widget->window,
				1, 1,
				widget->depth
			);
			if (widget->colors[i][j].pix == None) {
				goto error;
			}
			widget->colors[i][j].pict = XRenderCreatePicture(
				widget->display,
				widget->colors[i][j].pix,
				widget->format,
				CPRepeat,
				&(XRenderPictureAttributes){
					.repeat = RepeatNormal,
				}
			);
			if (widget->colors[i][j].pict == None) {
				goto error;
			}
			XRenderFillRectangle(
				widget->display,
				PictOpSrc,
				widget->colors[i][j].pict,
				&widget->colors[i][j].chans,
				0, 0, 1, 1
			);
		}
	}
	/*
	 * The colours we stored before the window existed are drawn now that their
	 * pictures do, and the resources may name colours we did not have then.
	 */
	(void)loadresources(widget, XResourceManagerString(widget->display));
	if (widget->fontset == NULL)
		setfont(widget);
	if (widget->fontset == NULL) {
		warnx("could not load any font");
		return RETURN_FAILURE;
	}
	return RETURN_SUCCESS;
error:
	warnx("could not create XRender picture");
	return RETURN_FAILURE;
}

static int
initicons(Widget *widget, struct Options *options)
{
	(void)options;
	return loadicons(widget);
}

static int
initstreams(Widget *widget, struct Options *options)
{
	struct clipboard *clips[] = {
		&widget->plainclip,
		&widget->uriclip,
	};

	(void)options;
	for (size_t i = 0; i < LEN(clips); i++) {
		clips[i]->buf = NULL;
		clips[i]->size = 0;
		clips[i]->filled = False;
		clips[i]->stream = open_memstream(
			(char **)&clips[i]->buf,
			&clips[i]->size
		);
		if (clips[i]->stream == NULL) {
			warn("open_memstream");
			return RETURN_FAILURE;
		}
	}
	return RETURN_SUCCESS;
}

static int
initmisc(Widget *widget, struct Options *options)
{
	(void)options;

	/*
	 * The progress/half-busy cursor (rendered as the regular
	 * pointing cursor with a spinning wheel or hourglass) is used
	 * to indicate that some computation is in progress, but the
	 * program still responds to user input.
	 *
	 * There is no default name for such cursor; and each theme may
	 * use a different name for it.  We try all these possibilities
	 * in turn.
	 *
	 * If all fail, we fallback to XC_watch, from default X11 cursor
	 * set.  It is mostly used to show that a program is busy and is
	 * unresponsive to user input.
	 */
	for (int i = 0; i < 3; i++) {
		static char *names[] = {
			"progress", "half-busy", "left_ptr_watch"
		};

		widget->busycursor = XcursorLibraryLoadCursor(
			widget->display, names[i]
		);
		if (widget->busycursor != None)
			break;
	}
	if (widget->busycursor == None)
		widget->busycursor = XCreateFontCursor(widget->display, XC_watch);

	/*
	 * Detect property changes on root to watch X Resources.
	 */
	(void)XSelectInput(widget->display, widget->root, PropertyChangeMask);

	/*
	 * No need to check for errors here:
	 * If cursor is None, XDefineCursor(3) fallback to default cursor.
	 * If not watching resources, we'll just not reload theme on the fly.
	 */
	return RETURN_SUCCESS;
}

/*
 * public routines
 */

void
widget_free(Widget *widget)
{
	int i, j;

	if (widget == NULL)
		return;
	cleanwidget(widget);
	if (widget->xim != NULL)
		XCloseIM(widget->xim);
	for (i = 0; i < widget->nicons; i++)
		freeicon(widget, i);
	for (i = 0; i < SELECT_LAST; i++) {
		for (j = 0; j < COLOR_LAST; j++) {
			if (widget->colors[i][j].pict != None) {
				XRenderFreePicture(
					widget->display,
					widget->colors[i][j].pict
				);
			}
			if (widget->colors[i][j].pix != None) {
				XFreePixmap(
					widget->display,
					widget->colors[i][j].pix
				);
			}
		}
	}
	for (i = 0; i < LAYER_LAST; i++) {
		if (widget->layers[i].pict != None) {
			XRenderFreePicture(
				widget->display,
				widget->layers[i].pict
			);
		}
		if (widget->layers[i].pix != None) {
			XFreePixmap(
				widget->display,
				widget->layers[i].pix
			);
		}
	}
	free(widget->icons);
	free(widget->droptext);
	free((char *) widget->facename);
	free(widget->iconcolors);
	if (widget->plainclip.stream != NULL)
		fclose(widget->plainclip.stream);
	if (widget->uriclip.stream != NULL)
		fclose(widget->uriclip.stream);
	if (widget->plainclip.buf != NULL)
		free(widget->plainclip.buf);
	if (widget->uriclip.buf != NULL)
		free(widget->uriclip.buf);
	if (widget->busycursor != None)
		XFreeCursor(widget->display, widget->busycursor);
	if (widget->fontset != NULL)
		ctrlfnt_free(widget->fontset);
	if (widget->namepix != None)
		XFreePixmap(widget->display, widget->namepix);
	if (widget->namepict != None)
		XRenderFreePicture(widget->display, widget->namepict);
	if (widget->dragpix != None)
		XFreePixmap(widget->display, widget->dragpix);
	if (widget->scroller != None)
		XDestroyWindow(widget->display, widget->scroller);
	if (widget->window != None)
		XDestroyWindow(widget->display, widget->window);
	if (widget->colormap != None)
		XFreeColormap(widget->display, widget->colormap);
	if (widget->gc != NULL)
		XFreeGC(widget->display, widget->gc);
	if (widget->display != NULL)
		XCloseDisplay(widget->display);
	free(widget);
}

Widget *
widget_create(const char *class, const char *name, int argc, char *argv[], const char *resources[])
{
	Widget *widget;
	size_t i;
	struct Options options = {
		.class = class,
		.name = name,
		.argc = argc,
		.argv = argv,
	};
	int (*initsteps[])(Widget *, struct Options *) = {
		initxconn,
		initvisual,
		initscale,
		initwindow,
		inittheme,
		initicons,
		initstreams,
		initmisc,
	};

	if ((widget = malloc(sizeof(*widget))) == NULL) {
		warn("malloc");
		return NULL;
	}

#define COLOR(r,g,b) ((XRenderColor){ \
	.red = 0x##r##FF, .green = 0x##g##FF, .blue = 0x##b##FF, .alpha = 0xFFFF \
	})
	*widget = (Widget){
		.class = class,
		/*
		 * A dark screen with light writing, for the icons of the set glow
		 * rather than reflect; the colours are the ones of a fluorescent
		 * tube, which is what the interface is meant to look like.
		 */
		.colors[SELECT_NOT][COLOR_BG].chans = COLOR(00,00,00),
		.colors[SELECT_NOT][COLOR_FG].chans = COLOR(FF,FF,FF),
		.colors[SELECT_NOT][COLOR_ACCENT].chans = COLOR(FF,FF,66),
		.colors[SELECT_YES][COLOR_BG].chans = COLOR(66,CC,FF),
		.colors[SELECT_YES][COLOR_FG].chans = COLOR(FF,FF,FF),
		.tints[TINT_ICON]  = COLOR(66,FF,FF),
		.tints[TINT_DIR]   = COLOR(66,CC,FF),
		.tints[TINT_EXEC]  = COLOR(66,FF,66),
		.tints[TINT_MEDIA] = COLOR(CC,66,FF),
		.tints[TINT_ALERT] = COLOR(FF,66,66),
		.tints[TINT_SCIENCE] = COLOR(FF,AA,33),
		.facesize = 10.0 * UI_SCALE,
		.labelsize = 8.0 * UI_SCALE,     /* a caption, not a headline */
		.status_enable = True,
		.spatial_browse = True,
		.opacity = 0xFFFF,
		.lock = PTHREAD_MUTEX_INITIALIZER,
		.highlight = -1,
		.cliresources = resources,
		.spring.index = -1,
		.spring.fired = -1,
		.springdelay = SPRING_DELAY,
		.springkeep = True,
		.springarmed = True,
	};
	for (i = 0; i < LEN(initsteps); i++) {
		if ((*initsteps[i])(widget, &options) == RETURN_FAILURE) {
			widget_free(widget);
			return NULL;
		}
	}
	return widget;
}

int
widget_set(Widget *widget, const char *cwd, const char *title, Item items[], size_t nitems, Scroll *scrl)
{
	widget->isset = True;
	XUndefineCursor(widget->display, widget->window);
	cleanwidget(widget);
	widget->items = items;
	widget->nitems = nitems;
	if (scrl == NULL) {
		widget->highlight = -1;
		widget->ydiff = 0;
		widget->row = 0;
	} else {
		if (scrl->highlight < widget->nitems)
			widget->highlight = scrl->highlight;
		else
			widget->highlight = widget->nitems - 1;
		widget->ydiff = scrl->ydiff;
		widget->row = scrl->row;
	}
	widget->title = title;
	(void)calcsize(widget, -1, -1);
	if (scrl != NULL && widget->row >= widget->nscreens) {
		widget->ydiff = 0;
		setrow(widget, widget->nscreens - 1);
	}
	if ((widget->issel = calloc(widget->nitems, sizeof(*widget->issel))) == NULL) {
		warn("calloc");
		goto error;
	}
	if ((widget->linelen = calloc(widget->nitems, sizeof(*widget->linelen))) == NULL) {
		warn("calloc");
		goto error;
	}
	if ((widget->nlines = calloc(widget->nitems, sizeof(*widget->nlines))) == NULL) {
		warn("calloc");
		goto error;
	}
	if ((widget->thumbs = calloc(widget->nitems, sizeof(*widget->thumbs))) == NULL) {
		warn("calloc");
		goto error;
	}
	widget->thumbhead = NULL;
	settitle(widget);
	drawitems(widget);
	drawstatusbar(widget);
	commitdraw(widget);
	XChangeProperty(
		widget->display,
		widget->window,
		atoms[_CONTROL_CWD],
		atoms[UTF8_STRING],
		8,
		PropModeReplace,
		(unsigned char *)cwd,
		strlen(cwd)
	);
	return RETURN_SUCCESS;
error:
	cleanwidget(widget);
	return RETURN_FAILURE;
}

void
widget_map(Widget *widget)
{
	XWindowAttributes wa;
	Window rootret, childret;
	unsigned int mask;
	int px, py, wx, wy, x, y, i;
	long usertime = 0;

	if (!widget->springloaded && widget->springorigin.width > 0) {
		/*
		 * A folder opened with a double click comes out of its icon as
		 * a folder that springs open does, and is opened over it, which
		 * is where the eye already is.
		 */
		x = widget->springorigin.x + widget->springorigin.width / 2 - widget->winw / 2;
		y = widget->springorigin.y + widget->springorigin.height / 2 - widget->winh / 3;
		x = max(0, min(x, DisplayWidth(widget->display, widget->screen) - widget->winw));
		y = max(0, min(y, DisplayHeight(widget->display, widget->screen) - widget->winh));
		XMoveWindow(widget->display, widget->window, x, y);
		XSetWMNormalHints(widget->display, widget->window, &(XSizeHints){
			.flags = USPosition | PPosition,
			.x = x, .y = y,
			.width = widget->winw, .height = widget->winh,
		});
		zoomrects(widget, widget->springorigin, (XRectangle){
			x, y, widget->winw, widget->winh
		});
		XMapRaised(widget->display, widget->window);
		XFlush(widget->display);
		return;
	}
	if (!widget->springloaded) {
		XMapWindow(widget->display, widget->window);
		return;
	}
	/*
	 * A window that is sprung open is opened under the pointer, which is
	 * where the drag that opened it goes on; a third of it above, so that
	 * the pointer is over the icons and not over the title of the window.
	 */
	if (!XQueryPointer(
		widget->display, widget->root, &rootret, &childret,
		&px, &py, &wx, &wy, &mask
	)) {
		px = widget->springorigin.x;
		py = widget->springorigin.y;
	}
	x = px - widget->winw / 2;
	y = py - widget->winh / 3;
	x = max(0, min(x, DisplayWidth(widget->display, widget->screen) - widget->winw));
	y = max(0, min(y, DisplayHeight(widget->display, widget->screen) - widget->winh));
	XMoveWindow(widget->display, widget->window, x, y);
	XSetWMNormalHints(widget->display, widget->window, &(XSizeHints){
		.flags = USPosition | PPosition,
		.x = x, .y = y,
		.width = widget->winw, .height = widget->winh,
	});
	/* it is passed through, not looked at; do not take the focus for it */
	XChangeProperty(
		widget->display, widget->window,
		atoms[_NET_WM_USER_TIME], XA_CARDINAL, 32,
		PropModeReplace, (unsigned char *)&usertime, 1
	);
	if (widget->springparent != None) {
		XChangeProperty(
			widget->display, widget->springparent,
			atoms[_XFILES_SPRING_CHILD], XA_WINDOW, 32,
			PropModeReplace, (unsigned char *)&widget->window, 1
		);
	}
	if (widget->springorigin.width > 0) {
		zoomrects(widget, widget->springorigin, (XRectangle){
			x, y, widget->winw, widget->winh
		});
	}
	XMapRaised(widget->display, widget->window);
	XSync(widget->display, False);
	/*
	 * The program that drags looks for the window under the pointer only
	 * when the pointer moves, and a hand that waits for a folder to open is
	 * a hand that holds still; so the pointer is nudged once the window is
	 * there, which is a move it is told of and the hand does not notice.
	 */
	for (i = 0; i < 25; i++) {
		if (XGetWindowAttributes(widget->display, widget->window, &wa)
		    && wa.map_state == IsViewable)
			break;
		napms(10);
	}
	/*
	 * A window opens with whatever it holds under the pointer, and that may
	 * well be another folder; springing that one open too while the hand
	 * still holds still would be a fall through every folder in the way.
	 * Nothing springs here until the pointer moved away from where it was.
	 */
	if (XQueryPointer(
		widget->display, widget->root, &rootret, &childret,
		&px, &py, &wx, &wy, &mask
	)) {
		widget->armx = px;
		widget->army = py;
	}
	XWarpPointer(widget->display, None, None, 0, 0, 0, 0, 1, 0);
	XWarpPointer(widget->display, None, None, 0, 0, 0, 0, -1, 0);
	XFlush(widget->display);
}

/*
 * What is written for a resource of the application this window belongs to, in
 * a string that belongs to the caller, or NULL where nothing is written for it.
 * The class and the name of the resource are both asked for, because a resource
 * is written by either.  A resource that this window does not draw itself with
 * is read here rather than added to the resources of the window, which keeps
 * what the resource is for with the program that owns the window.
 */
char *
widget_getresource(Widget *widget, const char *class, const char *name)
{
	XrmDatabase xdb;
	char *value, *p;

	/*
	 * A display need not carry a resource database at all, and is then no
	 * reason to read nothing: what was given on the command line and in the
	 * environment is what a person who runs no resource manager has.
	 */
	if ((xdb = loadxdb(widget, XResourceManagerString(widget->display))) == NULL)
		return NULL;
	value = getresource(
		xdb,
		widget->application.class,
		widget->application.name,
		XrmPermStringToQuark(class),
		XrmPermStringToQuark(name)
	);
	if (value == NULL)
		p = NULL;
	else
		p = strdup(value);
	XrmDestroyDatabase(xdb);
	return p;
}

char *
widget_geticons(Widget *widget)
{
	return widget_getresource(widget, "FileIcons", "fileIcons");
}

WidgetEvent
widget_poll(Widget *widget, int *selitems, int *nitems, Scroll *scrl, char **text)
{
	WidgetEvent retval;

	*text = NULL;
	*nitems = 0;
	retval = widget_wait(widget);
	if (widget->gototext != NULL) {
		*text = widget->gototext;
		return WIDGET_GOTO;
	}
	if (widget->rescaled) {
		widget->rescaled = False;
		return WIDGET_INTERNAL;
	}
	if (retval == WIDGET_CLOSE || retval == WIDGET_ERROR)
		return retval;
	widget->start = True;
	retval = mainmode(widget, selitems, nitems, text);
	endevent(widget);
	scrl->ydiff = widget->ydiff;
	scrl->row = widget->row;
	scrl->highlight = widget->highlight;
	return retval;
}

WidgetEvent
widget_wait(Widget *widget)
{
	XEvent ev;

	while (widget->start && XPending(widget->display) > 0) {
		(void)XNextEvent(widget->display, &ev);
		(void)filter_event(widget, &ev);
		if (widget->error)
			return WIDGET_ERROR;
		if (ev.type == CloseNotify)
			return WIDGET_CLOSE;
	}
	return WIDGET_NONE;
}

int
widget_fd(Widget *widget)
{
	return widget->fd;
}

/*
 * Size, in pixels, that the interface draws its icons at.
 *
 * The thumbnails are drawn by another program, which has to be told how big
 * to make them, for a thumbnail that we have to scale is a thumbnail that
 * is blurred.
 */
int
widget_iconsize(Widget *widget)
{
	return widget->iconsize;
}

/*
 * Whether opening a directory is to show it in a window of its own.
 *
 * A spatial browser leaves a directory where it was put, so that the
 * directories one is working with are remembered by the place they take
 * on the screen; one closes a window when one is done with a directory,
 * rather than looking for it again in the history of another window.
 */
int
widget_spatialbrowse(Widget *widget)
{
	return widget->spatial_browse;
}

/*
 * Discard the thumbnail of an item, if it has one.
 *
 * The thumbnails we have are also kept in a list, from which the one we are
 * discarding has to be removed: were it to stay, its memory would not be
 * given back until the widget is freed, and an item of another directory
 * could be drawn with the picture of this one.
 */
static void
freethumb(Widget *widget, int item)
{
	struct Thumb *thumb, **link;

	if (widget->thumbs == NULL || (thumb = widget->thumbs[item]) == NULL)
		return;
	for (link = &widget->thumbhead; *link != NULL; link = &(*link)->next)
		if (*link == thumb) {
			*link = thumb->next;
			break;
		}
	if (thumb->img != NULL)
		(void)XDestroyImage(thumb->img);
	free(thumb);
	widget->thumbs[item] = NULL;
}

void
widget_thumb(Widget *widget, char *path, int item)
{
	enum color_depths {
		CLIP_DEPTH = 1,		/* 0/1 */
		PPM_DEPTH = 3,		/* RGB */
		DATA_DEPTH = 4,		/* BGRA */
	};
	FILE *fp;
	size_t size, i;
	int w, h;
	char buf[DATA_DEPTH];
	unsigned char *data;
	struct Thumb *thumb;
	static unsigned char const PPM_HEADER[] = {'P', '6', '\n'};
	static unsigned char const PPM_COLOR[] = {'2', '5', '5', '\n'};

	if (item < 0 || item >= widget->nitems || widget->thumbs == NULL)
		return;
	data = NULL;
	if ((fp = fopen(path, "rb")) == NULL) {
		warn("%s", path);
		goto error;
	}
	if (checkheader(fp, PPM_HEADER, sizeof(PPM_HEADER)) == -1) {
		warnx("%s: not a ppm file", path);
		goto error;
	}
	if ((w = readsize(fp)) <= 0 || (h = readsize(fp)) <= 0) {
		warnx("%s: ppm file with invalid header", path);
		goto error;
	}
	if (w > widget->iconsize || h > widget->iconsize) {
		warnx("%s: ppm file too large: %dx%d", path, w, h);
		goto error;
	}
	if (checkheader(fp, PPM_COLOR, sizeof(PPM_COLOR)) == -1) {
		warnx("%s: ppm file with invalid header", path);
		goto error;
	}
	size = w * h;
	if ((data = malloc(size * DATA_DEPTH)) == NULL) {
		warn("malloc");
		goto error;
	}
	for (i = 0; i < size; i++) {
		if (fread(buf, 1, PPM_DEPTH, fp) != PPM_DEPTH) {
			warn("%s", path);
			goto error;
		}
		data[i * DATA_DEPTH + 0] = buf[2];   /* B */
		data[i * DATA_DEPTH + 1] = buf[1];   /* G */
		data[i * DATA_DEPTH + 2] = buf[0];   /* R */
		data[i * DATA_DEPTH + 3] = 0xFF;     /* A */
	}
	fclose(fp);
	fp = NULL;
	if ((thumb = malloc(sizeof(*thumb))) == NULL) {
		warn("malloc");
		goto error;
	}
	*thumb = (struct Thumb){
		.w = w,
		.h = h,
		.img = NULL,
		.next = NULL,
	};
	/*
	 * The image takes the pixels with it; they are given back when the
	 * image is destroyed, which is when the thumbnail is discarded.
	 */
	thumb->img = XCreateImage(
		widget->display,
		widget->visual,
		widget->depth,
		ZPixmap,
		0, (char *)data,
		w, h,
		DATA_DEPTH * CHAR_BIT,
		0
	);
	if (thumb->img == NULL) {
		warnx("%s: could not allocate XImage", path);
		free(thumb);
		goto error;
	}
	XInitImage(thumb->img);
	etlock(&widget->lock);
	freethumb(widget, item);
	thumb->next = widget->thumbhead;
	widget->thumbhead = thumb;
	widget->thumbs[item] = thumb;
	etunlock(&widget->lock);
	if (item >= widget->row * widget->ncols && item < widget->row * widget->ncols + widget->nrows * widget->ncols) {
		drawitem(widget, item);
		commitdraw(widget);
	}
	return;
error:
	if (fp != NULL)
		fclose(fp);
	free(data);
}

/*
 * Put an item back to its icon.
 *
 * The picture that is given back is the one that was drawn from a file whose
 * cached picture was asked to be gone; the item is drawn again at once, so that
 * what is deleted is seen to be deleted.
 */
void
widget_unthumb(Widget *widget, int item)
{
	if (item < 0 || item >= widget->nitems || widget->thumbs == NULL)
		return;
	etlock(&widget->lock);
	freethumb(widget, item);
	etunlock(&widget->lock);
	if (item >= widget->row * widget->ncols && item < widget->row * widget->ncols + widget->nrows * widget->ncols) {
		drawitem(widget, item);
		commitdraw(widget);
	}
}

void
widget_busy(Widget *widget)
{
	XDefineCursor(widget->display, widget->window, widget->busycursor);
	XFlush(widget->display);
}

/*
 * A menu and a field of writing are asked of the widget because they are drawn
 * with the colours and the face of the widget, and are placed with relation to
 * its window; what they are asked for, and what is made of the answer, is the
 * business of whoever asked for them.
 *
 * Both keep the input to themselves, as the scroller does, and so they read the
 * events of their own window from the loop of the widget until the user answers
 * them or gives up.  Nothing else is done meanwhile, which is what a menu asks
 * for: the window behind it is not to change while it is being read.
 */
int
widget_menu(
	Widget                   *widget,
	const struct WidgetEntry  entries[],
	int                       nentries,
	int                       initial,
	int                      *index)
{
	CtrlMenu *menu;
	struct ctrlmenu_entry *items;
	struct ctrlmenu_theme theme;
	XEvent ev;
	unsigned int mask;
	Window rootreturn, childreturn;
	int relx, rely, i, answer, status, x, y, width, height;

	if (index != NULL)
		*index = -1;
	if (nentries < 1)
		return WIDGET_CANCELED;
	if ((items = calloc((size_t)nentries, sizeof(*items))) == NULL) {
		warn("calloc");
		return WIDGET_CANCELED;
	}
	for (i = 0; i < nentries; i++) {
		items[i].text = entries[i].text;
		items[i].hint = entries[i].hint;
		switch (entries[i].kind) {
		case WIDGET_DISABLED:   items[i].kind = CTRLMENU_DISABLED;   break;
		case WIDGET_SEPARATOR:  items[i].kind = CTRLMENU_SEPARATOR;  break;
		default:                items[i].kind = CTRLMENU_ITEM;       break;
		}
	}
	theme = (struct ctrlmenu_theme){
		.normalbg = widget->colors[SELECT_NOT][COLOR_BG].chans,
		.normalfg = widget->colors[SELECT_NOT][COLOR_FG].chans,
		.selectbg = widget->colors[SELECT_YES][COLOR_BG].chans,
		.selectfg = widget->colors[SELECT_YES][COLOR_FG].chans,
		.accent = widget->colors[SELECT_NOT][COLOR_ACCENT].chans,
		.opacity = 0xFFFF,
		.linewidth = widget->linewidth,
		.padding = max(widget->iconsize / 8, widget->linewidth),
		.spacing = widget->linewidth,
	};
	menu = ctrlmenu_open(
		widget->display,
		widget->screen,
		widget->visual,
		widget->depth,
		widget->colormap,
		widget->format,
		widget->fontset,
		&theme,
		items,
		nentries,
		initial,
		&widget->lock
	);
	if (menu == NULL) {
		free(items);
		return WIDGET_CANCELED;
	}
	/* a menu grows to the right and down from the place it was called at */
	if (!XQueryPointer(
		widget->display, widget->window,
		&rootreturn, &childreturn, &x, &y, &relx, &rely, &mask
	))
		x = y = 0;
	ctrlmenu_geometry(menu, NULL, NULL, &width, &height);
	x = max(x - theme.linewidth, 0);
	y = max(y - theme.linewidth, 0);
	/* a menu that is bigger than the screen is moved to the corner of it and
	 * not pushed off, for what hangs off the left or the top of the screen is
	 * the beginning of the menu, which is the part that matters */
	x = min(x, max(DisplayWidth(widget->display, widget->screen) - width, 0));
	y = min(y, max(DisplayHeight(widget->display, widget->screen) - height, 0));
	ctrlmenu_move(menu, x, y);
	if (ctrlmenu_map(menu, CurrentTime) != 0) {
		ctrlmenu_free(menu);
		free(items);
		return WIDGET_CANCELED;
	}
	status = WIDGET_CANCELED;
	for (;;) {
		switch (nextevent(widget, &ev, 0)) {
		case CloseNotify:
			status = WIDGET_CLOSED;
			goto done;
		default:
			if (ev.xany.window != ctrlmenu_window(menu))
				break;
			answer = ctrlmenu_handle(menu, &ev);
			if (answer == CTRLMENU_PENDING)
				break;
			if (answer >= 0) {
				if (index != NULL)
					*index = answer;
				status = WIDGET_ANSWERED;
			}
			goto done;
		}
	}
done:
	ctrlmenu_close(menu, CurrentTime);
	ctrlmenu_free(menu);
	free(items);
	return status;
}

/*
 * Write in the field what is selected in the desktop, which is what the middle
 * button writes wherever writing is asked for.
 *
 * The writing of others is asked for and not that of ours: a selection of our
 * own holds the names of the selected files, which are seldom what a field is
 * being given, and could not be asked for in the first place, because the
 * answer to it would come from the very loop that here waits for it.
 */
static void
pasteselection(Widget *widget, CtrlPrompt *prompt, Time timestamp)
{
	unsigned char *text = NULL;
	ssize_t size;

	if (XGetSelectionOwner(widget->display, XA_PRIMARY) == widget->window)
		return;
	/* the face of the writing is asked for first, because a selection of
	 * only one face may be one that was written in letters of another */
	size = ctrlsel_request(
		widget->display, timestamp, XA_PRIMARY, atoms[UTF8_STRING], &text
	);
	if (size <= 0) {
		if (text != NULL)
			XFree(text);
		text = NULL;
		size = ctrlsel_request(
			widget->display, timestamp, XA_PRIMARY, XA_STRING, &text
		);
	}
	if (size <= 0) {
		if (text != NULL)
			XFree(text);
		return;
	}
	ctrlprompt_paste(prompt, (char *)text, (size_t)size);
	XFree(text);
}

/*
 * Slide the bar of a prompt from one height to another, which is how it comes
 * down from under the top edge of the window and goes back up there: a bar that
 * pops into existence is a bar the eye has to look for, and one that comes down
 * is one the eye follows.  It takes a few frames and nothing waits on it.
 */
static void
promptslide(Widget *widget, CtrlPrompt *prompt, int from, int to)
{
	enum { FRAMES = 7, FRAMETIME = 11 };   /* in milliseconds */
	struct timespec ts = { 0, FRAMETIME * 1000000L };
	double t;
	int i;

	for (i = 1; i <= FRAMES; i++) {
		t = (double)i / FRAMES;
		t = 1.0 - (1.0 - t) * (1.0 - t) * (1.0 - t);   /* ease out */
		ctrlprompt_move(prompt, 0, from + (int)((to - from) * t));
		XFlush(widget->display);
		(void)nanosleep(&ts, NULL);
	}
	ctrlprompt_move(prompt, 0, to);
	XFlush(widget->display);
}

int
widget_prompt(
	Widget      *widget,
	const char  *label,
	const char  *initial,
	char       **text)
{
	CtrlPrompt *prompt;
	struct ctrlprompt_theme theme;
	XEvent ev;
	Window promptwin;
	int status, closed, width, height;

	if (text != NULL)
		*text = NULL;
	closed = 0;
	if (widget->xim == NULL) {
		(void)XSetLocaleModifiers("");
		widget->xim = XOpenIM(widget->display, NULL, NULL, NULL);
	}
	theme = (struct ctrlprompt_theme){
		.normalbg = widget->colors[SELECT_NOT][COLOR_BG].chans,
		.normalfg = widget->colors[SELECT_NOT][COLOR_FG].chans,
		.selectbg = widget->colors[SELECT_YES][COLOR_BG].chans,
		.selectfg = widget->colors[SELECT_YES][COLOR_FG].chans,
		.accent = widget->colors[SELECT_NOT][COLOR_ACCENT].chans,
		.opacity = 0xFFFF,
		.linewidth = widget->linewidth,
		.padding = max(widget->iconsize / 8, widget->linewidth),
		.spacing = widget->iconsize / 8,
	};
	/*
	 * The field is a bar across the top of the window, drawn inside of it:
	 * it is as wide as the window is and follows it when it is resized,
	 * moved, iconified or left on another desk, as any other part of the
	 * window does.
	 */
	prompt = ctrlprompt_open(
		widget->display,
		widget->screen,
		widget->visual,
		widget->depth,
		widget->colormap,
		widget->format,
		widget->fontset,
		&theme,
		label,
		initial,
		widget->winw,
		widget->window,
		widget->xim,
		&widget->lock
	);
	if (prompt == NULL)
		return WIDGET_CANCELED;
	promptwin = ctrlprompt_window(prompt);
	ctrlprompt_geometry(prompt, NULL, NULL, &width, &height);
	ctrlprompt_move(prompt, 0, -height);
	if (ctrlprompt_map(prompt, CurrentTime) != 0) {
		ctrlprompt_free(prompt);
		return WIDGET_CANCELED;
	}
	widget->prompt = prompt;
	promptslide(widget, prompt, -height, 0);
	status = CTRLPROMPT_CANCELED;
	for (;;) {
		switch (nextevent(widget, &ev, 0)) {
		case CloseNotify:
			closed = 1;
			goto answered;
		case KeyPress:
		case KeyRelease:
			/*
			 * The keys arrive at the window that has the focus, or
			 * at the bar when the pointer is over it; the input
			 * method knows the window, so the bar is told they
			 * came to the window.
			 */
			if (ev.xkey.window != widget->window && ev.xkey.window != promptwin)
				break;
			ev.xkey.window = widget->window;
			status = ctrlprompt_handle(prompt, &ev);
			if (status != CTRLPROMPT_PENDING)
				goto answered;
			break;
		case ButtonPress:
			if (ev.xbutton.window == widget->window) {
				/* a click on the icons is a click away from the bar */
				status = CTRLPROMPT_CANCELED;
				goto answered;
			}
			if (ev.xbutton.window != promptwin)
				break;
			status = ctrlprompt_handle(prompt, &ev);
			if (status == CTRLPROMPT_PASTE) {
				pasteselection(widget, prompt, ev.xbutton.time);
				status = CTRLPROMPT_PENDING;
			}
			if (status != CTRLPROMPT_PENDING)
				goto answered;
			break;
		default:
			break;
		}
	}
answered:
	widget->prompt = NULL;
	if (closed)
		status = WIDGET_CLOSED;
	else if (status == CTRLPROMPT_ACCEPTED) {
		if (text != NULL)
			*text = estrdup(ctrlprompt_text(prompt));
		status = WIDGET_ANSWERED;
	} else {
		status = WIDGET_CANCELED;
	}
	if (!closed)
		promptslide(widget, prompt, 0, -height);
	ctrlprompt_close(prompt, CurrentTime);
	ctrlprompt_free(prompt);
	return status;
}

void
widget_selectall(Widget *widget)
{
	selectall(widget, CurrentTime);
	endevent(widget);
}

void
widget_springhandler(
	Widget *widget,
	void (*fn)(void *, int, unsigned long, int, int, int, int),
	void *arg)
{
	widget->springfn = fn;
	widget->springarg = arg;
}

void
widget_springload(Widget *widget, unsigned long parent, int x, int y, int w, int h)
{
	widget->springloaded = True;
	widget->springarmed = False;
	widget->springparent = (Window)parent;
	widget->springorigin = (XRectangle){ x, y, max(w, 0), max(h, 0) };
	widget->redraw = True;
}

int
widget_springdone(Widget *widget)
{
	if (!widget->springdropped)
		return False;
	widget->springdropped = False;
	return !widget->springkeep;
}

/* this window was opened out of a folder at (x, y) of the screen; call before widget_map() */
void
widget_zoomfrom(Widget *widget, int x, int y, int w, int h)
{
	widget->springorigin = (XRectangle){ x, y, max(w, 0), max(h, 0) };
}

/* where the icon of item `index` is on the screen; False when it is not shown */
int
widget_iconrect(Widget *widget, int index, int *x, int *y, int *w, int *h)
{
	XRectangle r;
	Window child;

	if (index < 0 || index >= widget->nitems || !iconrect(widget, index, &r))
		return False;
	if (!XTranslateCoordinates(
		widget->display, widget->window, widget->root,
		r.x, r.y, x, y, &child
	))
		return False;
	*w = r.width;
	*h = r.height;
	return True;
}

/*
 * The end of a folder springing open, played for a folder that is opened by
 * hand: its charge is drawn complete, and it blinks, while the window for it
 * is being made.
 */
void
widget_openflash(Widget *widget, int index)
{
	int i;

	if (index < 0 || index >= widget->nitems)
		return;
	widget->spring.index = index;
	widget->spring.fired = -1;
	widget->spring.progress = 1.0;
	widget->spring.flash = False;
	commitdraw(widget);
	napms(90);
	for (i = 0; i < 4; i++) {
		widget->spring.flash = (i % 2 == 0);
		commitdraw(widget);
		napms(55);
	}
	springreset(widget);
	commitdraw(widget);
}

/*
 * The panel of a long operation.
 *
 * Copying a few gigabytes, or a few thousand files, takes long enough for the
 * person who asked for it to want to know how long, and to want to be able to
 * change their mind.  The panel is drawn inside the window, over the middle of
 * its icons, in the colours of the window: a title in the accent colour, a bar
 * that fills with the colour of the selection and glows where it is filling,
 * how much was done of how much and how fast, and the file at hand.  While the
 * files are still being counted there is nothing to fill, and a light sweeps
 * the bar instead.
 *
 * The operation runs in the thread of the window, which is what keeps the
 * window from being used for anything else meanwhile; the events of the window
 * are read between two pieces of the operation, so that the window is redrawn,
 * moved and resized as ever, and Escape or a click on "cancel" stops it.
 */

static Picture
solidpict(Widget *widget, XRenderColor color, unsigned short alpha)
{
	return XRenderCreateSolidFill(widget->display, &(XRenderColor){
		.red   = (unsigned short)((unsigned long)color.red   * alpha / 0xFFFF),
		.green = (unsigned short)((unsigned long)color.green * alpha / 0xFFFF),
		.blue  = (unsigned short)((unsigned long)color.blue  * alpha / 0xFFFF),
		.alpha = alpha,
	});
}

static void
panelrect(Widget *widget, XRenderColor color, unsigned short alpha, int x, int y, int w, int h)
{
	XRenderColor c;

	if (w <= 0 || h <= 0)
		return;
	c = premultiply(color, alpha);
	XRenderFillRectangle(
		widget->display, PictOpOver, widget->progress.pict,
		&c, x, y, (unsigned)w, (unsigned)h
	);
}

/* Draw `text`, cut from the left with an ellipsis where it is too wide. */
static int
paneltext(Widget *widget, Picture color, int x, int y, int maxw, const char *text, Bool cutleft)
{
	static const char ellipsis[] = "\xE2\x80\xA6";
	char buf[PATH_MAX + 8];
	const char *s;
	int len, w;

	if (text == NULL || maxw <= 0)
		return 0;
	s = text;
	len = (int)strlen(s);
	w = ctrlfnt_width(widget->fontset, s, len);
	if (w > maxw) {
		int ew = ctrlfnt_width(widget->fontset, ellipsis, 3);

		if (cutleft) {
			while (*s != '\0' && ctrlfnt_width(widget->fontset, s, (int)strlen(s)) > maxw - ew) {
				s++;
				while (((unsigned char)*s & 0xC0) == 0x80)
					s++;
			}
			(void)snprintf(buf, sizeof(buf), "%s%s", ellipsis, s);
		} else {
			while (len > 0 && ctrlfnt_width(widget->fontset, s, len) > maxw - ew) {
				len--;
				while (len > 0 && ((unsigned char)s[len] & 0xC0) == 0x80)
					len--;
			}
			(void)snprintf(buf, sizeof(buf), "%.*s%s", len, s, ellipsis);
		}
		s = buf;
		len = (int)strlen(s);
	}
	return ctrlfnt_draw(
		widget->fontset, widget->progress.pict, color,
		(XRectangle){ x, y, maxw, widget->fonth },
		s, len
	);
}

static void
progressgeometry(Widget *widget, int *x, int *y, int *w, int *h)
{
	int pad = max(widget->iconsize / 6, 2 * widget->linewidth);

	*w = min(widget->winw - 2 * pad, max(widget->iconsize * 8, widget->winw * 2 / 3));
	*w = max(*w, widget->iconsize * 3);
	*h = 2 * pad + 4 * widget->fonth + 3 * (widget->fonth / 2) + widget->fonth / 2;
	*x = (widget->winw - *w) / 2;
	*y = max((widget->h - *h) / 2, 0);
}

static int
progressopen(Widget *widget)
{
	int x, y, w, h;

	progressgeometry(widget, &x, &y, &w, &h);
	if (widget->progress.win != None && (w != widget->progress.w || h != widget->progress.h)) {
		XRenderFreePicture(widget->display, widget->progress.pict);
		XFreePixmap(widget->display, widget->progress.pix);
		widget->progress.pict = None;
		widget->progress.pix = None;
		XResizeWindow(widget->display, widget->progress.win, w, h);
	}
	if (widget->progress.win == None) {
		widget->progress.win = createwindow(
			widget, widget->window, (XRectangle){ x, y, w, h },
			ButtonPressMask | KeyPressMask, True
		);
		if (widget->progress.win == None)
			return -1;
		(void)clock_gettime(CLOCK_MONOTONIC, &widget->progress.epoch);
		XDefineCursor(widget->display, widget->progress.win, widget->busycursor);
		XMapRaised(widget->display, widget->progress.win);
	}
	if (widget->progress.pix == None) {
		widget->progress.pix = XCreatePixmap(
			widget->display, widget->progress.win, w, h, widget->depth
		);
		widget->progress.pict = XRenderCreatePicture(
			widget->display, widget->progress.pix, widget->format, 0, NULL
		);
	}
	if (x != widget->progress.x || y != widget->progress.y)
		XMoveWindow(widget->display, widget->progress.win, x, y);
	widget->progress.x = x;
	widget->progress.y = y;
	widget->progress.w = w;
	widget->progress.h = h;
	return 0;
}

static void
progressdraw(Widget *widget, const struct WidgetProgress *p, Bool done)
{
	XRenderColor bg, fg, sel, acc;
	Picture accpict, fgpict, dimpict, faintpict;
	int pad, t, w, h, y, barx, barw, barh, fillw, i, pctw, cancelw;
	char pct[16];
	double f, phase;
	static const char cancel[] = "esc \xC2\xB7 cancel";

	bg = widget->colors[SELECT_NOT][COLOR_BG].chans;
	fg = widget->colors[SELECT_NOT][COLOR_FG].chans;
	sel = widget->colors[SELECT_YES][COLOR_BG].chans;
	acc = widget->colors[SELECT_NOT][COLOR_ACCENT].chans;
	w = widget->progress.w;
	h = widget->progress.h;
	pad = max(widget->iconsize / 6, 2 * widget->linewidth);
	t = max(widget->linewidth, 2);

	etlock(&widget->lock);
	XRenderFillRectangle(
		widget->display, PictOpSrc, widget->progress.pict,
		&(XRenderColor){ bg.red, bg.green, bg.blue, 0xFFFF }, 0, 0, w, h
	);
	/* a faint wash of the selection, and a frame of light with corners */
	panelrect(widget, sel, 0x1000, 0, 0, w, h);
	panelrect(widget, sel, 0x9000, 0, 0, w, t / 2 + 1);
	panelrect(widget, sel, 0x9000, 0, h - t / 2 - 1, w, t / 2 + 1);
	panelrect(widget, sel, 0x9000, 0, 0, t / 2 + 1, h);
	panelrect(widget, sel, 0x9000, w - t / 2 - 1, 0, t / 2 + 1, h);
	{
		int arm = min(w, h) / 5;

		panelrect(widget, acc, 0xFFFF, 0, 0, arm, t);
		panelrect(widget, acc, 0xFFFF, 0, 0, t, arm);
		panelrect(widget, acc, 0xFFFF, w - arm, 0, arm, t);
		panelrect(widget, acc, 0xFFFF, w - t, 0, t, arm);
		panelrect(widget, acc, 0xFFFF, 0, h - t, arm, t);
		panelrect(widget, acc, 0xFFFF, 0, h - arm, t, arm);
		panelrect(widget, acc, 0xFFFF, w - arm, h - t, arm, t);
		panelrect(widget, acc, 0xFFFF, w - t, h - arm, t, arm);
	}

	accpict = solidpict(widget, acc, 0xFFFF);
	fgpict = solidpict(widget, fg, 0xFFFF);
	dimpict = solidpict(widget, fg, 0x9000);
	faintpict = solidpict(widget, acc, 0x9000);

	/* the title, and how much is done, as a number */
	f = done ? 1.0 : p->fraction;
	if (f >= 0.0)
		(void)snprintf(pct, sizeof(pct), "%d%%", (int)(f * 100.0 + (done ? 0.0 : 0.0)));
	else
		(void)snprintf(pct, sizeof(pct), "\xE2\x80\xA6");
	pctw = ctrlfnt_width(widget->fontset, pct, (int)strlen(pct));
	y = pad;
	(void)paneltext(widget, accpict, pad, y, w - 3 * pad - pctw, p->title, False);
	(void)paneltext(widget, fgpict, w - pad - pctw, y, pctw, pct, False);

	/* the bar */
	y += widget->fonth + widget->fonth / 2;
	barx = pad;
	barw = w - 2 * pad;
	barh = max(widget->fonth / 2, 3 * t);
	panelrect(widget, sel, 0x2800, barx, y, barw, barh);
	panelrect(widget, sel, 0x7000, barx, y, barw, 1);
	panelrect(widget, sel, 0x7000, barx, y + barh - 1, barw, 1);
	if (f >= 0.0) {
		fillw = (int)(barw * (f > 1.0 ? 1.0 : f));
		/* the glow around what is filled, then what is filled */
		panelrect(widget, sel, 0x3000, barx, y - t, fillw, barh + 2 * t);
		panelrect(widget, sel, 0xFFFF, barx, y, fillw, barh);
		/* the edge that moves is the brightest part of it */
		if (fillw > 0 && !done) {
			panelrect(widget, acc, 0x5000, barx + fillw - 3 * t, y - 2 * t, 3 * t, barh + 4 * t);
			panelrect(widget, acc, 0xFFFF, barx + fillw - t, y - t, t, barh + 2 * t);
		}
	} else {
		/* counting: a light that sweeps to and fro */
		struct timespec now;
		int segw = barw / 4, sx;

		(void)clock_gettime(CLOCK_MONOTONIC, &now);
		phase = (double)(now.tv_sec - widget->progress.epoch.tv_sec)
		      + (now.tv_nsec - widget->progress.epoch.tv_nsec) / 1e9;
		phase = phase / 1.4 - (long)(phase / 1.4);
		phase = phase < 0.5 ? phase * 2.0 : 2.0 - phase * 2.0;
		phase = phase * phase * (3.0 - 2.0 * phase);
		sx = barx + (int)((barw - segw) * phase);
		panelrect(widget, sel, 0x3000, sx - segw / 2, y, segw * 2, barh);
		panelrect(widget, sel, 0xC000, sx, y, segw, barh);
		panelrect(widget, acc, 0xFFFF, sx + segw / 2 - t / 2, y - t, t, barh + 2 * t);
	}
	/* the marks of the tenths, as on an instrument */
	for (i = 1; i < 10; i++)
		panelrect(widget, bg, 0xB000, barx + barw * i / 10, y, 1, barh);

	/* how much of how much, and how fast */
	y += barh + widget->fonth / 2 + t;
	(void)paneltext(widget, fgpict, pad, y, w - 2 * pad, p->detail, False);

	/* the file at hand, and the way out */
	y += widget->fonth + widget->fonth / 2;
	cancelw = ctrlfnt_width(widget->fontset, cancel, (int)strlen(cancel));
	(void)paneltext(widget, dimpict, pad, y, w - 3 * pad - cancelw, p->current, True);
	if (!done)
		(void)paneltext(widget, faintpict, w - pad - cancelw, y, cancelw, cancel, False);
	widget->progress.cancelx = w - 2 * pad - cancelw;

	XRenderFreePicture(widget->display, accpict);
	XRenderFreePicture(widget->display, fgpict);
	XRenderFreePicture(widget->display, dimpict);
	XRenderFreePicture(widget->display, faintpict);
	XSetWindowBackgroundPixmap(widget->display, widget->progress.win, widget->progress.pix);
	XClearWindow(widget->display, widget->progress.win);
	XFlush(widget->display);
	etunlock(&widget->lock);
}

int
widget_progress(Widget *widget, const struct WidgetProgress *p)
{
	XEvent ev;
	KeySym ksym;
	int status = WIDGET_ANSWERED;

	/* the events of the window, read between two pieces of the work */
	while (XPending(widget->display) > 0) {
		(void)XNextEvent(widget->display, &ev);
		if (filter_event(widget, &ev))
			continue;
		switch (ev.type) {
		case CloseNotify:
			status = WIDGET_CLOSED;
			break;
		case KeyPress:
			ksym = XLookupKeysym(&ev.xkey, 0);
			if (ksym == XK_Escape && status == WIDGET_ANSWERED)
				status = WIDGET_CANCELED;
			break;
		case ButtonPress:
			if (ev.xbutton.window == widget->progress.win &&
			    ev.xbutton.x >= widget->progress.cancelx &&
			    status == WIDGET_ANSWERED)
				status = WIDGET_CANCELED;
			break;
		default:
			break;
		}
	}
	endevent(widget);
	if (progressopen(widget) == -1)
		return status;
	progressdraw(widget, p, False);
	return status;
}

void
widget_progressend(Widget *widget, const struct WidgetProgress *p, int completed)
{
	if (widget->progress.win == None)
		return;
	if (completed && p != NULL && progressopen(widget) == 0) {
		/* a moment of the bar full, so that the end is seen and not missed */
		progressdraw(widget, p, True);
		napms(220);
	}
	if (widget->progress.pict != None)
		XRenderFreePicture(widget->display, widget->progress.pict);
	if (widget->progress.pix != None)
		XFreePixmap(widget->display, widget->progress.pix);
	XDestroyWindow(widget->display, widget->progress.win);
	widget->progress.win = None;
	widget->progress.pix = None;
	widget->progress.pict = None;
	XFlush(widget->display);
}
