/* SPDX-License-Identifier: GPL-3.0-only
 * Files in /fs/ram3 about calls, the phone's lists and its Bluetooth link. */
#ifndef CORE_CONTRACT_RAM3_PHONE_H
#define CORE_CONTRACT_RAM3_PHONE_H

/* The car's own telephone call is up, set by knob. */
#define RAM3_CALL "/fs/ram3/nbt-aa-call"
/* The iPhone reports a call, from ringing to the end. */
#define RAM3_PHONECALL "/fs/ram3/nbt-aa-phonecall"
/* The iPhone's call: status, direction, number, name. */
#define RAM3_CP_CALL "/fs/ram3/nbt-cp-call"
/* One command from knob for the iPhone: dial, end or redial. */
#define RAM3_CP_CMD "/fs/ram3/nbt-cp-cmd"
/* The iPhone's favourites, one per line. */
#define RAM3_CP_FAVOURITES "/fs/ram3/nbt-cp-favourites"
/* The iPhone's recent calls, one per line. */
#define RAM3_CP_RECENTS "/fs/ram3/nbt-cp-recents"
/* The iPhone's signal strength, 0 to 5. */
#define RAM3_CP_SIGNAL "/fs/ram3/nbt-cp-signal"
/* The iPhone's track: title, artist, place in the queue. */
#define RAM3_CP_NOWPLAYING "/fs/ram3/nbt-cp-nowplaying"
/* CarPlay asks knob for call audio: ring, scenario or call, every second. */
#define RAM3_CP_TEL_WANT "/fs/ram3/nbt-cp-tel-want"
/* knob's answer to that request. */
#define RAM3_CP_TEL_HAVE "/fs/ram3/nbt-cp-tel-have"
/* What knob holds for calls, released by its next start. */
#define RAM3_CP_TEL_HELD "/fs/ram3/nbt-cp-tel-held"
/* Another phone holds the car's telephone; CarPlay backs off. */
#define RAM3_CP_TEL_FOREIGN "/fs/ram3/nbt-cp-tel-foreign"
/* The phone key was pressed: open CarPlay's Phone app. */
#define RAM3_CP_UI "/fs/ram3/nbt-cp-ui"
/* on or off for this start; off means calls only over CarPlay. Set by boot.sh. */
#define RAM3_CP_BT_MODE "/fs/ram3/nbt-cp-bt-mode"
/* CarPlay holds this Bluetooth address; the car's Bluetooth audio stays off for it. */
#define RAM3_BT_OFF "/fs/ram3/nbt-aa-bt-off"
/* The car's own Bluetooth address, written by knob for CarPlay. */
#define RAM3_BT_OWN_ADDR "/fs/ram3/nbt-bt-own-addr"
/* knob already handled the first phone session of this start. */
#define RAM3_FAV_DONE "/fs/ram3/nbt-aa-fav-done"
/* The last session knob handled, so a restarted knob does not repeat it. */
#define RAM3_SESSION_DONE "/fs/ram3/nbt-aa-session-done"
/* Waiting for Trust on the iPhone; nothing reads it. */
#define RAM3_CARPLAY_TRUST "/fs/ram3/nbt-carplay-trust"
/* nbt_carplay_probe's pair record folder. */
#define RAM3_CARPLAY_PAIR "/fs/ram3/carplay-pair"
/* Certificate nbt_carplay_probe read from the Apple chip. */
#define RAM3_ACP_CERT "/fs/ram3/acp-cert.der"

#endif
