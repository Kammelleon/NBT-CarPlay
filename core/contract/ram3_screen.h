/* SPDX-License-Identifier: GPL-3.0-only
 * Files in /fs/ram3 that decide what is on the screen and where keys go. */
#ifndef CORE_CONTRACT_RAM3_SCREEN_H
#define CORE_CONTRACT_RAM3_SCREEN_H

/* Session status lines from the supervisor every 2 s; stale means the service is down. */
#define RAM3_STATE "/fs/ram3/nbt-aa-state"
/* Connection stage text for the page; ready once the first picture came. */
#define RAM3_STEP "/fs/ram3/nbt-aa-step"
/* The phone page is not on screen, so the picture is hidden. Set by knob and the plugin. */
#define RAM3_HIDDEN "/fs/ram3/nbt-aa-hidden"
/* Asks the plugin to show the phone page; the text says why. */
#define RAM3_SHOW "/fs/ram3/nbt-aa-show"
/* The phone page was opened; in gate mode the supervisor waits for it. */
#define RAM3_REQUEST "/fs/ram3/nbt-aa-request"
/* A key from knob to leave the picture for iDrive; taken by the plugin. */
#define RAM3_LEAVE "/fs/ram3/nbt-aa-leave"
/* The phone key was pressed with CarPlay; its code tells the plugin what to do. */
#define RAM3_PHONE_BACK "/fs/ram3/nbt-aa-phone-back"
/* Key bits (01 MENU, 02 BACK) the plugin asks knob to send to iDrive. */
#define RAM3_HMI_KEY "/fs/ram3/nbt-aa-hmi-key"
/* The HMI plugin was destroyed; knob stops polling it. */
#define RAM3_HMI_DOWN "/fs/ram3/nbt-aa-hmi-down"
/* knob kept MENU or a long BACK for iDrive; the plugin leaves the full-screen view. */
#define RAM3_TUIKEY "/fs/ram3/nbt-aa-tuikey"
/* The plugin is back in the normal view; knob may send the kept key again. */
#define RAM3_REKEY "/fs/ram3/nbt-aa-rekey"
/* knob redirected a key; if iDrive jumps within 3 s the plugin sends BACK. */
#define RAM3_REDIRECT "/fs/ram3/nbt-aa-redirect"
/* The phone's car icon was pressed; knob sends MENU. */
#define RAM3_OEM "/fs/ram3/nbt-aa-oem"
/* The DPI changed in a session: the supervisor connects the phone again. */
#define RAM3_RECONNECT "/fs/ram3/nbt-aa-reconnect"
/* The DPI boot.sh started the service with, the default of the DPI gauge. */
#define RAM3_DPI_BOOT "/fs/ram3/nbt-aa-dpi-boot"
/* The trip overlay box is switched off. */
#define RAM3_PANEL_OFF "/fs/ram3/nbt-aa-panel-off"
/* The trip overlay box shows its second page. */
#define RAM3_PANEL_PAGE2 "/fs/ram3/nbt-aa-panel-page2"
/* the emulator's overlay bitmap, read by its guest GL bridge */
#define RAM3_OVERLAY "/fs/ram3/nbt-overlay.bin"
/* Copy of CDS hmi.display, written by the plugin; nothing reads it. */
#define RAM3_HMIDISPLAY "/fs/ram3/nbt-aa-hmidisplay"
/* Copy of CDS driving.keyPosition, written by the plugin; nothing reads it. */
#define RAM3_KEYPOSITION "/fs/ram3/nbt-aa-keyposition"

#endif
