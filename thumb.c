/*
 * The pictures a directory is full of, drawn by the program that shows them.
 *
 * They used to be drawn by a program of their own, asked for one file at a
 * time, and a directory is full of files: the price of that is a process per
 * picture, which is the difference between opening a directory and watching a
 * directory be opened.  Each kind of file is therefore handed to the library
 * that knows how to read it, in the thread of ours that draws nothing else,
 * and what we cannot draw we leave to an icon without a word about it — a file
 * whose picture we cannot make is not a file worth interrupting a user for.
 */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <limits.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include <Imlib2.h>
#include <cairo/cairo.h>
#include <glib.h>
#include <librsvg/rsvg.h>
#ifdef HAVE_LIBHEIF
#include <libheif/heif.h>
#endif
#ifdef HAVE_POPPLER
#include <poppler/glib/poppler.h>
#endif

#ifdef HAVE_FFMPEG
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libavutil/log.h>
#include <libavutil/mathematics.h>
#include <libswscale/swscale.h>
#endif

#include "thumb.h"
#include "util.h"

/*
 * The colour the pictures are flattened onto, which is the colour the
 * interface draws with: a picture with transparent corners is drawn with black
 * ones, and not with whatever happened to be on the screen below them.
 */
#define BACKGROUND 0x0A

/*
 * How many pixels we are willing to decode a picture from.  A thumbnail is
 * drawn in a box of some sixty of them; a phone holds photographs of forty
 * million, and paying a hundred and sixty megabytes for the second in order to
 * draw the first — for six hundred files of a directory at once — is a trade
 * we decline.  A picture bigger than this is drawn as an icon.
 */
#define MAXPIXELS (32.0 * 1000 * 1000)

/*
 * How far into a film we look for something worth drawing, both as a fraction
 * of its length and as a number of seconds: a tenth of a long film is the
 * middle of nothing in particular, and the beginning of a short one is an
 * advert.
 */
#define FILMFRACTION 10
#define FILMCAP 10

/* How many packets we read of a film before giving up on its pictures. */
#define MAXPACKETS 1024

struct TypePatt {
	char const *suffix;
	enum ThumbType type;
};

/*
 * The suffixes we draw pictures for, and which library reads each of them.
 * A file that is named like one of these but is not one — a letter saved under
 * the name of a picture — fails as quietly as a file we never asked about.
 */
static struct TypePatt const typetable[] = {
	{"3gp",    THUMB_VIDEO},
	{"asf",    THUMB_VIDEO},
	{"avif",   THUMB_PACKED},
	{"avi",    THUMB_VIDEO},
	{"bmp",    THUMB_RASTER},
	{"divx",   THUMB_VIDEO},
	{"flv",    THUMB_VIDEO},
	{"gif",    THUMB_RASTER},
	{"heic",   THUMB_PACKED},
	{"heics",  THUMB_PACKED},
	{"heif",   THUMB_PACKED},
	{"heifs",  THUMB_PACKED},
	{"jpe",    THUMB_RASTER},
	{"jpeg",   THUMB_RASTER},
	{"jfif",   THUMB_RASTER},
	{"jpg",    THUMB_RASTER},
	{"m2ts",   THUMB_VIDEO},
	{"m4v",    THUMB_VIDEO},
	{"mkv",    THUMB_VIDEO},
	{"mov",    THUMB_VIDEO},
	{"mp4",    THUMB_VIDEO},
	{"mpe",    THUMB_VIDEO},
	{"mpeg",   THUMB_VIDEO},
	{"mpg",    THUMB_VIDEO},
	{"mts",    THUMB_VIDEO},
	{"ogv",    THUMB_VIDEO},
	{"pam",    THUMB_RASTER},
	{"pbm",    THUMB_RASTER},
	{"pdf",    THUMB_PDF},
	{"pgm",    THUMB_RASTER},
	{"png",    THUMB_RASTER},
	{"pnm",    THUMB_RASTER},
	{"ppm",    THUMB_RASTER},
	{"psd",    THUMB_RASTER},
	{"svg",    THUMB_VECTOR},
	{"svgz",   THUMB_VECTOR},
	{"tga",    THUMB_RASTER},
	{"tif",    THUMB_RASTER},
	{"tiff",   THUMB_RASTER},
	{"webm",   THUMB_VIDEO},
	{"webp",   THUMB_RASTER},
	{"wmv",    THUMB_VIDEO},
	{"xbm",    THUMB_RASTER},
	{"xpm",    THUMB_RASTER},
};

static pthread_once_t backends = PTHREAD_ONCE_INIT;

static void
paintbackground(cairo_t *cr)
{
	cairo_set_source_rgb(cr,
	    BACKGROUND / 255.0, BACKGROUND / 255.0, BACKGROUND / 255.0);
	cairo_paint(cr);
}

/*
 * The box of size size, or smaller, that a picture of w by h pixels fits
 * inside of with its proportions kept.
 *
 * The interface draws no thumbnail bigger than an icon, and one no bigger than
 * the picture already is would be a picture drawn twice over; that is why a
 * small drawing is left small rather than blown up to fill the box.
 */
static void
fitbox(double w, double h, int size, int *dw, int *dh)
{
	if (w <= size && h <= size) {
		*dw = (int)w;
		*dh = (int)h;
	} else if (w > h) {
		*dw = size;
		*dh = max(1, (int)(h * size / w + 0.5));
	} else {
		*dh = size;
		*dw = max(1, (int)(w * size / h + 0.5));
	}
}

/*
 * Whether the picture of w by h pixels is one we are willing to pay for; the
 * sizes come from files we have not read, and are not ours to trust.
 */
static bool
canspare(int w, int h)
{
	return w > 0 && h > 0 && (double)w * (double)h <= MAXPIXELS;
}

/*
 * A picture written to path as a binary PPM, which is all the interface reads.
 * The file is filled under a name of its own and moved to the name it wanted,
 * for a thumbnail we were halfway through when something went wrong must never
 * be taken for a finished one — and never asked for a second time.
 */
static int
writeppm(char const *path, unsigned char const *rgb, int w, int h, int stride)
{
	char tmp[PATH_MAX];
	FILE *fp;
	int fd, y;

	if (snprintf(tmp, sizeof(tmp), "%s.XXXXXX", path) >= (int)sizeof(tmp))
		return RETURN_FAILURE;
	if ((fd = mkstemp(tmp)) == -1)
		return RETURN_FAILURE;
	if ((fp = fdopen(fd, "wb")) == NULL) {
		close(fd);
		unlink(tmp);
		return RETURN_FAILURE;
	}
	(void)fprintf(fp, "P6\n%d %d\n255\n", w, h);
	for (y = 0; y < h; y++)
		if (fwrite(rgb + (size_t)y * (size_t)stride, 3, (size_t)w, fp) != (size_t)w)
			break;
	if (ferror(fp) != 0 || fclose(fp) != 0) {
		unlink(tmp);
		return RETURN_FAILURE;
	}
	if (rename(tmp, path) == -1) {
		unlink(tmp);
		return RETURN_FAILURE;
	}
	return RETURN_SUCCESS;
}

/*
 * Whether this build carries the library that reads a kind of file.  The
 * optional ones are chosen when the program is configured; a kind whose
 * library was left out is drawn as an icon, as any file we cannot read is.
 */
static bool
backendbuilt(enum ThumbType type)
{
	switch (type) {
#ifndef HAVE_LIBHEIF
	case THUMB_PACKED:
		return false;
#endif
#ifndef HAVE_POPPLER
	case THUMB_PDF:
		return false;
#endif
#ifndef HAVE_FFMPEG
	case THUMB_VIDEO:
		return false;
#endif
	default:
		return true;
	}
}

enum ThumbType
thumbtype(const char *name)
{
	char const *suffix;
	size_t i;

	if (name == NULL || (suffix = strrchr(name, '.')) == NULL)
		return THUMB_NONE;
	suffix++;
	if (suffix[-1] == '\0')
		return THUMB_NONE;          /* a file named ".png" is no picture */
	for (i = 0; i < LEN(typetable); i++)
		if (strcasecmp(suffix, typetable[i].suffix) == 0)
			return backendbuilt(typetable[i].type) ? typetable[i].type : THUMB_NONE;
	return THUMB_NONE;
}

#ifdef HAVE_LIBHEIF
/*
 * An image made of pixels we are given, one pixel per four bytes of data.  The
 * bytes are red, green, blue, and the covering of the picture last; imlib2
 * keeps the same four in the order the covering first, and reads them as one
 * number of thirty-two bits with the covering in its top eight.
 */
static Imlib_Image
imlibfromrgba(unsigned char const *rgba, int w, int h, int stride)
{
	unsigned char const *px;
	uint32_t *data;
	Imlib_Image im;
	int x, y;

	if (!canspare(w, h))
		return NULL;
	if ((data = malloc((size_t)w * h * sizeof(*data))) == NULL)
		return NULL;
	for (y = 0; y < h; y++)
		for (x = 0; x < w; x++) {
			px = rgba + (size_t)y * (size_t)stride + (size_t)x * 4;
			data[(size_t)y * w + x] = ((uint32_t)px[3] << 24)
			                      | ((uint32_t)px[2] << 16)
			                      | ((uint32_t)px[1] << 8)
			                      | (uint32_t)px[0];
		}

	/*
	 * The image is made of a copy of the pixels we built, which we give back
	 * at once: an image built from the pixels of another gives none of them
	 * back when it is freed, and we have no one else to leave ours to.
	 */
	im = imlib_create_image_using_copied_data(w, h, data);
	free(data);
	return im;
}
#endif /* HAVE_LIBHEIF */

/*
 * A surface cairo drew on, as an imlib2 image, so that what cairo painted — a
 * drawing described in a file, the first page of a document — is scaled and
 * written like a picture that was photographed.
 *
 * The number cairo keeps for a pixel of an argb32 surface, read as thirty-two
 * bits of the machine, is already the number imlib2 keeps for a pixel: the
 * covering in the top eight, then red, green, and blue.  cairo's pixels are
 * moreover multiplied by their own covering, which is why whoever drew on them
 * filled the background before: the covering is then full everywhere, and a
 * pixel says what it is.
 */
static Imlib_Image
imlibfromcairo(cairo_surface_t *surface)
{
	unsigned char const *row;
	uint32_t *data;
	Imlib_Image im;
	int w, h, stride, y;

	w = cairo_image_surface_get_width(surface);
	h = cairo_image_surface_get_height(surface);
	stride = cairo_image_surface_get_stride(surface);
	if (!canspare(w, h))
		return NULL;
	if ((data = malloc((size_t)w * h * sizeof(*data))) == NULL)
		return NULL;
	(void)cairo_surface_flush(surface);
	row = cairo_image_surface_get_data(surface);
	for (y = 0; y < h; y++)
		(void)memcpy(data + (size_t)y * w,
		    row + (size_t)y * (size_t)stride, (size_t)w * sizeof(*data));
	im = imlib_create_image_using_copied_data(w, h, data);
	free(data);
	return im;
}

/*
 * A surface of dw by dh pixels, of the colour of the interface, ready to be
 * drawn on; whether the surface is a good one we learn when it is too late to
 * care, so the caller is left to find out from what it draws.
 */
static cairo_surface_t *
newsurface(int dw, int dh)
{
	cairo_surface_t *surface;

	surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, dw, dh);
	if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
		cairo_surface_destroy(surface);
		return NULL;
	}
	return surface;
}

/*
 * The picture im scaled to fit a box of size size.  We return a new image; im
 * is left where it was, still ours to give back in the way its kind asks.
 */
static Imlib_Image
scaledimage(Imlib_Image im, int size)
{
	Imlib_Image scaled;
	int w, h, dw, dh;

	imlib_context_set_image(im);
	w = imlib_image_get_width();
	h = imlib_image_get_height();
	if (!canspare(w, h))
		return NULL;
	fitbox(w, h, size, &dw, &dh);
	scaled = imlib_create_cropped_scaled_image(0, 0, w, h, dw, dh);
	imlib_context_set_image(im);
	return scaled;
}

/* An imlib2 image is only ever let go of as the image of the moment. */
static void
freeimage(Imlib_Image im)
{
	imlib_context_set_image(im);
	imlib_free_image();
}

/*
 * The picture flattened onto the colour of the interface and written to path.
 */
static int
saveppm(Imlib_Image im, char const *path)
{
	uint32_t *pixels, pix;
	unsigned char *rgb, *out;
	int i, size, w, h, ret;
	int r, g, b, a;

	imlib_context_set_image(im);
	w = imlib_image_get_width();
	h = imlib_image_get_height();
	if (!canspare(w, h))
		return RETURN_FAILURE;
	if ((pixels = imlib_image_get_data()) == NULL)
		return RETURN_FAILURE;
	size = w * h;
	if ((rgb = malloc((size_t)size * 3)) == NULL) {
		imlib_image_put_back_data(pixels);
		return RETURN_FAILURE;
	}
	out = rgb;
	for (i = 0; i < size; i++) {
		pix = pixels[i];
		a = (pix >> 24) & 0xff;
		r = (pix >> 16) & 0xff;
		g = (pix >> 8) & 0xff;
		b = pix & 0xff;
		if (a < 255) {
			r = (r * a + BACKGROUND * (255 - a)) / 255;
			g = (g * a + BACKGROUND * (255 - a)) / 255;
			b = (b * a + BACKGROUND * (255 - a)) / 255;
		}
		*out++ = (unsigned char)r;
		*out++ = (unsigned char)g;
		*out++ = (unsigned char)b;
	}
	ret = writeppm(path, rgb, w, h, w * 3);
	free(rgb);
	imlib_image_put_back_data(pixels);
	return ret;
}

/*
 * The picture im, brought down to the size of an icon and written to path.
 */
static int
writethumbnail(Imlib_Image im, char const *path, int size)
{
	Imlib_Image scaled;
	int ret;

	if ((scaled = scaledimage(im, size)) == NULL)
		return RETURN_FAILURE;
	ret = saveppm(scaled, path);
	freeimage(scaled);
	return ret;
}

static int
rasterthumb(char const *orig, char const *path, int size)
{
	Imlib_Image im;
	int ret;

	if ((im = imlib_load_image_immediately(orig)) == NULL)
		return RETURN_FAILURE;
	ret = writethumbnail(im, path, size);
	/*
	 * A picture we read is also kept, whole, among the pictures imlib2 has
	 * read — a good thing for a program drawing the same one over and over,
	 * and a ruinous one for a file manager drawing six hundred different
	 * ones.
	 */
	imlib_context_set_image(im);
	imlib_free_image_and_decache();
	return ret;
}

#ifdef HAVE_LIBHEIF
/*
 * A picture packed the way a phone packs them.
 *
 * Decoding is itself what turns and mirrors the picture the way the file says
 * it was taken, so that a photograph made with the phone turned sideways comes
 * to us upright without our having to ask.
 */
static int
packedthumb(char const *orig, char const *path, int size)
{
	struct heif_context *ctx;
	struct heif_image_handle *handle;
	struct heif_image *decoded;
	unsigned char const *plane;
	Imlib_Image im, scaled;
	int stride, ret, w, h;

	ret = RETURN_FAILURE;
	handle = NULL;
	decoded = NULL;
	if ((ctx = heif_context_alloc()) == NULL)
		return RETURN_FAILURE;
	if (heif_context_read_from_file(ctx, orig, NULL).code != heif_error_Ok)
		goto out;
	if (heif_context_get_primary_image_handle(ctx, &handle).code != heif_error_Ok)
		goto out;
	if (heif_decode_image(handle, &decoded, heif_colorspace_RGB,
	    heif_chroma_interleaved_RGBA, NULL).code != heif_error_Ok)
		goto out;
	heif_image_handle_release(handle);
	handle = NULL;
	w = heif_image_get_width(decoded, heif_channel_interleaved);
	h = heif_image_get_height(decoded, heif_channel_interleaved);
	plane = heif_image_get_plane_readonly(decoded, heif_channel_interleaved, &stride);
	if (plane == NULL || !canspare(w, h) || stride < w * 4)
		goto out;
	if ((im = imlibfromrgba(plane, w, h, stride)) == NULL)
		goto out;
	scaled = scaledimage(im, size);
	imlib_context_set_image(im);
	imlib_free_image();
	if (scaled != NULL) {
		ret = saveppm(scaled, path);
		freeimage(scaled);
	}
out:
	if (handle != NULL)
		heif_image_handle_release(handle);
	if (decoded != NULL)
		heif_image_release(decoded);
	heif_context_free(ctx);
	return ret;
}
#endif /* HAVE_LIBHEIF */

/*
 * A drawing that is described rather than painted, drawn into the box of an
 * icon.
 *
 * A drawing that says how big it meant to be is drawn that big and no bigger;
 * one that says only what it is a window onto is drawn the shape of that;
 * one that says neither is drawn to fill the box, which is the best guess
 * there is at what it meant.
 */
static int
vectorthumb(char const *orig, char const *path, int size)
{
	RsvgHandle *handle;
	RsvgLength width, height;
	cairo_surface_t *surface;
	cairo_t *cr;
	RsvgRectangle viewport, viewbox;
	Imlib_Image im;
	gboolean haswidth, hasheight, hasviewbox;
	double w, h;
	int dw, dh, ret;

	ret = RETURN_FAILURE;
	surface = NULL;
	if ((handle = rsvg_handle_new_from_file(orig, NULL)) == NULL)
		return RETURN_FAILURE;
	if (rsvg_handle_get_intrinsic_size_in_pixels(handle, &w, &h) && 0 < w && 0 < h) {
		fitbox(w, h, size, &dw, &dh);
	} else {
		rsvg_handle_get_intrinsic_dimensions(handle,
		    &haswidth, &width, &hasheight, &height, &hasviewbox, &viewbox);
		if (hasviewbox && 0 < viewbox.width && 0 < viewbox.height)
			fitbox(viewbox.width, viewbox.height, size, &dw, &dh);
		else
			dw = dh = size;
	}
	if ((surface = newsurface(dw, dh)) == NULL)
		goto out;
	cr = cairo_create(surface);
	paintbackground(cr);
	viewport.x = 0;
	viewport.y = 0;
	viewport.width = dw;
	viewport.height = dh;
	if (rsvg_handle_render_document(handle, cr, &viewport, NULL)) {
		cairo_destroy(cr);
		if ((im = imlibfromcairo(surface)) != NULL) {
			ret = writethumbnail(im, path, size);
			freeimage(im);
		}
	} else
		cairo_destroy(cr);
out:
	if (surface != NULL)
		cairo_surface_destroy(surface);
	g_object_unref(handle);
	return ret;
}

#ifdef HAVE_POPPLER
/*
 * The first page of a document, drawn into the box of an icon.
 *
 * A page is a number of points wide and tall, and the box is a number of
 * pixels; drawing the one into the other is a matter of saying how many of
 * each, which is what cairo is about.
 */
static int
pdfthumb(char const *orig, char const *path, int size)
{
	PopplerDocument *doc;
	PopplerPage *page;
	cairo_surface_t *surface;
	cairo_t *cr;
	Imlib_Image im;
	char *uri;
	double w, h;
	int dw, dh, ret;

	ret = RETURN_FAILURE;
	doc = NULL;
	page = NULL;
	surface = NULL;
	if ((uri = g_filename_to_uri(orig, NULL, NULL)) == NULL)
		return RETURN_FAILURE;
	doc = poppler_document_new_from_file(uri, NULL, NULL);
	g_free(uri);
	if (doc == NULL)
		return RETURN_FAILURE;
	page = poppler_document_get_page(doc, 0);
	if (page == NULL)
		goto out;
	poppler_page_get_size(page, &w, &h);
	if (w <= 0 || h <= 0)
		goto out;
	fitbox(w, h, size, &dw, &dh);
	if ((surface = newsurface(dw, dh)) == NULL)
		goto out;
	cr = cairo_create(surface);
	paintbackground(cr);
	cairo_scale(cr, (double)dw / w, (double)dh / h);
	poppler_page_render(page, cr);
	cairo_destroy(cr);
	if ((im = imlibfromcairo(surface)) != NULL) {
		ret = writethumbnail(im, path, size);
		freeimage(im);
	}
out:
	if (surface != NULL)
		cairo_surface_destroy(surface);
	if (page != NULL)
		g_object_unref(page);
	g_object_unref(doc);
	return ret;
}
#endif /* HAVE_POPPLER */

#ifdef HAVE_FFMPEG
/*
 * One picture of a film, brought down to the box of an icon and written out.
 *
 * The pixels of a film are not always square, and a frame that says something
 * other than its own width and height is drawn as it says: that is what it
 * will be drawn as when it is watched.
 */
static int
framethumbnail(AVFrame *frame, char const *path, int size)
{
	struct SwsContext *scaler;
	unsigned char *planes[4];
	int strides[4];
	double aspect;
	int w, h, dw, dh, ret;

	w = frame->width;
	h = frame->height;
	if (w <= 0 || h <= 0 || frame->format < 0)
		return RETURN_FAILURE;
	aspect = 1.0;
	if (frame->sample_aspect_ratio.num > 0 && frame->sample_aspect_ratio.den > 0)
		aspect = (double)frame->sample_aspect_ratio.num
		         / (double)frame->sample_aspect_ratio.den;
	fitbox((double)w * aspect, h, size, &dw, &dh);
	if (av_image_alloc(planes, strides, dw, dh, AV_PIX_FMT_RGB24, 32) < 0)
		return RETURN_FAILURE;
	scaler = sws_getContext(w, h, (enum AVPixelFormat)frame->format,
	    dw, dh, AV_PIX_FMT_RGB24, SWS_LANCZOS, NULL, NULL, NULL);
	if (scaler == NULL) {
		av_freep(&planes[0]);
		return RETURN_FAILURE;
	}
	sws_scale(scaler, (unsigned char const * const *)frame->data, frame->linesize,
	    0, h, planes, strides);
	sws_freeContext(scaler);
	ret = writeppm(path, planes[0], dw, dh, strides[0]);
	av_freep(&planes[0]);
	return ret;
}

/*
 * Whether a picture was taken at or after the moment we asked for.  A film
 * whose pictures say nothing of when they were taken is taken as arriving
 * whenever we asked for one, there being nothing better to go by.
 */
static bool
islater(AVFrame *frame, int64_t target)
{
	int64_t ts;

	if (target <= 0)
		return true;
	ts = frame->best_effort_timestamp;
	if (ts == AV_NOPTS_VALUE)
		ts = frame->pts;
	if (ts == AV_NOPTS_VALUE)
		return true;
	return target <= ts;
}

/*
 * A picture out of the middle of a film, written to path.
 *
 * A film does not begin with anything worth a look, so we look a little way
 * into it: a tenth of its length, and never more than ten seconds in.  We are
 * then put at the nearest whole picture before the point we asked for, which
 * for a film of any length is generally a good way before it — a whole picture
 * being made of every other picture that came after it — so we read on to the
 * point itself and draw the first picture we are given from there.  Of a film
 * we never reach the point in, being one whose pictures disagree with its
 * index or that is shorter than it says, we draw the last picture we were
 * given, and not none at all.
 */
static int
videothumb(char const *orig, char const *path, int size)
{
	const AVCodec *codec;
	AVCodecContext *decoder;
	AVFormatContext *format;
	AVFrame *frame;
	AVPacket *packet;
	int64_t into, target;
	int ret, stream, read;
	bool seen, reached;

	ret = RETURN_FAILURE;
	format = NULL;
	decoder = NULL;
	frame = NULL;
	packet = NULL;
	seen = false;
	reached = false;
	if (avformat_open_input(&format, orig, NULL, NULL) < 0)
		return RETURN_FAILURE;
	if (avformat_find_stream_info(format, NULL) < 0)
		goto out;
	stream = av_find_best_stream(format, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
	if (stream < 0)
		goto out;
	codec = avcodec_find_decoder(format->streams[stream]->codecpar->codec_id);
	if (codec == NULL)
		goto out;
	if ((decoder = avcodec_alloc_context3(codec)) == NULL)
		goto out;
	if (avcodec_parameters_to_context(decoder, format->streams[stream]->codecpar) < 0)
		goto out;
	if (avcodec_open2(decoder, codec, NULL) < 0)
		goto out;
	if ((frame = av_frame_alloc()) == NULL)
		goto out;
	if ((packet = av_packet_alloc()) == NULL)
		goto out;
	into = 0;
	target = 0;
	if (0 < format->duration) {
		into = format->duration / FILMFRACTION;
		if ((int64_t)FILMCAP * AV_TIME_BASE < into)
			into = (int64_t)FILMCAP * AV_TIME_BASE;
		target = av_rescale_q(into, AV_TIME_BASE_Q,
		    format->streams[stream]->time_base);
		if (av_seek_frame(format, stream, target, AVSEEK_FLAG_BACKWARD) < 0)
			target = 0;
	}
	for (read = 0; read < MAXPACKETS && !reached; read++) {
		if (av_read_frame(format, packet) < 0)
			break;
		if (packet->stream_index == stream && avcodec_send_packet(decoder, packet) == 0)
			while (!reached && avcodec_receive_frame(decoder, frame) == 0) {
				seen = true;
				reached = islater(frame, target);
			}
		av_packet_unref(packet);
	}
	if (seen)
		ret = framethumbnail(frame, path, size);
out:
	av_packet_free(&packet);
	av_frame_free(&frame);
	avcodec_free_context(&decoder);
	avformat_close_input(&format);
	return ret;
}
#endif /* HAVE_FFMPEG */

static void
initbackends(void)
{
	/*
	 * A file we cannot draw a picture of is a file we draw an icon for, and
	 * not an error; the libraries are loud about the former, and the
	 * interface would fill with the noise of them.
	 */
#ifdef HAVE_FFMPEG
	av_log_set_level(AV_LOG_FATAL);
#endif
}

int
makethumbnail(const char *orig, char *path, int size, enum ThumbType type)
{
	(void)pthread_once(&backends, initbackends);
	if (size <= 0)
		return RETURN_FAILURE;
	switch (type) {
	case THUMB_RASTER:
		return rasterthumb(orig, path, size);
#ifdef HAVE_LIBHEIF
	case THUMB_PACKED:
		return packedthumb(orig, path, size);
#endif
	case THUMB_VECTOR:
		return vectorthumb(orig, path, size);
#ifdef HAVE_POPPLER
	case THUMB_PDF:
		return pdfthumb(orig, path, size);
#endif
#ifdef HAVE_FFMPEG
	case THUMB_VIDEO:
		return videothumb(orig, path, size);
#endif
	case THUMB_NONE:
		break;
	}
	return RETURN_FAILURE;
}
