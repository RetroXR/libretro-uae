#!/bin/bash
# Per-drive disk control harness (puae_floppy_multidrive_dc).
#
#   retroxr/tests/run_dc_tests.sh <core built with RETROXR_TEST_HOOKS> <Kickstart 1.3 ROM>
#
# Builds the harness, makes three blank DOS ADFs (A, B, C) and two lists of A+B
# ("test (MD).m3u", a MultiDrive list, and plain.m3u), then runs every scenario
# twice: option on ("drive per index") and off (upstream). One scenario per
# process. Each step prints every drive as the emulation holds it; a drive
# whose prefs and mechanics disagree prints "[prefs X, pending Y]".
#
# Exits non-zero when a fork leg ends with the wrong drives or a leg crashes.
# Work files go to retroxr/tests/out/ (git-ignored).
set -u
here="$(cd "$(dirname "$0")" && pwd)"
core="$1"; kick="$2"
out="$here/out"
win() { if command -v cygpath >/dev/null; then cygpath -m "$1"; else echo "$1"; fi; }

mkdir -p "$out/sys" "$out/adf"
cp "$kick" "$out/sys/kick34005.A500"
python "$here/make_adfs.py" "$out/adf" >/dev/null
printf '%s\n%s\n' "$(win "$out/adf/diskA.adf")" "$(win "$out/adf/diskB.adf")" > "$out/adf/test (MD).m3u"
cp "$out/adf/test (MD).m3u" "$out/adf/plain.m3u"
exe="$out/dcharness"; [ -n "${COMSPEC:-}" ] && exe="$exe.exe"
${CC:-gcc} -O1 -o "$exe" "$here/dcharness.c" -I"$here/../../libretro-common/include" -ldl 2>/dev/null \
   || ${CC:-gcc} -O1 -o "$exe" "$here/dcharness.c" -I"$here/../../libretro-common/include" || exit 2

fails=0
leg() { # dc multidrive content scenario expected-final-drives
   local dc="$1" md="$2" content="$3" scen="$4" want="$5"
   rm -rf "$out/save" && mkdir -p "$out/save"
   "$exe" "$(win "$core")" "$(win "$out/sys")" "$(win "$out/save")" "$(win "$out/adf/$content")" \
      "$dc" "$md" "$scen" "$(win "$out/adf")" > "$out/last.log" 2>&1
   local rc=$?
   local last
   last="$(grep -a '^\[harness\] ' "$out/last.log" | grep -a ' | DF0=' | tail -1 | sed 's/.* | //')"
   echo "=== dc=$dc multidrive=$md $content $scen"
   grep -aE '^\[harness\]|Disk control' "$out/last.log" | sed "s|$(win "$out/adf")/||g"
   if [ $rc -ne 0 ]; then
      echo "FAIL: exit $rc"; fails=$((fails + 1))
   elif [ -n "$want" ] && [ "$last" != "$want" ]; then
      echo "FAIL: ended with  $last"; echo "      expected     $want"; fails=$((fails + 1))
   else
      echo "ok"
   fi
   echo
}

E="DF2=(empty) DF3=(empty)"
# Option on: each op touches its own drive.
leg on enabled  "test (MD).m3u" eject1          "DF0=diskA.adf DF1=diskB.adf $E"
leg on enabled  "test (MD).m3u" index_insert    "DF0=diskA.adf DF1=diskC.adf $E"
leg on enabled  "test (MD).m3u" replace1        "DF0=diskA.adf DF1=diskC.adf $E"
leg on enabled  "test (MD).m3u" replace0        "DF0=diskC.adf DF1=diskB.adf $E"
leg on enabled  "test (MD).m3u" replace0_direct "DF0=diskC.adf DF1=diskB.adf $E"
leg on enabled  "test (MD).m3u" remove1         "DF0=diskA.adf DF1=diskB.adf $E"
leg on enabled  diskA.adf       append1         "DF0=diskA.adf DF1=diskB.adf $E"
leg on disabled plain.m3u       swap            "DF0=diskB.adf DF1=(empty) $E"
# Option off: upstream, for comparison (only a crash fails these).
for s in eject1 index_insert replace1 replace0 replace0_direct remove1; do
   leg off enabled "test (MD).m3u" $s ""
done
leg off enabled  diskA.adf append1 ""
leg off disabled plain.m3u swap    "DF0=diskB.adf DF1=(empty) $E"

echo "[dc tests] $fails failed"
[ $fails -eq 0 ]
