#!/bin/sh
# Test of the log-keeping loop at the end of apps/boot/nbt-aa-boot.sh, on a PC: sh apps/boot/test-boot-log-loop.sh [shell]
# The loop is cut out of the real script and run unchanged except for three things: /fs/ram3 is a folder here, the
# 5 s sleep is one step of a fixed scenario, and it runs in the foreground. sloginfo, pidin and df are stand-ins that
# count their calls: sloginfo runs once per copy, pidin once per copy of the close watch (logs.fast).
# It proves the loop's own logic in a POSIX shell. It does not prove anything about the head unit's commands.
set -e
SH=${1:-sh}
HERE=`cd "\`dirname "$0"\`" && pwd`
SIM=${TMPDIR:-/tmp}/boot-log-loop.$$
mkdir -p $SIM/bin $SIM/ram3/nbt-aa-native $SIM/ram3/nbt-aa-start $SIM/pkg/logs
echo '2026-01-01 10:00:00' > $SIM/ram3/nbt-aa-start/began
cat > $SIM/bin/sloginfo <<EOF
#!/bin/sh
echo x >> $SIM/copies
echo 'Jan 01 00:00:20    4 10000     0 Application Version: TEST_1'
echo 'Jan 01 00:27:20    4 20004     2 [wal] visibility changed 1024=EARLYVIDEO: 0 => 0'
echo 'Jan 01 00:27:21    4 20004     2 [wal] visibility changed 1024=EARLYVIDEO: 0 => 1'
echo 'Jan 01 00:28:31    2 20001     0 io-fs-media: IPOD:ACP-I2C - ipod_i2c_lock with enum = 1'
echo 'Jan 01 00:28:05    4 20006     2 pid 577621: MARKER BT-ServiceConnect (StartReconnectionMechanism)'
echo 'Jan 01 00:28:06    4 20006     2 something else'
echo 'Jan 01 00:28:07    4 20006     2 NVRM: a line for the old filter'
EOF
cat > $SIM/bin/pidin <<EOF
#!/bin/sh
if test "\$1" = -p; then echo x >> $SIM/watches; fi
echo "pidin \$*"
if test \$# = 0; then
  echo '   12345   1 pkg/native_service  10 r RECEIVE'
  echo '   12345   2 pkg/native_service  10 r NANOSLEEP'
  echo '   12350   1 pkg/nbt_knob        10 r RECEIVE'
fi
EOF
printf '#!/bin/sh\necho "df $*"\n' > $SIM/bin/df
echo 'test-version' > $SIM/pkg/VERSION
printf '#!/bin/sh\n' > $SIM/pkg/native_service; chmod +x $SIM/pkg/native_service
chmod +x $SIM/bin/sloginfo $SIM/bin/pidin $SIM/bin/df
: > $SIM/copies; : > $SIM/watches; : > $SIM/trace
i=0; while test $i -lt 500; do i=$((i+1)); echo "carplay line $i"; done > $SIM/ram3/nbt-aa-native/carplay-7.log

# the scenario: step N runs where the loop would sleep after its Nth pass, notes the counts and changes the world
cat > $SIM/head.sh <<EOF
P=$SIM/pkg
R=$SIM/ram3/nbt-aa-native
L=$SIM/pkg/logs
PATH=$SIM/bin:\$PATH
sim=0
state() { echo "state=\$1 phone=1 session=1 reboot=0 kind=carplay" > $SIM/ram3/nbt-aa-state; }
step() {
  sim=\$((sim+1))
  echo "\$sim \`wc -l < $SIM/copies | tr -d ' '\` \`wc -l < $SIM/watches | tr -d ' '\`" >> $SIM/trace
  case \$sim in
    1) state waiting_for_phone; : > \$R/service.lock ;;
    3) echo '{"PDCStatus":1}' > $SIM/ram3/nbt-aa-pdc ;;
    4) echo '{"gear":2}' > $SIM/ram3/nbt-aa-gear ;;
    5) echo '{"gear":4}' > $SIM/ram3/nbt-aa-gear ;;
    6) echo '{"gear":5}' > $SIM/ram3/nbt-aa-gear ;;
    7) : > $SIM/ram3/nbt-aa-hidden ;;
    8) : > \$P/logs.fast ;;
    21) state running ;;
    58) state waiting_for_phone ;;
    75) rm \$R/service.lock ;;
    90) echo 'the loop did not end' >> $SIM/trace; rm -f \$R/service.lock; exit 1 ;;
  esac
}
EOF
{
  cat $SIM/head.sh
  sed -n '/^($/,$p' $HERE/nbt-aa-boot.sh | tr -d '\r' |
    sed -e "s|/fs/ram3|$SIM/ram3|g" -e 's|^    sleep 5$|    step|' -e 's|^) </dev/null >/dev/null 2>&1 &$|)|'
} > $SIM/run.sh
grep -q '^    step$' $SIM/run.sh || { echo 'FAILED: the loop no longer has its "sleep 5" line'; exit 1; }
if grep -q -e '/fs/ram3' -e 'sleep' -e '2>&1 &' $SIM/run.sh; then echo 'FAILED: the loop was not fully redirected'; exit 1; fi
$SH $SIM/run.sh

bad=0
want() { # step  copies  close-watch copies  what it shows
  got=`grep "^$1 " $SIM/trace | sed 's/^[0-9]* //'`
  if test "$got" = "$2 $3"; then echo "ok    after pass $1: $2 copies, $3 of the close watch   ($4)"
  else echo "WRONG after pass $1: $got, expected $2 $3   ($4)"; bad=1; fi
}
want 1 0 0 'nothing before the first state, and the loop goes on without the lock'
want 2 1 0 'the first state'
want 3 1 0 'no change, no copy'
want 4 2 0 'parking assistant on'
want 5 3 0 'reverse in'
want 6 4 0 'reverse out'
want 7 4 0 'another forward gear is no change'
want 8 5 0 'picture hidden'
want 9 6 1 'logs.fast: the minute after the last change has begun'
want 20 17 12 'twelve copies in that minute'
want 21 17 12 'then quiet: no session runs'
want 22 18 13 'session running: a change'
want 34 30 25 'its minute'
want 45 30 25 'quiet for the rest of the next minute'
want 46 31 26 'one copy a minute while the session runs'
want 57 31 26 'quiet'
want 58 32 27 'the next minute'
want 59 33 28 'session over: a change'
want 71 45 40 'its minute'
want 75 45 40 'no session, no copy a minute'
check() { if eval "$2"; then echo "ok    $1"; else echo "WRONG $1"; bad=1; fi; }
L=$SIM/pkg/logs
check 'the loop ended when the lock went' "test \"\`tail -1 $SIM/trace | sed 's/ .*//'\`\" = 75 && grep -q 'service ended' $L/states.txt"
check 'seven changes and two "still" lines in states.txt' "test \`grep -c -v -e still -e ended $L/states.txt\` = 7 -a \`grep -c still $L/states.txt\` = 2"
check 'states.txt names reverse and hidden' "grep -q 'PDCStatus.*reverse=1 hidden=0' $L/states.txt && grep -q 'reverse=0 hidden=1' $L/states.txt"
check 'the end of the CarPlay log: 400 lines, the newest last' "test \`wc -l < $L/carplay-last.log\` = 400 && tail -1 $L/carplay-last.log | grep -q 'line 500'"
check 'slog-wal.txt holds only the layer coming on' "test \`wc -l < $L/slog-wal.txt\` = 1 && grep -q '0 => 1' $L/slog-wal.txt"
check 'slog-usb.txt holds the iPod and Bluetooth lines' "test \`wc -l < $L/slog-usb.txt\` = 2"
check 'slog-tail.txt as before' "test \`wc -l < $L/slog-tail.txt\` = 1 && grep -q NVRM $L/slog-tail.txt"
check 'system-now.txt from the close watch' "grep -q 'pidin -p Connectivity' $L/system-now.txt && grep -q 'pidin info' $L/system-now.txt"
check 'no system log left in RAM' "test ! -e $SIM/ram3/nbt-aa-native/slog.now"
check 'the heartbeat file names the last state the loop saw' "grep -q '^began 2026-01-01 10:00:00, seen 20.*state=waiting_for_phone .*reverse=0 hidden=1' $SIM/pkg/alive && test ! -e $SIM/pkg/alive.tmp"
F=$L/fingerprint.txt
check 'fingerprint: package, guard, menu entry, clock' "grep -q '^package: test-version' $F && grep -q '^restart guard: none' $F && grep -q '^menu entry: NOT loaded' $F && grep -q '^written: 20' $F"
check 'fingerprint: the sum of each program in the package folder, not of other files' "grep -q 'pkg/native_service' $F && ! grep -q 'pkg/VERSION$' $F"
check 'fingerprint: our programs, once, at the first state' "test \`grep -c '^--- our programs at the first state' $F\` = 1 && grep -q '^native_service: 2\$' $F && grep -q '^nbt_knob: 1\$' $F && grep -q '^nbt_carplay: 0\$' $F && test ! -e $SIM/ram3/nbt-aa-native/pidin.now"
check 'the version line of the system log is kept' "test \`wc -l < $L/slog-version.txt\` = 1 && grep -q 'Application Version: TEST_1' $L/slog-version.txt"

# Second scenario: the state changes at every pass (a session that fails and starts again), without the close watch.
# 30 copies in 60 passes, then none; one copy when the 60 passes are over; every change still in states.txt.
rm -r $SIM/pkg/logs $SIM/pkg/logs.fast $SIM/ram3/nbt-aa-state $SIM/ram3/nbt-aa-pdc $SIM/ram3/nbt-aa-gear $SIM/ram3/nbt-aa-hidden 2>/dev/null || true
mkdir -p $SIM/pkg/logs
: > $SIM/copies; : > $SIM/watches; : > $SIM/trace
# a session log that native_service cut a moment ago: 10 new lines, 500 in the part before the cut; and a knob log
i=0; while test $i -lt 500; do i=$((i+1)); echo "before the cut $i"; done > $SIM/ram3/nbt-aa-native/carplay-9.log.1
sleep 1
i=0; while test $i -lt 10; do i=$((i+1)); echo "after the cut $i"; done > $SIM/ram3/nbt-aa-native/carplay-9.log
echo 'old native line' > $SIM/ram3/nbt-aa-native/native.log.1
echo 'new native line' > $SIM/ram3/nbt-aa-native/native.log
echo 'knob line' > $SIM/ram3/nbt-aa-native/knob.log
# logs after their first cut (only <name>.head is there), one without any part, and a part left on flash by an
# earlier session's log
i=0; while test $i -lt 300; do i=$((i+1)); echo "decoder head $i"; done > $SIM/ram3/nbt-aa-native/nbt_decoder-9.log.head
i=0; while test $i -lt 5; do i=$((i+1)); echo "decoder new $i"; done > $SIM/ram3/nbt-aa-native/nbt_decoder-9.log
echo 'capture head line' > $SIM/ram3/nbt-aa-native/capture-9.log.head
echo 'capture new line' > $SIM/ram3/nbt-aa-native/capture-9.log
echo 'hwvideo new line' > $SIM/ram3/nbt-aa-native/hwvideo-9.log
echo 'of a session before' > $SIM/pkg/logs/hwvideo-before.log
: > $SIM/beats
cat > $SIM/head.sh <<EOF
P=$SIM/pkg
R=$SIM/ram3/nbt-aa-native
L=$SIM/pkg/logs
PATH=$SIM/bin:\$PATH
sim=0
state() { echo "state=\$1 phone=1 session=\$sim reboot=0 kind=carplay" > $SIM/ram3/nbt-aa-state; }
al=''
step() {
  sim=\$((sim+1))
  echo "\$sim \`wc -l < $SIM/copies | tr -d ' '\` \`wc -l < $SIM/watches | tr -d ' '\`" >> $SIM/trace
  a=\`cat \$P/alive 2>/dev/null\`
  if test "\$a" != "\$al"; then al="\$a"; echo x >> $SIM/beats; fi
  case \$sim in
    1) : > \$R/service.lock ;;
    125) rm \$R/service.lock; return ;;
    140) echo 'the loop did not end' >> $SIM/trace; rm -f \$R/service.lock; exit 1 ;;
  esac
  state connecting
}
EOF
{
  cat $SIM/head.sh
  sed -n '/^($/,$p' $HERE/nbt-aa-boot.sh | tr -d '\r' |
    sed -e "s|/fs/ram3|$SIM/ram3|g" -e 's|^    sleep 5$|    step|' -e 's|^) </dev/null >/dev/null 2>&1 &$|)|'
} > $SIM/run.sh
$SH $SIM/run.sh
want 1 0 0 'limit: nothing before the first state'
want 31 30 0 'limit: a copy at each of the first 30 changes'
want 32 30 0 'limit: the 31st change gets none'
want 59 30 0 'limit: none for the rest of the 60 passes'
want 60 32 0 'limit: the 60 passes are over: one copy for the changes left out, one for the change of this pass'
want 88 60 0 'limit: the next 60 passes: 30 copies with those two'
want 89 60 0 'limit: then none again'
want 119 60 0 'limit: none until these 60 passes are over'
want 120 62 0 'limit: and the same again'
check 'limit: every change is in states.txt (124) with two "paused" and two "left out" lines' "test \`grep -c 'state=connecting' $L/states.txt\` = 124 -a \`grep -c 'copies paused: 30 in 5 minutes' $L/states.txt\` = 2 -a \`grep -c 'copy for the changes left out' $L/states.txt\` = 2"
check 'a log cut by the service: the tail on flash goes across the cut (390 old lines, then the 10 new ones)' "test \`wc -l < $L/carplay-last.log\` = 400 && sed 1q $L/carplay-last.log | grep -q 'before the cut 111\$' && tail -1 $L/carplay-last.log | grep -q 'after the cut 10\$'"
check 'native.log whole, and the end of its part before the cut' "grep -q 'new native line' $L/native.log && grep -q 'old native line' $L/native-before.log"
check 'a log without a part before a cut is copied as before' "grep -q 'knob line' $L/knob-tail.log && test \`wc -l < $L/knob-tail.log\` = 1"
check 'after the first cut of a log (only .head): the tail goes across the cut (195 old lines, then the 5 new ones)' "test \`wc -l < $L/nbt_decoder-last.log\` = 200 && sed 1q $L/nbt_decoder-last.log | grep -q 'decoder head 106\$' && tail -1 $L/nbt_decoder-last.log | grep -q 'decoder new 5'"
check '  and of a log copied whole the part before the cut is kept' "grep -q 'capture new line' $L/capture-last.log && grep -q 'capture head line' $L/capture-before.log"
check 'a log without a cut: the part left by an earlier log is removed' "grep -q 'hwvideo new line' $L/hwvideo-last.log && test ! -e $L/hwvideo-before.log"
check 'limit: the heartbeat file is written with the copies, not at each of the 124 changes' "test \`wc -l < $SIM/beats\` -ge 60 -a \`wc -l < $SIM/beats\` -le 70"
check 'limit: the fingerprint was written once' "test \`grep -c '^written: ' $L/fingerprint.txt\` = 1 -a \`grep -c '^--- our programs' $L/fingerprint.txt\` = 1"
rm -r $SIM
if test $bad = 0; then echo 'ALL OK'; else echo 'FAILED'; exit 1; fi
