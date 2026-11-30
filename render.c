#include <err.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include <cairo/cairo.h>
#include <librsvg/rsvg.h>

#include "render.h"
#include "util.h"

/* Strength of the halo added below each icon, from 0.0 to 1.0. */
#define GLOW 0.5

/* Size assumed for icons that specify no intrinsic size. */
#define DEFAULTSIZE 64.0

/* Radius of the halo, as a fraction of the icon size. */
#define GLOWRADIUS(size) (max((size) / 12, 1))

static float
clampf(float x)
{
	if (x < 0.0f)
		return 0.0f;
	if (x > 1.0f)
		return 1.0f;
	return x;
}

static unsigned char
bytef(float x)
{
	return (unsigned char)(clampf(x) * 255.0f + 0.5f);
}

/*
 * Blur a size x size grid of floating point values by averaging each
 * value with its neighbours within `radius` pixels; done three times so
 * that the result approximates a Gaussian blur.
 */
static void
blur(float *grid, float *tmp, int size, int radius)
{
	int width = 2 * radius + 1;
	int x, y, i, from, to;
	float sum;

	for (i = 0; i < 3; i++) {
		for (y = 0; y < size; y++) {
			for (x = 0; x < size; x++) {
				from = max(x - radius, 0);
				to = min(x + radius, size - 1);
				sum = 0.0f;
				for (; from <= to; from++)
					sum += grid[y * size + from];
				tmp[y * size + x] = sum / (float)width;
			}
		}
		for (x = 0; x < size; x++) {
			for (y = 0; y < size; y++) {
				from = max(y - radius, 0);
				to = min(y + radius, size - 1);
				sum = 0.0f;
				for (; from <= to; from++)
					sum += tmp[from * size + x];
				grid[y * size + x] = sum / (float)width;
			}
		}
	}
}

static RsvgHandle *
openicon(const char *svg, int size)
{
	GError *error = NULL;
	RsvgHandle *handle;

	handle = rsvg_handle_new_from_data(
		(const guint8 *)svg,
		strlen(svg),
		&error
	);
	if (handle == NULL) {
		warnx("could not parse icon (%d pixels): %s", size,
		      error != NULL ? error->message : "unknown error");
		if (error != NULL)
			g_error_free(error);
	}
	return handle;
}

static int
sizewithin(RsvgHandle *handle, double *size)
{
	double width, height;

	width = height = DEFAULTSIZE;
	if (rsvg_handle_get_intrinsic_size_in_pixels(handle, &width, &height)) {
		if (width > 0.0 && height > 0.0) {
			*size = max(width, height);
			return 1;
		}
	}
	*size = DEFAULTSIZE;
	return 0;
}

static int
drawicon(RsvgHandle *handle, unsigned char *argb, int size, double natural)
{
	cairo_surface_t *surface = NULL;
	cairo_t *cr = NULL;
	GError *error = NULL;
	const unsigned char *data;
	double scale = (double)size / natural;
	int stride, y;
	int retval = -1;

	if ((surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, size, size)) == NULL)
		goto done;
	if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS)
		goto done;
	if ((cr = cairo_create(surface)) == NULL)
		goto done;
	cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
	cairo_scale(cr, scale, scale);
	cairo_translate(cr, ((double)size / scale) / 2.0 - natural / 2.0,
	                ((double)size / scale) / 2.0 - natural / 2.0);
	if (!rsvg_handle_render_document(handle, cr, &(RsvgRectangle){0, 0, natural, natural}, &error)) {
		warnx("could not render icon: %s",
		      error != NULL ? error->message : "unknown error");
		if (error != NULL)
			g_error_free(error);
		goto done;
	}
	cairo_surface_flush(surface);
	data = cairo_image_surface_get_data(surface);
	stride = cairo_image_surface_get_stride(surface);
	for (y = 0; y < size; y++) {
		memcpy(argb + (size_t)y * size * 4, data + (size_t)y * stride, (size_t)size * 4);
	}
	retval = 0;
done:
	if (cr != NULL)
		cairo_destroy(cr);
	if (surface != NULL)
		cairo_surface_destroy(surface);
	return retval;
}

int
rendericon(struct Image *img, const char *svg, int size, struct Tint tint, int glow)
{
	RsvgHandle *handle = NULL;
	float *halo = NULL, *tmp = NULL;
	unsigned char *argb = NULL, *alpha = NULL;
	double natural;
	int i, n, retval = -1;

	if (img == NULL || svg == NULL || size < 1)
		return -1;
	*img = (struct Image){ 0 };

	n = size * size;
	if ((argb = calloc(n, 4)) == NULL || (alpha = calloc(n, 1)) == NULL)
		goto done;
	if ((handle = openicon(svg, size)) == NULL)
		goto done;
	(void)sizewithin(handle, &natural);
	if (drawicon(handle, argb, size, natural) == -1)
		goto done;

	/*
	 * The icons are drawn in a single colour, so tinting them is only a
	 * matter of multiplying each component of the (premultiplied) pixel
	 * by the corresponding component of the colour.
	 */
	for (i = 0; i < n; i++) {
		unsigned char *p = argb + (size_t)i * 4;
		alpha[i] = p[3];
		p[0] = (unsigned char)((p[0] * tint.blue + 127) / 255);
		p[1] = (unsigned char)((p[1] * tint.green + 127) / 255);
		p[2] = (unsigned char)((p[2] * tint.red + 127) / 255);
	}

	if (glow) {
		if ((halo = malloc(n * sizeof(*halo))) == NULL ||
		    (tmp = malloc(n * sizeof(*tmp))) == NULL)
			goto done;
		for (i = 0; i < n; i++)
			halo[i] = alpha[i] / 255.0f;
		blur(halo, tmp, size, GLOWRADIUS(size));
		for (i = 0; i < n; i++) {
			unsigned char *p = argb + (size_t)i * 4;
			float a = alpha[i] / 255.0f;
			float g = halo[i] * GLOW * (1.0f - a);
			p[0] = bytef(p[0] / 255.0f + tint.blue / 255.0f * g);
			p[1] = bytef(p[1] / 255.0f + tint.green / 255.0f * g);
			p[2] = bytef(p[2] / 255.0f + tint.red / 255.0f * g);
			p[3] = bytef(a + g);
		}
	}

	img->argb = argb;
	img->alpha = alpha;
	img->size = size;
	argb = NULL;
	alpha = NULL;
	retval = 0;
done:
	free(argb);
	free(alpha);
	free(halo);
	free(tmp);
	if (handle != NULL)
		g_object_unref(handle);
	return retval;
}

void
freeimage(struct Image *img)
{
	if (img == NULL)
		return;
	free(img->argb);
	free(img->alpha);
	*img = (struct Image){ 0 };
}

unsigned long *
imagetowinicon(struct Image *img)
{
	unsigned long *data;
	size_t size;
	int i, n;

	if (img == NULL || img->argb == NULL)
		return NULL;
	n = img->size * img->size;
	size = (size_t)n * sizeof(*data);
	if ((data = malloc(size)) == NULL)
		return NULL;
	for (i = 0; i < n; i++) {
		unsigned char *p = img->argb + (size_t)i * 4;
		unsigned long a = p[3];
		/*
		 * The _NET_WM_ICON format is not premultiplied, so undo the
		 * premultiplication done by cairo.
		 */
		data[i] = (a << 24)
		        | (a ? (unsigned long)p[2] * 255 / a : 0) << 16
		        | (a ? (unsigned long)p[1] * 255 / a : 0) << 8
		        | (a ? (unsigned long)p[0] * 255 / a : 0);
	}
	freeimage(img);
	return data;
}
