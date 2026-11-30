/*
 * The kinds of file we know how to draw a picture of, each of them drawn by
 * the library that knows how to read it.
 */
enum ThumbType {
	THUMB_NONE,       /* nothing to draw: a directory, a fifo, a letter */
	THUMB_RASTER,     /* imlib2: png, jpeg, gif, and the rest it reads */
	THUMB_PACKED,     /* libheif: heif, heic, avif */
	THUMB_VECTOR,     /* librsvg: a drawing described rather than painted */
	THUMB_PDF,        /* poppler: the first page of a document */
	THUMB_VIDEO,      /* libav: a frame out of the middle of a film */
};

enum ThumbType thumbtype(const char *name);
int makethumbnail(const char *orig, char *path, int size, enum ThumbType type);
