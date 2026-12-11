/* SPDX-License-Identifier: GPL-3.0-only
 * Files in /fs/ram3 with values read from the car. */
#ifndef CORE_CONTRACT_RAM3_CAR_H
#define CORE_CONTRACT_RAM3_CAR_H

/* CDS driving.gear from the plugin; "gear":2 is reverse. */
#define RAM3_GEAR "/fs/ram3/nbt-aa-gear"
/* CDS sensors.PDCStatus from the plugin (parking sensors). */
#define RAM3_PDC "/fs/ram3/nbt-aa-pdc"
/* CDS controls.headlights from the plugin; on means night mode. */
#define RAM3_HEADLIGHTS "/fs/ram3/nbt-aa-headlights"
/* Trip values from CDS (range, tank, temperatures), name and JSON per line. */
#define RAM3_TRIP "/fs/ram3/nbt-aa-trip"
/* CDS engine.torque from the plugin: sequence, monotonic ms and signed Nm. */
#define RAM3_TORQUE "/fs/ram3/nbt-aa-torque"
/* Trip values from the cluster, written by knob. */
#define RAM3_TRIPKOMBI "/fs/ram3/nbt-aa-tripkombi"
/* A short average speed runs; its start time in ms. Set by knob. */
#define RAM3_AVGSPEED "/fs/ram3/nbt-aa-avgspeed"
/* That average speed in km/h, written by the decoder for knob. */
#define RAM3_AVGSPEED_NOW "/fs/ram3/nbt-aa-avgspeed-now"
/* The last volume change for the decoder's volume popup, written by knob. */
#define RAM3_VOLUME "/fs/ram3/nbt-aa-volume"
/* left or right, from the supervisor, so the overlays avoid the phone's bar. */
#define RAM3_DRIVE_SIDE "/fs/ram3/nbt-aa-drive-side"
/* The car's driving side; nothing writes it yet. */
#define RAM3_DRIVE_SIDE_CAR "/fs/ram3/nbt-aa-drive-side-car"
/* Copy of CDS communication.currentCallInfo, written by the plugin; nothing reads it. */
#define RAM3_CALLINFO "/fs/ram3/nbt-aa-callinfo"

#endif
