AC_PREREQ([2.69])
AC_INIT([xfiles], [0.99], [https://github.com/haschka/xfiles/issues],
        [xfiles], [https://github.com/haschka/xfiles])
AC_CONFIG_SRCDIR([xfiles.c])
AC_CONFIG_AUX_DIR([build-aux])
AC_CONFIG_HEADERS([config.h])
AM_INIT_AUTOMAKE([1.13 foreign subdir-objects -Wall dist-xz no-dist-gzip])
AM_SILENT_RULES([yes])

AC_PROG_CC
AC_PROG_MKDIR_P
PKG_PROG_PKG_CONFIG

dnl --- mandatory libraries ------------------------------------------------
AC_SEARCH_LIBS([pthread_create], [pthread], [],
	[AC_MSG_ERROR([POSIX threads are required])])

PKG_CHECK_MODULES([X11], [x11 xext xcursor xrender xft fontconfig])
PKG_CHECK_MODULES([GFX], [cairo librsvg-2.0 glib-2.0 harfbuzz fribidi imlib2])

dnl --- optional thumbnail backends ----------------------------------------
dnl Each one is "auto" by default: used when found, skipped otherwise.
dnl --with-X makes it mandatory, --without-X turns it off.

AC_ARG_WITH([heif],
	[AS_HELP_STRING([--without-heif], [no HEIF/HEIC/AVIF thumbnails (libheif)])],
	[], [with_heif=auto])
have_heif=no
AS_IF([test "x$with_heif" != xno], [
	PKG_CHECK_MODULES([HEIF], [libheif], [have_heif=yes], [have_heif=no])
	AS_IF([test "x$have_heif" = xyes],
		[AC_DEFINE([HAVE_LIBHEIF], [1], [Define to draw HEIF/AVIF thumbnails])],
	      [test "x$with_heif" = xyes],
		[AC_MSG_ERROR([--with-heif given but libheif was not found])])
])

AC_ARG_WITH([poppler],
	[AS_HELP_STRING([--without-poppler], [no PDF thumbnails (poppler-glib)])],
	[], [with_poppler=auto])
have_poppler=no
AS_IF([test "x$with_poppler" != xno], [
	PKG_CHECK_MODULES([POPPLER], [poppler-glib], [have_poppler=yes], [have_poppler=no])
	AS_IF([test "x$have_poppler" = xyes],
		[AC_DEFINE([HAVE_POPPLER], [1], [Define to draw PDF thumbnails])],
	      [test "x$with_poppler" = xyes],
		[AC_MSG_ERROR([--with-poppler given but poppler-glib was not found])])
])

AC_ARG_WITH([ffmpeg],
	[AS_HELP_STRING([--without-ffmpeg], [no video thumbnails (FFmpeg libraries)])],
	[], [with_ffmpeg=auto])
have_ffmpeg=no
AS_IF([test "x$with_ffmpeg" != xno], [
	PKG_CHECK_MODULES([FFMPEG], [libavformat libavcodec libavutil libswscale],
		[have_ffmpeg=yes], [have_ffmpeg=no])
	AS_IF([test "x$have_ffmpeg" = xyes],
		[AC_DEFINE([HAVE_FFMPEG], [1], [Define to draw video thumbnails])],
	      [test "x$with_ffmpeg" = xyes],
		[AC_MSG_ERROR([--with-ffmpeg given but the FFmpeg libraries were not found])])
])

AC_CONFIG_FILES([Makefile])
AC_OUTPUT

AC_MSG_NOTICE([
  ${PACKAGE_NAME} ${PACKAGE_VERSION}
    prefix ............... ${prefix}
    compiler ............. ${CC} ${CFLAGS}
    HEIF/AVIF thumbnails . ${have_heif}
    PDF thumbnails ....... ${have_poppler}
    video thumbnails ..... ${have_ffmpeg}
])
