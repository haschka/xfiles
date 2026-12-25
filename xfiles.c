#include <sys/stat.h>
#include <sys/wait.h>

#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <grp.h>
#include <limits.h>
#include <pwd.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "util.h"
#include "widget.h"
#include "icons.h"
#include "thumb.h"
#include "operations.h"

#define APPCLASS        "XFiles"
#define APPNAME         "xfiles"
#define MAX_RESOURCES   32      /* actually 31, the last must be NULL */
#define URI_PREFIX      "file://"
#define INCRSIZE        512
#define DEF_OPENER      "xdg-open"
#define DEF_TERMINAL    "x-terminal-emulator"
#define DEV_NULL        "/dev/null"
#define UNIT_LAST       7
#define STATUS_BUFSIZE  1024
#define MAX_REPORT      25      /* lines of a report that are worth reading */
#define MAX_PROPERTIES  8       /* lines that tell what one file is */

struct FileType {
	char *patt, *name;
};

struct Cwd {
	struct Cwd *prev, *next;
	Scroll scrl;            /* scrolling position on this directory */
	char *path;             /* absolute path */
	char *here;             /* display path (~/foo rather than /home/user/foo) */
};

struct FM {
	Widget *widget;
	Item *entries;
	int widgetfd;           /* file descriptor for widget events */
	int *selitems;          /* array of indices to selected items */
	int capacity;           /* capacity of entries */
	int nentries;           /* number of entries */
	char *home;
	size_t homelen;
	struct Cwd *cwd;        /* pointer to current working directories */
	struct Cwd *hist;       /* list of working directories */
	struct Cwd *last;       /* last working directories */
	struct timespec time;   /* ctime of current directory */

	/* user-defined icon globbing patterns */
	struct IconPatt *userpatts;
	size_t nuserpatts;

	uid_t uid;
	gid_t gid;
	gid_t grps[NGROUPS_MAX];
	int ngrps;

	pthread_mutex_t thumblock;
	pthread_t thumbthread;
	int thumbthreadrunning;   /* whether the thread above is running */
	int thumbexit;
	int thumbforce;         /* whether the pictures are drawn again by demand */
	char *thumbnaildir;
	size_t thumbnaildirlen;

	char *opener;
	char *editor;         /* the program that is written in, when one was named */
	char *terminal;       /* the shell that is opened here, when one was named */

	/*
	 * The files that are waiting to be put somewhere else.  They are kept
	 * by name, and not by a copy of themselves, for a cut that was carried
	 * out at once would be a cut that could not be undone by giving up on it.
	 */
	char **clipboard;
	int nclipboard;
	int clipboardcut;       /* whether they are to be moved and not copied */

	/*
	 * What the menu asked for that cannot be done where it stands: where
	 * the window is to go, and whether it is to be read again rather than
	 * kept as it is drawn.
	 */
	char *destination;
	int reread;

	/*
	 * How we were started: a window we open for a directory is to be
	 * configured just as this one is, so we hand it the options and
	 * the resources we were ourselves given.
	 */
	char *selfpath;
	char *resname;
	const char **resources;
};

static int hide = 1;
static int thumbnails = 1;      /* whether the pictures of files are drawn */

static struct {
	char u;
	long long int n;
} units[UNIT_LAST] = {
	{ 'B', 1LL },
	{ 'K', 1024LL },
	{ 'M', 1024LL * 1024 },
	{ 'G', 1024LL * 1024 * 1024 },
	{ 'T', 1024LL * 1024 * 1024 * 1024 },
	{ 'P', 1024LL * 1024 * 1024 * 1024 * 1024 },
	{ 'E', 1024LL * 1024 * 1024 * 1024 * 1024 * 1024 },
};

static void
usage(void)
{
	(void)fprintf(stderr, "usage: xfiles [-a] [-N name] [-X resources] [-S window -Z x,y,w,h] [path]\n");
	exit(1);
}

static int
wchdir(const char *path)
{
	if (chdir(path) == -1) {
		warn("%s", path);
		return RETURN_FAILURE;
	}
	return RETURN_SUCCESS;
}

static int
direntselect(const struct dirent *dp)
{
	if (strcmp(dp->d_name, ".") == 0)
		return false;
	if (strcmp(dp->d_name, "..") == 0)
		return true;
	if (hide && dp->d_name[0] == '.')
		return false;
	return true;
}

static void
freeentries(struct FM *fm)
{
	int i;

	for (i = 0; i < fm->nentries; i++) {
		free(fm->entries[i].name);
		free(fm->entries[i].fullname);
		free(fm->entries[i].status);
		fm->entries[i].name = NULL;
		fm->entries[i].fullname = NULL;
		fm->entries[i].status = NULL;
	}
}

static char *
fullpath(char *dir, char *file)
{
	char buf[PATH_MAX];

	if (strcmp(dir, "/") == 0)
		dir = "";
	(void)snprintf(buf, sizeof(buf), "%s/%s", dir, file);
	return estrdup(buf);
}

/*
 * How big a file is, said the way a person says it: so many bytes, or
 * kilobytes and the like, with a decimal when the file is smaller than a
 * hundred of them and without one when it is bigger.
 */
static char *
sizetext(long long int size)
{
	int i;
	long long int number, fract;
	char buf[64];

	if (size <= 0)
		return estrdup("0B");
	/* the last unit is kept for whatever is bigger than the one before it */
	for (i = 0; i < UNIT_LAST - 1; i++)
		if (size < units[i + 1].n)
			break;
	fract = (i == 0) ? 0 : size % units[i].n;
	fract /= (i == 0) ? 1 : units[i - 1].n;
	fract = (10 * fract + 512) / 1024;
	number = size / units[i].n;
	if (number <= 0)
		return estrdup("0B");
	if (fract >= 10 || (fract >= 5 && number >= 100)) {
		number++;
		fract = 0;
	}
	/* a byte is a whole byte, and is not told as a part of one */
	if (number >= 100 || i == 0)
		(void)snprintf(buf, sizeof(buf), "%lld%c", number, units[i].u);
	else
		(void)snprintf(buf, sizeof(buf), "%lld.%lld%c", number, fract, units[i].u);
	return estrdup(buf);
}

/*
 * The line that is written under a selected icon, at the right of its name:
 * how big the file is, who it belongs to, and when it was last changed.  It
 * is written when the directory is read, which spares reading the file again
 * every time the pointer passes over it.
 */
static char *
statusfmt(struct stat *sb)
{
	time_t time;
	struct passwd *pw = NULL;
	struct group *gr = NULL;
	struct tm tm;
	char *user = "?";
	char *group = "";
	char *sep = "";
	char *size;
	char timebuf[128];
	char buf[STATUS_BUFSIZE];

	size = sizetext(sb->st_size);
	pw = getpwuid(sb->st_uid);
	gr = getgrgid(sb->st_gid);
	if (gr != NULL && gr->gr_name != NULL)
		group = gr->gr_name;
	if (pw != NULL && pw->pw_name != NULL) {
		user = pw->pw_name;
		if (strcmp(user, group) == 0) {
			group = "";
		} else {
			sep = ":";
		}
	}
	time = sb->st_mtim.tv_sec;
	(void)localtime_r(&time, &tm);
	(void)strftime(timebuf, sizeof(timebuf), "%F %R", &tm);
	(void)snprintf(
		buf,
		sizeof(buf),
		"%s - %s%s%s - %s",
		size,
		user,
		sep,
		group,
		timebuf
	);
	free(size);
	return estrdup(buf);
}

static int
isdir(Item *entry)
{
	return (entry->mode & MODE_MASK) == MODE_DIR;
}

static int
entrycmp(const void *ap, const void *bp)
{
	int aisdir, bisdir;
	Item *a, *b;

	a = (Item *)ap;
	b = (Item *)bp;
	/* dotdot (parent directory) first */
	if (strcmp(a->name, "..") == 0)
		return -1;
	if (strcmp(b->name, "..") == 0)
		return 1;

	/* directories first */
	aisdir = isdir(a);
	bisdir = isdir(b);
	if (aisdir && !bisdir)
		return -1;
	if (bisdir && !aisdir)
		return 1;

	/* dotentries (hidden entries) first */
	if (a->name[0] == '.' && b->name[0] != '.')
		return -1;
	if (b->name[0] == '.' && a->name[0] != '.')
		return 1;
	return strcoll(a->name, b->name);
}

/*
 * Where the thumbnail of a file is kept.
 *
 * The size of the thumbnail is part of its name, for the interface draws
 * them as big as its icons, which depends on the resolution of the screen:
 * a thumbnail we have to enlarge is a thumbnail that is blurred, and one we
 * have to shrink is a thumbnail whose making was wasted.
 */
static int
setthumbpath(struct FM *fm, char *orig, char *thumb, int size)
{
	char buf[PATH_MAX];
	int i, n;

	if (realpath(orig, buf) == NULL)
		return RETURN_FAILURE;
	for (i = 0; buf[i] != '\0'; i++)
		if (buf[i] == '/')
			buf[i] = '%';
	/*
	 * A name we had to cut short would be the name of another file, so
	 * such a file simply keeps its icon instead of sharing a thumbnail.
	 */
	n = snprintf(thumb, PATH_MAX, "%s/%s.%d.ppm", fm->thumbnaildir, buf, size);
	if (n < 0 || n >= PATH_MAX)
		return RETURN_FAILURE;
	return RETURN_SUCCESS;
}

static int
thumbexit(struct FM *fm)
{
	int ret;

	ret = 0;
	etlock(&fm->thumblock);
	if (fm->thumbexit)
		ret = 1;
	etunlock(&fm->thumblock);
	return ret;
}

/*
 * Whether the pictures of the directory are to be drawn although they are
 * already kept.
 */
static int
thumbforced(struct FM *fm)
{
	int ret;

	ret = 0;
	etlock(&fm->thumblock);
	if (fm->thumbforce)
		ret = 1;
	etunlock(&fm->thumblock);
	return ret;
}

static int
timespeclt(struct timespec *tsp, struct timespec *usp)
{
	return (tsp->tv_sec == usp->tv_sec)
	     ? (tsp->tv_nsec < usp->tv_nsec)
	     : (tsp->tv_sec < usp->tv_sec);
}

static bool
checkicon(struct FM *fm, Item *entry, struct IconPatt *icon)
{
	int flags;
	char *s, *t;

	t = icon->patt;
	if (t == NULL)
		return false;
	if (t[0] == '~' || strchr(t, '/') != NULL) {
		flags = FNM_CASEFOLD | FNM_PATHNAME;
		s = entry->fullname;
	} else {
		flags = FNM_CASEFOLD;
		s = entry->name;
	}
	if (s == NULL)
		return false;
	if (t[0] == '~') {
		if (strncmp(fm->home, s, fm->homelen) != 0)
			return false;
		t++;
		s += fm->homelen;
	}
	return s != NULL &&
		((icon->mode & MODE_MASK) == MODE_ANY ||
		(icon->mode & MODE_MASK) == (entry->mode & MODE_MASK)) &&
		(!(icon->mode & MODE_LINK) || (entry->mode & MODE_LINK)) &&
		(!(icon->mode & MODE_EXEC) || (entry->mode & MODE_EXEC)) &&
		(!(icon->mode & MODE_READ) || (entry->mode & MODE_READ)) &&
		(!(icon->mode & MODE_WRITE) || (entry->mode & MODE_WRITE)) &&
		fnmatch(t, s, flags) == 0;
}

static size_t
geticon(struct FM *fm, Item *entry)
{
	size_t i;

	/* parent directory is a special case */
	if (strcmp(entry->name, "..") == 0)
		return icon_for_updir;
	/* first check user-defined matches */
	for (i = 0; i < fm->nuserpatts; i++)
		if (checkicon(fm, entry, &fm->userpatts[i]))
			return fm->userpatts[i].index;
	/* then check hardcoded icon matches */
	for (i = 0; i < nicon_patts; i++)
		if (checkicon(fm, entry, &icon_patts[i]))
			return icon_patts[i].index;
	/* just return directory or regular file then */
	if (isdir(entry))
		return icon_for_dir;
	return icon_for_file;
}

/*
 * Whether the thumbnail we kept is newer than the file it was drawn from, and
 * is therefore still the picture of it.
 */
static int
thumbfresh(char *orig, char *thumb)
{
	struct timespec origt, thumbt;
	struct stat sb;

	if (stat(thumb, &sb) == -1)
		return false;
	thumbt = sb.st_mtim;
	if (stat(orig, &sb) == -1)
		return false;
	origt = sb.st_mtim;
	return timespeclt(&origt, &thumbt);
}

/*
 * Which picture to draw for a file, if it is the kind of file that has one.
 *
 * Only files can be drawn, and only the files we are allowed to read; which
 * files those are, and which library draws the picture of each of them, is
 * the business of ./thumb.h.
 */
static enum ThumbType
entrythumbtype(Item *entry)
{
	if ((entry->mode & MODE_MASK) != MODE_FILE || !(entry->mode & MODE_READ))
		return THUMB_NONE;
	return thumbtype(entry->name);
}

static void *
thumbnailer(void *arg)
{
	struct FM *fm;
	enum ThumbType type;
	int i, size;
	int force;
	char path[PATH_MAX];

	fm = (struct FM *)arg;
	/*
	 * The size we draw for does not change while we are drawing; were the
	 * interface to be drawn bigger while we run, the new thumbnails would
	 * come with the next directory we show.
	 */
	size = widget_iconsize(fm->widget);
	force = thumbforced(fm);
	for (i = 0; i < fm->nentries; i++) {
		if (thumbexit(fm))
			break;
		if (fm->entries[i].fullname == NULL)
			continue;
		if ((type = entrythumbtype(&fm->entries[i])) == THUMB_NONE)
			continue;
		if (strncmp(fm->entries[i].fullname, fm->thumbnaildir, fm->thumbnaildirlen) == 0)
			continue;
		if (setthumbpath(fm, fm->entries[i].fullname, path, size) == RETURN_FAILURE)
			continue;
		/*
		 * A thumbnail is kept until the file it was drawn from changes,
		 * which spares us drawing the same picture again every time we look
		 * at the same directory.  A file we cannot draw a picture of keeps
		 * its icon, and hears no more about it from us.  A directory whose
		 * pictures were asked for by hand is drawn again whole, whatever
		 * was kept of it before.
		 */
		if ((!thumbfresh(fm->entries[i].fullname, path) || force) &&
		    makethumbnail(fm->entries[i].fullname, path, size, type) == RETURN_FAILURE)
			continue;
		widget_thumb(fm->widget, path, i);
	}
	pthread_exit(0);
}

static void
closethumbthread(struct FM *fm)
{
	if (!fm->thumbthreadrunning)
		return;
	etlock(&fm->thumblock);
	fm->thumbexit = 1;
	etunlock(&fm->thumblock);
	etjoin(fm->thumbthread, NULL);
	fm->thumbthreadrunning = 0;
	etlock(&fm->thumblock);
	fm->thumbforce = 0;
	etunlock(&fm->thumblock);
}

/*
 * The thread that draws the thumbnails, started again whenever a directory is
 * read again; it is asked to stop, and waited for, before its window is
 * changed, for it draws into it.
 */
static void
createthumbthread(struct FM *fm)
{
	if (!thumbnails || fm->thumbnaildir == NULL || fm->thumbthreadrunning)
		return;
	etlock(&fm->thumblock);
	fm->thumbexit = 0;
	etunlock(&fm->thumblock);
	etcreate(&fm->thumbthread, thumbnailer, (void *)fm);
	fm->thumbthreadrunning = 1;
}

static unsigned char
filemode(struct FM *fm, struct stat *sb, char *name)
{
	bool ismember;
	struct stat lsb;
	size_t perm_off;
	unsigned char mask, type;
	int i;

	mask = 0x00;
	if (S_ISLNK(sb->st_mode)) {
		mask |= MODE_LINK;
		if (stat(name, &lsb) == -1) {
			type = MODE_BROK;
			goto done;
		}
		sb = &lsb;
	}
	switch (sb->st_mode & S_IFMT) {
	case S_IFBLK:   type = MODE_DEV;     break;
	case S_IFCHR:   type = MODE_DEV;     break;
	case S_IFDIR:   type = MODE_DIR;     break;
	case S_IFIFO:   type = MODE_FIFO;    break;
	case S_IFSOCK:  type = MODE_SOCK;    break;
	default:        type = MODE_FILE;    break;
	}
done:
	ismember = false;
	for (i = 0; i < fm->ngrps; i++) {
		if (fm->grps[i] == sb->st_gid) {
			ismember = true;
			break;
		}
	}
	if (sb->st_uid == fm->uid)
		perm_off = 0;
	else if (sb->st_gid == fm->gid || ismember)
		perm_off = 3;
	else
		perm_off = 6;
	if (sb->st_mode & (S_IRUSR >> perm_off))
		mask |= MODE_READ;
	if (sb->st_mode & (S_IWUSR >> perm_off))
		mask |= MODE_WRITE;
	if (sb->st_mode & (S_IXUSR >> perm_off))
		mask |= MODE_EXEC;
	return type | mask;
}

static int
diropen(struct FM *fm, struct Cwd *cwd, const char *path)
{
	struct dirent **array;
	struct stat sb;
	int i;
	char buf[PATH_MAX];

	if (path != NULL && wchdir(path) == RETURN_FAILURE)
		return RETURN_FAILURE;
	free(cwd->path);
	free(cwd->here);
	egetcwd(buf, sizeof(buf));
	if (stat(buf, &sb) == -1)
		err(EXIT_FAILURE, "stat");
	cwd->path = estrdup(buf);
	fm->time = sb.st_ctim;
	freeentries(fm);
	fm->nentries = escandir(cwd->path, &array, direntselect, NULL);
	if (fm->nentries > fm->capacity) {
		/*
		 * One index more than the entries we have: a drag asks for the
		 * entries it carries, and the array it hands over holds, besides
		 * them, the entry the drag started at.
		 */
		fm->selitems = erealloc(fm->selitems, (fm->nentries + 1) * sizeof(*fm->selitems));
		fm->entries = erealloc(fm->entries, fm->nentries * sizeof(*fm->entries));
		fm->capacity = fm->nentries;
	}
	for (i = 0; i < fm->nentries; i++) {
		if (lstat(array[i]->d_name, &sb) == -1) {
			warn("%s", array[i]->d_name);
			fm->entries[i].status = NULL;
			fm->entries[i].mode = 0;
		} else {
			fm->entries[i].status = statusfmt(&sb);
			fm->entries[i].mode = filemode(fm, &sb, array[i]->d_name);
		}
		fm->entries[i].name = estrdup(array[i]->d_name);
		fm->entries[i].fullname = fullpath(cwd->path, array[i]->d_name);
		fm->entries[i].icon = geticon(fm, &fm->entries[i]);
		free(array[i]);
	}
	free(array);
	qsort(fm->entries, fm->nentries, sizeof(*fm->entries), entrycmp);
	if (strstr(cwd->path, fm->home) == cwd->path &&
	    (cwd->path[fm->homelen] == '/' || cwd->path[fm->homelen] == '\0')) {
		snprintf(buf, PATH_MAX, "~%s", cwd->path + fm->homelen);
	} else {
		snprintf(buf, PATH_MAX, "%s", cwd->path);
	}
	cwd->here = estrdup(buf);
	return RETURN_SUCCESS;
}

static void
initthumbnailer(struct FM *fm)
{
	struct stat sb;
	mode_t mode, dir_mode;
	size_t len;
	int mkdir_errno;
	int written;
	bool done;
	char path[PATH_MAX];
	char *slash, *str;

	/*
	 * Where the pictures are kept: the cache a person named, and otherwise the
	 * place the desktop specification promises, which is the cache directory
	 * inside the home directory.  Almost nobody sets those variables, and a
	 * file manager that drew no pictures because one of them was missing would
	 * look broken rather than quiet.
	 */
	str = getenv("CACHEDIR");
	if (str == NULL || str[0] == '\0')
		str = getenv("XDG_CACHE_HOME");
	if (str != NULL && str[0] != '\0') {
		written = snprintf(path, PATH_MAX, "%s", str);
	} else if (fm->home != NULL && fm->home[0] != '\0') {
		written = snprintf(path, PATH_MAX, "%s/.cache", fm->home);
	} else
		return;
	if (written < 0 || PATH_MAX <= (size_t)written)
		return;
	/*
	 * The slashes a path ends with are taken off, so that the directory we add
	 * is joined by one slash and not by two.
	 */
	len = strlen(path);
	while (1 < len && path[len - 1] == '/')
		path[--len] = '\0';
	if (PATH_MAX < len + 12)        /* strlen("/thumbnails") + '\0' */
		return;
	mode = 0700;
	dir_mode = 0755;
	(void)snprintf(path + len, PATH_MAX - len, "/thumbnails");
	fm->thumbnaildir = estrdup(path);
	slash = path;
	for (;;) {
		slash += strspn(slash, "/");
		slash += strcspn(slash, "/");
		done = (*slash == '\0');
		*slash = '\0';
		if (mkdir(path, done ? mode : dir_mode) == -1) {
			mkdir_errno = errno;
			if (stat(path, &sb) == -1) {
				errno = mkdir_errno;
				warn("%s", fm->thumbnaildir);
				goto error;
			}
			if (!S_ISDIR(sb.st_mode)) {
				errno = ENOTDIR;
				warn("%s", fm->thumbnaildir);
				goto error;
			}
		}
		if (done)
			break;
		*slash = '/';
	}
	fm->thumbnaildirlen = strlen(fm->thumbnaildir);
	return;
error:
	free(fm->thumbnaildir);
	fm->thumbnaildir = NULL;
	fm->thumbnaildirlen = 0;
	return;
}

/*
 * A program that is started apart from us.
 *
 * The fork twice over leaves the program with no parent of ours to wait for,
 * so that it is not left half-way between us and the window manager when it
 * is done with; what is waited for is only the process of the fork itself,
 * which is gone as soon as the program is started.  Where the program is to
 * stand is given too, for a shell is asked to stand where the window is
 * looking, and a program that opens a file cares nothing where it stands.
 */
static void
detached(const char *dir, char *const argv[])
{
	pid_t pid;

	if ((pid = efork()) == 0) {
		if (efork() == 0) {
			if (dir != NULL)
				(void)wchdir(dir);
			eexec(argv);
			/*
			 * Not exit(): we are a process of our own since the fork
			 * above, with threads of the window that forked us running
			 * around us, and the state those threads share with us is
			 * not ours to flush.
			 */
			_exit(EXIT_FAILURE);
		}
		_exit(EXIT_SUCCESS);
	}
	waitpid(pid, NULL, 0);
}

static void
fileopen(struct FM *fm, char *path)
{
	detached(NULL, (char *[]){ fm->opener, path, NULL });
}


/*
 * The program we are running from.  A window we open for another directory
 * is started from that directory, so the name we were handed need not name
 * us there anymore.
 */
static char *
selfpath(char *argv0)
{
	char buf[PATH_MAX];
	ssize_t len;

	if ((len = readlink("/proc/self/exe", buf, sizeof(buf) - 1)) != -1) {
		buf[len] = '\0';
		return estrdup(buf);
	}
	return estrdup(argv0 != NULL ? argv0 : APPNAME);
}

/*
 * Show a directory in a window of its own.
 *
 * A spatial browser does not move a window from one directory to another:
 * every directory keeps the place it was given on the screen until the user
 * is done with it.  We therefore open another XFiles instead of changing
 * the directory of the window we have, and give it the options and the
 * resources we were ourselves given, so that it looks just as this window
 * does.  Where the new window ends up is left to the window manager.
 */
static int
windowspawn(struct FM *fm, const char *path, char *springparent, char *springorigin)
{
	char **argv, **p;
	int i;

	p = argv = emalloc((2 * MAX_RESOURCES + 10) * sizeof(*argv));
	*p++ = fm->selfpath;
	if (!hide)
		*p++ = "-a";
	*p++ = "-N";
	*p++ = fm->resname;
	for (i = 0; fm->resources[i] != NULL; i++) {
		*p++ = "-X";
		*p++ = (char *) fm->resources[i];
	}
	if (springparent != NULL) {
		*p++ = "-S";
		*p++ = springparent;
	}
	if (springorigin != NULL) {
		*p++ = "-Z";
		*p++ = springorigin;
	}
	*p++ = (char *) path;
	*p = NULL;
	detached(NULL, argv);
	free(argv);
	return RETURN_SUCCESS;
}

static int
windowopen(struct FM *fm, const char *path)
{
	return windowspawn(fm, path, NULL, NULL);
}

/*
 * Open the folder that is entry `index` in a window of its own, coming out of
 * its icon: the window is started first, and the folder blinks while it is
 * being made, so that the blinking costs no time of its own.
 */
static int
windowopenentry(struct FM *fm, int index)
{
	char origin[64];
	int x, y, w, h;

	if (!widget_iconrect(fm->widget, index, &x, &y, &w, &h))
		return windowopen(fm, fm->entries[index].fullname);
	(void)snprintf(origin, sizeof(origin), "%d,%d,%d,%d", x, y, w, h);
	(void)windowspawn(fm, fm->entries[index].fullname, NULL, origin);
	widget_openflash(fm->widget, index);
	return RETURN_SUCCESS;
}

/*
 * A folder that a drag was held over springs open: it is shown in a window of
 * its own that knows it was sprung open, and from where, so that it comes out
 * of the folder, and closes by itself when the drag is done with it.
 */
static void
springopen(void *arg, int index, unsigned long parent, int x, int y, int w, int h)
{
	struct FM *fm = arg;
	char win[32], origin[64];

	if (index < 0 || index >= fm->nentries || !isdir(&fm->entries[index]))
		return;
	(void)snprintf(win, sizeof(win), "%lu", parent);
	(void)snprintf(origin, sizeof(origin), "%d,%d,%d,%d", x, y, w, h);
	(void)windowspawn(fm, fm->entries[index].fullname, win, origin);
}


/*
 * What a right click, a drop, or a control key stands for.
 *
 * This was the business of a script that was looked for in the PATH, and the
 * script needed a menu, a prompt, a clipboard, and a mind of its own about what
 * a file is.  All of that is here now: the menus are drawn with the colours and
 * the face of the window they belong to, they ask for nothing but the screen
 * they are drawn on, and they cannot be missing, misconfigured, or of a different
 * opinion than the window behind them.
 *
 * Every function of this section answers with RETURN_SUCCESS, or with
 * RETURN_FAILURE when the window was closed while it was being dealt with, which
 * is the only reason there is nothing left to go on with.
 */

/* What a drop is to do with the files it carries. */
enum {
	DROP_COPY,
	DROP_MOVE,
	DROP_LINK,
	DROP_NONE,          /* the person looked at the menu and changed their mind */
};

static int keycommand(struct FM *fm, const char *name, int nitems);

/* the key of a command, written at the right of its entry in a menu */
#define K(command) widget_keyof(fm->widget, (command))

/* The menu of the selected files. */
enum {
	ENTRY_OPEN,
	ENTRY_EDIT,
	ENTRY_OPENWITH,
	ENTRY_NEWWINDOW,
	ENTRY_NEWBAR,
	ENTRY_NEWFOLDER,
	ENTRY_NEWFILE,
	ENTRY_FILEBAR,
	ENTRY_RENAME,
	ENTRY_DUPLICATE,
	ENTRY_LINK,
	ENTRY_CLIPBAR,
	ENTRY_COPY,
	ENTRY_CUT,
	ENTRY_DELBAR,
	ENTRY_DELETE,
	ENTRY_PROPBAR,
	ENTRY_PROPERTIES,
	ENTRY_LAST,
};

/* The menu of the directory, where nothing is selected. */
enum {
	DIR_NEWFOLDER,
	DIR_NEWFILE,
	DIR_CLIPBAR,
	DIR_PASTE,
	DIR_PASTEMOVE,
	DIR_SELECTALL,
	DIR_GOBAR,
	DIR_UP,
	DIR_HOME,
	DIR_TERMBAR,
	DIR_TERMINAL,
	DIR_NEWWINDOW,
	DIR_VIEWBAR,
	DIR_HIDE,
	DIR_REFRESH,
	DIR_THUMBBAR,
	DIR_THUMBS,
	DIR_CLEARTHUMBS,
	DIR_PROPBAR,
	DIR_PROPERTIES,
	DIR_LAST,
};

static void
clipboardclear(struct FM *fm)
{
	int i;

	for (i = 0; i < fm->nclipboard; i++)
		free(fm->clipboard[i]);
	free(fm->clipboard);
	fm->clipboard = NULL;
	fm->nclipboard = 0;
	fm->clipboardcut = false;
}

/*
 * Whether an entry of a directory is one of its own files.
 *
 * The parent directory is shown as an entry because it is somewhere a person
 * can go to, and not because it is a file of the directory it is listed in:
 * copying it, renaming it, or removing it would be an operation upon the
 * directory we are standing in, which is never what was asked for.
 */
static int
isownfile(Item *entry)
{
	return strcmp(entry->name, "..") != 0;
}

/* How many of the selected entries can be dealt with at all. */
static int
nmanageable(struct FM *fm, int nitems)
{
	int i, n;

	n = 0;
	for (i = 0; i < nitems; i++)
		if (isownfile(&fm->entries[fm->selitems[i]]))
			n++;
	return n;
}

/* The name with a text written at the end of it, in an allocated string. */
static char *
suffixed(const char *name, const char *suffix)
{
	size_t n, m;
	char *both;

	n = strlen(name);
	m = strlen(suffix);
	both = emalloc(n + m + 1);
	memcpy(both, name, n);
	memcpy(both + n, suffix, m + 1);
	return both;
}

/*
 * A box that is read and then closed.
 *
 * A box is a menu whose lines cannot be chosen, headed by what it is about and
 * closed by the one entry that can be chosen: a person who means to read it
 * reads it and presses Escape or chooses to close it, and one who does not means
 * to be rid of it either way.
 */
static int
readbox(struct FM *fm, const char *title, const struct WidgetEntry *lines, int nlines)
{
	struct WidgetEntry *entries;
	int i, n, index, answer;

	entries = emalloc((nlines + 3) * sizeof(*entries));
	n = 0;
	entries[n++] = (struct WidgetEntry){ title, NULL, WIDGET_DISABLED };
	entries[n++] = (struct WidgetEntry){ NULL, NULL, WIDGET_SEPARATOR };
	for (i = 0; i < nlines; i++)
		entries[n++] = lines[i];
	entries[n++] = (struct WidgetEntry){ "close", NULL, WIDGET_ENTRY };
	answer = widget_menu(fm->widget, entries, n, n - 1, &index);
	free(entries);
	return answer;
}

/*
 * The reasons of a batch, told once.
 *
 * A hundred files that could not be copied are a hundred lines of reasons, and
 * a box taller than the screen is a box nobody reads: what does not fit is
 * counted instead of written, which is at least honest about what is missing.
 */
static int
report(struct FM *fm, Errs *errs)
{
	struct WidgetEntry *lines;
	char more[64], *text, *line, *next;
	unsigned long left;
	int n, answer;

	if (!errs_failed(errs)) {
		errs_free(errs);
		return RETURN_SUCCESS;
	}

	text = estrdup(errs_text(errs));
	lines = emalloc((strlen(text) + 2) * sizeof(*lines));
	n = 0;
	line = text;
	while (*line != '\0' && n < MAX_REPORT) {
		next = strchr(line, '\n');
		if (next != NULL)
			*next++ = '\0';
		if (*line != '\0')
			lines[n++] = (struct WidgetEntry){ line, NULL, WIDGET_DISABLED };
		if (next == NULL)
			break;
		line = next;
	}
	left = errs->n - (unsigned long)n;
	if (left > 0) {
		(void)snprintf(more, sizeof(more), "and %lu more", left);
		lines[n++] = (struct WidgetEntry){ more, NULL, WIDGET_DISABLED };
	}
	answer = readbox(fm, "what could not be done", lines, n);
	free(text);
	free(lines);
	errs_free(errs);
	return answer == WIDGET_CLOSED ? RETURN_FAILURE : RETURN_SUCCESS;
}

#define QUESTIONLEN 60          /* bytes of a y-or-n question written out */

/*
 * Whether a batch of files is really to be lost.
 *
 * There is no place these files come back from, so the question is asked in
 * the minibuffer and answered with y or n; anything but y keeps them.
 */
static int
confirmtolose(struct FM *fm, int nitems)
{
	char question[PATH_MAX * 3 + 64];
	const char **names;
	int i, n = 0, answer;

	/*
	 * The question names what goes: up to three names in the line itself,
	 * and every one of them in the list above it, for the eye to run down
	 * before the y.
	 */
	names = ecalloc((size_t)max(nitems, 1), sizeof(*names));
	for (i = 0; i < nitems; i++)
		if (isownfile(&fm->entries[fm->selitems[i]]))
			names[n++] = fm->entries[fm->selitems[i]].name;
	/*
	 * As many names as keep the line short enough for a bar (QUESTIONLEN
	 * bytes), the rest counted: "delete a, b and 5 more"; when not even
	 * the first fits, the count alone.
	 */
	question[0] = '\0';
	for (i = min(n, 3); i > 0 && (question[0] == '\0' || strlen(question) > QUESTIONLEN); i--) {
		if (i == n && n == 1)
			(void)snprintf(question, sizeof(question), "delete %s for good?", names[0]);
		else if (i == n && n == 2)
			(void)snprintf(question, sizeof(question), "delete %s and %s for good?", names[0], names[1]);
		else if (i == n)
			(void)snprintf(question, sizeof(question), "delete %s, %s and %s for good?",
			               names[0], names[1], names[2]);
		else if (i == 1)
			(void)snprintf(question, sizeof(question), "delete %s and %d more for good?",
			               names[0], n - 1);
		else
			(void)snprintf(question, sizeof(question), "delete %s, %s%s%s and %d more for good?",
			               names[0], names[1], i > 2 ? ", " : "", i > 2 ? names[2] : "", n - i);
	}
	if (n > 1 && strlen(question) > QUESTIONLEN)
		(void)snprintf(question, sizeof(question), "delete %d files for good?", n);
	answer = n > 1 ? widget_yesnolist(fm->widget, question, names, n) :
	                 widget_yesno(fm->widget, question);
	free(names);
	return answer;
}

/*
 * The files that were opened.
 *
 * Only one directory can become the place this window shows, so the last of the
 * selected ones is where we go and the rest are opened with the program that was
 * chosen for them, which is the way it has to be done for a person who selects
 * three programs and presses Enter.
 */
static int
openentries(struct FM *fm, int nitems)
{
	Item *entry;
	int i;

	for (i = 0; i < nitems; i++) {
		if (fm->selitems[i] < 0 || fm->selitems[i] >= fm->nentries)
			continue;
		entry = &fm->entries[fm->selitems[i]];
		if (!isdir(entry)) {
			fileopen(fm, entry->fullname);
			continue;
		}
		if (widget_spatialbrowse(fm->widget)) {
			/*
			 * Spatial browsing: every directory keeps a window of its
			 * own, so that the directories one is working with stay
			 * where they were put.  The parent directory too comes
			 * out of its icon into a window of its own, as it does
			 * when a drag springs it open; going up with BackSpace or
			 * from the menu still moves this window instead.
			 */
			windowopenentry(fm, fm->selitems[i]);
			continue;
		}
		free(fm->destination);
		fm->destination = estrdup(entry->fullname);
		return RETURN_SUCCESS;
	}
	return RETURN_SUCCESS;
}

/* The selected files in windows of their own. */
static int
openinnewwindow(struct FM *fm, int nitems)
{
	Item *entry;
	int i;

	for (i = 0; i < nitems; i++) {
		if (fm->selitems[i] < 0 || fm->selitems[i] >= fm->nentries)
			continue;
		entry = &fm->entries[fm->selitems[i]];
		if (isdir(entry))
			windowopenentry(fm, fm->selitems[i]);
		else
			fileopen(fm, entry->fullname);
	}
	return RETURN_SUCCESS;
}

/*
 * The selected files, kept aside for later.
 *
 * Nothing is done to the files themselves: only their names are remembered, and
 * whether they are to be moved or copied when they are asked for again.  A
 * person who cuts a file and then copies another one has changed their mind, and
 * the first file stays where it is.
 */
static int
clipboardset(struct FM *fm, int nitems, int cut)
{
	int i;

	clipboardclear(fm);
	for (i = 0; i < nitems; i++) {
		if (!isownfile(&fm->entries[fm->selitems[i]]))
			continue;
		fm->clipboard = erealloc(fm->clipboard, (fm->nclipboard + 1) * sizeof(*fm->clipboard));
		fm->clipboard[fm->nclipboard++] = estrdup(fm->entries[fm->selitems[i]].fullname);
	}
	fm->clipboardcut = cut;
	return RETURN_SUCCESS;
}

/*
 * The progress of a long batch.
 *
 * A batch that copies, moves or deletes is told to the window as it goes, so
 * that a person who dropped a few gigabytes, or a few thousand files, sees how
 * far it has gone, how fast, how long it still takes, and can stop it.  What is
 * to be carried is counted first, for a bar is only worth something when it
 * knows its end; a move within one filesystem is a rename, which takes no time
 * whatever its size, and is not counted.  The panel shows only for a batch that
 * takes long enough to be waited for: one that is done in a moment is done
 * before the panel would have been read.
 */

#define FILEWEIGHT      4096    /* making a file costs about as much as carrying this */
#define PROGRESS_DELAY  400     /* milliseconds of a batch before the panel shows */
#define PROGRESS_FRAME  50      /* milliseconds between two drawings of it */

struct Job {
	struct FM *fm;
	const char *verb;       /* "copying", "moving", "deleting" */
	char *where;            /* where to, as it is written for a person */
	int bytewise;           /* whether bytes are carried, or only files removed */
	int counting;           /* whether the files are still being counted */
	int shown;              /* whether the panel is up */
	int closed;             /* whether the window was closed meanwhile */
	long long totalbytes, donebytes;
	long totalfiles, donefiles;
	struct timespec start, last, mark;
	long long markunits, markbytes;
	double rate, byterate;  /* units and bytes per second, smoothed */
	char current[PATH_MAX];
};

static char *shortpath(struct FM *fm, const char *path);

static long
msbetween(const struct timespec *a, const struct timespec *b)
{
	return (b->tv_sec - a->tv_sec) * 1000L + (b->tv_nsec - a->tv_nsec) / 1000000L;
}

static void
durationtext(char *buf, size_t size, double seconds)
{
	long s = (long)(seconds + 0.5);

	if (s >= 3600)
		(void)snprintf(buf, size, "%ld:%02ld:%02ld", s / 3600, s / 60 % 60, s % 60);
	else
		(void)snprintf(buf, size, "%ld:%02ld", s / 60, s % 60);
}

/* A count, written with a thin space between its thousands. */
static const char *
counttextn(char *buf, size_t size, long n)
{
	char digits[32];
	size_t len, i, j;

	(void)snprintf(digits, sizeof(digits), "%ld", n);
	len = strlen(digits);
	for (i = j = 0; i < len && j + 4 < size; i++) {
		if (i > 0 && (len - i) % 3 == 0 && digits[0] != '-') {
			buf[j++] = '\xE2';
			buf[j++] = '\x80';
			buf[j++] = '\x89';
		}
		buf[j++] = digits[i];
	}
	buf[j] = '\0';
	return buf;
}

static void
jobdescribe(struct Job *job, struct WidgetProgress *wp, char *title, size_t tsize,
	char *detail, size_t dsize, int finished)
{
	char *done, *total, *rate, eta[32], n1[48], n2[48];
	double units, totalunits, f;

	if (job->counting) {
		total = sizetext(job->totalbytes);
		(void)snprintf(title, tsize, "counting what to %s%s%s",
		    job->verb[0] == 'c' ? "copy" : job->verb[0] == 'm' ? "move" : "delete",
		    job->where != NULL ? " to " : "", job->where != NULL ? job->where : "");
		if (job->bytewise)
			(void)snprintf(detail, dsize, "%s items, %s so far",
			    counttextn(n1, sizeof(n1), job->totalfiles), total);
		else
			(void)snprintf(detail, dsize, "%s items so far",
			    counttextn(n1, sizeof(n1), job->totalfiles));
		free(total);
		wp->fraction = -1.0;
	} else {
		(void)snprintf(title, tsize, "%s %s %s%s%s",
		    !finished ? job->verb :
		    job->verb[0] == 'c' ? "copied" : job->verb[0] == 'm' ? "moved" : "deleted",
		    counttextn(n1, sizeof(n1), job->totalfiles),
		    job->totalfiles == 1 ? "item" : "items",
		    job->where != NULL ? " to " : "", job->where != NULL ? job->where : "");
		units = job->donebytes + (double)job->donefiles * FILEWEIGHT;
		totalunits = job->totalbytes + (double)job->totalfiles * FILEWEIGHT;
		f = totalunits > 0 ? units / totalunits : 0.0;
		wp->fraction = f > 1.0 ? 1.0 : f;
		if (job->rate > 0.0 && totalunits > units)
			durationtext(eta, sizeof(eta), (totalunits - units) / job->rate);
		else
			(void)snprintf(eta, sizeof(eta), "\xE2\x80\xA6");
		counttextn(n1, sizeof(n1), job->donefiles);
		counttextn(n2, sizeof(n2), job->totalfiles);
		if (finished) {
			struct timespec now;
			double took;

			(void)clock_gettime(CLOCK_MONOTONIC, &now);
			took = msbetween(&job->start, &now) / 1000.0;
			durationtext(eta, sizeof(eta), took);
			done = sizetext(job->donebytes);
			rate = sizetext(took > 0.0 ? (long long)(job->donebytes / took) : 0);
			if (job->bytewise)
				(void)snprintf(detail, dsize,
				    "%s  \xC2\xB7  %s items  \xC2\xB7  %s/s on average  \xC2\xB7  took %s",
				    done, n1, rate, eta);
			else
				(void)snprintf(detail, dsize, "%s items  \xC2\xB7  took %s", n1, eta);
			free(done);
			free(rate);
		} else if (job->bytewise) {
			done = sizetext(job->donebytes);
			total = sizetext(job->totalbytes);
			rate = sizetext((long long)job->byterate);
			(void)snprintf(detail, dsize,
			    "%s of %s  \xC2\xB7  %s of %s items  \xC2\xB7  %s/s  \xC2\xB7  %s left",
			    done, total, n1, n2, rate, eta);
			free(done);
			free(total);
			free(rate);
		} else {
			(void)snprintf(detail, dsize, "%s of %s items  \xC2\xB7  %s left",
			    n1, n2, eta);
		}
	}
}

static int
jobshow(struct Job *job)
{
	struct WidgetProgress wp;
	char title[PATH_MAX + 64], detail[256];
	char *current;
	int status;

	jobdescribe(job, &wp, title, sizeof(title), detail, sizeof(detail), 0);
	current = shortpath(job->fm, job->current);
	wp.title = title;
	wp.detail = detail;
	wp.current = current;
	status = widget_progress(job->fm->widget, &wp);
	free(current);
	return status;
}

static int
jobtick(void *arg, long long bytes, long files, const char *path)
{
	struct Job *job = arg;
	struct timespec now;
	double dt, inst, units;
	int status;

	if (!job->counting) {
		job->donebytes += bytes;
		job->donefiles += files;
	}
	(void)clock_gettime(CLOCK_MONOTONIC, &now);
	if (!job->shown && msbetween(&job->start, &now) < PROGRESS_DELAY)
		return 0;
	if (job->shown && msbetween(&job->last, &now) < PROGRESS_FRAME)
		return 0;
	if (path != NULL)
		(void)snprintf(job->current, sizeof(job->current), "%s", path);
	if (!job->counting && msbetween(&job->mark, &now) >= 500) {
		dt = msbetween(&job->mark, &now) / 1000.0;
		units = job->donebytes + (double)job->donefiles * FILEWEIGHT;
		inst = (units - job->markunits) / dt;
		job->rate = job->rate > 0.0 ? 0.7 * job->rate + 0.3 * inst : inst;
		inst = (job->donebytes - job->markbytes) / dt;
		job->byterate = job->byterate > 0.0 ? 0.7 * job->byterate + 0.3 * inst : inst;
		job->markunits = (long long)units;
		job->markbytes = job->donebytes;
		job->mark = now;
	}
	job->shown = 1;
	job->last = now;
	status = jobshow(job);
	if (status == WIDGET_CLOSED) {
		job->closed = 1;
		return 1;
	}
	return status == WIDGET_CANCELED;
}

static void
jobbegin(struct FM *fm, struct Job *job, const char *verb, const char *where, int bytewise)
{
	*job = (struct Job){
		.fm = fm,
		.verb = verb,
		.where = (where != NULL) ? shortpath(fm, where) : NULL,
		.bytewise = bytewise,
	};
	(void)clock_gettime(CLOCK_MONOTONIC, &job->start);
	job->last = job->mark = job->start;
	ops_setprogress(jobtick, job);
}

/* Count what is under `path` into the batch. */
static void
jobcount(struct Job *job, const char *path)
{
	job->counting = 1;
	ops_scan(path, &job->totalbytes, &job->totalfiles);
	job->counting = 0;
}

/* The counting is over and the carrying begins: the speed is measured from here. */
static void
jobgo(struct Job *job)
{
	(void)clock_gettime(CLOCK_MONOTONIC, &job->mark);
	job->markunits = 0;
	job->markbytes = 0;
}

/* Whether a move from `path` into `dir` is a rename, which takes no time. */
static int
isrename(const char *path, const char *dir)
{
	struct stat a, b;

	return lstat(path, &a) == 0 && stat(dir, &b) == 0 && a.st_dev == b.st_dev;
}

/* The batch is over; RETURN_FAILURE when the window was closed meanwhile. */
static int
jobend(struct Job *job)
{
	struct WidgetProgress wp;
	char title[PATH_MAX + 64], detail[256];

	if (job->shown) {
		jobdescribe(job, &wp, title, sizeof(title), detail, sizeof(detail), !ops_canceled());
		wp.title = title;
		wp.detail = detail;
		wp.current = "";
		widget_progressend(job->fm->widget, &wp, !ops_canceled());
	}
	ops_setprogress(NULL, NULL);
	free(job->where);
	job->where = NULL;
	return job->closed ? RETURN_FAILURE : RETURN_SUCCESS;
}

/*
 * The files that were kept aside, here.
 *
 * What was cut is forgotten once it has been moved, for a second paste of the
 * same files would be a second move of nothing, and the reason it failed would
 * be a mystery to whoever pressed the key the second time.
 */
static int
pastehere(struct FM *fm, int move)
{
	Errs errs = { NULL, 0 };
	struct Job job;
	char *name, *target;
	int i;

	jobbegin(fm, &job, move ? "moving" : "copying", fm->cwd->path, 1);
	for (i = 0; i < fm->nclipboard && !ops_canceled(); i++)
		if (!move || !isrename(fm->clipboard[i], fm->cwd->path))
			jobcount(&job, fm->clipboard[i]);
	jobgo(&job);
	for (i = 0; i < fm->nclipboard && !ops_canceled(); i++) {
		name = ops_basename(fm->clipboard[i]);
		target = ops_uniquepath(fm->cwd->path, name);
		if (target == NULL) {
			errs_add(&errs, "%s: no name left here\n", name);
		} else if (move) {
			(void)ops_move(fm->clipboard[i], target, &errs);
		} else {
			(void)ops_copy(fm->clipboard[i], target, &errs);
		}
		free(name);
		free(target);
	}
	if (!errs_failed(&errs) && !ops_canceled())
		widget_message(fm->widget, WIDGET_OK, "%s %d %s here", move ? "moved" : "copied",
		               fm->nclipboard, fm->nclipboard == 1 ? "file" : "files");
	if (move && !ops_canceled())
		clipboardclear(fm);
	fm->reread = true;
	if (jobend(&job) == RETURN_FAILURE) {
		errs_free(&errs);
		return RETURN_FAILURE;
	}
	return report(fm, &errs);
}

/*
 * What a file is to be called, written in a field.
 *
 * The field begins with the name the file has, and the part of it that has to
 * change is all that is typed.  A name that is already taken is not asked about:
 * the file that is there is moved under the name that is free of it, which is
 * what a person who did not notice the clash meant, and what a person who did
 * will see in the directory a moment later.
 */
static int
renameselected(struct FM *fm, int nitems)
{
	Errs errs = { NULL, 0 };
	char *from, *initial, *name, *to;
	int answer;

	if (nitems != 1) {
		widget_message(fm->widget, WIDGET_INFO, "rename one file at a time");
		return RETURN_SUCCESS;
	}
	from = fm->entries[fm->selitems[0]].fullname;
	initial = ops_basename(from);
	answer = widget_prompt(fm->widget, "rename", initial, &name);
	free(initial);
	if (answer != WIDGET_ANSWERED)
		return answer == WIDGET_CLOSED ? RETURN_FAILURE : RETURN_SUCCESS;
	if (name[0] != '\0') {
		to = ops_target(fm->cwd->path, name);
		if (strcmp(to, from) != 0)
			(void)ops_move(from, to, &errs);
		free(to);
	}
	free(name);
	fm->reread = true;
	return report(fm, &errs);
}

/*
 * The same files once more.
 *
 * The copy takes the first name that is free, which is the name a copy from
 * another directory would take too, so that the two are told apart by the number
 * and by nothing else.
 */
static int
duplicateselected(struct FM *fm, int nitems)
{
	Errs errs = { NULL, 0 };
	struct Job job;
	char *from, *name, *target;
	int i;

	jobbegin(fm, &job, "copying", fm->cwd->path, 1);
	for (i = 0; i < nitems && !ops_canceled(); i++)
		if (isownfile(&fm->entries[fm->selitems[i]]))
			jobcount(&job, fm->entries[fm->selitems[i]].fullname);
	jobgo(&job);
	for (i = 0; i < nitems && !ops_canceled(); i++) {
		if (!isownfile(&fm->entries[fm->selitems[i]]))
			continue;
		from = fm->entries[fm->selitems[i]].fullname;
		name = ops_basename(from);
		target = ops_uniquepath(fm->cwd->path, name);
		if (target == NULL)
			errs_add(&errs, "%s: no name left here\n", name);
		else
			(void)ops_copy(from, target, &errs);
		free(name);
		free(target);
	}
	fm->reread = true;
	if (jobend(&job) == RETURN_FAILURE) {
		errs_free(&errs);
		return RETURN_FAILURE;
	}
	return report(fm, &errs);
}

/*
 * A link to a file, written next to it.
 *
 * The name of a link says what it is led to, so the number of a file is kept and
 * only the ending of its name is changed: a link to a program, named after the
 * program, is what a person looks for by name.
 */
static int
linkselected(struct FM *fm, int nitems)
{
	Errs errs = { NULL, 0 };
	char *from, *name, *linkname, *target;
	int i;

	for (i = 0; i < nitems; i++) {
		if (!isownfile(&fm->entries[fm->selitems[i]]))
			continue;
		from = fm->entries[fm->selitems[i]].fullname;
		name = ops_basename(from);
		linkname = suffixed(name, ".lnk");
		target = ops_uniquepath(fm->cwd->path, linkname);
		if (target == NULL)
			errs_add(&errs, "%s: no name left here\n", linkname);
		else
			(void)ops_link(from, target, &errs);
		free(name);
		free(linkname);
		free(target);
	}
	fm->reread = true;
	return report(fm, &errs);
}

/*
 * The end of a file.
 *
 * Nothing here keeps a copy of what it destroys: a file that is deleted is gone
 * from the disk it was on, which is why the names are shown and a second answer
 * asked for.  Whoever deletes a thousand files by a key press reads a box once.
 */
static int
deleteselected(struct FM *fm, int nitems)
{
	Errs errs = { NULL, 0 };
	struct Job job;
	int i, answer;

	if (nmanageable(fm, nitems) == 0)
		return RETURN_SUCCESS;
	answer = confirmtolose(fm, nitems);
	if (answer == WIDGET_CLOSED)
		return RETURN_FAILURE;
	if (answer != WIDGET_ANSWERED)
		return RETURN_SUCCESS;
	jobbegin(fm, &job, "deleting", NULL, 0);
	for (i = 0; i < nitems && !ops_canceled(); i++)
		if (isownfile(&fm->entries[fm->selitems[i]]))
			jobcount(&job, fm->entries[fm->selitems[i]].fullname);
	jobgo(&job);
	for (i = 0; i < nitems && !ops_canceled(); i++) {
		if (!isownfile(&fm->entries[fm->selitems[i]]))
			continue;
		(void)ops_delete(fm->entries[fm->selitems[i]].fullname, &errs);
	}
	fm->reread = true;
	if (!errs_failed(&errs) && !ops_canceled())
		widget_message(fm->widget, WIDGET_OK, "deleted %d %s", nmanageable(fm, nitems),
		               nmanageable(fm, nitems) == 1 ? "file" : "files");
	if (jobend(&job) == RETURN_FAILURE) {
		errs_free(&errs);
		return RETURN_FAILURE;
	}
	return report(fm, &errs);
}

/*
 * A file made where none was.
 *
 * The name is written in a field that completes the paths it is given, which is
 * what a name is worth when it is written by hand: the part of it that the
 * directory already knows need not be typed again.
 */
static int
newsomething(struct FM *fm, int directory)
{
	Errs errs = { NULL, 0 };
	char *name, *path;
	int answer, fd;

	answer = widget_prompt(
		fm->widget,
		directory ? "new directory" : "new file",
		NULL,
		&name
	);
	if (answer != WIDGET_ANSWERED)
		return answer == WIDGET_CLOSED ? RETURN_FAILURE : RETURN_SUCCESS;
	if (name[0] != '\0') {
		path = ops_target(fm->cwd->path, name);
		if (directory) {
			(void)ops_mktree(path, &errs);
		} else if ((fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0666)) == -1) {
			errs_adderrno(&errs, path);
		} else {
			eclose(fd);
		}
		free(path);
		fm->reread = true;
	}
	free(name);
	return report(fm, &errs);
}

/*
 * Text written into memory of its own.
 *
 * The lines that tell what a file is are as long as what they have to say,
 * and how long that is is not known before it is said.
 */
static char *
formattext(const char *fmt, ...)
{
	va_list ap;
	char buf[512], *text;

	va_start(ap, fmt);
	(void)vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	text = estrdup(buf);
	return text;
}

/* Who a number written in a directory entry belongs to, when it belongs to
 * someone at all. */
static char *
ownertext(uid_t uid)
{
	struct passwd *pw;

	pw = getpwuid(uid);
	if (pw != NULL && pw->pw_name != NULL)
		return estrdup(pw->pw_name);
	return formattext("%u", (unsigned int)uid);
}

static char *
groupertext(gid_t gid)
{
	struct group *gr;

	gr = getgrgid(gid);
	if (gr != NULL && gr->gr_name != NULL)
		return estrdup(gr->gr_name);
	return formattext("%u", (unsigned int)gid);
}

/* The last moment a file was, told to the minute. */
static char *
timetext(time_t time)
{
	struct tm tm;
	char buf[64];

	(void)localtime_r(&time, &tm);
	if (strftime(buf, sizeof(buf), "%F %R", &tm) == 0)
		return estrdup("?");
	return estrdup(buf);
}

/*
 * What kind of file this is, in as few words as there are for it.
 *
 * Whether it is a folder one goes into, a link that leads to another file, a
 * pipe or a socket that is spoken over, or a file that runs when it is asked
 * to.
 */
static char *
typetext(struct stat *sb, int broken)
{
	if (S_ISDIR(sb->st_mode))
		return estrdup("folder");
	if (S_ISLNK(sb->st_mode))
		return estrdup(broken ? "broken link" : "link");
	if (S_ISFIFO(sb->st_mode))
		return estrdup("named pipe");
	if (S_ISSOCK(sb->st_mode))
		return estrdup("socket");
	if (S_ISCHR(sb->st_mode))
		return estrdup("character device");
	if (S_ISBLK(sb->st_mode))
		return estrdup("block device");
	if (sb->st_mode & (S_IXUSR | S_IXGRP | S_IXOTH))
		return estrdup("executable");
	return estrdup("file");
}

/*
 * The permissions of a file, both written down and spelled out: the number
 * that is typed at a prompt, and the letters that stand where the three digits
 * of owner, group, and everyone else stand.
 */
static char *
modetext(mode_t mode)
{
	static const char letters[] = "rwxrwxrwx";
	char text[10];
	int i;

	for (i = 0; i < 9; i++)
		text[i] = (mode & (1 << (8 - i))) ? letters[i] : '-';
	/*
	 * The three bits that are above the permissions of owner, group, and
	 * everyone else are written where the execute of the one they belong to
	 * stands; they are written in capital letters when there is no execute
	 * of that one to be written in.
	 */
	if (mode & S_ISUID)
		text[2] = (text[2] == 'x') ? 's' : 'S';
	if (mode & S_ISGID)
		text[5] = (text[5] == 'x') ? 's' : 'S';
	if (mode & S_ISVTX)
		text[8] = (text[8] == 'x') ? 't' : 'T';
	text[9] = '\0';
	return formattext("%04o %s", (unsigned int)(mode & 07777), text);
}

/* How many files a folder keeps, which is another thing than how big they
 * are. */
static char *
counttext(const char *path)
{
	DIR *dir;
	struct dirent *ent;
	int n;

	if ((dir = opendir(path)) == NULL)
		return NULL;
	n = 0;
	while ((ent = readdir(dir)) != NULL)
		if (strcmp(ent->d_name, ".") != 0 && strcmp(ent->d_name, "..") != 0)
			n++;
	(void)closedir(dir);
	return formattext("%d item%s", n, (n == 1) ? "" : "s");
}

/* A path with the home directory written as ~, as a path is written wherever
 * it is shown in the window. */
static char *
shortpath(struct FM *fm, const char *path)
{
	if (fm->home != NULL && fm->homelen > 0 &&
	    strncmp(fm->home, path, fm->homelen) == 0 &&
	    (path[fm->homelen] == '/' || path[fm->homelen] == '\0'))
		return formattext("~%s", path + fm->homelen);
	return estrdup(path);
}

/*
 * The lines that tell what one file is.
 *
 * What kind of file it is, how big it is, where it lives, who may do what with
 * it, and when it was last changed: the things that are compared between two
 * files, and nothing beyond them, for a box that is taller than the screen is
 * a box that is not read.  A link is told about as the file it leads to,
 * because that is the file one means when one asks after a link; a link that
 * leads nowhere is told about as itself, since there is nothing else to tell.
 */
static int
filelines(struct FM *fm, const char *path, struct WidgetEntry *lines)
{
	struct stat own, real;
	char *parent, *items, link[PATH_MAX];
	char *slash;
	ssize_t len;
	int n, broken;

	if (lstat(path, &own) == -1) {
		warn("%s", path);
		return 0;
	}
	broken = 0;
	if (S_ISLNK(own.st_mode)) {
		if (stat(path, &real) == -1) {
			broken = 1;
			real = own;
		}
	} else {
		real = own;
	}

	n = 0;
	lines[n++] = (struct WidgetEntry){
		"type", typetext(&own, broken), WIDGET_DISABLED
	};
	if (S_ISDIR(real.st_mode)) {
		items = counttext(path);
		if (items != NULL)
			lines[n++] = (struct WidgetEntry){
				"contents", items, WIDGET_DISABLED
			};
	} else {
		lines[n++] = (struct WidgetEntry){
			"size", sizetext(real.st_size), WIDGET_DISABLED
		};
	}
	parent = estrdup(path);
	slash = strrchr(parent, '/');
	if (slash != NULL) {
		if (slash == parent)
			parent[1] = '\0';    /* the folder that all folders are in */
		else
			*slash = '\0';
	}
	lines[n++] = (struct WidgetEntry){
		"where", shortpath(fm, parent), WIDGET_DISABLED
	};
	free(parent);
	lines[n++] = (struct WidgetEntry){
		"permissions", modetext(real.st_mode), WIDGET_DISABLED
	};
	lines[n++] = (struct WidgetEntry){
		"owner", ownertext(real.st_uid), WIDGET_DISABLED
	};
	lines[n++] = (struct WidgetEntry){
		"group", groupertext(real.st_gid), WIDGET_DISABLED
	};
	lines[n++] = (struct WidgetEntry){
		"modified", timetext(real.st_mtim.tv_sec), WIDGET_DISABLED
	};
	if (S_ISLNK(own.st_mode)) {
		len = readlink(path, link, sizeof(link) - 1);
		if (len != -1) {
			link[len] = '\0';
			lines[n++] = (struct WidgetEntry){
				"link to", shortpath(fm, link), WIDGET_DISABLED
			};
		}
	}
	return n;
}

/*
 * A box of lines that is read and then given back.
 *
 * What a line is worth is written at the right of it, which is made for the
 * box and is given back with it; what is asked at the left of it is written
 * into the program and stays where it is.
 */
static int
readlines(struct FM *fm, const char *title, struct WidgetEntry *lines, int nlines)
{
	int answer;

	answer = readbox(fm, title, lines, nlines);
	while (nlines-- > 0)
		free((char *)lines[nlines].hint);
	return answer == WIDGET_CLOSED ? RETURN_FAILURE : RETURN_SUCCESS;
}

/*
 * What a file is, as far as the directory knows it.
 *
 * One file is told about whole.  A handful of them are told about together,
 * for what is common between a hundred selected files is only how many they
 * are and how big between them.  Nothing selected at all is not nothing to
 * say: the folder that the window is looking at is what it is looking at, and
 * it is a file like any other.
 */
static int
propertiesbox(struct FM *fm, int nitems)
{
	struct WidgetEntry lines[MAX_PROPERTIES];
	Item *entry, *only;
	struct stat sb;
	char *title;
	int i, n, nlines, nfiles, nfolders, answer;
	long long int total;

	only = NULL;
	n = nfiles = nfolders = 0;
	total = 0;
	for (i = 0; i < nitems; i++) {
		if (fm->selitems[i] < 0 || fm->selitems[i] >= fm->nentries)
			continue;
		entry = &fm->entries[fm->selitems[i]];
		if (!isownfile(entry))
			continue;
		only = entry;
		n++;
		if (stat(entry->fullname, &sb) == -1) {
			if (isdir(entry))
				nfolders++;
			else
				nfiles++;
			continue;
		}
		if (S_ISDIR(sb.st_mode)) {
			nfolders++;
			continue;
		}
		/*
		 * The size of a folder is the room that the list of its names
		 * takes, and says nothing of what is in it; the folders are
		 * therefore left out of the total that the files are counted
		 * into.
		 */
		nfiles++;
		total += sb.st_size;
	}

	/*
	 * One file, or none at all but the folder the window stands in: either
	 * way there is a single thing to tell about, and it is told about whole.
	 */
	if (n <= 1) {
		nlines = filelines(fm, (n == 1) ? only->fullname : fm->cwd->path, lines);
		return readlines(
			fm,
			(n == 1) ? only->name : fm->cwd->here,
			lines,
			nlines
		);
	}

	nlines = 0;
	if (nfiles > 0) {
		lines[nlines++] = (struct WidgetEntry){
			"files", formattext("%d", nfiles), WIDGET_DISABLED
		};
	}
	if (nfolders > 0) {
		lines[nlines++] = (struct WidgetEntry){
			"folders", formattext("%d", nfolders), WIDGET_DISABLED
		};
	}
	if (nfiles > 0) {
		lines[nlines++] = (struct WidgetEntry){
			"size", sizetext(total), WIDGET_DISABLED
		};
	}
	title = formattext("%d selected", n);
	answer = readlines(fm, title, lines, nlines);
	free(title);
	return answer;
}

/*
 * The path a written line names.
 *
 * A name written by hand begins with the home directory of the person who wrote
 * it, because that is where the field that completes paths looks; the same
 * beginning therefore means the same thing here as it means there.
 */
static char *
writtenpath(struct FM *fm, const char *text)
{
	if (fm->home != NULL && text[0] == '~' && (text[1] == '/' || text[1] == '\0')) {
		if (text[1] == '\0')
			return estrdup(fm->home);
		return suffixed(fm->home, text + 1);
	}
	return ops_target(fm->cwd->path, text);
}

/*
 * Where this window is to go, asked for in a line of text.
 *
 * The line may name a file as well as a directory: a person who writes the name
 * of a program into it does not want to be told that only directories can be
 * gone to, but to be taken to the program they wrote about.
 */
static int
addressbar(struct FM *fm)
{
	struct stat sb;
	char *text, *path;
	int answer;

	answer = widget_prompt(fm->widget, "go to", fm->cwd->here, &text);
	if (answer != WIDGET_ANSWERED)
		return answer == WIDGET_CLOSED ? RETURN_FAILURE : RETURN_SUCCESS;
	path = writtenpath(fm, text);
	free(text);
	if (stat(path, &sb) == -1) {
		widget_message(fm->widget, WIDGET_FAIL, "%s: %s", path, strerror(errno));
		free(path);
	} else if (S_ISDIR(sb.st_mode)) {
		free(fm->destination);
		fm->destination = path;
		return RETURN_SUCCESS;
	} else {
		fileopen(fm, path);
		free(path);
	}
	return RETURN_SUCCESS;
}

/*
 * A shell that stands where this window stands.
 *
 * The commands one runs over the files one is looking at are the ones that are
 * typed the most, and the window is already looking at them.  Where it stands is
 * where we stand, so the shell is started as we are and finds itself there.
 */
/*
 * A shell that stands where this window stands.
 *
 * The commands one runs over the files one is looking at are the ones that are
 * typed the most, and the window is already looking at them.  Where it stands is
 * where we stand, so the shell is started as we are and finds itself there.
 *
 * Which shell that is, the resource says when it says, and the environment after
 * it, as it says to every other program that opens a terminal for a person to
 * type in; and where neither says, the conventional name is believed, however
 * little some systems have heard of it.
 */
static void
openterminal(struct FM *fm)
{
	char *terminal;

	terminal = fm->terminal;
	if (terminal == NULL)
		terminal = getenv("TERMINAL");
	if (terminal == NULL || terminal[0] == '\0')
		terminal = DEF_TERMINAL;
	detached(fm->cwd->path, (char *[]){ terminal, NULL });
}

/*
 * A command run over the files that were chosen.
 *
 * The command is run by the shell, for it is written by a person who means by
 * it a program and the arguments that program needs: what was written is
 * taken as a command, and the files are handed to it as the arguments after
 * it, each of them whole however it is named.  A command of our own would
 * have to say which program was meant and which of its words were arguments;
 * the shell has long since settled that.
 */
static void
runover(const char *command, char **files, int nfiles)
{
	char **argv, **p, *script;
	size_t len;

	len = strlen(command) + 16;
	script = emalloc(len);
	(void)snprintf(script, len, "exec %s \"$@\"", command);

	argv = emalloc((nfiles + 5) * sizeof(*argv));
	p = argv;
	*p++ = "/bin/sh";
	*p++ = "-c";
	*p++ = script;
	*p++ = APPNAME;          /* the name the command is asked under */
	while (nfiles-- > 0)
		*p++ = *files++;
	*p = NULL;

	detached(NULL, argv);
	free(argv);
	free(script);
}

/* The names of the files that were chosen, and can be dealt with. */
static char **
selectednames(struct FM *fm, int nitems, int *nfiles)
{
	char **names;
	Item *entry;
	int i, n;

	names = emalloc((nitems + 1) * sizeof(*names));
	n = 0;
	for (i = 0; i < nitems; i++) {
		if (fm->selitems[i] < 0 || fm->selitems[i] >= fm->nentries)
			continue;
		entry = &fm->entries[fm->selitems[i]];
		if (!isownfile(entry))
			continue;
		names[n++] = entry->fullname;
	}
	*nfiles = n;
	return names;
}

/*
 * The files that were asked for in the editor.
 *
 * Which editor that is is not ours to say: it is the one that the environment
 * names, as it is named to every other program that runs one.  There is no
 * default, for an editor that is guessed is the wrong editor half of the
 * time; the menu of a file says as much by leaving "edit" unwritable until an
 * editor is named.
 */
static int
editselected(struct FM *fm, int nitems)
{
	char **names;
	int n;

	if (fm->editor == NULL)
		return RETURN_SUCCESS;
	names = selectednames(fm, nitems, &n);
	if (n > 0)
		runover(fm->editor, names, n);
	free(names);
	return RETURN_SUCCESS;
}

/*
 * The files that were asked for in a program that was written down.
 *
 * The program that a kind of file is known to open is already the one that
 * opens it, and no such program is every program there is: what is written
 * here is the one that was not thought of, or the one that was thought of for
 * another kind of file.  It is asked for in the same field that a new name is
 * written in, and is run over the files that were chosen.
 */
static int
openwith(struct FM *fm, int nitems)
{
	char **names;
	char *command;
	int answer, n;

	answer = widget_prompt(fm->widget, "open with", NULL, &command);
	if (answer != WIDGET_ANSWERED)
		return answer == WIDGET_CLOSED ? RETURN_FAILURE : RETURN_SUCCESS;
	names = selectednames(fm, nitems, &n);
	if (command[0] != '\0' && n > 0)
		runover(command, names, n);
	free(names);
	free(command);
	return RETURN_SUCCESS;
}


/*
 * The pictures of the whole directory, drawn again.
 *
 * The thread that draws the pictures passes over the files it already has a
 * picture of, which is right while a directory is only being looked at and wrong
 * when the pictures are asked for: a picture that came out wrong, and a picture
 * that was drawn for another size of icon, are both kept until they are asked for
 * by name.  The drawing is therefore ordered again for the whole directory, and
 * it goes on in the background while the window is used as before.
 */
static int
makethumbnails(struct FM *fm)
{
	if (fm->thumbnaildir == NULL)
		return RETURN_SUCCESS;
	closethumbthread(fm);
	thumbnails = 1;
	etlock(&fm->thumblock);
	fm->thumbforce = 1;
	etunlock(&fm->thumblock);
	createthumbthread(fm);
	return RETURN_SUCCESS;
}

/*
 * The pictures of this directory, given back.
 *
 * What is deleted is a cache, and a cache fills itself again, so the drawing is
 * stopped with the deleting: were it not, the space that was given back would be
 * taken again the moment the directory was looked at.  The thread is stopped
 * first, because it would draw what is being deleted, and the icons return to the
 * places the pictures took.  Asking for the pictures of any directory starts the
 * drawing again.
 */
static int
clearthumbnails(struct FM *fm)
{
	enum ThumbType type;
	int i, size;
	char path[PATH_MAX];

	if (fm->thumbnaildir == NULL)
		return RETURN_SUCCESS;
	closethumbthread(fm);
	thumbnails = 0;
	size = widget_iconsize(fm->widget);
	for (i = 0; i < fm->nentries; i++) {
		if (fm->entries[i].fullname == NULL)
			continue;
		if ((type = entrythumbtype(&fm->entries[i])) == THUMB_NONE)
			continue;
		if (setthumbpath(fm, fm->entries[i].fullname, path, size) == RETURN_FAILURE)
			continue;
		(void)unlink(path);
		widget_unthumb(fm->widget, i);
	}
	return RETURN_SUCCESS;
}

static int keycommand(struct FM *fm, const char *name, int nitems);

/* the key of a command, written at the right of its entry in a menu */
#define K(command) widget_keyof(fm->widget, (command))

/* The menu of the selected files. */
static int
filemenu(struct FM *fm, int nitems)
{
	struct WidgetEntry entries[ENTRY_LAST];
	int answer, index;

	entries[ENTRY_OPEN] = (struct WidgetEntry){ "open", "RET", WIDGET_ENTRY };
	/* what a file is opened in is known by the kind of file it is; what it is
	 * written in is known by the person who writes it, so the editor is named by
	 * them and asked for only when it was named */
	entries[ENTRY_EDIT] = (struct WidgetEntry){
		"edit", K("edit-file"), (fm->editor != NULL) ? WIDGET_ENTRY : WIDGET_DISABLED
	};
	entries[ENTRY_OPENWITH] = (struct WidgetEntry){
		"open with...", K("open-with"), WIDGET_ENTRY
	};
	entries[ENTRY_NEWWINDOW] = (struct WidgetEntry){
		"open in new window", K("open-in-new-window"), WIDGET_ENTRY
	};
	entries[ENTRY_NEWBAR] = (struct WidgetEntry){ NULL, NULL, WIDGET_SEPARATOR };
	/* something new is made in the directory around the selection, which is
	 * why this is offered here too: the folder the files live in is the one
	 * the user is looking at */
	entries[ENTRY_NEWFOLDER] = (struct WidgetEntry){ "new directory", K("new-directory"), WIDGET_ENTRY };
	entries[ENTRY_NEWFILE] = (struct WidgetEntry){ "new file", K("new-file"), WIDGET_ENTRY };
	entries[ENTRY_FILEBAR] = (struct WidgetEntry){ NULL, NULL, WIDGET_SEPARATOR };
	entries[ENTRY_RENAME] = (struct WidgetEntry){
		"rename", K("rename-file"), (nitems == 1) ? WIDGET_ENTRY : WIDGET_DISABLED
	};
	entries[ENTRY_DUPLICATE] = (struct WidgetEntry){ "duplicate", K("duplicate-files"), WIDGET_ENTRY };
	entries[ENTRY_LINK] = (struct WidgetEntry){ "make link", K("link-files"), WIDGET_ENTRY };
	entries[ENTRY_CLIPBAR] = (struct WidgetEntry){ NULL, NULL, WIDGET_SEPARATOR };
	entries[ENTRY_COPY] = (struct WidgetEntry){ "copy", K("kill-ring-save"), WIDGET_ENTRY };
	entries[ENTRY_CUT] = (struct WidgetEntry){ "cut", K("kill-region"), WIDGET_ENTRY };
	entries[ENTRY_DELBAR] = (struct WidgetEntry){ NULL, NULL, WIDGET_SEPARATOR };
	entries[ENTRY_DELETE] = (struct WidgetEntry){ "delete", K("delete-files"), WIDGET_ENTRY };
	entries[ENTRY_PROPBAR] = (struct WidgetEntry){ NULL, NULL, WIDGET_SEPARATOR };
	entries[ENTRY_PROPERTIES] = (struct WidgetEntry){ "properties", K("file-properties"), WIDGET_ENTRY };

	answer = widget_menu(fm->widget, entries, ENTRY_LAST, ENTRY_OPEN, &index);
	if (answer != WIDGET_ANSWERED)
		return answer == WIDGET_CLOSED ? RETURN_FAILURE : RETURN_SUCCESS;

	switch (index) {
	case ENTRY_OPEN:       return openentries(fm, nitems);
	case ENTRY_EDIT:       return editselected(fm, nitems);
	case ENTRY_OPENWITH:   return openwith(fm, nitems);
	case ENTRY_NEWWINDOW:  return openinnewwindow(fm, nitems);
	case ENTRY_NEWFOLDER: return newsomething(fm, true);
	case ENTRY_NEWFILE:   return newsomething(fm, false);
	case ENTRY_RENAME:     return renameselected(fm, nitems);
	case ENTRY_DUPLICATE:  return duplicateselected(fm, nitems);
	case ENTRY_LINK:       return linkselected(fm, nitems);
	case ENTRY_COPY:       return keycommand(fm, "kill-ring-save", nitems);
	case ENTRY_CUT:        return keycommand(fm, "kill-region", nitems);
	case ENTRY_DELETE:     return deleteselected(fm, nitems);
	case ENTRY_PROPERTIES: return propertiesbox(fm, nitems);
	default:               return RETURN_SUCCESS;
	}
}

/* The menu of the directory, asked for over nothing at all. */
static int
dirmenu(struct FM *fm)
{
	struct WidgetEntry entries[DIR_LAST];
	int answer, index;

	entries[DIR_NEWFOLDER] = (struct WidgetEntry){ "new directory", K("new-directory"), WIDGET_ENTRY };
	entries[DIR_NEWFILE] = (struct WidgetEntry){ "new file", K("new-file"), WIDGET_ENTRY };
	entries[DIR_CLIPBAR] = (struct WidgetEntry){ NULL, NULL, WIDGET_SEPARATOR };
	entries[DIR_PASTE] = (struct WidgetEntry){
		fm->clipboardcut ? "move here" : "paste here", K("yank"), (fm->nclipboard > 0) ? WIDGET_ENTRY : WIDGET_DISABLED
	};
	entries[DIR_PASTEMOVE] = (struct WidgetEntry){
		fm->clipboardcut ? "paste here" : "move here", NULL, (fm->nclipboard > 0) ? WIDGET_ENTRY : WIDGET_DISABLED
	};
	entries[DIR_SELECTALL] = (struct WidgetEntry){ "select all", "C-x h", WIDGET_ENTRY };
	entries[DIR_GOBAR] = (struct WidgetEntry){ NULL, NULL, WIDGET_SEPARATOR };
	entries[DIR_UP] = (struct WidgetEntry){ "go up", K("up-directory"), WIDGET_ENTRY };
	entries[DIR_HOME] = (struct WidgetEntry){ "go home", K("home-directory"), WIDGET_ENTRY };
	entries[DIR_TERMBAR] = (struct WidgetEntry){ NULL, NULL, WIDGET_SEPARATOR };
	entries[DIR_TERMINAL] = (struct WidgetEntry){ "open terminal", K("open-terminal"), WIDGET_ENTRY };
	entries[DIR_NEWWINDOW] = (struct WidgetEntry){ "open in new window", K("open-in-new-window"), WIDGET_ENTRY };
	entries[DIR_VIEWBAR] = (struct WidgetEntry){ NULL, NULL, WIDGET_SEPARATOR };
	entries[DIR_HIDE] = (struct WidgetEntry){
		hide ? "show hidden files" : "hide hidden files", K("toggle-hidden"), WIDGET_ENTRY
	};
	entries[DIR_REFRESH] = (struct WidgetEntry){ "refresh", K("revert-buffer"), WIDGET_ENTRY };
	entries[DIR_THUMBBAR] = (struct WidgetEntry){ NULL, NULL, WIDGET_SEPARATOR };
	entries[DIR_THUMBS] = (struct WidgetEntry){
		"make thumbnails", NULL,
		(fm->thumbnaildir != NULL) ? WIDGET_ENTRY : WIDGET_DISABLED
	};
	entries[DIR_CLEARTHUMBS] = (struct WidgetEntry){
		"remove thumbnails", NULL,
		(fm->thumbnaildir != NULL) ? WIDGET_ENTRY : WIDGET_DISABLED
	};
	entries[DIR_PROPBAR] = (struct WidgetEntry){ NULL, NULL, WIDGET_SEPARATOR };
	entries[DIR_PROPERTIES] = (struct WidgetEntry){ "properties", K("file-properties"), WIDGET_ENTRY };

	answer = widget_menu(fm->widget, entries, DIR_LAST, DIR_NEWFOLDER, &index);
	if (answer != WIDGET_ANSWERED)
		return answer == WIDGET_CLOSED ? RETURN_FAILURE : RETURN_SUCCESS;

	switch (index) {
	case DIR_NEWFOLDER:
		return newsomething(fm, true);
	case DIR_NEWFILE:
		return newsomething(fm, false);
	case DIR_PASTE:
		return pastehere(fm, fm->clipboardcut);
	case DIR_PASTEMOVE:
		return pastehere(fm, !fm->clipboardcut);
	case DIR_SELECTALL:
		widget_selectall(fm->widget);
		return RETURN_SUCCESS;
	case DIR_UP:
		free(fm->destination);
		fm->destination = estrdup("..");
		return RETURN_SUCCESS;
	case DIR_HOME:
		if (fm->home == NULL)
			return RETURN_SUCCESS;
		free(fm->destination);
		fm->destination = estrdup(fm->home);
		return RETURN_SUCCESS;
	case DIR_TERMINAL:
		openterminal(fm);
		return RETURN_SUCCESS;
	case DIR_NEWWINDOW:
		windowopen(fm, fm->cwd->path);
		return RETURN_SUCCESS;
	case DIR_HIDE:
		hide = !hide;
		fm->reread = true;
		return RETURN_SUCCESS;
	case DIR_REFRESH:
		fm->reread = true;
		return RETURN_SUCCESS;
	case DIR_THUMBS:
		return makethumbnails(fm);
	case DIR_CLEARTHUMBS:
		return clearthumbnails(fm);
	case DIR_PROPERTIES:
		return propertiesbox(fm, 0);
	default:
		return RETURN_SUCCESS;
	}
}

/*
 * The menu of a right click.
 *
 * Over the files of a directory the menu is about them; over the directory
 * itself, which is where a click that found nothing lands, it is about the place.
 */
static int
contextmenu(struct FM *fm, int nitems)
{
	if (nmanageable(fm, nitems) > 0)
		return filemenu(fm, nitems);
	return dirmenu(fm);
}

/*
 * The commands of the program, and their keys.
 *
 * The keys are emacs's, as in the other programs of the desktop (see the help
 * pane, F1): the widget moves, selects and searches by itself, and hands the
 * commands below back to us by their names, with the files they are to work on.
 * The keys of the trade of a file manager are under C-c, as the keys of a mode
 * are in emacs; the single letters are dired's.
 */
static const struct WidgetCommand commands[] = {
	{ "find-file",          "go to a directory, or open a file, written in the minibuffer" },
	{ "up-directory",       "go to the parent directory" },
	{ "home-directory",     "go to the home directory" },
	{ "revert-buffer",      "read the directory again" },
	{ "toggle-hidden",      "show or hide the files whose names begin with a dot" },
	{ "kill-region",        "cut: the files are moved where they are yanked" },
	{ "kill-ring-save",     "copy: the files are copied where they are yanked" },
	{ "yank",               "put the files that were cut or copied here" },
	{ "delete-files",       "delete the files, after a y or n" },
	{ "rename-file",        "give the file another name" },
	{ "new-file",           "make an empty file" },
	{ "new-directory",      "make a directory" },
	{ "duplicate-files",    "copy the files here, under names of their own" },
	{ "link-files",         "make a link to each of the files" },
	{ "open-in-new-window", "open the directories in windows of their own" },
	{ "open-with",          "open the files with a program written in the minibuffer" },
	{ "edit-file",          "open the files in the editor" },
	{ "open-terminal",      "open a terminal in this directory" },
	{ "file-properties",    "what the files are: size, owner, permissions, times" },
	{ "make-thumbnails",    "draw the pictures of the whole directory again" },
	{ "clear-thumbnails",   "delete the pictures of this directory" },
};

static const struct WidgetKey commandkeys[] = {
	{ "C-x C-f", "find-file" },     { "C-x d", "find-file" },
	{ "^", "up-directory" },        { "DEL", "up-directory" },
	{ "~", "home-directory" },
	{ "g", "revert-buffer" },       { "C-c g", "revert-buffer" },   { "<f5>", "revert-buffer" },
	{ ".", "toggle-hidden" },       { "C-c h", "toggle-hidden" },
	{ "C-w", "kill-region" },
	{ "M-w", "kill-ring-save" },
	{ "C-y", "yank" },
	{ "C-d", "delete-files" },      { "<delete>", "delete-files" },
	{ "C-c r", "rename-file" },     { "<f2>", "rename-file" },
	{ "C-c n", "new-file" },
	{ "C-c d", "new-directory" },   { "+", "new-directory" },
	{ "C-c c", "duplicate-files" },
	{ "C-c l", "link-files" },
	{ "C-c w", "open-in-new-window" },
	{ "C-c o", "open-with" },       { "!", "open-with" },
	{ "C-c e", "edit-file" },
	{ "C-c t", "open-terminal" },
	{ "C-c i", "file-properties" },
};

static void
clipboardtold(struct FM *fm, int cut)
{
	if (fm->nclipboard == 0)
		widget_message(fm->widget, WIDGET_INFO, "no file to %s", cut ? "cut" : "copy");
	else
		widget_message(fm->widget, WIDGET_NOTICE, "%s %d %s - C-y puts %s here",
		               cut ? "cut" : "copied", fm->nclipboard,
		               fm->nclipboard == 1 ? "file" : "files",
		               fm->nclipboard == 1 ? "it" : "them");
}

/* What a command of the program does, by its name. */
static int
keycommand(struct FM *fm, const char *name, int nitems)
{
	int retval;

	if (!strcmp(name, "find-file"))
		return addressbar(fm);
	if (!strcmp(name, "up-directory") || !strcmp(name, "home-directory")) {
		if (name[0] == 'h' && fm->home == NULL)
			return RETURN_SUCCESS;
		free(fm->destination);
		fm->destination = estrdup(name[0] == 'u' ? ".." : fm->home);
		return RETURN_SUCCESS;
	}
	if (!strcmp(name, "revert-buffer")) {
		fm->reread = true;
		widget_message(fm->widget, WIDGET_INFO, "read again");
		return RETURN_SUCCESS;
	}
	if (!strcmp(name, "toggle-hidden")) {
		hide = !hide;
		fm->reread = true;
		widget_message(fm->widget, WIDGET_INFO, hide ? "hidden files hidden" : "hidden files shown");
		return RETURN_SUCCESS;
	}
	if (!strcmp(name, "kill-region") || !strcmp(name, "kill-ring-save")) {
		int cut = strcmp(name, "kill-region") == 0;

		retval = clipboardset(fm, nitems, cut);
		clipboardtold(fm, cut);
		return retval;
	}
	if (!strcmp(name, "yank")) {
		if (fm->nclipboard == 0) {
			widget_message(fm->widget, WIDGET_INFO, "nothing to yank - M-w copies, C-w cuts");
			return RETURN_SUCCESS;
		}
		return pastehere(fm, fm->clipboardcut);
	}
	if (!strcmp(name, "delete-files"))
		return deleteselected(fm, nitems);
	if (!strcmp(name, "rename-file"))
		return renameselected(fm, nitems);
	if (!strcmp(name, "new-file"))
		return newsomething(fm, false);
	if (!strcmp(name, "new-directory"))
		return newsomething(fm, true);
	if (!strcmp(name, "duplicate-files"))
		return duplicateselected(fm, nitems);
	if (!strcmp(name, "link-files"))
		return linkselected(fm, nitems);
	if (!strcmp(name, "open-in-new-window")) {
		if (nitems == 0)
			windowopen(fm, fm->cwd->path);
		return openinnewwindow(fm, nitems);
	}
	if (!strcmp(name, "open-with"))
		return openwith(fm, nitems);
	if (!strcmp(name, "edit-file")) {
		if (fm->editor == NULL)
			widget_message(fm->widget, WIDGET_FAIL, "no editor: set the Editor resource or $VISUAL");
		return editselected(fm, nitems);
	}
	if (!strcmp(name, "open-terminal")) {
		openterminal(fm);
		return RETURN_SUCCESS;
	}
	if (!strcmp(name, "file-properties"))
		return propertiesbox(fm, nitems);
	if (!strcmp(name, "make-thumbnails"))
		return makethumbnails(fm);
	if (!strcmp(name, "clear-thumbnails"))
		return clearthumbnails(fm);
	return RETURN_SUCCESS;
}

/*
 * The directory a drop is asking to be taken into.
 *
 * A drop over an icon of a directory asks for that directory; a drop over the
 * empty space between them asks for the directory the window is already showing,
 * which is the only place else there is to put anything.
 */
static const char *
droptarget(struct FM *fm, int nitems)
{
	if (nitems > 0 && fm->selitems[0] >= 0 && fm->selitems[0] < fm->nentries &&
	    isdir(&fm->entries[fm->selitems[0]]))
		return fm->entries[fm->selitems[0]].fullname;
	return fm->cwd->path;
}

/*
 * The files that were carried here, put into a directory.
 *
 * A drop that was not told what it meant is asked what it meant; the names the
 * files are to have are the ones that are free, for a person who drags a file
 * onto the directory it is already in means to have it twice.
 */
static int
applydrop(struct FM *fm, char **paths, int npaths, const char *dir, int action)
{
	Errs errs = { NULL, 0 };
	struct Job job;
	char *name, *target;
	int i;

	if (action == DROP_NONE)
		return RETURN_SUCCESS;

	jobbegin(fm, &job, action == DROP_MOVE ? "moving" : "copying", dir, 1);
	if (action == DROP_COPY || action == DROP_MOVE)
		for (i = 0; i < npaths && !ops_canceled(); i++)
			if (action == DROP_COPY || !isrename(paths[i], dir))
				jobcount(&job, paths[i]);
	jobgo(&job);
	for (i = 0; i < npaths && !ops_canceled(); i++) {
		name = ops_basename(paths[i]);
		target = ops_uniquepath(dir, name);
		if (target == NULL) {
			errs_add(&errs, "%s: no name left there\n", name);
		} else {
			switch (action) {
			case DROP_COPY:  (void)ops_copy(paths[i], target, &errs);  break;
			case DROP_MOVE:  (void)ops_move(paths[i], target, &errs);  break;
			case DROP_LINK:  (void)ops_link(paths[i], target, &errs);  break;
			default: break;
			}
		}
		free(name);
		free(target);
	}
	fm->reread = true;
	if (jobend(&job) == RETURN_FAILURE) {
		errs_free(&errs);
		return RETURN_FAILURE;
	}
	return report(fm, &errs);
}

/*
 * What a drop that did not say what it meant is asked to mean.
 *
 * The keys of the keyboard say it already, by holding a modifier while the file
 * is dragged; this menu is for the drag that was done without thinking, and it
 * is asked of the pointer, where the drop just happened.
 */
static int
askdrop(struct FM *fm, int *action)
{
	static const struct WidgetEntry entries[] = {
		{ "copy here", NULL, WIDGET_ENTRY },
		{ "move here", NULL, WIDGET_ENTRY },
		{ "link here", NULL, WIDGET_ENTRY },
		{ "nothing",     NULL, WIDGET_ENTRY },
	};
	int answer, index;

	*action = DROP_NONE;
	answer = widget_menu(fm->widget, entries, LEN(entries), 0, &index);
	if (answer == WIDGET_CLOSED)
		return RETURN_FAILURE;
	if (answer != WIDGET_ANSWERED)
		return RETURN_SUCCESS;
	switch (index) {
	case 0:  *action = DROP_COPY;  break;
	case 1:  *action = DROP_MOVE;  break;
	case 2:  *action = DROP_LINK;  break;
	default: break;
	}
	return RETURN_SUCCESS;
}

/* What the drop was told to do, or what the person said it was to do. */
static int
dropaction(struct FM *fm, WidgetEvent event, int *action)
{
	switch (event) {
	case WIDGET_DROPCOPY:  *action = DROP_COPY;  return RETURN_SUCCESS;
	case WIDGET_DROPMOVE:  *action = DROP_MOVE;  return RETURN_SUCCESS;
	case WIDGET_DROPLINK:  *action = DROP_LINK;  return RETURN_SUCCESS;
	default:               return askdrop(fm, action);
	}
}

/* The value of a hexadecimal digit; nothing, for a character that is not one. */
static int
hexvalue(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

/*
 * The name a URI stands for, written over the wire.
 *
 * A URI has room for only a handful of characters, so everything else in a
 * name (a space being the commonest) is written as a percent sign and two
 * hexadecimal digits, and is turned back into the character it means here.
 * A percent sign with no two digits after it is a percent sign that the name
 * of the file has itself, and stays where it was written.  Only the `size`
 * characters of one entry of the list are looked at, and the end of the name
 * is written among them, so that the rule that follows the entry is never
 * taken for a character of the name nor overwritten by the end of it.
 */
static void
unquoteuri(char *uri, size_t size)
{
	char *from, *to, *end;
	int high, low;

	end = uri + size;
	for (from = to = uri; from < end; from++, to++) {
		if (*from == '%' && from + 2 < end &&
		    (high = hexvalue(from[1])) >= 0 && (low = hexvalue(from[2])) >= 0) {
			*to = (char)(high * 16 + low);
			from += 2;
		} else {
			*to = *from;
		}
	}
	/* nothing was shortened, so the entry already ends where it did */
	if (to < end)
		*to = '\0';
}

/*
 * The files that were carried into the window by a window of somebody else's.
 *
 * They are handed over either as a list of URIs, which is how a name with a
 * space or a newline in it survives the wire, or, by those who know no URIs,
 * as the plain paths XFiles writes when it drags.  A name is taken out of
 * each of the entries of the list before any of them is used.
 */
static int
dropuris(struct FM *fm, char *text, const char *dir, int action)
{
	size_t capacity, size, n, i, j;
	char **paths, **p, sep;
	int result, isuri;

	capacity = INCRSIZE;
	if ((paths = malloc(capacity * sizeof(*paths))) == NULL) {
		warn("malloc");
		return RETURN_SUCCESS;
	}
	size = strlen(text);
	n = 0;
	for (i = 0; i < size;) {
		isuri = 0;
		if (strncmp(text + i, URI_PREFIX, sizeof(URI_PREFIX) - 1) == 0) {
			i += sizeof(URI_PREFIX) - 1;
			isuri = 1;
		}
		j = i + strcspn(text + i, "\r\n");
		/* a blank between two names is not itself the name of a file */
		if (j > i) {
			/*
			 * Room for the path we are about to add and for the end of the
			 * list, which no path of the loop can claim.
			 */
			if (n + 2 > capacity) {
				capacity += INCRSIZE;
				p = realloc(paths, capacity * sizeof(*paths));
				if (p == NULL) {
					warn("realloc");
					break;
				}
				paths = p;
			}
			if (isuri)
				unquoteuri(text + i, j - i);
			paths[n++] = text + i;
		}
		if (j == size)
			break;
		/*
		 * A name is parted from the next where the rule between them was,
		 * which is two characters when the list came from Windows.
		 */
		sep = text[j];
		text[j++] = '\0';
		if (sep == '\r' && j < size && text[j] == '\n')
			j++;
		i = j;
	}
	result = applydrop(fm, paths, (int)n, dir, action);
	free(paths);
	return result;
}

/*
 * The files that were dragged and dropped.
 *
 * Within one window, the entry the drop ended over is the directory the rest of
 * the selection is to be put into, which is why the first index of a drop names
 * a place and not a file.
 */
static int
dropfiles(struct FM *fm, WidgetEvent event, char *text, int nitems)
{
	const char *dir;
	char **paths;
	int i, n, action;

	dir = droptarget(fm, nitems);
	if (dropaction(fm, event, &action) == RETURN_FAILURE)
		return RETURN_FAILURE;
	if (text != NULL)
		return dropuris(fm, text, dir, action);

	if (nitems < 2)
		return RETURN_SUCCESS;
	paths = emalloc((nitems - 1) * sizeof(*paths));
	n = 0;
	for (i = 1; i < nitems; i++) {
		if (!isownfile(&fm->entries[fm->selitems[i]]))
			continue;
		paths[n++] = fm->entries[fm->selitems[i]].fullname;
	}
	if (n > 0)
		(void)applydrop(fm, paths, n, dir, action);
	free(paths);
	return RETURN_SUCCESS;
}

static void
clearcwd(struct Cwd *cwd)
{
	struct Cwd *tmp;

	while (cwd != NULL) {
		tmp = cwd;
		cwd = cwd->next;
		free(tmp->path);
		free(tmp->here);
		free(tmp);
	}
}

/*
 * How many directories back the history of a window reaches.  A window that is
 * kept open for weeks visits a great many directories, and remembering every
 * one of them would have it grow for as long as it runs.
 */
#define MAX_HISTORY 256

static void
newcwd(struct FM *fm)
{
	struct Cwd *cwd, *old;
	int n;

	clearcwd(fm->cwd->next);
	fm->cwd->next = NULL;
	for (n = 0, cwd = fm->hist; cwd != NULL; cwd = cwd->next)
		n++;
	/* forget the oldest directories, never the one we are at */
	while (n-- >= MAX_HISTORY && fm->hist != fm->cwd && fm->hist != fm->last) {
		old = fm->hist;
		fm->hist = old->next;
		fm->hist->prev = NULL;
		free(old->path);
		free(old->here);
		free(old);
	}
	cwd = emalloc(sizeof(*cwd));
	*cwd = (struct Cwd){
		.next = NULL,
		.prev = fm->cwd,
		.path = NULL,
		.here = NULL,
	};
	fm->cwd->next = cwd;
	fm->cwd = cwd;
}

static int
changedir(struct FM *fm, const char *path, int force_refresh)
{
	Scroll *scrl;
	struct stat sb;
	int keepscroll, retval;
	struct Cwd cwd = {
		.prev = NULL,
		.next = NULL,
		.path = NULL,
		.here = NULL,
	};

	if (!force_refresh && fm->last != NULL && path == fm->last->path) {
		/*
		 * We're cd'ing to the place we are currently at; only
		 * continue if the directory's ctime has changed
		 */
		if (stat(path, &sb) == -1) {
			return RETURN_FAILURE;
		}
		if (!timespeclt(&fm->time, &sb.st_ctim)) {
			return RETURN_SUCCESS;
		}
	}
	widget_busy(fm->widget);
	retval = RETURN_SUCCESS;
	closethumbthread(fm);
	if (diropen(fm, &cwd, path) == RETURN_FAILURE)
		goto done;
	if (fm->cwd->path != NULL && strcmp(cwd.path, fm->cwd->path) == 0) {
		/*
		 * We're changing to the directory we currently are.
		 * Keep the scroll position we have now.
		 */
		keepscroll = true;
	} else if (fm->cwd->prev != NULL && fm->cwd->prev->path != NULL &&
	           strcmp(cwd.path, fm->cwd->prev->path) == 0) {
		/*
		 * We're changing to the directory we were previously.
		 * Keep the scroll position we had there.
		 */
		fm->cwd = fm->cwd->prev;
		keepscroll = true;
	} else {
		/*
		 * We're changing to a new directory.
		 * Scroll to the top.
		 */
		newcwd(fm);
		keepscroll = false;
	}
	free(fm->cwd->path);
	free(fm->cwd->here);
	fm->cwd->path = cwd.path;
	fm->cwd->here = cwd.here;
	fm->last = fm->cwd;
	scrl = keepscroll ? &fm->cwd->scrl : NULL;
	retval = widget_set(
		fm->widget,
		fm->cwd->path,
		fm->cwd->here,
		fm->entries,
		fm->nentries,
		scrl
	);
done:
	createthumbthread(fm);
	return retval;
}

static void
inituserpatts(struct FM *fm)
{
	size_t i, j, npatts;
	char *s, *t, *icon, *patt, *buf;
	unsigned char type, mask;

	fm->nuserpatts = 0;
	fm->userpatts = NULL;
	buf = NULL;
	if ((buf = widget_geticons(fm->widget)) == NULL)
		return;
	npatts = 1;
	for (s = buf; *s != '\0'; s++)
		if (*s == ':' || *s == '\n')
			npatts++;
	fm->userpatts = calloc(npatts, sizeof(*fm->userpatts));
	if (fm->userpatts == NULL) {
		warn("could not set file icons");
		goto error;
	}
	i = 0;
	for (s = strtok(buf, ":\n"); s != NULL; s = strtok(NULL, ":\n")) {
		while (*s == ' ' || *s == '\t')
			s++;
		type = MODE_FILE;
		mask = 0x00;
		icon = strchr(s, '=');
		patt = s;
		if (icon == NULL)
			continue;
		if (icon == patt)
			continue;
		for (t = icon - 1; t > patt; t--) {
			switch (*t) {
			case '-':
				type = MODE_ANY;
				break;
			case '/':
				type = MODE_DIR;
				break;
			case '|':
				type = MODE_FIFO;
				break;
			case '=':
				type = MODE_SOCK;
				break;
			case '#':
				type = MODE_DEV;
				break;
			case '^':
				type = MODE_BROK;
				break;
			case '@':
				mask |= MODE_LINK;
				break;
			case '!':
				mask |= MODE_EXEC;
				break;
			default:
				goto loopout;
			}
			*t = '\0';
		}
loopout:
		*icon = '\0';
		icon++;
		icon[strcspn(icon, " \t")] = '\0';
		for (j = 0; j < nicon_types; j++) {
			if (strcmp(icon, icon_types[j].name) != 0)
				continue;
			fm->userpatts[i].index = j;
			fm->userpatts[i].patt = strdup(patt);
			fm->userpatts[i].mode = type | mask;
			if (fm->userpatts[i].patt == NULL)
				warn("strdup");
			else
				i++;
			break;
		}
	}
	fm->nuserpatts = i;
	free(buf);
	return;
error:
	free(fm->userpatts);
	free(buf);
	fm->nuserpatts = 0;
	fm->userpatts = NULL;
	return;
}

static void
freefm(struct FM *fm)
{
	size_t i;

	clearcwd(fm->hist);
	freeentries(fm);
	free(fm->entries);
	free(fm->selitems);
	free(fm->thumbnaildir);
	clipboardclear(fm);
	free(fm->destination);
	for (i = 0; i < fm->nuserpatts; i++)
		free(fm->userpatts[i].patt);
	free(fm->userpatts);
}

/*
 * The resources written for this program alone.
 *
 * The resources of the display belong to every program, and a colour asked
 * for there is asked for wherever the database is read; a setting that is ours
 * is therefore written in a file of our own, which is read whenever a window
 * is opened and so kept from one run to the next without other programs
 * finding it set.  The file is a resource database, just as the one of the
 * display is, and so just as ./examples/Xresources is.
 *
 * What is written there is merged under the resources given in the environment
 * and in the command line, for those were asked for this run alone.
 */
static char *
configresources(void)
{
	char path[PATH_MAX];
	char *buf, *dir;
	size_t capacity, n, r, len;
	FILE *fp;

	if ((dir = getenv("XDG_CONFIG_HOME")) != NULL && dir[0] == '/')
		len = (size_t) snprintf(path, sizeof(path), "%s/" APPNAME "/Xresources", dir);
	else if ((dir = getenv("HOME")) != NULL && dir[0] == '/')
		len = (size_t) snprintf(path, sizeof(path),
		    "%s/.config/" APPNAME "/Xresources", dir);
	else
		return NULL;
	if (len >= sizeof(path))
		return NULL;
	if ((fp = fopen(path, "r")) == NULL) {
		if (errno != ENOENT && errno != ENOTDIR)
			warn("%s", path);
		return NULL;
	}
	capacity = BUFSIZ;
	buf = emalloc(capacity);
	n = 0;
	do {
		if (n + 1 >= capacity) {
			capacity *= 2;
			buf = erealloc(buf, capacity);
		}
		r = fread(buf + n, 1, capacity - n - 1, fp);
		n += r;
		buf[n] = '\0';
	} while (r != 0);
	if (ferror(fp))
		warn("%s", path);
	(void)fclose(fp);
	if (n == 0) {
		free(buf);
		return NULL;
	}
	return buf;
}

int
main(int argc, char *argv[])
{
	struct FM fm;
	struct Cwd *cwd;
	int ch, nitems;
	int saveargc;
	int thumbsize;
	int nresources = 0;
	int exitval = EXIT_SUCCESS;
	const char *resources[MAX_RESOURCES];
	char *name;
	char *path = NULL;
	char *home = NULL;
	char **saveargv;
	char *text;
	char *endp;
	unsigned long springparent = 0;
	int springloaded = 0;
	int sx = 0, sy = 0, sw = 0, sh = 0;
	WidgetEvent event;

	saveargv = argv;
	saveargc = argc;
	home = getenv("HOME");
	name = getenv("RESOURCES_NAME");
	if (argv[0] != NULL && argv[0][0] != '\0') {
		if ((name = strrchr(argv[0], '/')) != NULL) {
			name++;
		} else {
			name = argv[0];
		}
	}
	if (name == NULL)
		name = APPNAME;
	if (nresources < MAX_RESOURCES - 1
	    && (resources[nresources] = configresources()) != NULL)
		nresources++;
	if (nresources < MAX_RESOURCES - 1
	    && (resources[nresources] = getenv("RESOURCES_DATA")) != NULL)
		nresources++;
	fm = (struct FM){
		.cwd = emalloc(sizeof(*fm.cwd)),
		.home = home,
		.homelen = ((home != NULL) ? strlen(home) : 0),
		.uid = getuid(),
		.gid = getgid(),
		.thumblock = PTHREAD_MUTEX_INITIALIZER,
	};
	(*fm.cwd) = (struct Cwd){ 0 };
	fm.hist = fm.cwd;
	fm.ngrps = getgroups(NGROUPS_MAX, fm.grps);
	if ((fm.opener = getenv("OPENER")) == NULL)
		fm.opener = DEF_OPENER;
	/*
	 * No editor of our own: the one that is named by the environment is the
	 * one that is meant, as it is everywhere else.  An editor that is named
	 * but names nothing is no editor at all, and the menu of a file says so
	 * by leaving "edit" unwritable.
	 */
	fm.editor = getenv("VISUAL");
	if (fm.editor == NULL || fm.editor[0] == '\0')
		fm.editor = getenv("EDITOR");
	if (fm.editor != NULL && fm.editor[0] == '\0')
		fm.editor = NULL;
	while ((ch = getopt(argc, argv, "aN:S:X:Z:")) != -1) {
		switch (ch) {
		case 'S':
			springparent = strtoul(optarg, &endp, 0);
			if (endp == optarg || *endp != '\0')
				usage();
			springloaded = 1;
			break;
		case 'Z':
			if (sscanf(optarg, "%d,%d,%d,%d", &sx, &sy, &sw, &sh) != 4)
				usage();
			break;
		case 'a':
			hide = 0;
			break;
		case 'N':
			name = optarg;
			break;
		case 'X':
			if (nresources < MAX_RESOURCES - 1)
				resources[nresources++] = optarg;
			break;
		default:
			usage();
			break;
		}
	}
	resources[nresources] = NULL;
	argc -= optind;
	argv += optind;
	if (argc > 1)
		usage();
	else if (argc == 1)
		path = *argv;
	initthumbnailer(&fm);
	if ((fm.widget = widget_create(APPCLASS, name, saveargc, saveargv, resources)) == NULL)
		exit(EXIT_FAILURE);
	fm.widgetfd = widget_fd(fm.widget);
	widget_springhandler(fm.widget, springopen, &fm);
	widget_commands(fm.widget, commands, LEN(commands), commandkeys, LEN(commandkeys));
	if (springloaded)
		widget_springload(fm.widget, springparent, sx, sy, sw, sh);
	else if (sw > 0 && sh > 0)
		widget_zoomfrom(fm.widget, sx, sy, sw, sh);
	fm.selfpath = selfpath(saveargv[0]);
	fm.resname = name;
	fm.resources = resources;
	/*
	 * The shell that a window opens is written in the resources of the
	 * application, where the rest of what a person's desktop is made of is
	 * written; what is written there but says nothing is the same as what is
	 * not written at all.
	 */
	fm.terminal = widget_getresource(fm.widget, "Terminal", "terminal");
	if (fm.terminal != NULL && fm.terminal[0] == '\0') {
		free(fm.terminal);
		fm.terminal = NULL;
	}
#if __OpenBSD__
	if (pledge("stdio rpath proc exec", NULL) == RETURN_FAILURE)
		err(EXIT_FAILURE, "pledge");
#endif
	inituserpatts(&fm);
	if (diropen(&fm, fm.cwd, path) == RETURN_FAILURE)
		goto error;
	fm.last = fm.cwd;
	if (widget_set(fm.widget, fm.cwd->path, fm.cwd->here, fm.entries, fm.nentries, NULL) == RETURN_FAILURE)
		goto error;
	createthumbthread(&fm);
	widget_map(fm.widget);
	thumbsize = widget_iconsize(fm.widget);
	text = NULL;
	while ((event = widget_poll(fm.widget, fm.selitems, &nitems, &fm.cwd->scrl, &text)) != WIDGET_CLOSE) {
		if (event == WIDGET_GOTO && strcmp(text, "-") == 0)
			event = WIDGET_PREV;
		else if (event == WIDGET_GOTO && strcmp(text, "+") == 0)
			event = WIDGET_NEXT;
		switch (event) {
		case WIDGET_ERROR:
			exitval = EXIT_FAILURE;
			goto done;
			break;
		case WIDGET_CONTEXT:
			if (contextmenu(&fm, nitems) == RETURN_FAILURE) {
				goto done;
			}
			break;
		case WIDGET_PREV:
		case WIDGET_NEXT:
			if (event == WIDGET_PREV)
				cwd = fm.cwd->prev;
			else
				cwd = fm.cwd->next;
			if (cwd == NULL)
				break;
			fm.cwd = cwd;
			if (changedir(&fm, cwd->path, false) == RETURN_FAILURE) {
				exitval = EXIT_FAILURE;
				goto done;
			}
			break;
		case WIDGET_OPEN:
			if (openentries(&fm, nitems) == RETURN_FAILURE) {
				exitval = EXIT_FAILURE;
				goto done;
			}
			break;
		case WIDGET_DROPASK:
		case WIDGET_DROPCOPY:
		case WIDGET_DROPMOVE:
		case WIDGET_DROPLINK:
			if (dropfiles(&fm, event, text, nitems) == RETURN_FAILURE) {
				goto done;
			}
			if (widget_springdone(fm.widget))
				goto done;
			break;
		case WIDGET_KEYPRESS:
			if (keycommand(&fm, text, nitems) == RETURN_FAILURE) {
				goto done;
			}
			break;
		case WIDGET_GOTO:
			if (changedir(&fm, text, true) == RETURN_FAILURE) {
				exitval = EXIT_FAILURE;
				goto done;
			}
			break;
		default:
			break;
		}
		/*
		 * What a command decided happens here, and not where it was
		 * decided: a command that only meant "look again" says so, one that
		 * meant "go elsewhere" leaves the place behind for us, and only the
		 * event loop, which has no menu of its own to keep open, goes and
		 * reads a directory.
		 */
		if (fm.destination != NULL) {
			if (changedir(&fm, fm.destination, true) == RETURN_FAILURE) {
				exitval = EXIT_FAILURE;
				goto done;
			}
			free(fm.destination);
			fm.destination = NULL;
		} else if (fm.reread) {
			if (changedir(&fm, fm.cwd->path, true) == RETURN_FAILURE) {
				exitval = EXIT_FAILURE;
				goto done;
			}
		}
		fm.reread = false;
		/*
		 * A screen that changed density is a screen we are drawn on
		 * again: the thumbnails we have were drawn for the size we had,
		 * so ask for them again.  The old ones stay in the cache, for the
		 * density may well go back the way it was.
		 */
		if (widget_iconsize(fm.widget) != thumbsize) {
			thumbsize = widget_iconsize(fm.widget);
			if (changedir(&fm, fm.cwd->path, true) == RETURN_FAILURE) {
				exitval = EXIT_FAILURE;
				goto done;
			}
		}
		text = NULL;
	}
done:
	closethumbthread(&fm);
error:
	freefm(&fm);
	widget_free(fm.widget);
	return exitval;
}
