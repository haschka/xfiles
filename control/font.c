#include <err.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <X11/Xlib.h>
#include <X11/Xft/Xft.h>
#include <X11/extensions/Xrender.h>
#include <fontconfig/fontconfig.h>

#include <fribidi.h>
#include <hb.h>
#include <hb-ft.h>

#include <control/font.h>

struct VArray {
	XftFont        **fonts;
	size_t          capacity;
	size_t          nmemb;
};

struct CtrlFontSet {
	Display        *display;
	int             screen;
	Visual         *visual;
	Colormap        colormap;
	struct VArray  *xft_fontset;
	hb_font_t     **hbfonts;    /* the fonts above, as shaping wants them */
	size_t          nhbfonts;
	XFontSet        xlfd_fontset;
	XFontStruct    *xlfd_font;
};

#define MAXGLYPHS 1024
#define BETWEEN(x, a, b)    ((a) <= (x) && (x) <= (b))

/* Number of points in an inch; the size of a font in points is scaled to
 * pixels by multiplying it with the resolution and dividing by this. */
#define DPI_BASE 72.0

/*
 * The font a name stands for.  Once a font is open, the Xft library owns the
 * pattern it was opened from and destroys it when the font is closed, so the
 * pattern is not kept around here.
 */
static XftFont *
openxftfont(Display *display, const char *fontname, double fontsize, double dpi)
{
	FcPattern *pattern = NULL;
	FcPattern *match = NULL;
	FcResult result;
	XftFont *font = NULL;

	if ((pattern = FcNameParse((FcChar8 *)fontname)) == NULL)
		goto error;
	if (fontsize > 0.0) {
		/*
		 * A size in points is scaled into pixels by the Xft library,
		 * which takes the number of dots per inch from the resource
		 * database.  Ask for an explicit number of pixels instead when
		 * the caller knows better, so that the size of the font does not
		 * depend on what the rest of the desktop is configured to.
		 */
		if (dpi > 0.0)
			(void)FcPatternAddDouble(
				pattern, FC_PIXEL_SIZE, fontsize * dpi / DPI_BASE
			);
		else
			(void)FcPatternAddDouble(pattern, FC_SIZE, fontsize);
	}
	FcDefaultSubstitute(pattern);
	if ((match = FcFontMatch(NULL, pattern, &result)) == NULL)
		goto error;
	FcPatternDestroy(pattern);
	pattern = NULL;
	if ((font = XftFontOpenPattern(display, match)) == NULL)
		goto error;
	return font;
error:
	warnx("%s: could not open font", fontname);
	if (pattern != NULL)
		FcPatternDestroy(pattern);
	if (match != NULL)
		FcPatternDestroy(match);
	return NULL;
}

static int
addxftfont(struct VArray *fontset, XftFont *font)
{
	XftFont **fonts;

	if (fontset->nmemb >= fontset->capacity) {
		if (fontset->capacity == 0)
			fontset->capacity = 1;
		else
			fontset->capacity += 2;
		fonts = realloc(fontset->fonts, fontset->capacity * sizeof(*fonts));
		if (fonts == NULL)
			return -1;
		fontset->fonts = fonts;
	}
	fontset->fonts[fontset->nmemb++] = font;
	return 0;
}

static struct VArray *
openxftfontset(Display *display, const char *fontspec, double fontsize, double dpi)
{
	struct VArray *fontset = NULL;
	XftFont *font = NULL;
	char *t, *last;
	char *s = NULL;

	if ((fontset = malloc(sizeof(*fontset))) == NULL)
		goto error;
	*fontset = (struct VArray){
		.fonts = NULL,
		.capacity = 0,
		.nmemb = 0,
	};
	if ((s = strdup(fontspec)) == NULL)
		goto error;
	if (fontspec[0] == '\0') {
		fontset->capacity = 1;
		fontset->nmemb = 1;
		fontset->fonts = malloc(sizeof(*fontset->fonts));
		if (fontset->fonts == NULL)
			goto error;
		fontset->fonts[0] = openxftfont(display, "", fontsize, dpi);
		if (fontset->fonts[0] == NULL)
			goto error;
		goto done;
	}
	for (t = strtok_r(s, ",", &last);
	     t != NULL;
	     t = strtok_r(NULL, ",", &last)) {
		font = openxftfont(display, t, fontsize, dpi);
		if (font == NULL)
			continue;
		if (addxftfont(fontset, font) == -1)
			goto error;
		font = NULL;
	}
	if (fontset->nmemb == 0)
		goto error;
done:
	free(s);
	return fontset;
error:
	free(s);
	if (font != NULL)
		XftFontClose(display, font);
	if (fontset != NULL)
		free(fontset->fonts);
	free(fontset);
	return NULL;
}

static XFontSet
openxfontset(Display *display, const char *fontspec, int dowarn)
{
	XFontSet fontset;
	char **mc = NULL;
	int nmc;

	fontset = XCreateFontSet(display, fontspec, &mc, &nmc, NULL);
	XFreeStringList(mc);
	if (fontset == NULL)
		goto error;
	return fontset;
error:
	if (dowarn)
		warnx("%s: could not open fonts", fontspec);
	return NULL;
}

static XFontStruct *
openxfont(Display *display, const char *fontspec, int dowarn)
{
	XFontStruct *font;

	font = XLoadQueryFont(display, fontspec);
	if (font == NULL)
		goto error;
	return font;
error:
	if (dowarn)
		warnx("%s: could not open font", fontspec);
	return NULL;
}

static FcChar32
getnextutf8char(const char *s, const char **next_ret)
{
	static const unsigned char utfbyte[] = {0x80, 0x00, 0xC0, 0xE0, 0xF0};
	static const unsigned char utfmask[] = {0xC0, 0x80, 0xE0, 0xF0, 0xF8};
	static const FcChar32 utfmin[] = {0, 0x00,  0x80,  0x800,  0x10000};
	static const FcChar32 utfmax[] = {0, 0x7F, 0x7FF, 0xFFFF, 0x10FFFF};
	/* 0xFFFD is the replacement character, used to represent unknown characters */
	static const FcChar32 unknown = 0xFFFD;
	FcChar32 ucode;         /* FcChar32 type holds 32 bits */
	size_t usize = 0;       /* n' of bytes of the utf8 character */
	size_t i;

	*next_ret = s+1;

	/* get code of first byte of utf8 character */
	for (i = 0; i < sizeof utfmask; i++) {
		if (((unsigned char)*s & utfmask[i]) == utfbyte[i]) {
			usize = i;
			ucode = (unsigned char)*s & ~utfmask[i];
			break;
		}
	}

	/* if first byte is a continuation byte or is not allowed, return unknown */
	if (i == sizeof utfmask || usize == 0)
		return unknown;

	/* check the other usize-1 bytes */
	s++;
	for (i = 1; i < usize; i++) {
		*next_ret = s+1;
		/* if byte is nul or is not a continuation byte, return unknown */
		if (*s == '\0' || ((unsigned char)*s & utfmask[0]) != utfbyte[0])
			return unknown;
		/* 6 is the number of relevant bits in the continuation byte */
		ucode = (ucode << 6) | ((unsigned char)*s & ~utfmask[0]);
		s++;
	}

	/* check if ucode is invalid or in utf-16 surrogate halves */
	if (!BETWEEN(ucode, utfmin[usize], utfmax[usize])
	    || BETWEEN (ucode, 0xD800, 0xDFFF))
		return unknown;

	return ucode;
}

/*
 * A font for a glyph none of the fonts of the fontset has, opened among the
 * installed fonts and added to the fontset; the pattern the font is opened from
 * belongs to the Xft library from then on, as it does everywhere else.
 */
static XftFont *
opennewfont(CtrlFontSet *fontset, FcChar32 glyph)
{
	XftFont *font = fontset->xft_fontset->fonts[0];
#ifndef CTRLFNT_NO_SEARCH
	XftFont *newfont = NULL;
	FcCharSet *fccharset = NULL;
	FcPattern *fcpattern = NULL;
	FcPattern *match = NULL;
	XftResult result;

	if ((fccharset = FcCharSetCreate()) == NULL)
		goto done;
	if (!FcCharSetAddChar(fccharset, glyph))
		goto done;
	if ((fcpattern = FcPatternCreate()) == NULL)
		goto done;
	if (!FcPatternAddCharSet(fcpattern, FC_CHARSET, fccharset))
		goto done;
	if (!FcConfigSubstitute(NULL, fcpattern, FcMatchPattern))
		goto done;
	FcDefaultSubstitute(fcpattern);
	match = XftFontMatch(
		fontset->display,
		fontset->screen,
		fcpattern,
		&result
	);
	if (match == NULL)
		goto done;
	newfont = XftFontOpenPattern(fontset->display, match);
	if (newfont == NULL)
		goto done;
	/* The font owns the pattern from now on. */
	match = NULL;
	if (XftCharExists(fontset->display, newfont, glyph) == FcFalse)
		goto done;
	if (addxftfont(fontset->xft_fontset, newfont) == -1)
		goto done;
	font = newfont;
	newfont = NULL;
done:
	if (fccharset != NULL)
		FcCharSetDestroy(fccharset);
	if (fcpattern != NULL)
		FcPatternDestroy(fcpattern);
	if (match != NULL)
		FcPatternDestroy(match);
	if (newfont != NULL)
		XftFontClose(fontset->display, newfont);
#endif /* CTRLFNT_NO_SEARCH */
	(void)glyph;
	return font;
}

static XftFont *
getfontforglyph(CtrlFontSet *fontset, FcChar32 glyph)
{
	size_t i;

	for (i = 0; i < fontset->xft_fontset->nmemb; i++)
		if (XftCharExists(fontset->display,
		    fontset->xft_fontset->fonts[i],
		    glyph) == FcTrue)
			return fontset->xft_fontset->fonts[i];
	return opennewfont(fontset, glyph);
}

static size_t
getfontcoverage(CtrlFontSet *fontset, XftFont *font, FcChar32 *glyphs, size_t nglyphs)
{
	size_t i;

	for (i = 0; i < nglyphs; i++)
		if (!XftCharExists(fontset->display, font, glyphs[i]))
			return i;
	return i;
}

static int
utf8toxchar2b(XChar2b *glyphs, int maxglyphs, const char *text, int nbytes)
{
	int i, nglyphs;
	unsigned char c;
	/*
	 * see http://xopendisplay.hilltopia.ca/2009/Mar/Xlib-tutorial-part-8----a-different-way-to-reach-wide-characters.html
	 */

	for (i = nglyphs = 0; i < nbytes && nglyphs < maxglyphs; i++) {
		c = text[i];
		if (c < 128) {
			glyphs[nglyphs].byte1 = 0;
			glyphs[nglyphs].byte2 = c;
			nglyphs++;
			continue;
		} else if (c < 0xC0) {
			/* we're inside a character we don't know */
			continue;
		} else switch (c & 0xF0) {
		case 0xC0: case 0xD0:
			if (nbytes < i + 1)
				return nglyphs;
			i++;
			glyphs[nglyphs].byte1 = (c & 0x1C) >> 2;
			glyphs[nglyphs].byte2 = ((c & 0x03) << 6) + (text[i] & 0x3F);
			nglyphs++;
			break;
		case 0xE0:
			if (nbytes < i + 2)
				return nglyphs;
			i++;
			glyphs[nglyphs].byte1 = ((c & 0x0F) << 4) + ((text[i] & 0x3C) >> 2);
			c = text[i];
			i++;
			glyphs[nglyphs].byte2 = ((c & 0x03) << 6) + (text[i] & 0x3F);
			nglyphs++;
			break;
		case 0xFF:
			continue;
		}
	}
	return nglyphs;
}

/*
 * The order the characters of a name are kept in is not the order they are
 * drawn in: an Arabic name is written from right to left, and its letters take
 * the shape of the letters they touch.  We therefore ask the Bidirectional
 * Algorithm library for the level of every character, which says in which
 * direction it is written and how deeply it is nested in the other direction;
 * we group the characters sharing a level and a font into a run; we have every
 * run shaped into glyphs by the shaping library; and we lay the runs out in
 * the visual order the Bidirectional Algorithm gives them.
 */
struct Run {
	FriBidiStrIndex  start;     /* index of the first character of the run */
	FriBidiStrIndex  nchars;    /* number of characters of the run */
	size_t           font;      /* index of the font drawing the run */
	FriBidiLevel     level;     /* an odd level is written right to left */
	FriBidiStrIndex  order;     /* where the run lands in the line */
	hb_buffer_t     *buf;       /* the run, shaped into glyphs */
};

struct Line {
	FcChar32        *codepoints;    /* the string, an element per character */
	FriBidiLevel    *levels;        /* the level of every character */
	struct Run      *runs;          /* in the order they are drawn in */
	FriBidiStrIndex  nchars;
	size_t           nruns;
};

static void
freeline(struct Line *line)
{
	size_t i;

	if (line->runs != NULL)
		for (i = 0; i < line->nruns; i++)
			if (line->runs[i].buf != NULL)
				hb_buffer_destroy(line->runs[i].buf);
	free(line->runs);
	free(line->levels);
	free(line->codepoints);
	line->runs = NULL;
	line->levels = NULL;
	line->codepoints = NULL;
	line->nruns = 0;
	line->nchars = 0;
}

/*
 * The index, in the fontset, of the font that has a glyph for a character;
 * getfontforglyph opens one found among the installed fonts when the fontset
 * has none, which is how the interface falls back from a font to another.
 */
static size_t
getfontindex(CtrlFontSet *fontset, FcChar32 codepoint)
{
	XftFont *font = getfontforglyph(fontset, codepoint);
	size_t i;

	for (i = 0; i < fontset->xft_fontset->nmemb; i++)
		if (fontset->xft_fontset->fonts[i] == font)
			return i;
	return 0;
}

/*
 * The font of the fontset as the shaping library wants it.  The Xft library
 * keeps the face of a font open only while it draws with it, so the face is
 * locked here for as long as a conversion needs it, which outlives the
 * conversion itself.
 */
static hb_font_t *
gethbfont(CtrlFontSet *fontset, size_t index)
{
	hb_font_t **fonts;
	XftFont *font;
	FT_Face face;
	size_t i, n = fontset->xft_fontset->nmemb;

	if (fontset->hbfonts == NULL || fontset->nhbfonts < n) {
		if ((fonts = realloc(fontset->hbfonts, n * sizeof(*fonts))) == NULL)
			return NULL;
		for (i = fontset->nhbfonts; i < n; i++)
			fonts[i] = NULL;
		fontset->hbfonts = fonts;
		fontset->nhbfonts = n;
	}
	if (fontset->hbfonts[index] == NULL) {
		font = fontset->xft_fontset->fonts[index];
		if ((face = XftLockFace(font)) != NULL)
			fontset->hbfonts[index] = hb_ft_font_create_referenced(face);
		XftUnlockFace(font);
	}
	return fontset->hbfonts[index];
}

/*
 * The runs a string is drawn in, with the level of every one of its characters
 * and the order the runs are drawn in.
 */
static int
bidiline(CtrlFontSet *fontset, struct Line *line, const char *text, int nbytes)
{
	FriBidiCharType *types = NULL;
	FriBidiBracketType *brackets = NULL;
	FriBidiStrIndex *visual = NULL;
	FriBidiStrIndex *runof = NULL;
	FriBidiParType base = FRIBIDI_PAR_ON;
	FriBidiStrIndex i, nchars;
	const char *end;
	struct Run *run;
	struct Run moved;
	size_t n, nruns = 0;
	int ret = -1;

	line->codepoints = NULL;
	line->levels = NULL;
	line->runs = NULL;
	line->nchars = 0;
	line->nruns = 0;
	if (nbytes <= 0)
		return 0;
	/* a character takes at least one byte, so this is room enough */
	if ((line->codepoints = malloc((nbytes + 1) * sizeof(*line->codepoints))) == NULL)
		goto done;
	nchars = 0;
	for (end = text; end < text + nbytes; nchars++)
		line->codepoints[nchars] = getnextutf8char(end, &end);
	line->nchars = nchars;
	if ((types = malloc(nchars * sizeof(*types))) == NULL)
		goto done;
	if ((brackets = malloc(nchars * sizeof(*brackets))) == NULL)
		goto done;
	if ((line->levels = malloc(nchars * sizeof(*line->levels))) == NULL)
		goto done;
	if ((visual = malloc(nchars * sizeof(*visual))) == NULL)
		goto done;
	if ((runof = malloc(nchars * sizeof(*runof))) == NULL)
		goto done;
	if ((line->runs = malloc(nchars * sizeof(*line->runs))) == NULL)
		goto done;
	fribidi_get_bidi_types(
		(const FriBidiChar *) line->codepoints,
		nchars,
		types
	);
	fribidi_get_bracket_types(
		(const FriBidiChar *) line->codepoints,
		nchars,
		types,
		brackets
	);
	if (fribidi_get_par_embedding_levels_ex(
	    types, brackets, nchars, &base, line->levels) == 0)
		goto done;
	for (i = 0; i < nchars; i++)
		visual[i] = i;
	if (fribidi_reorder_line(
	    FRIBIDI_FLAGS_DEFAULT, types, nchars, 0, base,
	    line->levels, NULL, visual) == 0)
		goto done;
	/*
	 * A run is broken where the direction of the writing changes and where
	 * another font must be written with; a mark is drawn over the character
	 * before it, and stays with it whatever font carries it.
	 */
	for (i = 0; i < nchars; i++) {
		if (nruns > 0) {
			run = &line->runs[nruns - 1];
			if (line->levels[i] == run->level
			    && (types[i] == FRIBIDI_TYPE_NSM
			        || getfontindex(fontset, line->codepoints[i])
			           == run->font)) {
				run->nchars++;
				runof[i] = nruns - 1;
				continue;
			}
		}
		line->runs[nruns] = (struct Run){
			.start = i,
			.nchars = 1,
			.font = getfontindex(fontset, line->codepoints[i]),
			.level = line->levels[i],
			.order = visual[i],
			.buf = NULL,
		};
		runof[i] = nruns;
		nruns++;
	}
	line->nruns = nruns;
	/* the place of a run is that of the first of its characters drawn */
	for (i = 0; i < nchars; i++) {
		run = &line->runs[runof[i]];
		if (visual[i] < run->order)
			run->order = visual[i];
	}
	/* they were grouped in the order of the string, not of the line */
	for (n = 1; n < nruns; n++) {
		moved = line->runs[n];
		for (i = n; i > 0 && line->runs[i - 1].order > moved.order; i--)
			line->runs[i] = line->runs[i - 1];
		line->runs[i] = moved;
	}
	ret = 0;
done:
	free(runof);
	free(visual);
	free(brackets);
	free(types);
	if (ret != 0)
		freeline(line);
	return ret;
}

/*
 * Every run of the line, shaped: the glyphs of a run and how far apart they
 * are, as the writing of the language they are in is written.
 */
static int
shapeline(CtrlFontSet *fontset, struct Line *line)
{
	hb_font_t *hbfont;
	hb_buffer_t *buf;
	size_t i;

	for (i = 0; i < line->nruns; i++) {
		struct Run *run = &line->runs[i];

		if ((hbfont = gethbfont(fontset, run->font)) == NULL)
			goto error;
		if ((buf = hb_buffer_create()) == NULL)
			goto error;
		hb_buffer_add_codepoints(
			buf,
			(const hb_codepoint_t *) line->codepoints,
			line->nchars,
			run->start,
			run->nchars
			);
		/* of which script the run is, its first letters tell */
		hb_buffer_guess_segment_properties(buf);
		/* which way the run runs is not the scripts saying but the Algorithm */
		hb_buffer_set_direction(
			buf,
			FRIBIDI_LEVEL_IS_RTL(run->level)
			? HB_DIRECTION_RTL : HB_DIRECTION_LTR
			);
		hb_shape(hbfont, buf, NULL, 0);
		if (hb_buffer_get_length(buf) == 0) {
			hb_buffer_destroy(buf);
			goto error;
		}
		run->buf = buf;
	}
	return 0;
error:
	for (i = 0; i < line->nruns; i++) {
		if (line->runs[i].buf != NULL)
			hb_buffer_destroy(line->runs[i].buf);
		line->runs[i].buf = NULL;
	}
	return -1;
}

/*
 * Whether the glyphs go apart exactly as the font says they do, which the
 * Render extension does of itself; when they do, a run is drawn with a single
 * request rather than with one per glyph.
 */
static int
naturalrun(hb_font_t *hbfont, const hb_glyph_info_t *info,
           const hb_glyph_position_t *pos, unsigned int nglyphs)
{
	unsigned int i;

	for (i = 0; i < nglyphs; i++)
		if (pos[i].x_offset != 0 || pos[i].y_offset != 0
		    || pos[i].y_advance != 0
		    || pos[i].x_advance != hb_font_get_glyph_h_advance(
			   hbfont, info[i].codepoint))
			return 0;
	return 1;
}

/*
 * Lay the runs of a line out, drawing them when told to, and tell how wide the
 * line came out.  The shaping library hands the glyphs of a run over in the
 * order they are seen in, however the run itself runs, so the runs follow one
 * another from the left of the rectangle to its right.
 */
static int
drawline(CtrlFontSet *fontset, struct Line *line, Picture picture,
         Picture src, XRectangle rect, int draw)
{
	FT_UInt glyphs[MAXGLYPHS];
	hb_font_t *hbfont;
	const hb_glyph_info_t *info;
	const hb_glyph_position_t *pos;
	XftFont *font;
	unsigned int nglyphs, i;
	size_t r;
	int acc, accy, runwidth, y, width = 0;

	for (r = 0; r < line->nruns; r++) {
		struct Run *run = &line->runs[r];

		if ((hbfont = gethbfont(fontset, run->font)) == NULL)
			continue;
		font = fontset->xft_fontset->fonts[run->font];
		info = hb_buffer_get_glyph_infos(run->buf, &nglyphs);
		pos = hb_buffer_get_glyph_positions(run->buf, NULL);
		if (info == NULL || pos == NULL || nglyphs == 0)
			continue;
		runwidth = 0;
		for (i = 0; i < nglyphs; i++)
			runwidth += pos[i].x_advance;
		if (draw) {
			y = rect.y + rect.height / 2
			    + font->ascent / 2 - font->descent / 2;
			if (naturalrun(hbfont, info, pos, nglyphs)
			    && nglyphs <= MAXGLYPHS) {
				for (i = 0; i < nglyphs; i++)
					glyphs[i] = info[i].codepoint;
				XftGlyphRender(
					fontset->display,
					PictOpOver,
					src,
					font,
					picture,
					0, 0,
					rect.x + width,
					y,
					glyphs,
					nglyphs
				);
			} else {
				/* the pen of the run, in the sixtyfourth parts of
				 * a pixel, which is what the shaping library counts in */
				acc = 0;
				accy = 0;
				for (i = 0; i < nglyphs; i++) {
					XftGlyphRender(
						fontset->display,
						PictOpOver,
						src,
						font,
						picture,
						0, 0,
						rect.x + width + (acc + pos[i].x_offset) / 64,
						y - (accy + pos[i].y_offset) / 64,
						&info[i].codepoint,
						1
					);
					acc += pos[i].x_advance;
					accy += pos[i].y_advance;
				}
			}
		}
		width += runwidth / 64;
	}
	return width;
}

static int
drawxftplain(CtrlFontSet *fontset, Picture picture, Picture src,
             XRectangle rect, const char *text, int nbytes)
{
	FT_UInt glyphs[MAXGLYPHS];
	XftFont *font;
	XGlyphInfo extents;
	const char *end = text;
	size_t nglyphs = 0;
	size_t nwritten = 0;
	size_t n = 0;
	int x = rect.x;
	int w = 0;

	if (nbytes == 0)
		return 0;
	while (end < text + nbytes && end < text + MAXGLYPHS)
		glyphs[nglyphs++] = getnextutf8char(end, &end);
	while (nwritten < nglyphs) {
		font = getfontforglyph(fontset, glyphs[nwritten]);
		n = 1 + getfontcoverage(
			fontset,
			font,
			glyphs + nwritten + 1,
			nglyphs - nwritten - 1
		);
		XftTextRender32(
			fontset->display,
			PictOpOver,
			src,
			font,
			picture,
			0, 0,
			x + w,
			rect.y + rect.height / 2
			       + font->ascent / 2
			       - font->descent / 2,

			glyphs + nwritten,
			n
		);
		XftTextExtents32(
			fontset->display,
			font,
			glyphs + nwritten,
			n,
			&extents
		);
		w += extents.width;
		nwritten += n;
	}
	return w;
}

static int
drawxmbstring(CtrlFontSet *fontset, Pixmap pix, GC gc, XRectangle rect,
              const char *text, int nbytes)
{
	XRectangle box, dummy;
	XmbTextExtents(fontset->xlfd_fontset, text, nbytes, &dummy, &box);
	XmbDrawString(
		fontset->display,
		pix,
		fontset->xlfd_fontset,
		gc,
		- box.x,
		rect.height / 2 - box.height / 2 - box.y,
		text,
		nbytes
	);
	return box.width;
}

static int
drawxstring(CtrlFontSet *fontset, Pixmap pix, GC gc, XRectangle rect,
            const char *text, int nbytes)
{
	XChar2b glyphs[MAXGLYPHS];
	int nglyphs;

	nglyphs = utf8toxchar2b(glyphs, MAXGLYPHS, text, nbytes);
	XSetFont(fontset->display, gc, fontset->xlfd_font->fid);
	XDrawString16(
		fontset->display,
		pix,
		gc,
		0,
		rect.height / 2
		+ fontset->xlfd_font->ascent / 2
		- fontset->xlfd_font->descent / 2,
		glyphs,
		nglyphs
	);
	return XTextWidth16(fontset->xlfd_font, glyphs, nglyphs);
}

static int
drawx(CtrlFontSet *fontset, Picture picture, Picture src,
      XRectangle rect, const char *text, int nbytes)
{
	Pixmap pix = None;
	Picture mask = None;
	GC gc = NULL;
	int retval;

	pix = XCreatePixmap(
		fontset->display,
		RootWindow(fontset->display, fontset->screen),
		rect.width,
		rect.height,
		1
	);
	if (pix == None)
		goto error;
	gc = XCreateGC(fontset->display, pix, 0, NULL);
	if (gc == NULL)
		goto error;
	mask = XRenderCreatePicture(
		fontset->display,
		pix,
		XRenderFindStandardFormat(
			fontset->display,
			PictStandardA1
		),
		0, NULL
	);
	if (mask == None)
		goto error;
	XSetForeground(fontset->display, gc, 0);
	XFillRectangle(
		fontset->display,
		pix,
		gc,
		0, 0,
		rect.width,
		rect.height
	);
	XSetForeground(fontset->display, gc, 1);
	if (fontset->xlfd_font != NULL)
		retval = drawxstring(fontset, pix, gc, rect, text, nbytes);
	else if (fontset->xlfd_fontset != NULL)
		retval = drawxmbstring(fontset, pix, gc, rect, text, nbytes);
	else
		goto error;
	XRenderComposite(
		fontset->display,
		PictOpOver,
		src,
		mask,
		picture,
		0, 0,
		0, 0,
		rect.x, rect.y,
		rect.width, rect.height
	);
	XFreeGC(fontset->display, gc);
	XFreePixmap(fontset->display, pix);
	XRenderFreePicture(fontset->display, mask);
	return retval;
error:
	if (gc != NULL)
		XFreeGC(fontset->display, gc);
	if (pix != None)
		XFreePixmap(fontset->display, pix);
	if (mask != None)
		XRenderFreePicture(fontset->display, mask);
	return -1;
}

static int
widthxftplain(CtrlFontSet *fontset, const char *text, int nbytes)
{
	FT_UInt glyphs[MAXGLYPHS];
	XftFont *font;
	XGlyphInfo extents;
	const char *end = text;
	size_t nglyphs = 0;
	size_t nwritten = 0;
	size_t n = 0;
	int width = 0;

	if (nbytes == 0)
		return 0;
	while (end < text + nbytes && end < text + MAXGLYPHS)
		glyphs[nglyphs++] = getnextutf8char(end, &end);
	while (nwritten < nglyphs) {
		font = getfontforglyph(fontset, glyphs[nwritten]);
		n = 1 + getfontcoverage(
			fontset,
			font,
			glyphs + nwritten + 1,
			nglyphs - nwritten - 1
		);
		XftTextExtents32(
			fontset->display,
			font,
			glyphs + nwritten,
			n,
			&extents
		);
		nwritten += n;
		width += extents.xOff;
	}
	return width;
}

/*
 * The width of a string, or the string drawn: the string is first run through
 * the Bidirectional Algorithm and shaped as the language it is written in
 * wants; a string that cannot be, for whatever reason, is written the plain
 * way it always was.
 */
static int
drawxftstring(CtrlFontSet *fontset, Picture picture, Picture src,
              XRectangle rect, const char *text, int nbytes)
{
	struct Line line = { NULL, NULL, NULL, 0, 0 };
	int width;

	if (nbytes == 0)
		return 0;
	if (bidiline(fontset, &line, text, nbytes) == 0
	    && shapeline(fontset, &line) == 0) {
		width = drawline(fontset, &line, picture, src, rect, 1);
		freeline(&line);
		return width;
	}
	freeline(&line);
	return drawxftplain(fontset, picture, src, rect, text, nbytes);
}

static int
widthxftstring(CtrlFontSet *fontset, const char *text, int nbytes)
{
	struct Line line = { NULL, NULL, NULL, 0, 0 };
	XRectangle rect = { 0, 0, 0, 0 };
	int width;

	if (nbytes == 0)
		return 0;
	if (bidiline(fontset, &line, text, nbytes) == 0
	    && shapeline(fontset, &line) == 0) {
		width = drawline(fontset, &line, None, None, rect, 0);
		freeline(&line);
		return width;
	}
	freeline(&line);
	return widthxftplain(fontset, text, nbytes);
}

static int
widthxmbstring(CtrlFontSet *fontset, const char *text, int nbytes)
{
	XRectangle box, dummy;

	XmbTextExtents(fontset->xlfd_fontset, text, nbytes, &dummy, &box);
	return box.width;
}

static int
widthxstring(CtrlFontSet *fontset, const char *text, int nbytes)
{
	XChar2b glyphs[MAXGLYPHS];
	int nglyphs;

	nglyphs = utf8toxchar2b(glyphs, MAXGLYPHS, text, nbytes);
	return XTextWidth16(fontset->xlfd_font, glyphs, nglyphs);
}

CtrlFontSet *
ctrlfnt_open(Display *display, int screen, Visual *visual, Colormap
             colormap, const char *fontspec, double fontsize, double dpi)
{
	CtrlFontSet *fontset = NULL;
	const char *str = fontspec;
	enum {
		XLFD_FONT,
		XLFD_FONTSET,
		XFT_FONTSET,
		GUESSTYPE,
	} fonttype = GUESSTYPE;
	int hascomma = strchr(fontspec, ',') != NULL;

	if ((fontset = malloc(sizeof(*fontset))) == NULL)
		goto error;
	*fontset = (CtrlFontSet){
		.display = display,
		.screen = screen,
		.visual = visual,
		.colormap = colormap,
		.xft_fontset = NULL,
		.hbfonts = NULL,
		.nhbfonts = 0,
		.xlfd_fontset = NULL,
		.xlfd_font = NULL,
	};
	if (strncasecmp(fontspec, "x:", 2) == 0) {
		str = fontspec + 2;
		fonttype = hascomma ? XLFD_FONTSET : XLFD_FONT;
	} else if (strncasecmp(fontspec, "x11:", 4) == 0) {
		str = fontspec + 4;
		fonttype = hascomma ? XLFD_FONTSET : XLFD_FONT;
	} else if (strncasecmp(fontspec, "xft:", 4) == 0) {
		str = fontspec + 4;
		fonttype = XFT_FONTSET;
	}
	switch (fonttype) {
	case XLFD_FONT:
		fontset->xlfd_font = openxfont(display, str, 1);
		break;
	case XLFD_FONTSET:
		fontset->xlfd_fontset = openxfontset(display, str, 1);
		break;
	case XFT_FONTSET:
		fontset->xft_fontset = openxftfontset(display, str, fontsize, dpi);
		break;
	case GUESSTYPE:
		if (hascomma)
			fontset->xlfd_fontset = openxfontset(display, str, 0);
		else
			fontset->xlfd_font = openxfont(display, str, 0);
		if (fontset->xlfd_font == NULL && fontset->xlfd_fontset == NULL)
			fontset->xft_fontset = openxftfontset(
				display, str, fontsize, dpi
			);
		break;
	}
	if (fontset->xft_fontset == NULL &&
	    fontset->xlfd_fontset == NULL &&
	    fontset->xlfd_font == NULL)
		goto error;
	return fontset;
error:
	free(fontset);
	return NULL;
}

int
ctrlfnt_draw(CtrlFontSet *fontset, Picture picture, Picture src,
             XRectangle rect, const char *text, int nbytes)
{
	if (fontset == NULL)
		return -1;
	if (fontset->xft_fontset != NULL)
		return drawxftstring(fontset, picture, src, rect, text, nbytes);
	if (fontset->xlfd_fontset != NULL)
		return drawx(fontset, picture, src, rect, text, nbytes);
	if (fontset->xlfd_font != NULL)
		return drawx(fontset, picture, src, rect, text, nbytes);
	return -1;
}

int
ctrlfnt_width(CtrlFontSet *fontset, const char *text, int nbytes)
{
	if (fontset == NULL)
		return 0;
	if (fontset->xft_fontset != NULL)
		return widthxftstring(fontset, text, nbytes);
	if (fontset->xlfd_fontset != NULL)
		return widthxmbstring(fontset, text, nbytes);
	if (fontset->xlfd_font != NULL)
		return widthxstring(fontset, text, nbytes);
	return 0;
}

int
ctrlfnt_height(CtrlFontSet *fontset)
{
	XFontSetExtents *extents;

	if (fontset == NULL)
		return 0;
	if (fontset->xft_fontset != NULL)
		return fontset->xft_fontset->fonts[0]->height;
	if (fontset->xlfd_font != NULL)
		return fontset->xlfd_font->ascent + fontset->xlfd_font->descent;
	if (fontset->xlfd_fontset != NULL) {
		extents = XExtentsOfFontSet(fontset->xlfd_fontset);
		/* return is owned by Xlib, do not free it */
		if (extents != NULL) {
			return extents->max_ink_extent.height;
		}
	}
	return 0;
}

void
ctrlfnt_free(CtrlFontSet *fontset)
{
	size_t i;

	if (fontset == NULL)
		return;
	if (fontset->xft_fontset != NULL) {
		/* Closing a font destroys the pattern it was opened from. */
		for (i = 0; i < fontset->xft_fontset->nmemb; i++)
			XftFontClose(fontset->display, fontset->xft_fontset->fonts[i]);
		free(fontset->xft_fontset->fonts);
		free(fontset->xft_fontset);
	}
	if (fontset->hbfonts != NULL) {
		for (i = 0; i < fontset->nhbfonts; i++)
			if (fontset->hbfonts[i] != NULL)
				hb_font_destroy(fontset->hbfonts[i]);
		free(fontset->hbfonts);
	}
	if (fontset->xlfd_fontset != NULL) {
		XFreeFontSet(fontset->display, fontset->xlfd_fontset);
	}
	if (fontset->xlfd_font != NULL) {
		XFreeFont(fontset->display, fontset->xlfd_font);
	}
	free(fontset);
}

/*
 * Fontconfig is started once and never finished.  Its state belongs to the
 * process as a whole and is shared by every library that reads a face: the Xft
 * library writing the names under the icons, and the cairo, pango, and poppler
 * drawing the icons and the thumbnails.  All of them are still holding pieces
 * of it while a window is being closed, and giving back memory they hold is
 * how closing a window came to report a corrupted heap.  A program on its way
 * out of the world has no heap left to corrupt, so nothing is given back.
 */
void
ctrlfnt_init(void)
{
	(void)FcInit();
}
