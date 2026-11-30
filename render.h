/*
 * Rendering of the (vector) icon set into X11-ready bitmaps.
 *
 * Icons are shipped as SVG documents, which are rasterised at the size
 * requested by the widget; this is what makes the interface independent
 * of the display resolution.  Because the icons are monochromatic, they
 * are also tinted at this point, and given a soft halo, which makes them
 * look like fluorescent outlines over a dark background.
 */

/* Colour to tint an icon with; components are 8-bit, non-premultiplied. */
struct Tint {
	unsigned char red, green, blue;
};

struct Image {
	unsigned char *argb; /* premultiplied BGRA8888, size x size */
	unsigned char *alpha; /* coverage of the icon, before the halo */
	int size;
};

/*
 * Rasterise the SVG document `svg` into a size x size image, tinted with
 * `tint`.  If `glow` is not zero, a blurred halo of the same colour is
 * added below the icon.  Returns 0 on success.
 */
int rendericon(
	struct Image *img,
	const char   *svg,
	int           size,
	struct Tint   tint,
	int           glow
);

/* Release the memory of an image created by rendericon(). */
void freeimage(struct Image *img);

/*
 * Convert an image to the format of the _NET_WM_ICON window property:
 * an array of size*size 32-bit pixels, each 0x00RRGGBB with the alpha
 * component in the most significant byte, not premultiplied.  The
 * returned array (and hence `img` itself, whose pixel data is consumed)
 * must be freed by the caller with free(3).
 */
unsigned long *imagetowinicon(struct Image *img);
