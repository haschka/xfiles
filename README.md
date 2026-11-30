# XFiles: a X11 File Manager

Upstream: <https://github.com/phillbush/xfiles> ·
this fork: <https://github.com/haschka/xfiles>

![XFiles showing a directory of icons and thumbnails](demo.png)

## Features

- Icons representing directory entries.
- Icon view only (list/culumn/tree/etc view is not and will not be implemented).
- Spatial browsing: a directory keeps the window it was given, and opening one
  of the directories it shows opens another window for it.
- Resolution independence: the interface is sized from the density of the
  screen, and is rescaled at once when that density changes.
- Scalable icons, drawn from SVG documents at the size they are shown, in a
  colour of its own for every kind of file.
- Icons for science, glowing in a colour of their own: gene sequences (FASTA,
  FASTQ, SAM/BAM, VCF, GFF), molecules and crystals (XYZ, PDB, CIF, POSCAR,
  trajectories), quantum chemistry (Quantum ESPRESSO, VASP, Gaussian,
  pseudopotentials), measurements (HDF5, NetCDF, FITS, NumPy, gnuplot),
  notebooks, and cluster jobs; and for 3D models, disk images, vector
  drawings, subtitles, calendars, contacts, maps, torrents and locks.
- Icons of its own for most kinds of file: sources, headers, scripts, build
  files, patches, markup, data, configuration, documents, spreadsheets, TeX,
  presentations, fonts, mail, databases, archives, games, secrets, leftovers.
- Bidirectional and shaped text: an Arabic or Hebrew name is joined and read
  from the right, as it is written by hand.
- Uncluttered interface (no toolbar, sidebar, etc but grid of icons).
- Mouse interaction with drag-and-drop and selection actions.
- Drag-and-drop within the same XFiles window.
- Drag-and-drop between two XFiles windows.
- Drag-and-drop between an XFiles window and another application.
- Spring-loaded folders: hold a drag over a folder and it zooms open under the
  pointer, so files are carried down into a directory, and into the ones inside
  it, without letting go of them.  The windows sprung open on the way close by
  themselves (see [below](#spring-loaded-folders)).
- Scroller widget (activated on middle mouse button) replacing scrollbars.
- XEmbed support, to incorporate other application's windows as widgets
  (for example, dmenu can be used as an address bar).
- Context menu at right click, drawn by itself in the colors and the face of
  the window it belongs to.
- Line of text for a path to go to, a name to give, a name to rename to, drawn
  by itself as a bar inside the window, with the Tab key completing a path as a
  shell does.
- Ctrl+A selects every file, Ctrl+Shift+A none, and Ctrl+I inverts the selection.
- A progress panel for long copies, moves and deletes: a glowing bar, how much
  of how much, how fast, how long still, and the file at hand; Escape cancels,
  and what was half-copied is taken away again.
- File operations of its own: copy, move, link, rename, new folder, new file,
  and delete — the last one asked for twice, and nothing kept anywhere.
- Clipboard of its own, so that a copy made in one window is pasted in another.
- Thumbnails drawn by itself, of the pictures, drawings, documents, and films
  it knows how to read, kept in a cache of its own.
- Appearance (like colors and font) customizable by X resources.

### Spring-loaded folders

![A file dragged over Projects, then thesis, then chapters: each folder springs open in a window of its own, the windows passed on the way zoom closed again, and the file is moved into chapters](springload.gif)

`report.pdf` is dragged onto *Projects* and held there: brackets close in on
the folder while the time runs, and a window for it zooms out of the icon under
the pointer.  The drag goes on into *thesis* and *chapters* the same way; the
windows left behind zoom back into their folders, and the drop menu moves the
file where the drag ended.  How long a folder is to be held is the
`XFiles.springDelay` resource.

## Installation

Build and install XFiles with

```sh
./autogen.sh      # only in a git checkout; release tarballs ship configure
./configure
make
make install
```

`configure` checks for every library below.  The thumbnails of HEIF pictures,
of PDF documents, and of films are drawn only when libheif, poppler-glib, and
FFmpeg are found; `--without-heif`, `--without-poppler`, and `--without-ffmpeg`
leave them out, and `--with-…` makes their absence an error.  A file whose
library was left out is drawn as its icon.
Optionally, copy `./examples/Xresources` to `~/.config/xfiles/Xresources`;
`make install` puts a copy in the documentation directory.

A Gentoo ebuild is in the overlay at <https://github.com/haschka/gentoo-overlay>
(`x11-misc/xfiles`), with the USE flags `heif`, `pdf`, and `ffmpeg` for the
optional thumbnails.

XFiles asks other programs only for what it cannot show in a window of its own,
and looks for them in `$PATH` the way a shell does: the opener named by
`$OPENER` (`xdg-open` by default) to open a file, the terminal named by
`$TERMINAL` (`x-terminal-emulator` by default) to stand where the window
stands, and the editor named by `$VISUAL` or `$EDITOR` to write a file.  Left
out of `$PATH`, they are simply missed: XFiles names the program it could not
run and carries on without it.  An editor is believed to be under no particular
name, so writing a file is offered only to whoever names one, and which program
opens which kind of file is left to the opener rather than decided here — where
`$OPENER` is `xdg-open`, it is the desktop's own list of kinds and programs
that answers, and the file menu's “open with...” is the answer for the once and
“edit” for the every time.  The pictures of a directory it draws itself, into
the cache directory named by `$CACHEDIR`.

Dependencies:

- C99 compiler, for building.
- make and pkg-config, for building (autoconf and automake as well, from git).
- Mandoc, for the manual.
- POSIX C standard library and headers.
- X11 libraries and headers (Xlib, Xcursor, Xext, Xft, Xrender).
- Fontconfig library and headers.
- librsvg and cairo libraries and headers, for drawing the icons and the
  thumbnails of drawings.
- imlib2 library and headers, for drawing the thumbnails of pictures.
- libheif library and headers, for the thumbnails of heif, heic, and avif (optional).
- poppler-glib library and headers, for the thumbnails of documents (optional).
- FFmpeg libraries and headers (libavformat, libavcodec, libavutil,
  libswscale), for a frame out of the middle of a film (optional).
- HarfBuzz library and headers, for shaping text.
- GNU FriBidi library and headers, for right-to-left text.
- Pthreads library and headers.

## Quick-start

**Context menu.**
Right click opens a menu of the operations that make sense for what is selected
— for the directory the window is looking at, when nothing of it is.  It is
drawn by XFiles itself, in the colors and the face of the window it belongs to,
and asks nothing of any other program.  A menu is moved through with the arrow
keys, with the wheel, or with the first letter of an entry, and is answered by
Return or by a click; Escape gives up, which is also what clicking outside of
it does.

**Address bar.**
Ctrl+L (or Ctrl+G) writes a line of text at the top of the window for a path to
go to.  The Tab key completes it the way a shell completes a path, a leading
`~` stands for the home directory, and the name of a file is taken as well as
the name of a directory: a program named in the line is opened, not gone to.

**File operations.**
Copy, move, link, rename, new folder, new file, and delete are done by XFiles,
without a script and without a shell, for nothing is delegated.  The clipboard
is kept by the program, so a copy made in one window is pasted in another, and
a file that is put where a name of it is already taken is given a name of its
own rather than covering the name that was there.  Deleting is the one
operation that cannot be undone, so it is asked for first, and the answer taken
by default is the one that keeps the files; nothing is moved aside to a trash
directory and nothing is kept anywhere else.

**Terminal.**
Ctrl+T runs the program named by `$TERMINAL` in the directory the window is
looking at, for the commands over the files one is looking at are typed more
often than any file manager gets around to offering.

**Configuration.**
XFiles reads its settings from X resources, all of which are documented in the
manual; they are gathered from the resource database of the display, from
`~/.config/xfiles/Xresources`, from the `RESOURCES_DATA` environment variable
and from the `-X` option, the settings read later winning over the earlier ones.
The file under `~/.config` (or under `$XDG_CONFIG_HOME`, when that is set) is
read by XFiles alone, which makes it the place for a setting that should
survive the restarting of XFiles without any other program finding it set; it
is an ordinary resources database, so the file `./examples/Xresources` can be
copied there as it is.
Two of the settings are worth knowing about early: `XFiles.labelSize` is the
size of the names under the icons, and `XFiles.iconColors` gives a single icon a
colour of its own, by the name the icon has, rather than the colour of the
family it belongs to:

```
XFiles.iconColors: archive=#FFAA00,music_dir=#66FFFF
```

**Resolution.**
XFiles sizes the interface from the density of the screen, in dots per inch.
It reads the `Xft.dpi` X resource for it; `XFiles.dpi` overrides that, and
`XFiles.iconSize` overrides both by giving the size of an icon directly.
Everything else (the font, the columns, the scroller, the lines) is a fraction
of an icon, so the interface keeps the same proportions on every screen; and
because icons are rasterised from SVG documents and the font is opened with a
size in pixels, nothing is ever upscaled.
An icon is 48 pixels wide on a screen of 96 dots per inch: the interface was
designed around icons of 64 and is drawn at three quarters of that, so a bigger
interface is either a denser screen or an `XFiles.iconSize` of your own.
The interface is rescaled as soon as the `RESOURCE_MANAGER` property changes,
which is what `xrdb -merge` does.

**Fonts.**
XFiles takes the face it writes with from the `XFiles.faceName` X resource, and
the size of it, in points, from `XFiles.faceSize`; with neither set it asks for
`xft:DejaVu Sans`, a face carrying the glyphs and the shaping tables of most of
the scripts a file name is ever written in, and where that face is not
installed fontconfig substitutes the machine's own default face.
Prefix the name with `xft:` to have the same face on every machine: without a
prefix an X11 core font is looked for first, and a machine that still carries
the old bitmap aliases answers with a Courier of its own however its fontconfig
is configured.
Names are separated with commas into a fontset, so that the writing a face has
no glyphs for is taken from the next one:

```
XFiles.faceName: xft:DejaVu Sans,Noto Sans CJK JP
```

The names under the icons are written in the same face but in a size of their
own, for a caption is not written as big as a headline:

```
XFiles.labelSize: 8
```

A name written right to left, in Arabic or in Hebrew, is drawn as it is read:
its letters are joined and its words keep the order of their script, for the
Xft path runs every name through the Unicode Bidirectional Algorithm (GNU
FriBidi) and shapes it with HarfBuzz before drawing it.  The face a name is
written in must therefore carry the glyphs and the tables for the joining of
its script, as the default face does for Arabic.

**Thumbnails.**
XFiles draws its own thumbnails, as it draws its own icons: there is no script
to write for them and none to install.  They are kept under `$CACHEDIR` (or
`$XDG_CACHE_HOME`) until the file they were drawn from changes, and are drawn
in a thread of its own, so that a directory is shown while its pictures are
still being made.

A file is drawn for what it is named as, and only then:

- Pictures: bmp, gif, jpe, jpeg, jfif, jpg, pam, pbm, pgm, png, pnm, ppm, psd,
  tga, tif, tiff, webp, xbm, xpm.
- Drawings: svg, svgz.
- Photographs as a phone keeps them: avif, heic, heics, heif, heifs.
- Documents: pdf, its first page.
- Films: 3gp, asf, avi, divx, flv, m2ts, m4v, mkv, mov, mp4, mpe, mpeg, mpg,
  mts, ogv, webm, wmv — a frame from partway into them, not the first.

A file named as none of these, and a file named as one of them that cannot be
read, is given an icon and no more, without a word about it.

**Examples.**
See the `./examples/` directory for a configuration example:

- `./examples/Xresources` (example X resources database).
  Copy it to `~/.config/xfiles/Xresources` to keep a setting for XFiles alone,
  over the restarting of it, without other programs seeing it.

Read the manual at `./xfiles.1` for more information on usage.

## Contributing

If possible, send feedback (positive or negative) via email or issue tracker.
If possible, report bugs (possibly with a fix) via email or issue tracker.

Feature requests and patches adding new features are welcome.
But it is ultimately up to author's discretion to approve them or not.

Keep in mind that this is a personal project and a work in progress.

Read [./TODO](TODO) for a list of known bugs and features intended to be added.

## Author

Original by Lucas de Sena <lucas at seninha dot org> © 2021-2024.
Resolution Independence, Reworked Interface, SVG Icons, Spring Loaded Folders by Thomas Haschka <haschka at gmail dot com> © 2026

Code and manual distributed under the MIT/X license.
Icons are distributed under CC0/Public Domain.
See [./LICENSE](LICENSE) for more information.
