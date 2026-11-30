bin_PROGRAMS = xfiles

xfiles_SOURCES = \
	xfiles.c \
	widget.c widget.h \
	util.c util.h \
	icons.c icons.h \
	render.c render.h \
	thumb.c thumb.h \
	operations.c operations.h \
	control/dragndrop.c control/dragndrop.h \
	control/selection.c control/selection.h \
	control/font.c control/font.h \
	control/menu.c control/menu.h \
	control/prompt.c control/prompt.h

nodist_xfiles_SOURCES = $(SVGDATA)

xfiles_CPPFLAGS = \
	-D_POSIX_C_SOURCE=200809L -D_BSD_SOURCE -D_GNU_SOURCE -D_DEFAULT_SOURCE \
	-I$(builddir) -I$(srcdir) \
	$(X11_CFLAGS) $(GFX_CFLAGS) \
	$(HEIF_CFLAGS) $(POPPLER_CFLAGS) $(FFMPEG_CFLAGS)

xfiles_CFLAGS = -std=c99 -pedantic

xfiles_LDADD = \
	$(X11_LIBS) $(GFX_LIBS) \
	$(HEIF_LIBS) $(POPPLER_LIBS) $(FFMPEG_LIBS)

# Scalable icons; they are rasterised at runtime and embedded into the
# program as C string literals (see icons/svgdata.h below).
ICONS = \
	icons/file-app.svg \
	icons/file-atom.svg \
	icons/file-calendar.svg \
	icons/file-cluster.svg \
	icons/file-contact.svg \
	icons/file-disk.svg \
	icons/file-dna.svg \
	icons/file-lock.svg \
	icons/file-map.svg \
	icons/file-model.svg \
	icons/file-molecule.svg \
	icons/file-notebook.svg \
	icons/file-plot.svg \
	icons/file-subtitle.svg \
	icons/file-torrent.svg \
	icons/file-vector.svg \
	icons/folder-science.svg \
	icons/file-archive.svg \
	icons/file-audio.svg \
	icons/file-binary.svg \
	icons/file-broken.svg \
	icons/file-checksum.svg \
	icons/file-code.svg \
	icons/file-config.svg \
	icons/file-core.svg \
	icons/file-data.svg \
	icons/file-database.svg \
	icons/file-env.svg \
	icons/file-font.svg \
	icons/file-formula.svg \
	icons/file-game.svg \
	icons/file-gear.svg \
	icons/file-header.svg \
	icons/file-image.svg \
	icons/file-info.svg \
	icons/file-key.svg \
	icons/file-mail.svg \
	icons/file-markup.svg \
	icons/file-object.svg \
	icons/file-patch.svg \
	icons/file-presentation.svg \
	icons/file-script.svg \
	icons/file-spreadsheet.svg \
	icons/file-temp.svg \
	icons/file-text.svg \
	icons/file-vcs.svg \
	icons/file-video.svg \
	icons/file.svg \
	icons/folder-apps.svg \
	icons/folder-book.svg \
	icons/folder-code.svg \
	icons/folder-db.svg \
	icons/folder-download.svg \
	icons/folder-game.svg \
	icons/folder-gear.svg \
	icons/folder-home.svg \
	icons/folder-image.svg \
	icons/folder-link.svg \
	icons/folder-mail.svg \
	icons/folder-meme.svg \
	icons/folder-mount.svg \
	icons/folder-music.svg \
	icons/folder-trash.svg \
	icons/folder-video.svg \
	icons/folder.svg \
	icons/up-dir.svg

# Embed the SVG icons into a header of C string literals, one per icon.
# The name of each literal is the file name of the icon in capitals, with
# dashes replaced by underscores (icons/file-app.svg becomes FILE_APP_SVG).
SVGDATA = icons/svgdata.h
BUILT_SOURCES = $(SVGDATA)
CLEANFILES = $(SVGDATA)

$(SVGDATA): $(ICONS) icons/mksvgdata.sh
	$(AM_V_GEN)$(MKDIR_P) icons && \
	out=`pwd`/$@ && \
	(cd $(srcdir) && $(SHELL) icons/mksvgdata.sh $(ICONS)) > $$out.tmp && \
	mv $$out.tmp $$out

dist_man_MANS = xfiles.1

dist_doc_DATA = README.md TODO
examplesdir = $(docdir)/examples
dist_examples_DATA = examples/Xresources

EXTRA_DIST = \
	autogen.sh LICENSE \
	$(ICONS) icons/mksvgdata.sh \
	demo.png springload.gif \
	control/ctrldnd.3 control/ctrlfnt.3 control/ctrlsel.3 \
	control/icccm.txt

# Unoptimised build with debugging symbols: make debug
debug:
	$(MAKE) $(AM_MAKEFLAGS) clean
	$(MAKE) $(AM_MAKEFLAGS) CFLAGS="-g -O0 -DDEBUG -Wall -Wextra -Wpedantic"

lint:
	-shellcheck $(srcdir)/icons/mksvgdata.sh
	-mandoc -T lint -W warning $(srcdir)/xfiles.1 \
		$(srcdir)/control/ctrldnd.3 $(srcdir)/control/ctrlfnt.3 \
		$(srcdir)/control/ctrlsel.3

.PHONY: debug lint
