#!/usr/bin/env bash
#
# Quick checks of a Dia folder made by bundle.sh: the program starts and
# exports the samples to the common formats.
#
# Dia runs with only Windows' own folders in PATH, so a DLL that was not
# bundled makes it fail here instead of on the user's machine.
#
#   build-aux/windows/smoke-test.sh <bundle> <samples folder> <output folder>

set -uo pipefail

bundle=$(cd "$1" && pwd)
samples=$(cd "$2" && pwd)
out=$3
mkdir -p "$out"
out=$(cd "$out" && pwd)

windir=$(cygpath -u "${WINDIR:-C:\\Windows}")
dia() {
  PATH="$bundle/bin:$windir/System32:$windir" "$bundle/bin/dia.exe" "$@"
}

failures=0
fail() {
  echo "::error title=Smoke test::$*"
  failures=$((failures + 1))
}

echo "== dia --version"
version=$(dia --version 2>&1) || fail "dia --version failed: $version"
echo "$version"
case $version in
  *"Dia version"*) ;;
  *) fail "unexpected version output: $version" ;;
esac

echo "== dia --list-filters"
filters=$(dia --list-filters 2>&1) || fail "dia --list-filters failed"
echo "$filters"

files=(render-test all_objects UML-demo ER-demo Circuit grafcet chronograms
       arrows text-rotate font-sizes)
formats=(cairo-png cairo-pdf cairo-svg dia-svg cairo-eps dxf vdx wpg cgm plt
         fig mp pgf-tex pstricks-tex)
if grep -q cairo-emf <<<"$filters"; then
  formats+=(cairo-emf)
else
  fail "the EMF export (used for copy and paste into Office) is missing"
fi

for format in "${formats[@]}"; do
  dir="$out/$format"
  mkdir -p "$dir"
  inputs=()
  for f in "${files[@]}"; do
    inputs+=("$samples/$f.dia")
  done
  log="$out/$format.log"
  if ! dia --log-to-stderr -t "$format" -O "$dir" "${inputs[@]}" >"$log" 2>&1; then
    fail "export to $format failed: $(tr '\n' ' ' <"$log" | head -c 1500)"
    continue
  fi
  made=$(find "$dir" -type f -size +0 | wc -l)
  if [ "$made" -ne "${#files[@]}" ]; then
    fail "export to $format made $made of ${#files[@]} files: $(tr '\n' ' ' <"$log" | head -c 1500)"
  fi
  if grep -E -q "CRITICAL|ERROR|Gtk-WARNING|GLib-WARNING" "$log"; then
    fail "export to $format logged problems: $(grep -E "CRITICAL|ERROR|WARNING" "$log" | sort | uniq -c | head -20 | tr '\n' ' ')"
  fi
  echo "$format: $made files"
done

# A metafile (EMF, also what "Copy Diagram" puts on the clipboard) is
# drawn in screen pixels and shown in its frame (in 0.01 mm) with the
# screen's pixels per millimetre: the drawing has to fill the frame, or
# the diagram comes out too big, too small or cut off when pasted
for emf in "$out"/cairo-emf/*.emf; do
  [ -f "$emf" ] || continue
  # ENHMETAHEADER: rclBounds and rclFrame from byte 8, szlDevice and
  # szlMillimeters from byte 72
  h=($(od -An -t d4 -j 8 -N 32 "$emf") $(od -An -t d4 -j 72 -N 16 "$emf"))
  if ! awk -v f="${emf##*/}" \
      -v bl="${h[0]}" -v bt="${h[1]}" -v br="${h[2]}" -v bb="${h[3]}" \
      -v fl="${h[4]}" -v ft="${h[5]}" -v fr="${h[6]}" -v fb="${h[7]}" \
      -v dx="${h[8]}" -v dy="${h[9]}" -v mx="${h[10]}" -v my="${h[11]}" 'BEGIN {
        w = (br - bl + 1) * mx / dx; h = (bb - bt + 1) * my / dy
        fw = (fr - fl) / 100; fh = (fb - ft) / 100
        printf "%s: drawing %.1f x %.1f mm, frame %.1f x %.1f mm (screen %d x %d px, %d x %d mm)\n",
               f, w, h, fw, fh, dx, dy, mx, my
        exit (fw <= 0 || fh <= 0 || w < 0.97 * fw || w > 1.03 * fw || h < 0.97 * fh || h > 1.03 * fh)
      }'; then
    fail "the metafile ${emf##*/} does not fill its frame"
  fi
done

# File names outside of ASCII and of the Windows code page: cairo takes
# UTF-8 file names on Windows, older Dia passed the code page there
special="$out/Netzwerkplan Grün"
mkdir -p "$special"
cp "$samples/render-test.dia" "$special/Büro Łódź.dia"
for format in cairo-png cairo-pdf cairo-svg; do
  ext=${format#cairo-}
  dia -t "$format" -e "$special/Büro Łódź.$ext" "$special/Büro Łódź.dia" \
    >"$out/non-ascii-$format.log" 2>&1
  if [ ! -s "$special/Büro Łódź.$ext" ]; then
    fail "export to $format with a non-ASCII file name failed: $(tr '\n' ' ' <"$out/non-ascii-$format.log" | head -c 800)"
  fi
done

# A bitmap export with an explicit size (the old "PNG export size")
dia -t cairo-png -s 1600x -e "$out/sized.png" "$samples/render-test.dia" \
  >"$out/sized.log" 2>&1 || fail "export with --size failed"
if [ -f "$out/sized.png" ]; then
  width=$(od -An -tu1 -j16 -N4 "$out/sized.png" | awk '{print $1*16777216+$2*65536+$3*256+$4}')
  [ "$width" = 1600 ] || fail "export with --size 1600x made a $width pixel wide image"
fi

echo "$failures problem(s)"
exit $((failures > 0))
