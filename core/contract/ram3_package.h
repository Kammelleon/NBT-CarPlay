/* SPDX-License-Identifier: GPL-3.0-only
 * Files in /fs/ram3 that start, place and log the package. */
#ifndef CORE_CONTRACT_RAM3_PACKAGE_H
#define CORE_CONTRACT_RAM3_PACKAGE_H

/* The RAM disk; everything here is gone after a restart. */
#define RAM3_ROOT "/fs/ram3"
/* The service's folder: program copies, mode flags, fifos, logs. Made by boot.sh. */
#define RAM3_RUNTIME "/fs/ram3/nbt-aa-native"
/* H.264 from the phone session to the decoder. Made by the supervisor. */
#define RAM3_ANNEXB_FIFO "/fs/ram3/nbt-aa-native/annexb.fifo"
/* Controller key lines from knob to the phone session. Made by the supervisor. */
#define RAM3_INPUT_FIFO "/fs/ram3/nbt-aa-native/input.fifo"
/* Use nbt_decoder, not the old video path. Set by boot.sh. */
#define RAM3_DECODER_MODE "/fs/ram3/nbt-aa-native/decoder.mode"
/* The phone's route guidance; written by the phone sessions, read by cluster. */
#define RAM3_NAV_STATE "/fs/ram3/nbt-aa-native/nav.state"
/* Link to the slot folder (a or b) of this start. Made by the loader. */
#ifndef RAM3_SLOT
#define RAM3_SLOT "/fs/ram3/nbt-aa-slot"
#endif
/* running= and selected= lines from the loader, for the plugin. */
#ifndef RAM3_SLOT_INFO
#define RAM3_SLOT_INFO "/fs/ram3/nbt-aa-slot-info"
#endif
/* Slot and attempt id of the loader's latest load in this boot. Written by the loader, read by it. */
#ifndef RAM3_LOADED
#define RAM3_LOADED "/fs/ram3/nbt-aa-loaded"
#endif
/* The stability notice while a new slot proves itself: "checking <end>" or "validated <end>", monotonic seconds.
 * Written by the plugin, read by nbt_decoder and the supervisor. */
#define RAM3_NOTICE "/fs/ram3/nbt-aa-notice"
/* boot.sh saw this start; began inside says when. */
#define RAM3_START "/fs/ram3/nbt-aa-start"
/* Restart guard result of boot.sh: ok or blocked. */
#define RAM3_GUARD "/fs/ram3/nbt-aa-guard"
/* Persistent session logs are on for this start. Set by boot.sh, read by the plugin. */
#define RAM3_LOGGING "/fs/ram3/nbt-aa-logging"
/* boot.sh's own log. */
#define RAM3_BOOT_LOG "/fs/ram3/nbt-aa-boot.log"
/* The HMI plugin's log, at most 64 KB. */
#define RAM3_PLUGIN_LOG "/fs/ram3/nbt-aa-plugin.log"
/* nbt_cluster's output, sent there by boot.sh. */
#define RAM3_CLUSTER_LOG "/fs/ram3/nbt-cluster.log"
/* nbt_reset's output when the plugin runs it. */
#define RAM3_REBOOT_LOG "/fs/ram3/nbt-reboot.log"
/* nbt_reset's exit code, polled by the plugin. */
#define RAM3_REBOOT_RC "/fs/ram3/nbt-reboot.rc"
/* Lock folder: one gpu-watch.sh per start. */
#define RAM3_GPU_WATCH_LOCK "/fs/ram3/nbt-gpu-watch.lock"
/* Never created: a trace-only knob's key lines go nowhere. */
#define RAM3_TRACE_FIFO "/fs/ram3/nbt-trace-dummy.fifo"

#endif
