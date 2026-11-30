typedef struct Scroll {
	/* scroll position */
	int row, ydiff;
	int highlight;
} Scroll;

typedef struct Item {
	unsigned char mode;     /* entry mode */
	char *name;             /* item display name */
	char *fullname;         /* item full name */
	char *status;           /* item statusbar info */
	size_t icon;            /* index for the icon array */
} Item;

typedef enum {
	WIDGET_NONE,
	WIDGET_INTERNAL,
	WIDGET_CONTEXT,
	WIDGET_CLOSE,
	WIDGET_OPEN,
	WIDGET_PREV,
	WIDGET_NEXT,
	WIDGET_GOTO,
	WIDGET_KEYPRESS,
	WIDGET_DROPASK,
	WIDGET_DROPCOPY,
	WIDGET_DROPMOVE,
	WIDGET_DROPLINK,
	WIDGET_ERROR,
} WidgetEvent;

typedef struct Widget Widget;

/*
 * An entry of the menu that is asked of the widget, and the answers of
 * widget_menu() and widget_prompt() when the user chose nothing.
 */
enum {
	WIDGET_ENTRY,
	WIDGET_DISABLED,        /* written on the menu, but not to be chosen */
	WIDGET_SEPARATOR,       /* a rule between entries that do not belong together */
};

enum {
	WIDGET_ANSWERED = 0,    /* the user chose an entry, or wrote a line */
	WIDGET_CANCELED,        /* the user gave up on the menu or on the line */
	WIDGET_CLOSED,          /* the window was closed while it was asked for */
};

struct WidgetEntry {
	const char *text;       /* what is written on the entry */
	const char *hint;       /* what is written at its right, if anything */
	int kind;
};

Widget *widget_create(
	const char *class,
	const char *name,
	int argc,
	char *argv[],
	const char *resources[]
);

int widget_set(
	Widget *widget,
	const char *cwd,
	const char *title,
	Item *items,
	size_t nitems,
	Scroll *scrl
);

/* get value of icons resource into allocated string */
char *widget_geticons(Widget *widget);

/*
 * Get, into an allocated string, what is written for the resource of the
 * application that `widget` belongs to; NULL when nothing is written for it.
 * A resource that the widget does not draw with is read this way, by the
 * program that owns the window and knows what the resource is for.
 */
char *widget_getresource(Widget *widget, const char *class, const char *name);

WidgetEvent widget_wait(Widget *widget);

int widget_fd(Widget *widget);

/* size, in pixels, the interface draws its icons and thumbnails at */
int widget_iconsize(Widget *widget);

/* whether opening a directory shows it in a window of its own */
int widget_spatialbrowse(Widget *widget);

void widget_map(Widget *widget);

WidgetEvent widget_poll(Widget *widget, int *selitems, int *nselitems, Scroll *scrl, char **sel);

void widget_thumb(Widget *widget, char *path, int index);

/* put an item back to its icon, forgetting the thumbnail it had */
void widget_unthumb(Widget *widget, int index);

void widget_free(Widget *widget);

void widget_busy(Widget *widget);

/*
 * Spring-loaded folders.  `fn` is called when a drag was held over the folder
 * that is item `index` long enough for it to spring open; it is to open a
 * window for that folder and tell it, with widget_springload(), that it was
 * sprung open from the window `parent`, out of the icon that is at (x, y) of
 * the screen and is w by h pixels.
 */
void widget_springhandler(
	Widget *widget,
	void (*fn)(void *arg, int index, unsigned long parent, int x, int y, int w, int h),
	void *arg
);

/* this window was sprung open; call it before widget_map() */
void widget_springload(Widget *widget, unsigned long parent, int x, int y, int w, int h);

/* this window was opened out of the folder icon at (x, y), w by h; call before widget_map() */
void widget_zoomfrom(Widget *widget, int x, int y, int w, int h);

/* where the icon of item `index` is on the screen; 0 when it is not shown */
int widget_iconrect(Widget *widget, int index, int *x, int *y, int *w, int *h);

/* play the end of the spring animation over item `index`: complete, then blink */
void widget_openflash(Widget *widget, int index);

/* after a drop: whether the window was sprung open and is now to be closed */
int widget_springdone(Widget *widget);

/*
 * How far a long operation on files has gone, drawn in a panel over the middle
 * of the window.  A `fraction` below zero says that the files are still being
 * counted.  widget_progress() opens the panel the first time it is called and
 * draws it anew every time after; it reads the events of the window meanwhile
 * and answers WIDGET_ANSWERED to go on, WIDGET_CANCELED when the user asked to
 * stop, or WIDGET_CLOSED when the window was closed.  widget_progressend()
 * takes the panel away, after showing it full for a moment if `completed`.
 */
struct WidgetProgress {
	const char *title;      /* what is being done, and where */
	const char *detail;     /* how much of how much, how fast, how long */
	const char *current;    /* the file at hand */
	double fraction;        /* from 0 to 1; negative while counting */
};
int widget_progress(Widget *widget, const struct WidgetProgress *p);
void widget_progressend(Widget *widget, const struct WidgetProgress *p, int completed);

/* select every file of the window, as Control+A does */
void widget_selectall(Widget *widget);

/*
 * Show a menu of entries at the pointer, drawn in the colours and the face of
 * the widget, and wait for the user to choose one of them.  Returns
 * WIDGET_ANSWERED, with the index of the entry written to `index`; or
 * WIDGET_CANCELED; or WIDGET_CLOSED when the window was closed meanwhile.
 */
int widget_menu(
	Widget *widget,
	const struct WidgetEntry entries[],
	int nentries,
	int initial,
	int *index
);

/*
 * Show a field at the top of the window, drawn in the colours and the face of
 * the widget, and wait for the user to write a line of it.  The label says what
 * is asked for; the field is filled with `initial`, which the user may edit.
 * `initial` may name a directory, in which case the Tab key completes it as a
 * shell does.  Returns WIDGET_ANSWERED, with the line in a string that belongs
 * to the caller and is written to `text`; or WIDGET_CANCELED; or WIDGET_CLOSED
 * when the window was closed meanwhile.
 */
int widget_prompt(
	Widget *widget,
	const char *label,
	const char *initial,
	char **text
);
