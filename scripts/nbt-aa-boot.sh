#!/bin/sh
# Android Auto on the original NBT: start the service from the PERSISTENT package (installed by car-aa-autostart-install.sh).
# Started by the "Android Auto" HMI plugin (libNbtAndroidAuto.so) ~15 s after the HMI loaded it, and again when the page
# is opened while the service is not running. Also usable by hand: sh /var/opt/hmi/data/rw/NbtAndroidAutoRT/boot.sh
# Hardware video path (VideoApp, car-proven 2026-11-07), iDrive controller (nbt_knob), RAM only at runtime.
# Disable the automatic start: touch /var/opt/hmi/data/rw/NbtAndroidAutoRT/disabled
P=/var/opt/hmi/data/rw/NbtAndroidAutoRT
R=/fs/ram3/nbt-aa-native
LOG=/fs/ram3/nbt-aa-boot.log
exec >> $LOG 2>&1
echo "=== boot.sh `date`"
# Emergency switch without a laptop (2026-12-08): a USB stick that has, in its top folder, a file whose name starts
# with NBTAAOFF (any case, any ending, empty is fine) switches the whole package off for good: the service (the file
# "disabled") and the menu entry (the plugin's manifest is moved out of the plugin folder to $P/manifest.off, so iDrive
# does not load the plugin at its next start: HmiMain3D looks for ".manifest" files under "/Plugins/", and a plugin
# folder without its manifest is what a first installation leaves for a moment, the manifest is written last).
# The stick's place: BMW's own files name two, and which one this head unit uses for a stick is not known, so both are
# looked at: /fs/usb* (/etc/mcd.cfg; /fs/usb0 in /opt/sys/bin/mc-upload.sh, /opt/sys/etc/SPOT/srm_startup.cfg and
# /opt/car/bin/run_performancetest.sh) and /mnt/umass* (/etc/mcd.cfg; mc-upload.sh looks there for a folder in a
# stick's top folder).
# Looked for here, before anything else, and every 5 s during the first 3 minutes of a start of the head unit (a stick
# the head unit mounts later; that only marks the package as off for the next start and stops nothing that runs).
# What was really written is checked and logged; the look every 5 s goes on until it worked.
# On again: take the stick out, then "Install / Update" in the installer.
# NOT car-tested: when the head unit mounts a stick compared with the start of this script, and iDrive's start with
# the manifest moved away.
PL=/var/opt/hmi/data/rw/Plugins/NbtAndroidAuto
stick_off() {
  for f in /fs/usb*/[Nn][Bb][Tt][Aa][Aa][Oo][Ff][Ff]* /mnt/umass*/[Nn][Bb][Tt][Aa][Aa][Oo][Ff][Ff]*; do
    if test -f "$f"; then return 0; fi
  done
  return 1
}
switch_off() {
  touch $P/disabled
  if test -f $PL/NbtAndroidAuto.manifest; then mv $PL/NbtAndroidAuto.manifest $P/manifest.off; fi
  if test -e $P/disabled -a ! -e $PL/NbtAndroidAuto.manifest; then
    echo "`date` switched off by a USB stick with NBTAAOFF ($1)" >> $P/boot.guard.log
    return 0
  fi
  echo "`date` USB stick with NBTAAOFF ($1): the switch-off could NOT be written" >> $P/boot.guard.log
  return 1
}
if stick_off; then
  if switch_off 'seen at the start'; then
    echo 'USB stick with NBTAAOFF: the package is switched off (service and menu entry). On again: take the stick out, then "Install / Update" in the installer.'
  else
    echo 'USB stick with NBTAAOFF: the switch-off could NOT be written. Nothing is started in this run.'
  fi
  exit 0
fi
# Start history (2026-12-08), once per start of the head unit (/fs/ram3 is empty then): when the start before began,
# when it was last seen and in which state, from the file "alive" that the loop at the end rewrites (after 0, 15 and
# 30 s, 1, 2, 3 and 5 minutes, then every 5 minutes, and whenever the service's state changes). It tells a head unit
# that restarts every few minutes (GitHub #53, #29: no data at all) from normal use, which the restart guard below
# cannot see: it only counts starts that end within 3 minutes. Only written and read; nothing is decided from it.
# The last 40 starts are kept.
# mkdir is the test and the mark in one step, so two runs of this script at the same moment cannot both be the first.
if mkdir /fs/ram3/nbt-aa-start 2>/dev/null; then
  date '+%Y-%m-%d %T' > /fs/ram3/nbt-aa-start/began
  before=`cat $P/alive 2>/dev/null`
  # the old measurement goes only once it is in the history
  if echo "`cat /fs/ram3/nbt-aa-start/began` start; guard `cat $P/boot.guard 2>/dev/null || echo none`; the start before: ${before:-no alive file}" >> $P/boot.history; then
    rm -f $P/alive
  fi
  tail -40 $P/boot.history > $P/boot.history.tmp && mv $P/boot.history.tmp $P/boot.history
  # the stick, once more every 5 s for 3 minutes
  ( n=0
    while test $n -lt 36; do
      sleep 5
      if stick_off; then
        if switch_off 'seen later'; then break; fi
      fi
      n=$((n+1))
    done ) </dev/null >/dev/null 2>&1 &
fi
# The restart guard runs before everything else of this script, also before the hands-free library link
# below (a head unit that restarts again and again must not get that link either); not while the package is
# disabled.
if test ! -e $P/disabled; then
# Restart guard (2026-12-07; GitHub #82: a head unit that restarted about 6 s after every CarPlay session start, every
# 40 s with the iPhone plugged in while it started; nobody gets a command in by SSH in between). Counted per start of
# the head unit (/fs/ram3 is empty then), not per run of this script, which also runs for "Restart Android Auto" and
# when the page is opened. A start is "fast" until the service has been started for 3 minutes. After 3 fast starts in
# a row the next start goes without the service, so the phone can be unplugged in peace; the start after that tries
# again. If that happens twice with no good start in between, the service stays off until boot.guard is removed:
# "Install / Update" in the installer does that, or  rm $P/boot.guard
# boot.guard: "<fast starts in a row> <starts skipped>". boot.guard.log: one line per skipped start.
G=$P/boot.guard
GR=/fs/ram3/nbt-aa-guard
if test -e $GR; then
  if test "`cat $GR`" = blocked; then echo 'restart guard: no service in this start of the head unit'; exit 0; fi
else
  fast=0; skipped=0
  if test -f $G; then read fast skipped < $G; fi
  case "$fast" in ''|*[!0-9]*) fast=0 ;; esac
  case "$skipped" in ''|*[!0-9]*) skipped=0 ;; esac
  if test $skipped -ge 2; then
    echo blocked > $GR
    echo "restart guard: the head unit kept restarting right after the service started, also after a start without it. The service stays off. Unplug the phone. On again: \"Install / Update\" in the installer, or rm $G"
    exit 0
  fi
  if test $fast -ge 3; then
    skipped=$((skipped+1))
    echo "0 $skipped" > $G.tmp && mv $G.tmp $G
    echo blocked > $GR
    echo "`date` 3 starts of the head unit in a row ended within 3 minutes of the service's start: one start without the service (number $skipped)" >> $P/boot.guard.log
    echo 'restart guard: 3 starts of the head unit in a row ended within 3 minutes of the service start. This start goes without the service; unplug the phone. The next start tries again.'
    exit 0
  fi
  fast=$((fast+1))
  echo "$fast $skipped" > $G.tmp && mv $G.tmp $G
  echo ok > $GR
  echo "restart guard: fast starts in a row $fast, skipped $skipped"
  # up for 3 minutes: a good start, all forgotten
  ( sleep 180; echo '0 0' > $G.tmp && mv $G.tmp $G ) </dev/null >/dev/null 2>&1 &
fi
# end of the restart guard
fi
# A disabled package starts nothing and links nothing (2026-12-08): before, the hands-free library link below was still
# made with "Maintain Bluetooth" ticked, although nothing of the package would use it. The restart guard above leaves
# before that link for the same reason. The installer's first step ("menu entry only") relies on this.
if test -e $P/disabled; then echo 'disabled'; exit 0; fi
# CarPlay calls in the car's call audio (docs/CARPLAY.md): at every boot the shim is linked as natp's liba2i_client.so
# (process manager link, memory only) before the starter launches natp, which waits for the HMI. Guard: a2i-shim.trying
# is written before the link and removed once natp has run 60 s with the shim; still there at a boot (that boot did not
# get so far: a natp failing with the shim may reset the head unit), this boot goes without the shim and removes it, so
# the next one tries again. a2i-shim.off: never (a2i-shim.sh off / on).
# "Maintain Bluetooth" (iDrive's Advanced page, 2026-12-03; ticked: maintain-bt-on in the package; off by default since
# 2026-12-03, user): ticked = as before; unticked = the CarPlay-only call mode (docs/CARPLAY.md): the iPhone's calls through the car's
# own ring and call connections without Bluetooth, and the shim is not linked at all. Decided once per boot, like the
# link (natp loads its libraries at its start): /fs/ram3/nbt-cp-bt-mode says "on" or "off" for the whole boot (a
# change on the page applies after a reboot); nbt_knob and nbt_carplay read it.
if test ! -e /fs/ram3/nbt-cp-bt-mode; then
  if test -e $P/maintain-bt-on; then echo on > /fs/ram3/nbt-cp-bt-mode; else echo off > /fs/ram3/nbt-cp-bt-mode; fi
  echo "Maintain Bluetooth: `cat /fs/ram3/nbt-cp-bt-mode` for this boot"
fi
# The kill switch of the CarPlay-only call mode, without reinstalling: NBT_CP_TEL=0 in the environment (nbt_knob,
# nbt_carplay), also set from the package file cp-tel.off; Maintain Bluetooth off then behaves as on, without the shim.
if test -e $P/cp-tel.off; then export NBT_CP_TEL=0; echo "cp-tel.off: NBT_CP_TEL=0"; fi
if test "`cat /fs/ram3/nbt-cp-bt-mode`" = off; then
  echo "a2i-shim: not linked (Maintain Bluetooth off)"
elif test -e $P/a2i-shim.off; then
  echo "a2i-shim: off (a2i-shim.off)"
elif pidin -p natp arg 2>/dev/null | grep -q natp; then
  echo "a2i-shim: natp already running, not linked"
elif test -e $P/a2i-shim.trying; then
  rm -f $P/a2i-shim.trying
  echo "a2i-shim: the last boot with it did not get natp through 60 s: not linked this time"
elif test -f $P/libnbt_a2i_shim.so; then
  touch $P/a2i-shim.trying
  if ln -sP $P/libnbt_a2i_shim.so /opt/speech/lib/liba2i_client.so; then
    echo "a2i-shim: linked before natp"
    (sleep 60
     if pidin -p natp mem 2>/dev/null | grep -q nbt-a2i-real; then
       rm -f $P/a2i-shim.trying
       echo "a2i-shim: natp runs with it"
     else
       echo "a2i-shim: natp not running with it after 60 s"
     fi) &
  else
    rm -f $P/a2i-shim.trying
  fi
fi
if test -e $P/disabled; then echo 'disabled'; exit 0; fi
if test -e $R/service.lock; then echo 'service already running (lock)'; exit 0; fi
mkdir -p $R
chmod 700 $R
for f in native_service oneplus_native nbt_knob nbt_hwvideo decode_runner accessory_window fifo_http; do
  cp $P/$f $R/$f && chmod 700 $R/$f
done
# io-nme's global options as they are at boot, saved by decode_runner on its first start (2026-11-12, see
# nbt_decode_runner.c): a new boot takes a new copy
rm -f $R/nme-options.saved $R/nme-options.saved.tmp
cp $P/cert.pem $P/key.pem $P/ca.pem $R/ && chmod 600 $R/*.pem
cp /opt/mm/bin/NmeCmdLine /opt/mm/lib/cinemo/cinemo_classes.xml /opt/mm/lib/cinemo/cinemo_links.xml $R/
chmod 700 $R/NmeCmdLine
touch $R/hw.mode
# optional sharper picture: phone sends 1280x720 (touch $P/res720 to enable, rm to go back to 800x480)
rm -f $R/res720
if test -e $P/res720; then touch $R/res720; echo 'res720 on'; fi
rm -f $R/wal.args $R/shadow.path
# No gate (user 2026-11-12): the phone is taken at once, the session runs in the background and the picture stays hidden
# (/fs/ram3/nbt-aa-hidden) until the Android Auto page is opened. The old behaviour (phone only after the page was opened
# once): touch $P/gate-on ("Connect automatically" unticked in iDrive's menu; native_service looks at it before every
# connection, so this copy only matters for older native_service builds)
rm -f $R/gate.mode
if test -e $P/gate-on; then touch $R/gate.mode; echo 'gate on'; fi
# Decoder mode (2026-11-18): nbt_decoder (FFmpeg decoder, the car's video path, src/android_auto/decoder), used whenever
# it is installed, at 60 fps. touch $P/decoder.off = old picture path (Cinemo), touch $P/decoder.30fps = ask the phone for
# 30 fps, $P/decoder.args = extra arguments, $P/decoder.stale = ms without a picture before its window hides (default
# 5000). In $R, decoder.mode and decoder.60fps tell native_service and nbt_knob.
# A running nbt_decoder (decoder.pid, native_service) outlives service restarts (2026-11-24: its car stream works once per
# boot): its program file stays, a new one in the package runs after a reboot.
rm -f $R/decoder.mode $R/decoder.60fps $R/decoder.bgvideo $R/decoder.args $R/decoder.stale $R/decoder.delay $R/decoder.720
test -e $R/decoder.pid || rm -f $R/nbt_decoder
rm -f $R/decoder.hw $R/decoder.hwfail
if test -f $P/nbt_decoder -a ! -e $P/decoder.off; then
  test -e $R/decoder.pid || { cp $P/nbt_decoder $R/nbt_decoder && chmod 700 $R/nbt_decoder; }
  test -x $R/nbt_decoder && touch $R/decoder.mode
  test -e $P/decoder.30fps || touch $R/decoder.60fps
  test -e $P/decoder.bgvideo && touch $R/decoder.bgvideo   # keep decoding while the page is not on screen (as before 2026-11-25)
  test -f $P/decoder.args && cp $P/decoder.args $R/decoder.args
  test -f $P/decoder.stale && cp $P/decoder.stale $R/decoder.stale
  test -e $P/decoder.800 || touch $R/decoder.720       # full screen 1280x720, top 480 rows 1:1 (default; touch $P/decoder.800 = 800x480 stretched)
  test -e $P/decoder.sw || touch $R/decoder.hw         # the car's hardware H.264 decoder (default since 2026-11-27; $P/decoder.sw = FFmpeg on the CPU, "Use software decoder" in iDrive's menu)
  test -f $P/decoder.delay && cp $P/decoder.delay $R/decoder.delay   # seconds after "MARKER HMIReady" at boot (default 2)
  echo "video: nbt_decoder (`test -e $R/decoder.60fps && echo 60 || echo 30` fps)"
fi
# CarPlay mode (2026-11-23, docs/CARPLAY.md): with nbt_carplay installed, an iPhone gets CarPlay through the same
# decoder and window (decoder mode only). touch $P/carplay.off = Apple devices left alone, as before.
rm -f $R/nbt_carplay
if test -f $P/nbt_carplay -a ! -e $P/carplay.off -a -e $R/decoder.mode; then
  cp $P/nbt_carplay $R/nbt_carplay && chmod 700 $R/nbt_carplay && echo "CarPlay: nbt_carplay"
fi
DPI=140
if test -f $P/vid.dpi; then DPI=`sed 1q $P/vid.dpi`; fi
# picture mode (car-tested 2026-11-08), one flag file in $P, none = classic 800x300 stretched to the whole display:
#   anamorph   whole 800x480 canvas, phone told pixels are 1.6x wide, stretched to 1280 horizontally only
#   center800  whole 800x480 canvas 1:1 in the middle, black bars left/right
#   split800   whole 800x480 canvas 1:1 at the left edge, iDrive split screen visible on the right
# These modes use the full 800x480 canvas: DPI 150 by default (the 800x300 DPI of 100 would make everything tiny),
# own value in $P/mode.dpi.
# Default without any flag: anamorph ("Breitbild" in the Android Auto page, which writes split800 or anamorph);
# $P/classic restores the old 800x300 picture.
rm -f $R/center800 $R/anamorph $R/split800
MODE=anamorph
for m in split800 center800 anamorph classic; do
  if test -e $P/$m; then MODE=$m; break; fi
done
if test $MODE != classic; then
  touch $R/$MODE; DPI=150                    # 140 -> 150 (user 2026-11-09: everything a bit bigger)
  if test -f $P/mode.dpi; then DPI=`sed 1q $P/mode.dpi`; fi
fi
echo "picture mode $MODE, dpi $DPI"
cd $R
NBT_VID_DPI=$DPI NBT_VID_INSETS=0,180,0,0 LD_LIBRARY_PATH=/opt/mm/lib:/opt/mm/lib/cinemo:/lib:/usr/lib ./native_service </dev/null >$R/native.log 2>&1 &
echo "native_service started pid=$!"

# Android Auto turn-by-turn in the instrument cluster (arrow, distance, street, road shield, lanes; nbt_cluster draws only
# while the phone guides and yields to the iDrive navigation). Disable: touch $P/cluster-off
if test -f $P/nbt_cluster -a ! -e $P/cluster-off; then
  # stop a running copy first: a running binary cannot be overwritten (car 2026-11-10: "cp: Resource busy")
  slay nbt_cluster 2>/dev/null
  sleep 1
  cp $P/nbt_cluster $R/nbt_cluster && chmod 700 $R/nbt_cluster
  (cd $R; LD_LIBRARY_PATH=/opt/sys/lib:/lib:/usr/lib ./nbt_cluster </dev/null > /fs/ram3/nbt-cluster.log 2>&1 &)
  echo 'cluster guidance started'
fi

# Diagnostic logs on PERSISTENT storage (car 2026-11-07: after an Android Auto drop-out SSH only worked again after a
# restart, and the RAM logs were gone). Written only when the public state changes (connecting, running, draining, ...),
# so the flash sees a few small writes per session. The previous boot's set is kept as logs.prev.
L=$P/logs
rm -r $L.prev 2>/dev/null
if test -d $L; then mv $L $L.prev; fi
mkdir -p $L
# optional passive MOST trace of the cluster graphics terminal (FBlock 0x82) right after the start, when the NBT creates
# its drawing instances (touch $P/trace-most; writes $L/most-boot-82.txt, 4 minutes, observe only)
if test -e $P/trace-most -a -x $R/nbt_knob; then
  (cd $R; LD_LIBRARY_PATH=/opt/sys/lib:/lib:/usr/lib ./nbt_knob --trace --filter 82 --seconds 240 --fifo /fs/ram3/nbt-trace-dummy.fifo > $L/most-boot-82.txt 2>&1 &)
  echo 'most boot trace started'
fi
# iDrive graphics hang recorder (2026-11-26): snapshots every 20 s from the first NVRM wait on, see gpu-watch.sh
if test ! -e $P/gpu-watch.off -a -f $P/gpu-watch.sh; then
  sh $P/gpu-watch.sh </dev/null >/dev/null 2>&1 &
fi
# optional read-only observer for the cluster investigation (touch $P/trace-cluster; writes $L/cluster-trace.txt)
if test -e $P/trace-cluster -a -f $P/cluster-trace.sh; then
  sh $P/cluster-trace.sh 3600 </dev/null >/dev/null 2>&1 &
  echo "cluster trace started pid=$!"
fi
(
  # one copy of the RAM logs into $L; $1 = 1 adds what only the close watch (logs.fast, below) asks for
  # native_service cuts a log in RAM that passes 128 KB (log_guard) and keeps what it had: at the log's first cut as
  # <name>.head, at every later one as <name>.1. A tail taken right after a cut would be nearly empty, so:
  # the last $1 lines of log $2 together with the part before its last cut, as $L/$3
  cut_tail() {
    if test -f $2.1; then cat $2.1 $2; else cat $2.head $2; fi 2>/dev/null | tail -$1 > $L/$3
  }
  # for a log that is copied whole: the end of the part before its last cut as $L/$2; no such part: no $L/$2 (one
  # left by a log before this one would be taken for this one's)
  cut_part() {
    if test -f $1.1; then tail -200 $1.1 > $L/$2 2>/dev/null
    elif test -f $1.head; then tail -200 $1.head > $L/$2 2>/dev/null
    else rm -f $L/$2; fi
  }
  keep() {
    cp /fs/ram3/nbt-aa-plugin.log /fs/ram3/nbt-aa-boot.log $R/native.log $L/ 2>/dev/null
    cut_part $R/native.log native-before.log
    for k in capture decoder hwvideo; do
      f=`ls -t $R/$k-*.log 2>/dev/null | sed 1q`
      if test -n "$f"; then
        cp $f $L/$k-last.log
        cut_part $f $k-before.log
      fi
    done
    # nbt_decoder-N.log and carplay-N.log do not match the names above: the end of the newest of each, and
    # nbt_decoder's arguments (which decoder ran)
    f=`ls -t $R/nbt_decoder-*.log 2>/dev/null | sed 1q`
    if test -n "$f"; then cut_tail 200 $f nbt_decoder-last.log; fi
    f=`ls -t $R/carplay-*.log 2>/dev/null | sed 1q`
    if test -n "$f"; then cut_tail 400 $f carplay-last.log; fi
    cp $R/decoder.argv $L/ 2>/dev/null
    cut_tail 200 $R/knob.log knob-tail.log
    tail -100 /fs/ram3/nbt-cluster.log > $L/cluster-tail.log 2>/dev/null
    # the system log once into RAM, then cut three ways
    sloginfo > $R/slog.now 2>/dev/null
    grep -e DisplayManagerScreen -e nvideocapture -e 'WindowVisible' -e 'zorder' -e 'NVRM' -e watchdog -e nme -e Nme -e NME -e udio $R/slog.now | tail -60 > $L/slog-tail.txt
    # the head unit's own handling of an iPhone on USB (io-fs-media, the Apple chip) and of Bluetooth
    grep -e medialaunch -e EHCI -e ipod_i2c -e 'Reading reg' -e 'BT-Service' $R/slog.now | tail -80 > $L/slog-usb.txt
    # layer 1024 (the picture) whenever it is anything but "stays off"
    grep -e 'EARLYVIDEO: ' $R/slog.now | grep -v -e ': 0 => 0' | tail -20 > $L/slog-wal.txt
    # the head unit's software version: only early in a start is the line still in the system log
    if test ! -s $L/slog-version.txt; then grep 'Application Version' $R/slog.now | sed 3q > $L/slog-version.txt; fi
    rm -f $R/slog.now
    if test "$1" = 1; then
      # what each thread of Connectivity waits for (BMW's watchdog resets the head unit when one of them hangs), the
      # free memory and the RAM disk's fill
      { date +%T; pidin info; df -k /fs/ram3; pidin -p Connectivity; } > $L/system-now.txt 2>&1
    fi
  }
  # The unit's fingerprint (logs/fingerprint.txt), once per start of the service: what a report needs and hardly
  # anyone states (which package, which switches are set, what is missing, the head unit's clock: Android Auto fails
  # with the year 2000). Only facts that cannot name the car or a phone: no serial numbers, no names, no addresses;
  # version.txt and the folder's listing are what the installer has always put into its zip.
  {
    echo "written: `date '+%Y-%m-%d %T'`"
    echo "package: `cat $P/VERSION 2>/dev/null`"
    echo "restart guard: `cat $P/boot.guard 2>/dev/null || echo none`"
    if test -s /fs/ram3/nbt-aa-plugin.log; then echo 'menu entry: loaded by iDrive in this start of the head unit'
    else echo 'menu entry: NOT loaded by iDrive in this start of the head unit (no plugin log)'; fi
    echo '--- iDrive version.txt'
    cat /opt/hmi/data/ro/version.txt 2>&1
    echo '--- package folder'
    ls -l $P 2>&1
    echo '--- programs (cksum)'
    for f in $P/*; do if test -f $f -a -x $f; then cksum $f; fi; done 2>&1
    echo '--- free space (KB)'
    df -k /fs/ram3 $P 2>&1
  } > $L/fingerprint.txt 2>&1
  last=''
  seen=''
  hot=0
  beat=0
  n=0
  # the limit of the copies (below): passes in the present 5 minutes, copies in them, a copy still owed
  win=0
  used=0
  owed=0
  # as before: until the first state is there the loop runs without the service's lock
  while test -e $R/service.lock -o -z "$seen"; do
    # Besides the service's state, three more things count as a change, so a reset soon after reversing still leaves
    # the logs from just before it: the parking assistant's state, reverse gear in or out (2 in /fs/ram3/nbt-aa-gear;
    # not every gear, a copy per shift would be too many) and the picture hidden or not (/fs/ram3/nbt-aa-hidden).
    rev=0
    case "`cat /fs/ram3/nbt-aa-gear 2>/dev/null`" in *'"gear":2}'*) rev=1 ;; esac
    hid=0
    if test -e /fs/ram3/nbt-aa-hidden; then hid=1; fi
    st=`cat /fs/ram3/nbt-aa-state /fs/ram3/nbt-aa-pdc 2>/dev/null | tr '\n' ' '`
    if test -n "$st" -a -z "$seen"; then
      # the second half of the fingerprint, at the first state: which of our programs run (threads of each)
      {
        echo "--- our programs at the first state (`date +%T`): threads"
        pidin > $R/pidin.now 2>/dev/null
        for k in native_service nbt_knob nbt_cluster nbt_decoder nbt_hwvideo nbt_carplay oneplus_native; do
          echo "$k: `grep -c -e $k $R/pidin.now`"
        done
        rm -f $R/pidin.now
      } >> $L/fingerprint.txt 2>&1
    fi
    if test -n "$st"; then seen=1; fi
    s="${st}reverse=$rev hidden=$hid"
    # the heartbeat for the start history (top of this script): a few bytes on the flash, rarely, and with every copy
    # made at a change of the state (the logs go to the flash then anyway; so it has the same limit as those copies),
    # so the history names the state a start ended in
    case $n in
      0|3|6|12|24|36) hb=1 ;;
      *) hb=0; if test $((n % 60)) = 0; then hb=1; fi ;;
    esac
    n=$((n+1))
    # Close watch, only while $P/logs.fast exists (touch it for a test drive, remove it afterwards: every copy is about
    # 100 KB on the flash): a copy every 5 s for a minute after each change, and one a minute while a session runs.
    # Without it a reset by the watchdog, which changes nothing first, leaves no trace of its last minutes.
    fast=0
    if test -e $P/logs.fast; then fast=1; fi
    # The limit of the copies made at a change: at most 30 in 60 passes (5 minutes). A session that fails and starts
    # again every few seconds would otherwise put about 100 KB on the flash each time, for as long as the phone stays
    # plugged in. Normal use stays below it (car logs of 2026-12-06, two starts: at most 15 changes in any 5 minutes).
    # The changes left out still go to states.txt, and when the 5 minutes are over one copy makes up for them.
    # Not for the close watch (logs.fast): that one is asked for.
    win=$((win+1))
    if test $win -ge 60; then
      win=0
      used=0
      if test $owed = 1; then
        owed=0
        used=1
        echo "`date +%T` copy for the changes left out" >> $L/states.txt
        hb=1
        keep $fast
      fi
    fi
    if test -n "$st" -a "$s" != "$last"; then
      last="$s"
      hot=12
      beat=0
      echo "`date +%T` $s" >> $L/states.txt
      if test $fast = 1 -o $used -lt 30; then
        used=$((used+1))
        owed=0
        hb=1
        keep $fast
      else
        if test $owed = 0; then echo "`date +%T` copies paused: 30 in 5 minutes (the changes go on here)" >> $L/states.txt; fi
        owed=1
      fi
    elif test $fast = 1; then
      beat=$((beat+1))
      if test $hot -gt 0; then
        hot=$((hot-1))
        beat=0
        keep 1
      else
        case "$s" in
          *state=running*)
            if test $beat -ge 12; then
              beat=0
              echo "`date +%T` still: $s" >> $L/states.txt
              keep 1
            fi ;;
        esac
      fi
    fi
    if test $hb = 1; then
      echo "began `cat /fs/ram3/nbt-aa-start/began 2>/dev/null`, seen `date '+%Y-%m-%d %T'`, $s" > $P/alive.tmp && mv $P/alive.tmp $P/alive
    fi
    sleep 5
  done
  echo "`date +%T` service ended" >> $L/states.txt
) </dev/null >/dev/null 2>&1 &
