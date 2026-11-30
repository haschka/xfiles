#include <sys/stat.h>
#include <sys/types.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "operations.h"
#include "util.h"

/* How much of a file is carried at a time from the one to the other. */
#define BUFSIZE  (1 << 18)

/* How long a way a name is looked for before it is given up on. */
#define MAXTRIES 1000000

static void  errs_vadd(Errs *errs, const char *fmt, va_list ap);
static int   copyone(const char *from, const char *to, const struct stat *sb, Errs *errs);
static int   rmtree(const char *path, Errs *errs);
static char *apath(const char *dir, const char *name);
static char *abspath(const char *path);
static char *parentof(const char *path);
static char *baseof(const char *path);

/*
 * Whoever is told how far a batch has gone, and whether it was asked to stop.
 *
 * The operations tell the progress function of every piece of a file they
 * carry and of every file they finish; it answers nonzero when the person
 * watching asked for the batch to stop, after which every operation stops at
 * the next piece and leaves nothing half-made behind it.
 */
static int (*progressfn)(void *, long long, long, const char *);
static void *progressarg;
static int canceled;

static int
tick(long long bytes, long files, const char *path)
{
	if (canceled)
		return 1;
	if (progressfn != NULL && progressfn(progressarg, bytes, files, path))
		canceled = 1;
	return canceled;
}

void
ops_setprogress(int (*fn)(void *, long long, long, const char *), void *arg)
{
	progressfn = fn;
	progressarg = arg;
	canceled = 0;
}

int
ops_canceled(void)
{
	return canceled;
}

/*
 * How much there is under a path: the files, counting the directories and the
 * links as files of their own, and the bytes of the regular ones.  The counts
 * are added to as the tree is walked, so that whoever watches sees them grow.
 */
void
ops_scan(const char *path, long long *bytes, long *files)
{
	struct dirent *entry;
	struct stat sb;
	DIR *dir;
	char *child;

	if (canceled || lstat(path, &sb) == -1)
		return;
	(*files)++;
	if (S_ISREG(sb.st_mode))
		*bytes += sb.st_size;
	if (tick(0, 0, path) || !S_ISDIR(sb.st_mode))
		return;
	if ((dir = opendir(path)) == NULL)
		return;
	while (!canceled && (entry = readdir(dir)) != NULL) {
		if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
			continue;
		child = apath(path, entry->d_name);
		ops_scan(child, bytes, files);
		free(child);
	}
	(void)closedir(dir);
}

/*
 * The report.
 *
 * The reasons are kept one line after another in a string that grows as they
 * come, and the number of them is kept apart, because whoever runs a batch
 * wants to know whether there is anything to tell at all before it wants to
 * know what the telling is.  A reason is dropped when there is nobody to tell,
 * which is how the operations that are of no consequence are run.
 */

static void
errs_vadd(Errs *errs, const char *fmt, va_list ap)
{
	va_list copy;
	unsigned long n;
	int len;
	char *buf;

	if (errs == NULL) {
		return;
	}

	va_copy(copy, ap);
	len = vsnprintf(NULL, 0, fmt, copy);
	va_end(copy);

	if (len < 0) {
		return;
	}

	n = errs->buf != NULL ? strlen(errs->buf) : 0;
	buf = erealloc(errs->buf, n + len + 1);
	vsnprintf(buf + n, len + 1, fmt, ap);
	errs->buf = buf;
	errs->n++;
}

void
errs_add(Errs *errs, const char *fmt, ...)
{
	va_list ap;

	if (errs == NULL) {
		return;
	}

	va_start(ap, fmt);
	errs_vadd(errs, fmt, ap);
	va_end(ap);
}

void
errs_adderrno(Errs *errs, const char *path)
{
	int errn;

	errn = errno;
	errs_add(errs, "%s: %s\n", path, strerror(errn));
}

void
errs_free(Errs *errs)
{
	free(errs->buf);
	errs->buf = NULL;
	errs->n = 0;
}

int
errs_failed(const Errs *errs)
{
	return errs->n > 0;
}

const char *
errs_text(const Errs *errs)
{
	return errs->buf != NULL ? errs->buf : "";
}

/*
 * Names.
 *
 * A path is built by joining rather than by printing into a buffer of the size
 * a path was once thought to have, for the length of a path is only bounded by
 * how much a filesystem is willing to hold, and a program that runs out of
 * names halfway through a directory is of no use to anybody.
 */

static size_t
dirlen(const char *dir)
{
	size_t n;

	n = strlen(dir);
	while (n > 0 && dir[n - 1] == '/') {
		n--;
	}

	return n;
}

static char *
apath(const char *dir, const char *name)
{
	size_t n, m;
	char *path;

	n = dirlen(dir);
	m = strlen(name);

	path = emalloc(n + m + 2);
	memcpy(path, dir, n);
	if (m == 0) {
		path[n] = '\0';
	} else {
		path[n] = '/';
		memcpy(path + n + 1, name, m + 1);
	}

	return path;
}

/* The name `name` of `dir` with the number `n` put between its stem and its
   extension, which is how the second of a name that is taken is told from the
   first. */
static char *
apathnumbered(const char *dir, const char *name, size_t nstem, const char *ext, int n)
{
	char number[16];
	size_t nnumber, ndir, off;
	char *path;

	ndir = dirlen(dir);
	snprintf(number, sizeof(number), "_%d", n);
	nnumber = strlen(number);

	path = emalloc(ndir + nstem + nnumber + strlen(ext) + 2);

	off = 0;
	memcpy(path + off, dir, ndir);
	off += ndir;
	path[off++] = '/';
	memcpy(path + off, name, nstem);
	off += nstem;
	memcpy(path + off, number, nnumber);
	off += nnumber;
	memcpy(path + off, ext, strlen(ext) + 1);

	return path;
}

/*
 * The path made absolute, with the empty and the `.` components of it taken
 * out and its slashes collapsed.
 *
 * The `..` are left standing as they are: which directory one of them is the
 * parent of depends on whether what comes before it is a link, and that is not
 * to be known from the name alone.  A path with a `..` in it that is left as it
 * was asked for is right, and one that is tidied up may not be.
 */
static char *
abspath(const char *path)
{
	char cwd[4096];
	size_t off, n;
	const char *next, *end;
	char *out;

	out = emalloc(2 * strlen(path) + sizeof(cwd) + 4);

	off = 0;
	if (path[0] != '/') {
		egetcwd(cwd, sizeof(cwd));
		n = dirlen(cwd);
		memcpy(out, cwd, n);
		off = n;
	}

	for (next = path; *next != '\0';) {
		while (*next == '/') {
			next++;
		}

		end = next;
		while (*end != '\0' && *end != '/') {
			end++;
		}

		n = end - next;
		if (n == 0) {
			break;
		}
		if (n == 1 && next[0] == '.') {
			next = end;
			continue;
		}

		out[off++] = '/';
		memcpy(out + off, next, n);
		off += n;
		next = end;
	}

	if (off == 0) {
		out[off++] = '/';
	}
	out[off] = '\0';

	return out;
}

/* The directory a path stands in, without the slashes that may follow it. */
static char *
parentof(const char *path)
{
	size_t n;
	char *parent;

	n = dirlen(path);
	while (n > 0 && path[n - 1] != '/') {
		n--;
	}

	if (n == 0) {
		return estrdup("/");
	}

	parent = emalloc(n + 1);
	memcpy(parent, path, n);
	while (n > 1 && parent[n - 1] == '/') {
		n--;
	}
	parent[n] = '\0';

	return parent;
}

/*
 * The last component of a path, in an allocated string.
 *
 * A path with a slash at the end of it names the same thing as the one without,
 * so what is wanted from it is the name and not the slash.  The root has no name
 * of its own, and is named as it is named everywhere.
 */
static char *
baseof(const char *path)
{
	size_t end, start;
	char *base;

	end = dirlen(path);
	if (end == 0) {
		return estrdup(".");
	}

	start = end;
	while (start > 0 && path[start - 1] != '/') {
		start--;
	}

	base = emalloc(end - start + 1);
	memcpy(base, path + start, end - start);
	base[end - start] = '\0';

	return base;
}

/*
 * Copying.
 *
 * A batch is not stopped by the one file of it that could not be read or
 * written, because the person who asked for a hundred files to be copied would
 * rather have ninety-nine of them where they wanted them than none of them and
 * a complaint.
 */

/* Give a new file what the old one had.  None of this can be had by the one who
   is not the owner of the file it comes from, and none of it is worth losing a
   copy for. */
static void
copyattributes(int fd, const struct stat *sb)
{
	struct timespec times[2];
	int ignored;

	/* Only the owner of a file can hand its copy an owner, and the library
	   insists on being answered about it, so a refusal is taken quietly: a
	   copy is not worth losing over who owns it. */
	ignored = fchown(fd, sb->st_uid, sb->st_gid);
	(void) ignored;

	(void) fchmod(fd, sb->st_mode & 07777);

	times[0] = sb->st_atim;
	times[1] = sb->st_mtim;
	(void) futimens(fd, times);
}

static int
copycontent(const char *from, const char *to, int srcfd, int destfd, Errs *errs)
{
	ssize_t n, off, m;
	char *buf;
	int error;

	buf = emalloc(BUFSIZE);

	error = 0;
	while ((n = read(srcfd, buf, BUFSIZE)) != 0) {
		if (canceled) {
			error = -1;
			break;
		}
		if (n == -1) {
			if (errno == EINTR) {
				continue;
			}
			errs_adderrno(errs, from);
			error = -1;
			break;
		}

		for (off = 0; off < n;) {
			m = write(destfd, buf + off, n - off);
			if (m == -1) {
				if (errno == EINTR) {
					continue;
				}
				errs_adderrno(errs, to);
				error = -1;
				break;
			}
			off += m;
		}

		if (error == -1) {
			break;
		}
		(void)tick(n, 0, from);
	}

	free(buf);

	return error;
}

static int
copyfile(const char *from, const char *to, const struct stat *sb, Errs *errs)
{
	int srcfd, destfd, error;

	srcfd = open(from, O_RDONLY);
	if (srcfd == -1) {
		errs_adderrno(errs, from);
		return -1;
	}

	destfd = open(to, O_WRONLY | O_CREAT | O_TRUNC, sb->st_mode & 07777);
	if (destfd == -1) {
		errs_adderrno(errs, to);
		eclose(srcfd);
		return -1;
	}

	error = copycontent(from, to, srcfd, destfd, errs);

	copyattributes(destfd, sb);

	eclose(srcfd);
	eclose(destfd);

	/* a file that was stopped half-way is no copy of anything */
	if (error == -1 && canceled)
		(void)unlink(to);

	return error;
}

/*
 * A link is copied as the name it holds and not as the file it leads to, which
 * is what a copy of a directory full of links has to be, and what a person who
 * copies a link to a file that is not there wants.
 */
static int
copysymlink(const char *from, const char *to, Errs *errs)
{
	size_t size;
	ssize_t n;
	struct stat sb;
	char *target;

	if (lstat(from, &sb) == -1) {
		errs_adderrno(errs, from);
		return -1;
	}

	size = sb.st_size + 1;
	if (size < 2) {
		size = 2;
	}

	for (;;) {
		target = emalloc(size);
		n = readlink(from, target, size - 1);
		if (n == -1) {
			errs_adderrno(errs, from);
			free(target);
			return -1;
		}
		if ((size_t)n < size - 1) {
			break;
		}
		/* The link was found to be as long as the buffer, which means either
		   that it was made longer while we read it or that it really is of
		   that length; read it again with room to spare. */
		free(target);
		size *= 2;
	}
	target[n] = '\0';

	if (symlink(target, to) == -1) {
		errs_adderrno(errs, to);
		free(target);
		return -1;
	}

	free(target);

	return 0;
}

static int
copytree(const char *from, const char *to, const struct stat *sb, Errs *errs)
{
	struct dirent *entry;
	struct stat child;
	DIR *dir;
	char *childfrom, *childto;
	int error;

	if (mkdir(to, sb->st_mode & 0777) == -1) {
		errs_adderrno(errs, to);
		return -1;
	}

	dir = opendir(from);
	if (dir == NULL) {
		errs_adderrno(errs, from);
		return -1;
	}

	error = 0;
	while (!canceled && (entry = readdir(dir)) != NULL) {
		if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) {
			continue;
		}

		childfrom = apath(from, entry->d_name);
		childto = apath(to, entry->d_name);

		if (lstat(childfrom, &child) == -1) {
			errs_adderrno(errs, childfrom);
			error = -1;
		} else if (copyone(childfrom, childto, &child, errs) == -1) {
			error = -1;
		}

		free(childfrom);
		free(childto);
	}

	(void) closedir(dir);

	/* a directory that was stopped half-way is not a copy of the one it
	   was copied from, however well its files were copied */
	if (canceled) {
		error = -1;
	}

	/* The mode and the times of a directory are set only once everything of
	   it is in place, for writing into a directory changes its own time. */
	(void) chmod(to, sb->st_mode & 07777);

	return error;
}

static int
copyone(const char *from, const char *to, const struct stat *sb, Errs *errs)
{
	int error;

	if (canceled) {
		return -1;
	}
	if (S_ISLNK(sb->st_mode)) {
		error = copysymlink(from, to, errs);
		(void)tick(0, 1, from);
		return error;
	}
	if (S_ISDIR(sb->st_mode)) {
		error = copytree(from, to, sb, errs);
		(void)tick(0, 1, from);
		return error;
	}
	if (S_ISREG(sb->st_mode)) {
		error = copyfile(from, to, sb, errs);
		(void)tick(0, 1, from);
		return error;
	}

	/* A copy of a socket, a fifo, or a device would be a different thing
	   standing in the same place, so it is not made. */
	errs_add(errs, "%s: unsupported file type\n", from);

	return -1;
}

/*
 * Removing.
 *
 * Everything under a directory is gone before the directory itself can be, and
 * a directory whose removal fails is reported and left behind: what was taken
 * away from it is gone for good, so it is better to leave one entry in a
 * directory a person can still look at than to have emptied one they had not
 * agreed to lose.  Whoever asks for this is asked twice, once by the menu and
 * once by the message that says what is about to be lost.
 */
static int
rmtree(const char *path, Errs *errs)
{
	struct dirent *entry;
	struct stat sb;
	DIR *dir;
	char *child;
	int error;

	if (lstat(path, &sb) == -1) {
		errs_adderrno(errs, path);
		return -1;
	}

	if (!S_ISDIR(sb.st_mode)) {
		if (canceled) {
			return -1;
		}
		if (unlink(path) == -1) {
			errs_adderrno(errs, path);
			return -1;
		}
		(void)tick(0, 1, path);
		return 0;
	}

	dir = opendir(path);
	if (dir == NULL) {
		errs_adderrno(errs, path);
		return -1;
	}

	error = 0;
	while (!canceled && (entry = readdir(dir)) != NULL) {
		if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) {
			continue;
		}

		child = apath(path, entry->d_name);
		if (rmtree(child, errs) == -1) {
			error = -1;
		}
		free(child);
	}

	(void) closedir(dir);

	/* a directory that was stopped half-way is left with what is left in it */
	if (canceled) {
		return -1;
	}

	if (rmdir(path) == -1) {
		errs_adderrno(errs, path);
		return -1;
	}
	(void)tick(0, 1, path);

	return error;
}

/*
 * The operations the menu stands for.
 */

int
ops_copy(const char *from, const char *to, Errs *errs)
{
	struct stat sb;
	int error;

	if (lstat(from, &sb) == -1) {
		errs_adderrno(errs, from);
		return -1;
	}

	error = copyone(from, to, &sb, errs);

	/*
	 * A copy that was stopped half-way is taken away again, so that nothing
	 * is left that looks like a copy and is not one.  The path was a free one
	 * when the copy began (see ops_uniquepath), so what is there is ours.
	 */
	if (error == -1 && canceled) {
		int (*fn)(void *, long long, long, const char *) = progressfn;

		progressfn = NULL;
		canceled = 0;
		(void)rmtree(to, NULL);
		canceled = 1;
		progressfn = fn;
	}

	return error;
}

/*
 * A file is moved by being renamed, which is done in an instant and leaves
 * nothing half-way behind.  Where it cannot be renamed, which is the moment the
 * two places are not on one filesystem, it is made again where it is wanted and
 * taken away from where it was, and the one that was there first is only
 * removed once the other one is where it is wanted.
 */
int
ops_move(const char *from, const char *to, Errs *errs)
{
	if (rename(from, to) == 0) {
		return 0;
	}

	if (errno != EXDEV) {
		errs_adderrno(errs, to);
		return -1;
	}

	if (ops_copy(from, to, errs) == -1) {
		return -1;
	}

	return ops_delete(from, errs);
}

int
ops_link(const char *from, const char *to, Errs *errs)
{
	char *origin;

	origin = abspath(from);

	if (symlink(origin, to) == -1) {
		errs_adderrno(errs, to);
		free(origin);
		return -1;
	}

	free(origin);

	return 0;
}

int
ops_mktree(const char *path, Errs *errs)
{
	struct stat sb;
	char *copy, *slash;

	copy = estrdup(path);

	for (slash = copy + 1; *slash != '\0'; slash++) {
		if (*slash != '/') {
			continue;
		}
		*slash = '\0';
		if (mkdir(copy, 0777) == -1 && errno != EEXIST) {
			errs_adderrno(errs, copy);
			free(copy);
			return -1;
		}
		*slash = '/';
	}

	if (mkdir(copy, 0777) == -1 && errno != EEXIST) {
		errs_adderrno(errs, copy);
		free(copy);
		return -1;
	}

	free(copy);

	if (stat(path, &sb) == -1) {
		errs_adderrno(errs, path);
		return -1;
	}
	if (!S_ISDIR(sb.st_mode)) {
		errs_add(errs, "%s: not a directory\n", path);
		return -1;
	}

	return 0;
}

int
ops_delete(const char *path, Errs *errs)
{
	return rmtree(path, errs);
}

char *
ops_uniquepath(const char *dir, const char *name)
{
	const char *ext, *start, *dot;
	size_t nstem;
	int n;
	char *path;

	path = apath(dir, name);
	if (access(path, F_OK) == -1) {
		return path;
	}

	/*
	 * The number goes before the extension, because two files are told
	 * apart by what they are called as much as by what they are.  The dots a
	 * name begins with are part of what it is called, which is why a second
	 * .rc becomes .rc_1 and not ._1rc.
	 */
	start = name;
	while (*start == '.') {
		start++;
	}

	dot = strrchr(name, '.');
	if (dot == NULL || dot <= start || !strcmp(name, ".") || !strcmp(name, "..")) {
		ext = "";
		nstem = strlen(name);
	} else {
		ext = dot;
		nstem = dot - name;
	}

	for (n = 1; n <= MAXTRIES; n++) {
		free(path);
		path = apathnumbered(dir, name, nstem, ext, n);
		if (access(path, F_OK) == -1) {
			return path;
		}
	}

	free(path);

	return NULL;
}

/*
 * The two halves a path is made of, for whoever copies a file into a directory
 * copies it under the name the file already has, and that name is what is left
 * of the path once the directory is taken away from it.
 */
char *
ops_basename(const char *path)
{
	return baseof(path);
}

char *
ops_dirname(const char *path)
{
	return parentof(path);
}

char *
ops_target(const char *dir, const char *name)
{
	char *path, *absolute;

	/* Nothing is known about where the name is to be found, which is to say
	   that it is to be found where we are standing. */
	if (dirlen(dir) == 0) {
		return abspath(name);
	}

	path = apath(dir, name);
	absolute = abspath(path);
	free(path);

	return absolute;
}
