#!/bin/sh
# Test of the top of apps/boot/nbt-aa-boot.sh on a PC: the start history, the restart guard, and everything else up to
# the point where the script would start the service.
#   sh apps/boot/test-boot-guard.sh [shell]
# The part from "# Start history" to the "service already running (lock)" line is cut out of the real script and run
# unchanged except for this: the head unit's folders (/var/opt/hmi/data/rw, /fs/ram3, /opt/speech/lib) are folders
# here, the script's own folder ($S) is the package folder, the "3 minutes up" of the guard happens at once when the
# file "good" exists, and the 60 s wait of the hands-free library check is left out. ln, pidin and touch are stand-ins
# (ln and pidin only note their call). One run of the cut-out = one run of boot.sh; an emptied ram3 folder = a new start
# of the head unit. "goes on" = the script got to the point where it starts the service.
# The USB stick that switches the package off is not here any more: the loader reads it (apps/hmi-loader/aa_loader.c).
# It proves the logic in a POSIX shell. It does not prove anything about the head unit.
set -e
SH=${1:-sh}
HERE=`cd "\`dirname "$0"\`" && pwd`
SIM=${TMPDIR:-/tmp}/boot-guard.$$
CUT=${TMPDIR:-/tmp}/boot-guard-cut.$$.sh
RUN=${TMPDIR:-/tmp}/boot-guard-run.$$.sh
P=$SIM/rw/NbtAndroidAutoRT
PL=$SIM/rw/Plugins/NbtAndroidAuto
TOUCH=`command -v touch`
bad=0
check() { if eval "$2"; then echo "ok    $1"; else echo "WRONG $1"; bad=1; fi; }

world() { # a freshly installed package
  rm -rf $SIM
  mkdir -p $P $PL $SIM/ram3 $SIM/usb0 $SIM/bin $SIM/speech
  echo manifest > $PL/NbtAndroidAuto.manifest
  : > $SIM/out
  printf '#!/bin/sh\necho "$*" >> %s/linked\n' $SIM > $SIM/bin/ln
  printf '#!/bin/sh\nexit 0\n' > $SIM/bin/pidin
  printf '#!/bin/sh\nif test -e %s/touch-fails; then exit 1; fi\nexec %s "$@"\n' $SIM $TOUCH > $SIM/bin/touch
  chmod +x $SIM/bin/ln $SIM/bin/pidin $SIM/bin/touch
}
sed -n '/^# Start history/,/service already running (lock)/p' $HERE/nbt-aa-boot.sh | tr -d '\r' |
  sed -e "s|/var/opt/hmi/data/rw|$SIM/rw|g" -e "s|/fs/ram3|$SIM/ram3|g" -e "s|/fs/usb|$SIM/usb|g" -e "s|/mnt/umass|$SIM/umass|g" \
      -e "s|/opt/speech/lib|$SIM/speech|g" \
      -e "s|^  ( sleep 180; \(.*\) ) </dev/null >/dev/null 2>&1 &\$|  if test -e $SIM/good; then \1; fi|" \
      -e 's|^    (sleep 60$|    (:|' > $CUT
grep -q "if test -e $SIM/good; then echo '0 0'" $CUT || { echo 'FAILED: the guard no longer has its "sleep 180" line'; exit 1; }
grep -q 'service already running (lock)' $CUT || { echo 'FAILED: the cut-out does not reach the service lock line'; exit 1; }
if grep -v '^ *#' $CUT | grep -q -e '/fs/' -e '/mnt/' -e '/var/opt' -e '/opt/' -e 'sleep' -e '2>&1 &'; then echo 'FAILED: the cut-out was not fully redirected'; exit 1; fi
cat > $RUN <<EOF
P=$P
S=$P
R=$SIM/ram3/nbt-aa-native
PATH=$SIM/bin:\$PATH
( . $CUT
  echo GOES-ON )
EOF

run() { $SH $RUN > $SIM/out 2>&1 || true; }          # boot.sh once more in the same start of the head unit
start() { rm -rf $SIM/ram3; mkdir $SIM/ram3; run; }  # a new start of the head unit
went() { grep -q '^GOES-ON$' $SIM/out; }
guard() { cat $P/boot.guard 2>/dev/null; }

echo '--- the restart guard, as before'
world
start; check 'start 1 goes on, 1 fast start' 'went && test "`guard`" = "1 0"'
mkdir -p $SIM/ram3/nbt-aa-native; : > $SIM/ram3/nbt-aa-native/service.lock
run;   check 'boot.sh again in the same start does not count, and ends at the lock of the running service' '! went && grep -q "already running" $SIM/out && test "`guard`" = "1 0"'
start; start
check 'start 3 goes on, 3 fast starts' 'went && test "`guard`" = "3 0"'
start; check 'start 4 goes without the service' '! went && test "`guard`" = "0 1" && grep -q "number 1" $P/boot.guard.log'
run;   check 'and stays without it when boot.sh runs again (page opened)' '! went && test "`guard`" = "0 1"'
start; start; start
check 'starts 5 to 7 try again' 'went && test "`guard`" = "3 1"'
start; check 'start 8 goes without the service, the second time' '! went && test "`guard`" = "0 2"'
start; check 'start 9: the service stays off' '! went && grep -q "stays off" $SIM/out && test "`guard`" = "0 2"'
start; check 'start 10: still off' '! went'
rm $P/boot.guard
start; check 'boot.guard removed (Install / Update): on again' 'went && test "`guard`" = "1 0"'
start; : > $SIM/good; start
check 'a start that lives 3 minutes forgets the fast starts' 'went && test "`guard`" = "0 0"'
rm $SIM/good
: > $P/disabled; echo '2 0' > $P/boot.guard
start; check 'a disabled package: the guard counts nothing, nothing goes on' '! went && grep -q "^disabled$" $SIM/out && test "`guard`" = "2 0"'
check 'the manifest was never touched by the guard' 'test -f $PL/NbtAndroidAuto.manifest -a ! -e $P/manifest.off'

echo '--- a disabled package links nothing (the first step of an installation in steps)'
world
: > $P/maintain-bt-on; : > $P/libnbt_a2i_shim.so
start; check 'with "Maintain Bluetooth" ticked and the package on: the hands-free library is linked, as before' 'went && grep -q "libnbt_a2i_shim.so" $SIM/linked && test -e $P/a2i-shim.trying'
world
: > $P/maintain-bt-on; : > $P/libnbt_a2i_shim.so; : > $P/disabled
start; check 'the same with the package disabled: no link, no "trying" mark, nothing goes on' '! went && test ! -e $SIM/linked -a ! -e $P/a2i-shim.trying'
check '  the start history is still written' 'test `wc -l < $P/boot.history` = 1'
world
: > $P/maintain-bt-on; : > $P/libnbt_a2i_shim.so; echo '3 0' > $P/boot.guard
start; check 'a start the restart guard blocks: no link either, as before' '! went && test ! -e $SIM/linked'

echo '--- the start history'
world
start
check 'first start: one line, no alive file' 'test `wc -l < $P/boot.history` = 1 && grep -q "^20.* start; guard none; the start before: no alive file" $P/boot.history'
run
check 'boot.sh again in the same start adds no line' 'test `wc -l < $P/boot.history` = 1'
echo 'began 2026-01-01 10:00:00, seen 2026-01-01 10:05:00, state=running reverse=0 hidden=0' > $P/alive
start
check 'second start: the line holds what the start before left' 'test `wc -l < $P/boot.history` = 2 && tail -1 $P/boot.history | grep -q "guard 1 0; the start before: began 2026-01-01 10:00:00, seen 2026-01-01 10:05:00, state=running"'
check 'and the alive file is gone, so an older one is never read twice' 'test ! -e $P/alive'
i=0; while test $i -lt 45; do i=$((i+1)); : > $SIM/good; echo "began x, seen y, n=$i" > $P/alive; start; done; rm $SIM/good
check 'only the last 40 starts are kept' 'test `wc -l < $P/boot.history` = 40'
check '  the newest is the last line, the oldest kept is start 6 of 45' 'tail -1 $P/boot.history | grep -q "n=45$" && sed 1q $P/boot.history | grep -q "n=6$"'
world
rm -rf $SIM/ram3; mkdir $SIM/ram3 $SIM/ram3/nbt-aa-start
run; check 'another run of boot.sh has just taken this start (its mark is there): no second history line' 'went && test ! -e $P/boot.history'

rm -rf $SIM $CUT $RUN
if test $bad = 0; then echo 'ALL OK'; else echo 'FAILED'; exit 1; fi
