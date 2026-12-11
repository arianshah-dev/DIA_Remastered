#!/usr/bin/env bash
#
# The user manual as HTML for the Windows build, so Help > Help (F1)
# opens it as in Dia 0.97 instead of reporting a missing folder.
#
#   build-aux/windows/manual.sh <help folder>    e.g. _install/share/dia/help
#
# Needs xsltproc with the DocBook XML and XSL stylesheets in its catalog
# (MSYS2: pacman -S libxslt docbook-xml docbook-xsl, Debian: xsltproc
# docbook-xsl). The meson build makes the same files with -Ddoc=enabled.

set -euo pipefail

src=$(cd "$(dirname "$0")/../.." && pwd)
out=$1
xsltproc=${XSLTPROC:-xsltproc}

for lang in de en eu fr; do
  dir="$out/$lang"
  mkdir -p "$dir"
  "$xsltproc" --nonet --stringparam graphic.default.extension png \
    --output "$dir/" "$src/doc/$lang/html.xsl" "$src/doc/$lang/dia.xml"
  cp -r "$src/doc/$lang/graphics" "$dir/"
  cp -r "$src/doc/html/." "$dir/"
  if [ ! -s "$dir/index.html" ]; then
    echo "manual.sh: no index.html for $lang" >&2
    exit 1
  fi
  echo "$lang: $(find "$dir" -name '*.html' | wc -l) pages"
done
