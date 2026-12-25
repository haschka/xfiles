# Copyright 2026 Thomas Haschka
# Distributed under the terms of the MIT License

EAPI=8

# Live ebuild: builds the default branch of the GitHub repository.  The
# checkout carries no generated configure, so autotools regenerates it
# (the autotools eclass pulls autoconf/automake in by itself, as git-r3
# pulls dev-vcs/git).
EGIT_REPO_URI="https://github.com/haschka/xfiles.git"

# configure.ac has no LT_INIT, so eautoreconf never runs libtoolize.
WANT_LIBTOOL=none

inherit autotools git-r3 optfeature

DESCRIPTION="Spatial X11 file manager with neon icons, emacs keys and M-x"
HOMEPAGE="https://github.com/haschka/xfiles"

LICENSE="MIT"
SLOT="0"
# live ebuild, deliberately without KEYWORDS
IUSE="+ffmpeg +heif +pdf"

# configure.ac checks every one of these through pkg-config, without version
# floors.  The thumbnail backends are optional and map onto its --with-X
# switches; poppler-glib is built by app-text/poppler with USE=cairo.  cairo
# only rasterises the SVG icons into image surfaces, so it needs no X backend.
RDEPEND="
	dev-libs/fribidi
	dev-libs/glib:2
	gnome-base/librsvg:2=
	media-libs/fontconfig
	media-libs/harfbuzz:=
	media-libs/imlib2
	x11-libs/cairo
	x11-libs/libX11
	x11-libs/libXcursor
	x11-libs/libXext
	x11-libs/libXft
	x11-libs/libXrender
	ffmpeg? ( media-video/ffmpeg:= )
	heif? ( media-libs/libheif:= )
	pdf? ( app-text/poppler:=[cairo] )
"
# The libraries are needed at run time as well, hence RDEPEND.
DEPEND="${RDEPEND}"
BDEPEND="virtual/pkgconfig"

src_prepare() {
	default
	eautoreconf
}

src_configure() {
	# --with-X makes a backend mandatory, so a missing library is an error
	# at configure time rather than a silently missing kind of thumbnail.
	econf \
		$(use_with ffmpeg) \
		$(use_with heif) \
		$(use_with pdf poppler)
}

src_install() {
	# make install puts the binary, xfiles(1), README.md, TODO and
	# examples/Xresources into the prefix and $(docdir).
	emake DESTDIR="${D}" install
	dodoc LICENSE
}

pkg_postinst() {
	elog "The resources of xfiles are read from ~/.config/xfiles/Xresources and"
	elog "from the X resource database (XFiles.*).  A worked example is at"
	elog "${EPREFIX}/usr/share/doc/${PF}/examples/Xresources."
	elog ""
	elog "Other programs are looked for in PATH when they are wanted: \$OPENER"
	elog "(xdg-open by default) for a file, \$TERMINAL (x-terminal-emulator by"
	elog "default) for C-c t, and \$VISUAL or \$EDITOR for C-c e."

	optfeature "opening files with the default opener (xdg-open)" x11-misc/xdg-utils
	optfeature "the interface font, DejaVu Sans Mono, shared with nebu, pinsel and veda" \
		media-fonts/dejavu
}
