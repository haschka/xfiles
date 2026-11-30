/*
 * File operations of the file manager itself.
 *
 * These are the operations the entries of the context menu stand for: copying,
 * moving, linking, and removing.  They are written to be used in batches, and a
 * batch that fails on one file is not stopped by it: the reason is kept in an
 * `Errs`, which whoever runs the batch shows when it is over, so that a hundred
 * files that could not be copied are told about once and not a hundred times.
 *
 * Nothing here keeps a copy of what it destroys.  Removing a file is the end of
 * it, which is why whoever asks for it is asked again before it happens.
 */
#ifndef OPERATIONS_H
#define OPERATIONS_H

typedef struct Errs {
	char *buf;                  /* the reasons, one after another, by lines */
	unsigned long n;            /* how many of them there are */
} Errs;

/* Why an operation failed, written as a line of a report. */
void errs_add(Errs *errs, const char *fmt, ...);
void errs_adderrno(Errs *errs, const char *path);

/* Give back the memory of the report. */
void errs_free(Errs *errs);

/* Whether anything went wrong, and what did. */
int errs_failed(const Errs *errs);
const char *errs_text(const Errs *errs);

/*
 * Every operation returns 0 when it did what was asked of it, and -1 when it
 * did not, in which case the reason was added to `errs`, which may be NULL for
 * the operations whose failure is of no consequence.
 *
 * `to` names the path the result is to have, and not the directory it is to be
 * put into: a file copied into a directory is copied to the path made of that
 * directory and of its own name (see ops_target).
 */
int ops_copy(const char *from, const char *to, Errs *errs);
int ops_move(const char *from, const char *to, Errs *errs);
int ops_link(const char *from, const char *to, Errs *errs);
int ops_mktree(const char *path, Errs *errs);
int ops_delete(const char *path, Errs *errs);

/*
 * Progress of a batch.  `fn` is told, for as long as it is set, of every piece
 * of `bytes` carried and of every one of `files` finished, under `path`; it is
 * also told of every file counted by ops_scan(), with nothing carried.  It
 * answers nonzero for the batch to stop, after which every operation fails at
 * once, a copy that was half-made is taken away again, and ops_canceled() says
 * so until ops_setprogress() is called again.  NULL tells nobody.
 */
void ops_setprogress(int (*fn)(void *arg, long long bytes, long files, const char *path), void *arg);
int ops_canceled(void);

/* Add to `bytes` and to `files` what there is under `path`. */
void ops_scan(const char *path, long long *bytes, long *files);

/* What a path is called, and the directory it stands in.  Both allocated. */
char *ops_basename(const char *path);
char *ops_dirname(const char *path);

/*
 * The path `name` is to have in the directory `dir` without overwriting what is
 * there already: the name itself where it is free, and the name with a number
 * in it, before its extension, where it is not.  The path is allocated.
 */
char *ops_uniquepath(const char *dir, const char *name);

/*
 * The path `name` of `dir` joined into one path, and made absolute where it is
 * not.  The path is allocated.
 */
char *ops_target(const char *dir, const char *name);

#endif
