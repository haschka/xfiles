#!/bin/sh
#
# mksvgdata: turn the SVG icons into a header of C string literals
#
# Each icon becomes a literal whose name is the base name of the file in
# capitals, with dashes replaced by underscores; that is, icons/file-app.svg
# becomes the literal FILE_APP_SVG.  Usage:
#
#	mksvgdata icons/file-app.svg ... >icons/svgdata.h
#
echo '/* Generated from the SVG icons; do not edit. */'

for f in "$@"; do
	printf 'static const char %s_SVG[] =\n' \
		"$(basename "$f" .svg | tr 'a-z-' 'A-Z_')"
	sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e 's/^/"/' -e 's/$/\\n"/' "$f"
	printf ';\n'
done
