# apps/knob

The `nbt_knob` program and its helpers: the rotary knob and button input, the instrument cluster and the Bluetooth
audio and phone parts of the head unit.

## Cluster lists (kombi_list.hpp)

The instrument cluster is the MOST function block CA "KombiMiscFkts", instance 00, device 0101. iDrive's HMI sends it
the steering wheel's phone list, the call screens, the radio's station list and the track skip list. The layouts are
read from the HMI's encoders (CStbKombiMiscFkts: CKIListInfo, CKIListContent, CKIListPosition) and match the HMI's
messages byte for byte in a trace taken with `nbt_knob --trace --notify CA`. A list sent from our own MOST device is
shown by the cluster exactly like the HMI's.

One list is three Status messages to the cluster, in the HMI's order, with a new list id for every new content.

C02 KIListContent (transmission type 1): `00 00 00`, the rows, an end row.

- Row: `[tag u16, 1-based][list id][content type][text format 1][text format 2][text][symbol]`.
- Content type: 01 station-list row, 02 text row, 03 symbol-only row (the skip list's arrows).
- Text format 1: 00 selectable, 01 an information line. Text format 2: 01 (02 on the skip list's top row).
- Text: `00`, UTF-16BE, `00 00`. The HMI cuts its texts at 25 characters.
- Symbol: 00 none, 01 previous, 02 next.
- End row: `ff ff [list id] ff ff ff 00 00 00 ff`.

C03 KIListPosition: `[list id][rows u16][active row u16, 0 none][focus row u16, 0 none]`. The active row is the
station list's mark (the station playing). The HMI marks a new one with two messages: active 0, then the new row.

C01 KIListInfo (14 bytes): `[list id][format][phone][signal u16][00 x6][e3][e4][e5]`.

- Format: 01 station list, 03 media information / track skip, 08 phone list, 09 call screen, 00 closed.
- Phone: 01 with a connected phone (the cluster then shows its signal bars), signal is its strength.
- e3: 03 a selection list, 04 a short information / action list.
- e4: a variant. Call screen: 03 dialling, 02 incoming, 01 ended. Track skip: 04. Otherwise 01.
- e5: 02 telephone, 03 entertainment (the symbol top left).

Closing a list: an empty C02, a C03 of zeros and a C01 with format 00 (the signal stays), each with a new list id.

## Log time stamp (log_stamp.hpp)

The time in front of every log line is the time since the head unit started (CLOCK_MONOTONIC). It is written like the
CarPlay session log writes it (seconds in five digits, then milliseconds), so a key press can be put next to a line of
the session log. One line may be built by several calls, so the time is written only where a line begins. Only the
text in front of a line changes. With `g_stamp = false` the output is exactly what printf would print.
