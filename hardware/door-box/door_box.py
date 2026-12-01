"""A printable box for the door board: an ESP32 DevKit V1 and a garage remote's circuit board,
stacked, with the ESP32's USB port reachable from outside and a lid that snaps on.

    /Applications/Blender.app/Contents/MacOS/Blender --background --python hardware/door-box/door_box.py

(Blender 4.1 or newer; on Linux, `blender --background --python ...`.) It writes, beside itself:

    door-box-base.stl      the box
    door-box-spacer.stl    the frame that holds the ESP32 down and carries the remote
    door-box-lid.stl       the lid
    door-box-fit-test.stl  the bottom 13 mm of the box: print this first (20 minutes) and try both boards in it
    preview.png            a picture of the parts, pulled apart

Each STL already lies the way it should be printed; none needs supports.

How it goes together, from the bottom up:
  - the ESP32 lies PARTS DOWN, PINS UP, on four corner pads, its USB socket in the opening;
  - the jumper plugs go on its pins, pointing up;
  - the spacer drops in over it: its four feet stand in the corners and keep the ESP32 down;
  - the remote's board rests on the spacer's two end ledges, either side up, its wires going down to the plugs
    (the spacer touches it only at its two short ends: buttons, an LED or a battery clip near its long edges hang free);
  - the lid snaps on, and its rim holds the remote's board down by its edges.

Every measurement is here at the top, in millimetres. The remote's size is one board's,
measured with calipers: MEASURE YOURS, change REMOTE_L and REMOTE_W, and run this again.
"""
import math
import os
import sys

import bmesh
import bpy

# ---------------------------------------------------------------- the two boards
ESP_L, ESP_W, ESP_T = 51.5, 28.3, 1.6   # ESP32 DevKit V1 with 30 pins: length (USB end to antenna end), width, thickness
ESP_UNDER = 6.0       # room under it for its own parts (it lies parts down): the tallest is about 3.5
USB_BODY = 2.7        # how far the micro-USB socket stands off the board
USB_W, USB_H = 13.0, 8.5   # the opening for the plug's moulded grip (about 11 x 7)
PLUG_ROOM = 26.4      # above the ESP32: a push-on jumper plug stands 16.5 off the board, and its wire has to bend

REMOTE_L, REMOTE_W, REMOTE_T = 56.83, 36.94, 1.6   # the remote's board (marked 014D1175 RevC), measured with calipers: measure yours
REMOTE_OVER = 7.5     # room above it: its tallest part (the LED) is about 6.5
REMOTE_UNDER = 8.0    # the spacer keeps out from under it down to here, in case it lies buttons down (the LED hangs about 6.5)
REMOTE_PARTS_END = 2.3    # no part of the remote is nearer than this to a short end of its board (its buttons: about 3) ...
REMOTE_PARTS_SIDE = 1.5   # ... or nearer than this to a long edge (its LED: about 1.5; its buttons and battery clip: about 2.2)

# ---------------------------------------------------------------- the box
FIT = 0.5             # room round the remote's board, each side
WALL, FLOOR, LID = 2.0, 2.0, 2.0
ROUND = 2.5           # the outside's upright corners
GAP = 0.2             # between parts that slide into each other, each side
BEAD = 0.6            # how far the lid's two snap ridges stand out
BEAD_DROP = 5.5       # ... and how far below the lid they sit
END_LEDGE = 1.5       # the spacer's ledge at each short end, which the remote's board rests on: this wide
SIDE_RAIL = 0.9       # the spacer's rail along each long wall: thin, so that parts near the board's long edges clear it
LEDGE_DIP = 14.0      # the middle of each end ledge is lower over this width: some boards have small parts right at an end

# ---------------------------------------------------------------- what follows from those
CAV_L, CAV_W = REMOTE_L + 2 * FIT, REMOTE_W + 2 * FIT      # the hollow inside
OUT_L, OUT_W = CAV_L + 2 * WALL, CAV_W + 2 * WALL
ESP_Y = (CAV_W - ESP_W) / 2            # the ESP32 sits in the middle of the width, its USB end against the wall
PCB_TOP = ESP_UNDER + ESP_T            # heights are from the floor's top
FENCE_TOP = PCB_TOP + 2.0
SEAT = PCB_TOP + PLUG_ROOM             # where the remote's board rests
REMOTE_TOP = SEAT + REMOTE_T
CAV_H = REMOTE_TOP + REMOTE_OVER
RIM_D = REMOTE_OVER - 0.3              # the lid's rim comes down to just above the remote's board
RIM_T = 1.2

assert CAV_L >= ESP_L + 0.5, "the remote's board must be at least as long as the ESP32"
assert ESP_Y >= 2.6, "the remote's board must be at least 5.5 mm wider than the ESP32"
assert BEAD_DROP + 1.0 < RIM_D, "the snap ridges must be on the rim"
assert 0.3 + END_LEDGE < FIT + REMOTE_PARTS_END, "the end ledges must stop short of the remote's parts"
assert 0.3 + SIDE_RAIL < FIT + REMOTE_PARTS_SIDE, "the side rails must stop short of the remote's parts"

HERE = os.path.dirname(os.path.abspath(__file__))


# ---------------------------------------------------------------- shapes
def make(name, verts, faces):
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(verts, [], faces)
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(mesh)
    bm.free()
    return obj


_HEX_FACES = [(0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)]


def hexa(name, bottom, top):
    """A block between two rectangles: each (x0, y0, x1, y1, z)."""
    (ax0, ay0, ax1, ay1, az), (bx0, by0, bx1, by1, bz) = bottom, top
    verts = [(ax0, ay0, az), (ax1, ay0, az), (ax1, ay1, az), (ax0, ay1, az),
             (bx0, by0, bz), (bx1, by0, bz), (bx1, by1, bz), (bx0, by1, bz)]
    return make(name, verts, _HEX_FACES)


def box(name, x0, y0, z0, x1, y1, z1):
    return hexa(name, (x0, y0, x1, y1, z0), (x0, y0, x1, y1, z1))


def rounded_box(name, x0, y0, z0, x1, y1, z1, radius):
    """A box whose four upright corners are rounded."""
    obj = box(name, x0, y0, z0, x1, y1, z1)
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    upright = [e for e in bm.edges if abs(e.verts[0].co.x - e.verts[1].co.x) < 1e-6
               and abs(e.verts[0].co.y - e.verts[1].co.y) < 1e-6]
    bmesh.ops.bevel(bm, geom=upright, offset=radius, segments=8, profile=0.5, affect='EDGES')
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(obj.data)
    bm.free()
    return obj


def prism_x(name, x0, x1, profile):
    """A shape with the same outline all along x: `profile` is its (y, z) corners, in order."""
    n = len(profile)
    verts = [(x0, y, z) for y, z in profile] + [(x1, y, z) for y, z in profile]
    faces = [tuple(range(n - 1, -1, -1)), tuple(range(n, 2 * n))]
    faces += [(i, (i + 1) % n, n + (i + 1) % n, n + i) for i in range(n)]
    return make(name, verts, faces)


def combine(target, other, how):
    """target = target (UNION | DIFFERENCE | INTERSECT) other; `other` is used up."""
    mod = target.modifiers.new("b", 'BOOLEAN')
    mod.operation = how
    mod.object = other
    mod.solver = 'EXACT'
    bpy.context.view_layer.objects.active = target
    bpy.ops.object.modifier_apply(modifier=mod.name)
    bpy.data.objects.remove(other, do_unlink=True)
    return target


def add(target, *others):
    for other in others:
        combine(target, other, 'UNION')
    return target


def cut(target, *others):
    for other in others:
        combine(target, other, 'DIFFERENCE')
    return target


def inside(name, x0, y0, z0, x1, y1, z1):
    """A box given in the hollow's own measures: from its corner, and from the floor's top."""
    return box(name, WALL + x0, WALL + y0, FLOOR + z0, WALL + x1, WALL + y1, FLOOR + z1)


# ---------------------------------------------------------------- the three parts, as they sit when assembled
def build_base():
    top = FLOOR + CAV_H
    base = rounded_box("base", 0, 0, 0, OUT_L, OUT_W, top, ROUND)
    cut(base, box("hollow", WALL, WALL, FLOOR, WALL + CAV_L, WALL + CAV_W, top + 1))
    lo, hi = ESP_Y - 0.25, ESP_Y + ESP_W + 0.25            # just outside the ESP32's two long edges
    for name, y0, y1 in (("near", -0.5, lo), ("far", hi, CAV_W + 0.5)):
        # A block each side of the board at each end: the board can't slide sideways, and the spacer's feet stand on them.
        add(base, inside("fence-usb-" + name, -0.5, y0, -0.5, 8.0, y1, FENCE_TOP),
            inside("fence-end-" + name, ESP_L - 8.0, y0, -0.5, CAV_L + 0.5, y1, FENCE_TOP))
    # Behind the board's far end, so that pushing a plug in can't move it.
    add(base, inside("stop-near", ESP_L + 0.3, lo - 0.5, -0.5, CAV_L + 0.5, lo + 5.0, FENCE_TOP),
        inside("stop-far", ESP_L + 0.3, hi - 5.0, -0.5, CAV_L + 0.5, hi + 0.5, FENCE_TOP))
    # Four small pads under the board's corners (under its mounting holes, clear of its buttons).
    for x0, x1 in ((-0.5, 2.6), (ESP_L - 2.6, ESP_L + 0.5)):
        add(base, inside("pad-near", x0, lo - 0.5, -0.5, x1, ESP_Y + 2.6, ESP_UNDER),
            inside("pad-far", x0, ESP_Y + ESP_W - 2.6, -0.5, x1, hi + 0.5, ESP_UNDER))
    # The USB opening: the socket hangs under the board, in the middle of its width.
    usb_z = ESP_UNDER - USB_BODY / 2
    cut(base, box("usb", -1, WALL + CAV_W / 2 - USB_W / 2, FLOOR + usb_z - USB_H / 2,
                  WALL + 0.5, WALL + CAV_W / 2 + USB_W / 2, FLOOR + usb_z + USB_H / 2))
    # Two grooves inside the long walls for the lid's ridges to click into.
    groove_z = CAV_H - BEAD_DROP
    for y0, y1 in ((-BEAD, 0.3), (CAV_W - 0.3, CAV_W + BEAD)):
        cut(base, inside("groove", CAV_L / 2 - 17, y0, groove_z - 0.9, CAV_L / 2 + 17, y1, groove_z + 0.9))
    # A slot under the lid's edge, at the end away from the USB port, for a fingernail or a coin.
    cut(base, box("pry", OUT_L - 1.2, OUT_W / 2 - 7, top - 1.5, OUT_L + 1, OUT_W / 2 + 7, top + 1))
    return base


def build_spacer():
    # A frame at the height where the remote's board rests. The board lies on the two END ledges only. Along
    # the long walls there is just a thin rail, because a remote's buttons, LED and battery clip sit close to
    # its long edges and hang below it when it lies buttons down: nothing of the frame may be under them.
    ring_z = SEAT - 3.0
    spacer = inside("spacer", 0.3, 0.3, ring_z, CAV_L - 0.3, CAV_W - 0.3, SEAT)
    cut(spacer, inside("ring-hole", 0.3 + END_LEDGE, 0.3 + SIDE_RAIL, ring_z - 1,
                       CAV_L - 0.3 - END_LEDGE, CAV_W - 0.3 - SIDE_RAIL, SEAT + 1))
    # The middle of each end ledge dips, so the board rests near its four corners.
    cut(spacer, inside("dip", -1, CAV_W / 2 - LEDGE_DIP / 2, SEAT - 1.5, CAV_L + 1, CAV_W / 2 + LEDGE_DIP / 2, SEAT + 1))
    toe = ESP_Y + 1.6                      # how far in a foot reaches: 1.6 mm onto the ESP32's edge
    for x0, x1 in ((0.3, 3.8), (ESP_L - 4.1, ESP_L - 0.4)):   # the board's four corners, clear of its pin rows
        for side in (0, 1):
            def y(v):                      # the same leg on the other long wall is its mirror image
                return CAV_W - v if side else v
            ys = lambda a, b: (min(y(a), y(b)), max(y(a), y(b)))
            (ty0, ty1), (by0, by1), (fy0, fy1) = ys(0.3, 0.3 + SIDE_RAIL), ys(0.3, toe), ys(ESP_Y + 0.05, toe)
            # A leg from the rail down to the block beside the board. It goes straight down the wall, no wider
            # than the rail, until it is below anything that hangs under the remote; only then does it lean in ...
            knee = SEAT - REMOTE_UNDER
            post = inside("post", x0, ty0, knee, x1, ty1, ring_z + 0.5)
            leg = hexa("leg", (WALL + x0, WALL + by0, WALL + x1, WALL + by1, FLOOR + FENCE_TOP),
                       (WALL + x0, WALL + ty0, WALL + x1, WALL + ty1, FLOOR + knee))
            add(spacer, post)
            # ... and its foot, which reaches down inside the block to just above the board.
            foot = inside("foot", x0, fy0, PCB_TOP + 0.2, x1, fy1, FENCE_TOP + 0.5)
            add(spacer, leg, foot)
    return spacer


def build_lid():
    top = FLOOR + CAV_H
    lid = rounded_box("lid", 0, 0, top, OUT_L, OUT_W, top + LID, ROUND)
    z0, z1 = CAV_H - RIM_D, CAV_H + 0.5
    # A rim in four separate pieces (so each can give a little), just inside the walls.
    add(lid, inside("rim", 3, GAP, z0, CAV_L - 3, GAP + RIM_T, z1),
        inside("rim", 3, CAV_W - GAP - RIM_T, z0, CAV_L - 3, CAV_W - GAP, z1),
        inside("rim", GAP, 3, z0, GAP + RIM_T, CAV_W - 3, z1),
        inside("rim", CAV_L - GAP - RIM_T, 3, z0, CAV_L - GAP, CAV_W - 3, z1))
    # A ridge along each long piece: it clicks into the wall's groove.
    bz = FLOOR + CAV_H - BEAD_DROP
    for face, out in ((WALL + GAP, -1), (WALL + CAV_W - GAP, 1)):
        add(lid, prism_x("bead", WALL + CAV_L / 2 - 15, WALL + CAV_L / 2 + 15,
                         [(face - out * 0.3, bz - 0.9), (face + out * BEAD, bz), (face - out * 0.3, bz + 0.9)]))
    return lid


# ---------------------------------------------------------------- checking, and writing the files
def report(obj):
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    bmesh.ops.triangulate(bm, faces=bm.faces)
    open_edges = sum(1 for e in bm.edges if not e.is_manifold)
    volume = abs(bm.calc_volume())
    xs, ys, zs = zip(*[tuple(v.co) for v in bm.verts])
    bm.free()
    size = (max(xs) - min(xs), max(ys) - min(ys), max(zs) - min(zs))
    print(f"PART {obj.name}: {size[0]:.1f} x {size[1]:.1f} x {size[2]:.1f} mm, {volume / 1000:.1f} cm3, "
          f"{'watertight' if open_edges == 0 else str(open_edges) + ' OPEN EDGES'}")
    return open_edges == 0


def standins():
    """Plain blocks standing in for the boards and what is plugged into them: for checking the fit, and for the picture."""
    plug_top = PCB_TOP + 16.5
    return {
        "esp32": inside("esp32", 0, ESP_Y, ESP_UNDER, ESP_L, ESP_Y + ESP_W, PCB_TOP),
        "esp32 parts": inside("esp32-parts", 0.2, ESP_Y + 3.0, ESP_UNDER - 3.5, ESP_L - 0.2, ESP_Y + ESP_W - 3.0, ESP_UNDER),
        "usb socket": inside("usb-socket", -1.2, CAV_W / 2 - 3.75, ESP_UNDER - USB_BODY, 4.5, CAV_W / 2 + 3.75, ESP_UNDER),
        "usb plug": inside("usb-plug", -24, CAV_W / 2 - 5.5, ESP_UNDER - USB_BODY / 2 - 3.5, -1.3, CAV_W / 2 + 5.5,
                           ESP_UNDER - USB_BODY / 2 + 3.5),
        "jumper plugs (near row)": inside("pins", 4.4, ESP_Y + 0.2, PCB_TOP, ESP_L - 4.4, ESP_Y + 2.8, plug_top),
        "jumper plugs (far row)": inside("pins", 4.4, ESP_Y + ESP_W - 2.8, PCB_TOP, ESP_L - 4.4, ESP_Y + ESP_W - 0.2, plug_top),
        "remote": inside("remote", FIT, FIT, SEAT, FIT + REMOTE_L, FIT + REMOTE_W, REMOTE_TOP),
        # The remote may lie either side up, so its tallest parts are allowed for both above and below it, at
        # each of the two places its board can slide to between the walls.
        **{f"remote parts {where} ({slid})": inside(
            "remote-parts", FIT + dx + REMOTE_PARTS_END, FIT + dy + REMOTE_PARTS_SIDE, z0,
            FIT + dx + REMOTE_L - REMOTE_PARTS_END, FIT + dy + REMOTE_W - REMOTE_PARTS_SIDE, z1)
           for where, z0, z1 in (("above", REMOTE_TOP, REMOTE_TOP + 6.5), ("below", SEAT - 6.5, SEAT))
           for slid, dx, dy in (("slid to the USB end and the near wall", -FIT, -FIT),
                                ("slid to the far end and the far wall", FIT, FIT))},
    }


def shared(a, b):
    """How much of two shapes is in the same place, in cubic millimetres."""
    both = copy_of(a, "both")
    other = copy_of(b, "other")
    combine(both, other, 'INTERSECT')
    bm = bmesh.new()
    bm.from_mesh(both.data)
    volume = abs(bm.calc_volume()) if bm.faces else 0.0
    bm.free()
    bpy.data.objects.remove(both, do_unlink=True)
    return volume


def check_fit(parts, things):
    """Nothing may be in the same place as anything else: the printed parts, the boards, the plugs."""
    solids = dict(parts)
    solids.update(things)
    names, clashes = list(solids), []
    for i, a in enumerate(names):
        for b in names[i + 1:]:
            if a in things and b in things and not ("below" in a + b and "plugs" in a + b):
                continue   # (stand-ins touch each other by design; but the remote's underside must clear the plugs)
            both = shared(solids[a], solids[b])
            if both > 0.05:
                clashes.append(f"{a} and {b} overlap by {both:.1f} mm3")
    print("FIT ok: no part, board or plug is in another's place" if not clashes else "FIT CLASH: " + "; ".join(clashes))
    return not clashes


def overhang(obj):
    """The area, as printed, that faces down more steeply than 45 degrees with nothing under it (mm2)."""
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    floor = min(v.co.z for v in bm.verts)
    area = sum(f.calc_area() for f in bm.faces if f.normal.z < -0.72 and min(v.co.z for v in f.verts) > floor + 0.05)
    bm.free()
    return area


def copy_of(obj, name):
    dup = obj.copy()
    dup.data = obj.data.copy()
    dup.name = name
    bpy.context.scene.collection.objects.link(dup)
    return dup


def lay_down(obj, flip):
    """Put a part on the printer's bed: turned over if `flip`, its lowest point at 0, one corner at the origin."""
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    if flip:
        for v in bm.verts:
            v.co.y, v.co.z = -v.co.y, -v.co.z   # half a turn about x
    x0, y0, z0 = (min(getattr(v.co, a) for v in bm.verts) for a in "xyz")
    for v in bm.verts:
        v.co.x, v.co.y, v.co.z = v.co.x - x0, v.co.y - y0, v.co.z - z0
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(obj.data)
    bm.free()


def write_stl(obj, filename):
    bpy.ops.object.select_all(action='DESELECT')
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    path = os.path.join(HERE, filename)
    bpy.ops.wm.stl_export(filepath=path, export_selected_objects=True, ascii_format=False)
    print(f"WROTE {filename} ({os.path.getsize(path) // 1024} KB)")


def picture(parts, things):
    """The parts pulled apart, with a block standing in for each board."""
    scene = bpy.context.scene
    lift = {"base": 0, "esp32": 46, "pins": 46, "usb-socket": 46, "spacer": 62, "remote": 76, "lid": 92}
    colour = {"base": (0.75, 0.75, 0.78, 1), "spacer": (0.95, 0.55, 0.15, 1), "lid": (0.75, 0.75, 0.78, 1),
              "esp32": (0.08, 0.08, 0.1, 1), "pins": (0.8, 0.7, 0.2, 1), "usb-socket": (0.7, 0.7, 0.72, 1),
              "remote": (0.1, 0.5, 0.2, 1)}
    for obj in list(parts) + list(things.values()):
        key = obj.name.split(".")[0]
        if key not in lift:        # (the stand-ins that are only for checking are left out of the picture)
            bpy.data.objects.remove(obj, do_unlink=True)
            continue
        obj.location.z = lift[key]
        obj.color = colour[key]
    cam_data = bpy.data.cameras.new("cam")
    cam_data.type = 'ORTHO'
    cam_data.ortho_scale = 190
    cam = bpy.data.objects.new("cam", cam_data)
    scene.collection.objects.link(cam)
    cam.location = (-170, -210, 260)
    target = (OUT_L / 2, OUT_W / 2, 72)
    dx, dy, dz = (target[i] - cam.location[i] for i in range(3))
    cam.rotation_euler = (math.atan2(math.hypot(dx, dy), -dz), 0, math.atan2(dy, dx) - math.pi / 2)
    scene.camera = cam
    scene.render.engine = 'BLENDER_WORKBENCH'
    scene.display.shading.light = 'STUDIO'
    scene.display.shading.color_type = 'OBJECT'
    scene.display.shading.show_cavity = True
    scene.display.shading.show_object_outline = True
    scene.display.shading.background_type = 'VIEWPORT'
    scene.display.shading.background_color = (1, 1, 1)
    scene.render.resolution_x, scene.render.resolution_y = 1000, 1300
    scene.render.film_transparent = False
    scene.render.filepath = os.path.join(HERE, "preview.png")
    bpy.ops.render.render(write_still=True)
    print("WROTE preview.png")


def main():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    base, spacer, lid = build_base(), build_spacer(), build_lid()
    good = all([report(base), report(spacer), report(lid)])
    print(f"BOX outside {OUT_L:.1f} x {OUT_W:.1f} x {FLOOR + CAV_H + LID:.1f} mm; the remote rests {SEAT:.1f} mm above the floor")
    things = standins()
    good = check_fit({"base": base, "spacer": spacer, "lid": lid}, things) and good
    # The fit test: the box's bottom 13 mm, which has everything the ESP32 touches.
    test = copy_of(base, "fit-test")
    combine(test, box("slab", -5, -5, -5, OUT_L + 5, OUT_W + 5, FLOOR + 11), 'INTERSECT')
    good = report(test) and good
    for obj, flip, filename in ((base, False, "door-box-base.stl"), (spacer, True, "door-box-spacer.stl"),
                                (lid, True, "door-box-lid.stl"), (test, False, "door-box-fit-test.stl")):
        printable = copy_of(obj, obj.name + "-print")
        lay_down(printable, flip)
        print(f"PRINT {filename}: {overhang(printable):.0f} mm2 faces down with nothing under it")
        write_stl(printable, filename)
        bpy.data.objects.remove(printable, do_unlink=True)
    bpy.data.objects.remove(test, do_unlink=True)
    try:
        picture([base, spacer, lid], things)
    except Exception as e:   # no picture is not a reason to have no box
        print(f"NO PICTURE: {e}")
    if not good:
        print("FAILED: a part is not watertight, or something doesn't fit")
        sys.exit(1)


if __name__ == "__main__":
    main()
