#!/bin/sh
# Test of the top of scripts/nbt-aa-boot.sh on a PC: the USB stick switch, the start history, the restart guard, and
# everything else up to the point where the script would start the service.
#   sh scripts/test-boot-guard.sh [shell]
# The part from "# Emergency switch" to the "service already running (lock)" line is cut out of the real script and run
# unchanged except for this: the head unit's folders (/var/opt/hmi/data/rw, /fs/ram3, /fs/usb*, /mnt/umass*,
# /opt/speech/lib) are folders here, the 5 s sleep of the stick watch is one step of a scenario, the "3 minutes up" of
# the guard happens at once when the file "good" exists, and the 60 s wait of the hands-free library check is left out.
# The stick watch stays a background job, as on the head unit: its first step waits until the rest of the cut-out is
# through, the way a 5 s sleep outlasts it. ln, pidin and touch are stand-ins (ln and pidin only note their call, touch
# can be told to fail). One run of the cut-out = one run of boot.sh; an emptied ram3 folder = a new start of the head
# unit. "goes on" = the script got to the point where it starts the service.
# It proves the logic in a POSIX shell. It does not prove anything about the head unit: when it mounts a stick, what
# iDrive does without the manifest, or whether a write reaches the flash before a reset.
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

world() { # a freshly installed package, no stick
  rm -rf $SIM
  mkdir -p $P $PL $SIM/ram3 $SIM/usb0 $SIM/bin $SIM/speech
  echo manifest > $PL/NbtAndroidAuto.manifest
  : > $SIM/out
  printf '#!/bin/sh\necho "$*" >> %s/linked\n' $SIM > $SIM/bin/ln
  printf '#!/bin/sh\nexit 0\n' > $SIM/bin/pidin
  printf '#!/bin/sh\nif test -e %s/touch-fails; then exit 1; fi\nexec %s "$@"\n' $SIM $TOUCH > $SIM/bin/touch
  chmod +x $SIM/bin/ln $SIM/bin/pidin $SIM/bin/touch
}
sed -n '/^# Emergency switch/,/service already running (lock)/p' $HERE/nbt-aa-boot.sh | tr -d '\r' |
  sed -e "s|/var/opt/hmi/data/rw|$SIM/rw|g" -e "s|/fs/ram3|$SIM/ram3|g" -e "s|/fs/usb|$SIM/usb|g" -e "s|/mnt/umass|$SIM/umass|g" \
      -e "s|/opt/speech/lib|$SIM/speech|g" \
      -e 's|^      sleep 5$|      step|' -e "s|^  ( n=0\$|  : > $SIM/watch-running; ( n=0|" \
      -e "s|^    done ) </dev/null >/dev/null 2>&1 &\$|    done; : > $SIM/watch-done ) \&|" \
      -e "s|^  ( sleep 180; \(.*\) ) </dev/null >/dev/null 2>&1 &\$|  if test -e $SIM/good; then \1; fi|" \
      -e 's|^    (sleep 60$|    (:|' > $CUT
grep -q '^      step$' $CUT || { echo 'FAILED: the stick watch no longer has its "sleep 5" line'; exit 1; }
grep -q "watch-running; ( n=0" $CUT || { echo 'FAILED: the stick watch no longer begins with "( n=0"'; exit 1; }
grep -q "watch-done ) &" $CUT || { echo 'FAILED: the stick watch no longer ends as a background job'; exit 1; }
grep -q "if test -e $SIM/good; then echo '0 0'" $CUT || { echo 'FAILED: the guard no longer has its "sleep 180" line'; exit 1; }
grep -q 'service already running (lock)' $CUT || { echo 'FAILED: the cut-out does not reach the service lock line'; exit 1; }
if grep -v '^ *#' $CUT | grep -q -e '/fs/' -e '/mnt/' -e '/var/opt' -e '/opt/' -e 'sleep' -e '2>&1 &'; then echo 'FAILED: the cut-out was not fully redirected'; exit 1; fi
cat > $RUN <<EOF
P=$P
R=$SIM/ram3/nbt-aa-native
PATH=$SIM/bin:\$PATH
sim=0
step() {
  while test ! -e $SIM/main-done; do sleep 0.05; done
  sim=\$((sim+1)); echo \$sim > $SIM/steps
  if test -e $SIM/stick-at-\$sim; then : > $SIM/usb0/nbtaaoff.txt; fi
  if test -e $SIM/fix-at-\$sim; then rm -f $SIM/touch-fails; fi
}
rm -f $SIM/main-done $SIM/watch-running $SIM/watch-done
( . $CUT
  echo GOES-ON )
: > $SIM/main-done
if test -e $SIM/watch-running; then while test ! -e $SIM/watch-done; do sleep 0.05; done; fi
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
run; check 'another run of boot.sh has just taken this start (its mark is there): no second history line, no second stick watch' 'went && test ! -e $P/boot.history -a ! -e $SIM/watch-running'

echo '--- the USB stick'
world
: > $SIM/usb0/NBTAAON.txt; : > $SIM/usb0/music.mp3; mkdir $SIM/usb0/NBTAAOFF
start; check 'a stick without the file changes nothing (a folder of that name does not count)' 'went && test ! -e $P/disabled -a -f $PL/NbtAndroidAuto.manifest'
check 'the stick watch ends by itself after 36 looks (3 minutes)' 'test "`cat $SIM/steps`" = 36'
for name in NBTAAOFF nbtaaoff.txt NbtAaOff.TXT NBTAAOFF.txt.txt; do
  world
  : > "$SIM/usb0/$name"
  start
  check "stick with $name at the start: no service, package disabled, manifest moved away" '! went && test -e $P/disabled -a ! -e $PL/NbtAndroidAuto.manifest -a -f $P/manifest.off && grep -q "switched off by a USB stick with NBTAAOFF (seen at the start)" $P/boot.guard.log'
  check '  and the guard counted nothing, no history line, no stick watch' 'test ! -e $P/boot.guard -a ! -e $P/boot.history -a ! -e $SIM/watch-running'
done
world
mkdir $SIM/usb1; : > $SIM/usb1/NBTAAOFF
start; check 'the stick in the second USB place (usb1)' '! went && test -e $P/disabled'
world
mkdir $SIM/umass0; : > $SIM/umass0/nbtaaoff.txt
start; check 'the stick under the other mount name of the head unit (/mnt/umass0)' '! went && test -e $P/disabled -a -f $P/manifest.off'
world
mkdir -p $SIM/usb0/folder; : > $SIM/usb0/folder/NBTAAOFF
start; check 'the file in a folder of the stick, not in its top folder: nothing happens' 'went && test ! -e $P/disabled'
world
: > $SIM/stick-at-3
start
check 'a stick that shows up 15 s later: this start goes on' 'went'
check '  and the package is off for the next one' 'test -e $P/disabled -a -f $P/manifest.off && grep -q "seen later" $P/boot.guard.log'
check '  and the watch stopped looking' 'test "`cat $SIM/steps`" = 3'
start; check '  the next start (stick still in): nothing runs' '! went'
rm $SIM/usb0/nbtaaoff.txt
start; check '  stick pulled out: the package stays disabled until it is installed again' '! went && test -e $P/disabled -a ! -e $PL/NbtAndroidAuto.manifest'
world
: > $SIM/usb0/NBTAAOFF; rm $PL/NbtAndroidAuto.manifest; echo older > $P/manifest.off
start; check 'no manifest in the plugin folder: nothing is moved, nothing fails' '! went && test -e $P/disabled && grep -q older $P/manifest.off'
world
: > $SIM/usb0/NBTAAOFF; : > $SIM/touch-fails
start; check 'the switch-off cannot be written (stick at the start): said so in the log, and still nothing is started' '! went && grep -q "could NOT be written" $P/boot.guard.log && grep -q "could NOT be written" $SIM/out && ! grep -q "switched off by" $P/boot.guard.log'
world
: > $SIM/stick-at-1; : > $SIM/touch-fails; : > $SIM/fix-at-4
start
check 'the switch-off cannot be written (stick seen later): the watch tries again until it works' 'test -e $P/disabled -a -f $P/manifest.off && test "`cat $SIM/steps`" = 4 && test `grep -c "could NOT be written" $P/boot.guard.log` = 3 && grep -q "switched off by" $P/boot.guard.log'

rm -rf $SIM $CUT $RUN
if test $bad = 0; then echo 'ALL OK'; else echo 'FAILED'; exit 1; fi
