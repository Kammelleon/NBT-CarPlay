# Notice font generator

`python tools/build/gen_notice_font.py [font.ttf] [pixel size]` generates `apps/decoder/nbt_notice.font`.
The generator takes Pillow and DejaVu Sans Bold, available from Debian or Ubuntu's `fonts-dejavu-core` package
or in Matplotlib's `mpl-data/fonts/ttf` directory. It defaults to 32 pixels and writes 8-bit coverage bitmaps for
ASCII 32 through 126. The build uses the checked-in font. The decoder loads it from its slot during a stability
check. See `NOTICE.md` for the font license.
