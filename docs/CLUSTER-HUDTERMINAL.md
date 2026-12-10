# Instrument cluster (6WB) – navigation graphics over the MOST "HUDTerminal" (status 8.11.2026)

## Result
- The 6WB cluster is **not a display of the NBT**. `/etc/system/config/nvkddisplay.conf` only knows the LVDS panel 1280x480 (CID),
  and on the Intel side there is only `DisplayManager:0`.
- The navigation graphics in the cluster are drawn by the **cluster itself**. The NBT controls it remotely through a graphics terminal on the MOST bus.
  Device **0x0101**, FBlock **0x82**, instance 00 (there is also 82/02, presumably HUD).
- Who sends: `NavNBTHighController` (CGuidanceViewerIcHud / CIcHudComm, logic device `CHUDTerminalLogDev`).
  The local client 0x2033 receives the acknowledgements.
- The junction view in the 6WB (FPK, "TopFrame 11–13") consists of polygons, lines, circles and bitmaps
  (NBT_RLE32 Bosch / NBT_RLE16 Conti). In addition there is the "Carsor", the moving position arrow. Drawing is
  double-buffered: one instance is drawn while the other is visible, then they are switched.

## Functions of 82/00
FktIDs reply, 12-bit pairs start/end:

```
000-003, 200-202, 203-206, 20E-20F, 210-212, 215-216, 218-21A, 21B-221, 226-228, 229-22A, 22B-22C,
247-248, 300-301, C01-C0A
```

Names in the controller (HUDTerminal.*), mapping to numbers not yet proven:
- CreateInstance, ReleaseInstance, GetInstanceId, TerminalInterface
- ImageAddBitmap (segmented), ImageGetSize, ImageSetTextareaFormat, FrameAddItem
- PotentiometerSetRange/Value/Type
- ImageRemoveAllItems, ImageRemoveItem
- ImageAddPolygon, ImageSetFillMode/FillColor/LineWidth/LineColor
- ImageSetPositionRotation, ImageSetRotation, ImageAddCircle(Diameter)
- TextareaSetText, KOMBITextareaSetFormat
- SwitchVisibility, IsVisible, SetVisibility
- AnimationSetGuidingStep, CurrentGuidingStep

## Acknowledgements from the drive
`local/gv-analysis/hudterminal-results-drive1.txt`, 1079 lines. ResultAck op=D, tx=4. The payload repeats
the parameters:

| fkt | Count | Payload (example) | Interpretation (hypothesis) |
|---|---|---|---|
| 21D | 400 | `inst16 item16 type8(02 line/03 area) n8 n×(x16,y16)` | ImageAddPolygon |
| C06 | 188 | `inst16 x16 y16 0 0 0x0064 0` (x/y keep changing) | ImageSetPositionRotation (Carsor) |
| 227 | 123 | `inst16 0000 00xx 02` (xx falls: fc, ec, e5, de …) | PotentiometerSetValue (distance bar) |
| 210 | 82 | `inst16 00` | SetVisibility or similar |
| 220 | 67 | `inst16` | ImageRemoveAllItems or similar |
| 204 | 65 | `inst16 00/01` | Visibility |
| 20E | 55 | `instA16 instB16` | SwitchVisibility (swap buffers) |
| 219 | 41 | `inst16 u8` | Color / line style |
| 21B | 27 | `inst16 u8` (04 / 0a) | LineWidth / FillMode |
| C09 | 16 | `inst16 item16 02 x16 y16 r16 …` | ImageAddCircle |
| C04/C05 | 15 | `inst16 …` | Properties (guiding step?) |

## Actively confirmed in the car (8.11.2026, stationary, route active)
- Sending via `nbt_knob --send 0101,82,00,<fkt>,6,4,1,0,FFFF,<hex>`: OpType 6 (StartResultAck), tx=4 (tx=0 also works),
  payload = instance (u16) + parameters as in the acknowledgements. The acknowledgements go to the NBT client 0x2033.
- `204 [inst16][00|01]` hides or shows: instance 0x17 switches the entire navigation graphics in the cluster off and on again.
  Confirmed.
- `21D [inst][item16][03=area|02=line][n][n×(x16,y16)]` in instance 0x1F/0x20 (junction view) draws over the
  navigation graphics: square 0x30..0x90 plus X 0x10..0xB0. Confirmed.
- `C06` (driving arrow 0x25) with an old position is acknowledged.
- Instances at route start: 0x17 (overall container), 0x18/0x19 (C04/C05), 0x1A–0x1C (210/204), pairs 0x1D/0x1E,
  0x1F/0x20, 0x21/0x22, 0x23/0x24 (double buffer: draw, `20E [old][new]`, clear `220 [old]`), 0x25 driving arrow,
  0x35 distance bar (`227`).

## Colors, areas, original design (8.11.2026 evening)
- `21B [inst][c]` = color/style of the following elements. Values 0–19 are valid (from 20 the element is discarded). Palette:
  white, cream, shades of gray, black, red, partly transparent. **No blue/yellow.** The colors presumably follow the
  cluster design (Comfort/Sport/Eco).
- `219 [inst][c]` does not change the fill color, presumably line width (the NBT uses 0x0A/0x0E/0x16).
- Instance 0x1F/0x20 is **in perspective** (road plane, narrower at the top). The upper area (y < ~70) lies behind the
  horizon and is invisible.
- Polygons in 0x1D/0x21/0x23 were not visible. Presumably bitmap/text areas or a different size.
- Original (photo from the user): at the top a flat row with the next maneuver symbol, road sign (yellow "45" =
  federal road) and road name/exit (text), at the bottom the large arrow as an **outline**. Signs = bitmap (RoadIcon,
  `ImageAddBitmap`, NBT_RLE32), text = `TextareaSetText` (CommingRoad). Both are presumably not acknowledged and
  therefore did not show up in the captures.
- Capture from NBT start set up: the flag `$P/trace-most` makes boot.sh write `nbt_knob --trace --filter 82` for 4 min to
  `$P/logs/most-boot-82.txt`. Goal: CreateInstance acknowledgements with type, position and size of all areas.
- Caution: `nbt_knob --trace` forwards controller keys into the standard FIFO. For captures in parallel with AA, specify
  `--fifo /fs/ram3/<dummy>`.
- nbt_cluster v1 (RAM test): arrow plus bar work. Bug: it takes its own late acknowledgements for
  BMW activity, backs off and does not clean up. Fix: remember sent commands and match acknowledgements to them.

## Handover for the next session (8.11.2026, credits running low)
- **Start capture:** The start capture (flag `$P/trace-most`) ran for 4 min after an NBT restart, but despite a route
  **without a single 82 entry** (`local/gv-analysis/most-boot-82-full.txt`). So CreateInstance happens earlier than
  boot.sh (HMI +15 s), or the route was not active in that window. The flag is still set, value low.
- **Desired logic** (user):
  - If the next maneuver is > 1 km away: large straight-ahead arrow at the bottom, in the flat row at the top the upcoming
    maneuver with symbol, distance and road.
  - Under 1 km: the maneuver large at the bottom with distance, the top row empty.
  - Then start over.
  - Arrow as an **outline** like the original, not filled.
  - **Lanes** at the bottom (AA delivers `lanes`: shape + highlighted).
  - **Motorway/federal road sign** (blue/yellow) at entries and exits.
- **Technically open:**
  - Text command and bitmap command (numbers and format) as well as the flat instances for the top row and the
    lane row.
  - Way A: analyze the serializer in the controller (`ctl.dis`, CIcHudComm / HUDTerminal classes).
  - Way B: query unused function numbers of 82/00 with tx=0 and analyze the error codes (op F):
    04 = OpType, 05/06 = length/parameter.
- **nbt_cluster v1:** Code in `apps/cluster/nbt_cluster.cpp`. It ran only in RAM, is gone after the restart and
  is not in the package. The nav export in `aa_video_capture.cpp` (`nav.state`) is built (`center-test/oneplus_native`), but
  is likewise not in the package. To fix: wrong BMW detection (remember sent commands), cleanup on exit,
  1 km logic, outline arrow.

## Function numbers and parameters from the controller (parameter records, ctl.dis 0x8792f8e–0x879f366)
For each function the controller creates a record (`movw $fkt,0x12(%ebx)`) and before it parameter objects
(`CHBParaNumber` with width, `CHBParaStream(max)`, `CHBParaString(max)`, `CHBParaBool`). At the end there is always a
generic `u8, Stream(10)`.

```
C06 u16,i16,i16,i16,i16,i16,u16        Carsor position (confirmed)
C09 u16,u16,u8,i16,i16,u16,i32,i32     ImageAddCircle (21E has the same layout)
C07 u16,u16,u8                         ?
C05 u16,u16,u16,u8,u8,u8,u8,Stream(60000)   ImageAddBitmap (acknowledgements inst 0x18/0x19)
C04 u16,u8,Stream,u16,u16              ImageGetSize (0x19 -> 0x31 x 0x2c = 49x44)
C03 u16,u8,u8,u8,u8,u16,u8             ?
22B u16,u16,u8,u16,u8                  FrameAddItem?
220 u16                                ImageRemoveAllItems (confirmed)
21F u16,u16,u16                        ?
21D u16,u16,u8,u8,Stream(400)          ImageAddPolygon (confirmed)
21C/21B/219/218 u16,u8                 style setters (21B = color, confirmed)
215 u16,i16,i16,i16,u16                ImageSetPositionRotation?
211 u16,u8 x6                          textarea format?
20E u16,u16                            SwitchVisibility (confirmed)
203 u16,u8                             ?
226 u16,u8,bool                        ?
205 u16,u8,Stream,bool                 IsVisible?
204 u16,bool                           SetVisibility (confirmed)
C08 bool,u8,Stream,u8                  ?
300 Stream(10200)                      bitmap segment over tx 3?
C01 u16                                ?
247 u8,u8,u8                           ?
C00 u8,u8,String(18)x3                 TerminalInterface (versions)
210 u16,String(255)                    TextareaSetText (the NBT clears 0x1A/0x1B/0x1C at route start)
201 u16,String(255),...,u16            ?
200 u16,u8,u8,String(255),...,u16      CreateInstance?
229 u16,u8,i32,i8,i32,i8,i32,i8        PotentiometerSetRange
227 u16,i32,i8                         PotentiometerSetValue (confirmed)
```
Instances: 0x1A–0x1C text fields, 0x18/0x19 image areas (sign/symbol), 0x1D–0x24 drawing areas
(0x1F/0x20 in perspective), 0x25 Carsor, 0x35 bar, 0x17 container.
MOST string: first byte encoding (00 UTF-16, 01 ISO-8859-15, 02 UTF-8 according to the MOST specification, still to be
checked in the car), then text, null-terminated.

## Next steps
1. Clarify the form of the request. Presumably the same parameters as in the acknowledgement, but which OpType (Start or StartResultAck),
   which tx (4 = "packetizer"?) and which sender handles? Source: serializer in the controller (`ctl.dis`).
2. First active test while stationary with the route running: draw our own circle or polygon into the currently visible
   instance, or move the Carsor.
3. Goal: AA turn arrow (polygon or RLE bitmap), distance (bar/text) and road name in the cluster.

A live map is not realistic. Only vector graphics or a small bitmap over the MOST control line are possible.

## Bitmaps, area sizes and lane row (car 2026-11-08)

**Area sizes** via `C04` ImageGetSize (`[inst][01]`, tx 4). The reply is `[inst][01][w u16][h u16]`:

| Instance | Size | Position in the cluster (frame test) |
|---|---|---|
| 0x17 | 309 × 330 | whole navigation area up to just above the info row (time/range) |
| 0x18/0x19 | 305 × 44 | top row (RoadIcon, bitmap) |
| 0x1D/0x1E | 145 × 44 | flat strip below the top row, center |
| 0x1F/0x20, 0x21/0x22, 0x25 | 221 × 158 | perspective plane in the middle |
| 0x23/0x24 | 283 × 40 | flat strip directly above the info row (lane row) |
| 0x35 | 28 × 113 | distance bar |

Lines directly on the edge of an area are clipped. The color 0x0E (gray) is not visible in the cluster.

**ImageAddBitmap `C05`** must be sent on **transfer type 0**. On tx 4 there is no reply.

```
[inst u16][x u16][y u16][file type 01][01][00][bitmap no. u8][RLE32 data]
```

- The reply is `ResultAck [inst][bitmap no.][01]`.
- A wrong 4th byte (file type) results in `ErrorAck 06 04` (parameter 4 out of range).
- For file type ≤ 0x7F the image must have **exactly** the size of the area, i.e. 305 × 44 for 0x18/0x19. A 49 × 44 image arrived as a striped band.

**NBT_RLE32** (from `CGVRLE32Compressor`, NavigationGuidanceViewer_NV 0x80f0972):

- Packets:
  - `[0x80|n][A B G R]` means this pixel n times (n = 2..127).
  - `[n][n × A B G R]` are n single pixels (n = 1..127).
- Line by line without separator.
- At the end padded with zeros to a multiple of 8 bytes, at least 1 byte.
- Byte order **A B G R**: with A R G B, blue became brown.
- A = 0 is transparent.

**Bitmap speed** (measurement run in the car 10.11.2026, `nbt_cluster --bench` / `--bench2`, car parked):

| Channel | Image | Size | Time to reply |
|---|---|---|---|
| tx 0 (control channel) | sign 305×44 | 1.4 KB | 250–420 ms |
| tx 0 | strip 305×44 | 5.7 KB | 830 ms (~7 KB/s) |
| tx 0 | map 221×158 | 7.2 KB | **ErrorAck `0C 01`** (segmentation error), from ~6 KB |
| tx 1 (asynchronous) | map 221×158 | 7 KB | 360–490 ms (~15–19 KB/s) |
| tx 1 | strip 221×158 | 11 KB | 570 ms |

- The perspective area 0x21 accepts bitmaps.
- Three map images in a row on tx 1 gave **1.5 images/s**, and that with a heavily simplified test graphic:
  route, six roads, a few areas.
- A real Google Maps image has gradients and anti-aliasing. With RLE it becomes many times larger, estimated
  50–120 KB, i.e. several seconds per image.
- A smooth map in the cluster is not possible on this path. At most a heavily simplified graphic that changes about once per
  second would be feasible.
- **Visual test (`--mapdemo`, 10.11.2026):** In the drawing areas 0x21, 0x1F, 0x1D and 0x23 bitmaps are acknowledged with
  ResultAck, but **not displayed**. Polygons in the same areas are visible. The cluster shows images
  only in the RoadIcon areas 0x18/0x19 (top row, 305×44). A map is therefore ruled out.

**Text:** The large distance font (0x1B) has no comma: "5,4" appears as "5 4", "5.4" with a period works.
`nbt_cluster` therefore converts the comma to a period.

**Signs:** Since 10.11.2026 digits and edges are drawn anti-aliased (stroke font, edge pixels blended over black
and opaque). This makes the images larger (about 5.5 KB with a sign and a 50 sign), so they go over
tx 1. The distance bar only appears under 1 km.

**Implementation in `nbt_cluster`:**

- **Signs:** "A 66" becomes a blue sign with a white number, "B 40" a yellow one with a black number. Both sit on the left in the top row (0x18 and 0x19). The number is then removed from the road text.
- **Lanes:** The lane row is in 0x23. Lanes that should be taken are filled, the others are drawn only as an outline.
- **Test modes:**
  - `--demo` shows fixed test data.
  - `--frames` draws test frames in 0x21, 0x23 and 0x1D.
  - `--bmp VARIANT INST ROAD` is used to test the C04/C05 variants.
