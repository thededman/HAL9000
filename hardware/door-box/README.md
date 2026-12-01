# A box for the door board

A 3D-printable box for the optional door board (setup guide, step 11): an ESP32 DevKit V1 and
a garage remote's circuit board, stacked, with the ESP32's USB port reachable from outside and
a lid that snaps on. Three printed parts, no screws, no supports.

<p align="center"><img src="preview.png" alt="The box pulled apart: base, ESP32, spacer, remote, lid" width="380"></p>

It was drawn for an ESP32 DevKit V1 with 30 pins (51.5 x 28.3 mm, micro-USB) and a remote board
marked 014D1175 RevC, measured with calipers at 56.83 x 36.94 mm. Outside it is 62 x 42 x 47 mm.

**At this size only the fit test has been printed** (the remote's board fits it). Print the fit
test first yourself: boards differ, and a first box, drawn from a photograph of the remote's
board, came out 4 mm too short for it.

## Print

| File | What it is | How it lies |
|---|---|---|
| `door-box-fit-test.stl` | The box's bottom 13 mm. About 20 minutes: try both boards in it before the long print | as it stands |
| `door-box-base.stl` | The box | open side up |
| `door-box-spacer.stl` | The frame between the two boards | frame on the bed, legs up |
| `door-box-lid.stl` | The lid | flat side on the bed |

Each file already lies the way it prints. PLA or PETG, 0.2 mm layers, 3 walls, 15 % infill, no
supports. The spacer is slight (its rails and legs are under a millimetre thick): print it
slowly, a brim does no harm, and ease it off the bed.

**With the fit test in your hand:** the ESP32 should drop in parts down with its USB socket in
the opening, and a cable should plug in. The remote's board should lie in the box's outline
with about half a millimetre to spare all round. If either is wrong, change the numbers (below)
before printing the rest.

## Put it together

1. **The ESP32**, parts down and pins up. Lead with the USB end, tilted, so the socket goes
   into the opening, then lower the other end between the blocks.
2. **The jumper plugs** onto its pins, pointing up.
3. **The spacer** over it, legs down: its four feet stand in the corners and keep the ESP32
   from lifting.
4. **The remote's board** on the spacer, either side up, its wires going down through the
   middle. It rests on the ledges at the spacer's two short ends only: buttons, an LED or a
   battery clip near the board's long edges hang free, down to 8 mm below it.
5. **The lid**: press until both long sides click. To take it off, a fingernail or a coin goes
   in the slot at the end away from the USB port.

## A different board, or a tighter or looser fit

Every measurement is at the top of `door_box.py`, in millimetres. Change what you need and
make the files again (Blender 4.1 or newer, which is free):

```bash
/Applications/Blender.app/Contents/MacOS/Blender --background --python hardware/door-box/door_box.py
```

(On Linux: `blender --background --python hardware/door-box/door_box.py`.) It checks its own
work as it goes: every part must be watertight, and no part, board or plug may be in another's
place. It says `FIT ok`, or what clashes.

| If | Change |
|---|---|
| your remote's board is another size | `REMOTE_L`, `REMOTE_W` (it must be longer than the ESP32, and at least 5.5 mm wider) |
| a part of your remote lands on the spacer | `END_LEDGE` (1.5) and `SIDE_RAIL` (0.9): how far the spacer reaches under the board's short ends and long edges. `REMOTE_PARTS_END` and `REMOTE_PARTS_SIDE` say how near its edges your board's parts come, and the fit check uses them |
| the lid is too hard to press on, or falls off | `BEAD`: how far its two snap ridges stand out (0.6). Try 0.45, or 0.75 |
| parts that slide into each other are tight | `GAP` (0.2 each side) |
| your wires are soldered, not plugged | `PLUG_ROOM` (26.4) can come down to about 12, for a box 14 mm lower |
| the USB plug's grip doesn't fit the opening | `USB_W`, `USB_H` (13 x 8.5) |
