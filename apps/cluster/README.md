# Cluster (nbt_cluster)

`nbt_cluster` shows the Android Auto (and CarPlay) turn-by-turn state in the instrument cluster. The cluster draws
the navigation graphics itself: the NBT remote-controls a graphics terminal in it over MOST (device 0x0101, FBlock
0x82 `HUDTerminal`, instance 00; see `docs/CLUSTER-HUDTERMINAL.md`).

`nbt_cluster.cpp` is one translation unit: it includes the `part_*.inc` files (one topic each) in a fixed order
and holds the result tap and `main`. The parts are not compiled on their own. qcc decides what to inline from the
whole translation unit and the order of its definitions, and separate files changed the x87 floating-point code
of the arrows, the pictures and `main`; as one unit the program builds byte for byte as before.

Usage: `nbt_cluster [--seconds N]`. It needs `LD_LIBRARY_PATH=/opt/sys/lib:/lib:/usr/lib` for the DSI library. It
reads `nav.state` (written by the session from the phone's navigation status) and `/fs/ram3/nbt-aa-state`.

## Commands

All commands are OpType 6 (StartResultAck), transmission type 4, payload = instance (u16) + parameters.

| FktID | Parameters | Meaning |
| --- | --- | --- |
| 204 | [inst][0 or 1] | visibility; instance 0x17 is the whole guidance area |
| 210 | [inst][01][ISO-8859-15 text][00] | text: 0x1A street (top line, right-aligned, about 15 characters), 0x1B distance (big, about 5 characters), 0x1C unit (small, about 3 characters) |
| 21D | [inst][item][03 filled or 02 line][n][n x (x i16, y i16)] | polygon or polyline; 0x1F is the junction-view plane, drawn in perspective, about 233 x 206, visible from y 70 down |
| 21B | [inst][colour 0..19] | colour of the following items |
| 219 | [inst][width] | line width; 0x06 is right, 0x16 is far too thick |
| 220 | [inst] | remove all items |
| 20E | [old inst][new inst] | swap two instances (double buffer of the 6WA) |
| 227 | [0x35][i32 value][i8 2] | distance bar |
| C05 | see Bitmaps | ImageAddBitmap |

The big distance font has no comma: "5,4" is shown as "5 4", so a point is sent. Text is ISO-8859-15 (umlauts work).

## Display logic

- The bottom shows the current step (Android Auto step 0) as the big arrow. Its distance is the bar: full from 1 km on,
  empty at the maneuver, no number.
- The top line shows the following step (step 1): its street goes to 0x1A. The phone sends no distance for it, so
  0x1B and 0x1C stay empty.
- The iDrive navigation has priority. A HUDTerminal result that matches none of our own commands of the last 8 seconds
  means the NBT draws a route itself. Its drawing results come in bursts (polygons 21D, buffer swaps 20E, cursor C06,
  bar 227, C09); only four or more within 3 seconds count, because single stray results made the program yield by
  mistake. Then nothing is sent until 20 seconds after the last such result.

## Cluster models

The program asks the cluster for its FktIDs (FktID 000, op C): they are packed 12-bit values, index 0 ends the list
000..end, then come pairs [start, end]. A 6WB has C01..C0A, a 6WA has C03..C0A. A 6WA also answers command C04 for
instance 0x17 with an error. Either finding selects the 6WA. `--6wa` and `--6wb` force a model.

- 6WB (the usual cluster): perspective arrow in plane 0x1F, street, road shield, lane row (0x23, 283 x 40) and
  distance bar.
- 6WA (extended black-panel cluster): a flat 2D arrow drawn alternately into the buffers 0x05 and 0x06 (BMW's own
  arrows sit in x 48..124, y 37..107, centre about 86,74), then 20E swaps to the new one; big distance 0x03, small
  unit 0x04, container 0x01. It has no street, road shield, lanes or distance bar.

## Arrow drawing

- The arrow outline is a thick path with an arrow head. At a joint the inner side meets in the miter point; when the
  turn is sharp the outer side is bevelled, because a miter at 135 degrees shoots far out and draws a big triangle.
- Plane 0x1F is in perspective: vertical distances look about half as long as horizontal ones, so vertical components
  are stretched by 1.5; without it the arrows look squashed and their upper part vanishes behind the horizon.
- Everything is raised by 32 units; lower arrows sat too low.
- A frame drawn on the very edge of an area is cut off; test frames sit 5 px inside.
- Lanes: the shapes are digits (as in the `lanes=` line of `nav.state`, for example `4h,1o,1o`: shape, then `h` for a
  lane to take). A lane to take is a filled arrow, the others an outline; grey was invisible.

## Bitmaps

ImageAddBitmap (C05) goes into the RoadIcon areas 0x18 and 0x19, which together are the whole top line, 305 x 44.
The size must match the area exactly (ImageGetSize answers `[inst][01][w u16][h u16]`); a 49 x 44 picture came out as
a striped band. Other areas: 0x1D and 0x1E 145 x 44, 0x21 and 0x1F 221 x 158, 0x23 and 0x24 283 x 40.

Parameters, sent on transmission type 1 (the asynchronous channel; on type 0 a bitmap above about 6 KB ends with
ErrorAck 0C, a segmentation error; type 4 gets no answer):

```
[inst u16][x u16][y u16][file type 1][1][0][bitmap id][RLE32 data]
```

A wrong 4th byte gives ErrorAck 06 04. The answer is ResultAck `[inst][bitmapId][p5]`.

Format NBT_RLE32 ("Bosch", file type 1), as the guidance viewer's `CGVRLE32Compressor` writes it
(NavigationGuidanceViewer_NV, 0x80f0972). Packets:

| Bytes | Meaning |
| --- | --- |
| [0x80 or n][A B G R] | n (2..127) times this pixel |
| [n][n x (A B G R)] | n (1..127) single pixels |

The rows follow each other without breaks and the stream is zero-padded to a multiple of 8 bytes (always at least one
byte of padding). The byte order on the wire is A B G R; with A R G B the blue shield turned brown.

The pictures are drawn with anti-aliasing (coverage from the distance to the shape edge). Edge pixels are blended over
black and kept opaque, because partial alpha is not proven on the cluster. The shield is a white number on blue with a
white rim (motorway A) or a black number on yellow with a black rim (federal road B); the speed limit sign is a red
ring, white disc and black number. Android Auto sends no speed limit; only `--demo` has one.

The shield number comes from the road name: "A 66", "A66 Frankfurt" and "Richtung B 40" give A66 and B40.

## Test options

| Option | What it does |
| --- | --- |
| `--demo` | fixed navigation data instead of the phone (with `--seconds`) |
| `--frames` | test frames in the drawing areas 0x1D, 0x21 and 0x23 |
| `--bmp VARIANT INST ROAD` | try one layout of the C05 parameters, for example `--bmp 1 18 A66`; variant 2 fails with ErrorAck 06 04 |
| `--bench`, `--bench2` | time from sending a bitmap to its answer, on the control and the asynchronous channel (car parked, no route) |
| `--mapdemo`, `--mapinst AREA` | a moving test map in an area (default 0x21), as fast as the cluster takes it, for `--seconds` seconds |
