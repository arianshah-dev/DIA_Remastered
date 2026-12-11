#!/usr/bin/env bash
#
# Turn an installed Dia into a self-contained Windows folder that runs
# without MSYS2: copies the DLLs Dia needs and the GTK runtime data.
#
# Run it from an MSYS2 UCRT64 (or MINGW64/CLANG64) shell:
#
#   meson setup _build --buildtype=release --prefix=/ -Dtests=false
#   meson install -C _build --destdir "$PWD/_install"
#   build-aux/windows/bundle.sh _install dist/Dia
#
# The result can be zipped as is (portable) or packed by dia.iss.

set -euo pipefail

if [ $# -ne 2 ]; then
  echo "usage: $0 <installed prefix> <output folder>" >&2
  exit 2
fi

src=$1
out=$2
mingw=${MINGW_PREFIX:?run this from an MSYS2 UCRT64/MINGW64 shell}

if [ ! -f "$src/bin/dia.exe" ]; then
  echo "$src/bin/dia.exe not found, run meson install first" >&2
  exit 1
fi

rm -rf "$out"
mkdir -p "$out"
cp -r "$src"/. "$out"/

# Development files are not needed to run Dia
rm -rf "$out/include" "$out/lib/pkgconfig" "$out/share/man" \
       "$out/share/doc/dia/html" "$out/share/applications" \
       "$out/share/metainfo" "$out/share/mime"
find "$out" -name '*.a' -delete

# --- GTK runtime data -------------------------------------------------

# Image loaders (PNG, JPEG, SVG, ...). The cache holds paths relative to
# the installation folder on Windows, so it can be copied unchanged.
mkdir -p "$out/lib"
cp -r "$mingw/lib/gdk-pixbuf-2.0" "$out/lib/"

# Settings schemas, without them the file dialogs abort
mkdir -p "$out/share/glib-2.0/schemas"
cp "$mingw"/share/glib-2.0/schemas/org.gtk.Settings.*.gschema.xml \
   "$out/share/glib-2.0/schemas/"
glib-compile-schemas "$out/share/glib-2.0/schemas"

# Icon themes: Adwaita for GTK's own icons, hicolor for Dia's
mkdir -p "$out/share/icons"
cp -r "$mingw/share/icons/Adwaita" "$out/share/icons/"
mkdir -p "$out/share/icons/hicolor"
cp "$mingw/share/icons/hicolor/index.theme" "$out/share/icons/hicolor/"
for theme in Adwaita hicolor; do
  gtk-update-icon-cache -q -f -t "$out/share/icons/$theme" || true
done

# GTK and GLib translations, for every language Dia is translated to
if [ -d "$out/share/locale" ]; then
  for dir in "$out"/share/locale/*/; do
    lang=$(basename "$dir")
    for mo in gtk30 gtk30-properties glib20; do
      if [ -f "$mingw/share/locale/$lang/LC_MESSAGES/$mo.mo" ]; then
        cp "$mingw/share/locale/$lang/LC_MESSAGES/$mo.mo" \
           "$out/share/locale/$lang/LC_MESSAGES/"
      fi
    done
  done
fi

# Use the Windows fonts and keep native looking dialogs
mkdir -p "$out/etc/gtk-3.0"
cat > "$out/etc/gtk-3.0/settings.ini" <<'EOF'
[Settings]
gtk-dialogs-use-header=false
gtk-enable-animations=true
gtk-primary-button-warps-slider=false
EOF

# GLib needs these to start helper processes
for helper in gspawn-win64-helper.exe gspawn-win64-helper-console.exe \
              gspawn-win32-helper.exe gspawn-win32-helper-console.exe; do
  if [ -f "$mingw/bin/$helper" ]; then
    cp "$mingw/bin/$helper" "$out/bin/"
  fi
done

# --- DLLs ---------------------------------------------------------------

# Follow the import tables of every program, plug-in and loader and copy
# each DLL that comes from MSYS2. System DLLs are not in $mingw/bin.
declare -A seen=()
mapfile -t queue < <(find "$out" -type f \( -iname '*.exe' -o -iname '*.dll' \))
while [ ${#queue[@]} -gt 0 ]; do
  file=${queue[0]}
  queue=("${queue[@]:1}")
  while read -r dll; do
    [ -n "$dll" ] || continue
    key=${dll,,}
    if [ -n "${seen[$key]:-}" ]; then
      continue
    fi
    seen[$key]=1
    if [ -f "$out/bin/$dll" ]; then
      continue
    fi
    if [ -f "$mingw/bin/$dll" ]; then
      cp "$mingw/bin/$dll" "$out/bin/"
      queue+=("$out/bin/$dll")
    fi
  done < <(objdump -p "$file" | sed -n 's/^[[:space:]]*DLL Name: //p' | tr -d '\r')
done

# Smaller download, same code. Dia's own programs and plug-ins keep their
# symbol table: the crash report (app/dia-win32.c) names the functions.
declare -A own=()
while IFS= read -r -d '' file; do
  own["$out/${file#./}"]=1
done < <(cd "$src" && find . -type f \( -iname '*.exe' -o -iname '*.dll' \) -print0)
while IFS= read -r -d '' file; do
  if [ -n "${own[$file]:-}" ]; then
    strip --strip-debug "$file" 2>/dev/null || true
  else
    strip --strip-unneeded "$file" 2>/dev/null || true
  fi
done < <(find "$out" -type f \( -iname '*.exe' -o -iname '*.dll' \) -print0)

echo "Bundled $(find "$out/bin" -iname '*.dll' | wc -l) DLLs into $out"
du -sh "$out"
