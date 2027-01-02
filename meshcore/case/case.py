"""MeshCore case: a Heltec V3 behind the TrimUI Brick's screen, on its USB-C host port.

Runs inside an open Blender (Scripting tab, or the MCP server's execute_code).
Rebuilds the "case" collection, checks the fits and writes shell.stl and back.stl.
Millimetres. The origin is the middle of the host port, seen from behind the Brick:
x to the right (the volume side), y up (the module slides on along -y), z towards you.
The Brick is on the -z side.
"""
import bpy, bmesh, math, os
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree

HERE = globals().get("CASE_DIR") or os.path.dirname(os.path.abspath(__file__))

# --- TrimUI Brick Hammer, measured with a ruler, so to about 0.5 mm. The side keys come from pocketforge-os/platform's
# model of the plastic Brick, and photos of the Hammer agree with them when measured from the top edge ---
BRICK_W = 72.0                               # width behind the screen, without the keys: 71 to 72
PORT_TO_BACK = (3.85, 4.15)                  # middle of the port to the Brick's back: 4.0, give or take
BRICK_D = 12.0                               # thickness behind the screen: 11.5 to 12
BRICK_BACK = -PORT_TO_BACK[0] + .45          # the back plate's face
BRICK_FRONT = -PORT_TO_BACK[1] - BRICK_D
BRICK_TOP = 45.0                             # the port's rim to the top edge
TRIGGERS_TOP = 9.8                           # the inner shoulder buttons end here (off a photo)
KEYS_Y, KEYS_Z = (BRICK_TOP - 25.4, BRICK_TOP - 5.7), (-12.9, -7.6)  # volume keys and the gap between them
SLIDER_TOP = BRICK_TOP - 18
# its front: a 0.5 mm metal edge, then glass with black borders under it: 2.5 mm, and 4.5 mm below the 4:3 picture
PICTURE = (33.0, BRICK_TOP - 3, BRICK_TOP - 52.5)    # the lit part: half its width, top, bottom
GLASS = (35.5, BRICK_TOP - .5, BRICK_TOP - 57)       # the same for the glass, flush with the metal
LOGO_TOP = BRICK_TOP - 58.2                  # the engraved name under it; the keys start 2.6 mm lower
LIGHT_W, LIGHT_Z = 38.0, -7.96                # the light bar, flush with the top edge: width, and how far forward it goes

# --- the look, taken from the Brick Hammer: one slab, soft edges, 45 degree flanks, fine grooves ---
CORNER, INNER = 4.8, 3.0                     # outline radii: the Brick's grip, and inside corners
EDGE = 5.0                                   # edge roll; it meets the face at 45 degrees, so it prints face down
GROOVE_W, GROOVE_D, GROOVE_STEP = .6, .4, 2.3
SCOOP_Z = 4.0                                # the finger scoops start level with the back of the grip

# --- USB-C plug pocket, from the Teensy Slim Case STLs ---
STEM_W = 13.0
PLUG_HALF, PLUG_R, PLUG_R_TOP = 2.55, 2.05, 1.75   # bare USB-C plug: 9.2 wide, 3.8 high
PLUG_Y0, PLUG_Y1 = 2.0, 10.0

# --- Heltec V3, from Heltec's V3.7 STEP (board frame: x from the USB end, z=0 on top of the PCB) ---
PCB_W, PCB_T, PCB_X0, PCB_X1 = 25.4, 1.12, -1.27, 50.42
UFL_X1 = 50.66
BELOW = 4.52                                 # battery socket, lowest point
OLED = (14.8, 48.1, 9.28, 5.0)               # x0, x1, half width, height: datasheet drawing
WINDOW = (31.5, 1.9, 25.0, 14.4)             # centre x, centre y, size: read off Heltec's photo
PRG, RST, BUTTON_H = (2.16, 7.9), (2.16, -7.9), 2.0

# --- printing: tune these to your printer ---
WALL, SKIN, BACK = 1.8, 1.6, 2.0
GAP = 0.4                                    # around the board
HOOK_GAP = 0.3                               # between the hooks and the Brick, per side
HOOK = 2.4                                   # the frame's thickness
VIEW = 0.6                                   # from the picture to the bezel, so play and a slanted look don't hide any of it
SMA_HOLE = 6.5
CABLE = 2.4                                  # the USB cable between the two plugs, thickness
POCKET = 0.8                                 # the display and the battery socket sink this far into the walls
SCREW_PILOT, SCREW_HOLE, SCREW_HEAD = 1.7, 2.3, 4.0   # M2 x 8 countersunk, into plastic

# --- derived ---
BODY_Y0 = TRIGGERS_TOP + 10                  # room above the shoulder buttons, for your fingers
X1 = BRICK_W / 2
XI = X1 - WALL
YI = BODY_Y0 + WALL
FLOOR = BRICK_BACK + BACK                    # the back plate's inside
BX = XI - 0.5 - UFL_X1                       # board frame origin in the case
BY = YI + GAP + PCB_W / 2
BZ = FLOOR + 0.3 + BELOW - POCKET
PCB_B = BZ - PCB_T
CEIL = BZ + 4.3                              # over the angled plug; the display goes 0.8 further
TOP = CEIL + SKIN
RIM = FLOOR + 0.02                           # the shell stops a hair above the back plate
Y_LOW = BY + PCB_W / 2 + GAP + WALL          # top edge over the board
Y_HIGH = Y_LOW + 4.8                         # antenna shoulder
SMA = (-23.5, (FLOOR + CEIL) / 2)
SCREWS = [(-X1 + 4.6, YI + 2.7, 5.2), (-X1 + 4.6, BRICK_TOP - 4, 5.2),      # inside the frame, or no screw gets in; so none at the top right
          (X1 - 2.4, YI + 1.6, 4.2), (-5, BODY_Y0 - 1.5, 0), (5, BODY_Y0 - 1.5, 0)]
BODY = [(X1, BODY_Y0, CORNER), (X1, Y_LOW, CORNER), (-11.7, Y_LOW, INNER), (-16.5, Y_HIGH, INNER),
        (-X1, Y_HIGH, CORNER), (-X1, BODY_Y0, CORNER)]
NECK_R = 7.0                                 # the neck flows into the body in one curve
WHOLE = [(-STEM_W / 2, .3, .8), (STEM_W / 2, .3, .8), (STEM_W / 2, BODY_Y0, NECK_R)] + BODY + [(-STEM_W / 2, BODY_Y0, NECK_R)]


def link(ob, col):
    c = bpy.data.collections.get(col)
    if not c:
        c = bpy.data.collections.new(col)
        bpy.context.scene.collection.children.link(c)
    c.objects.link(ob)
    return ob


def prism(poly, a, b, axis="z", poly_b=None):
    """Extrude a polygon from a to b. axis z: points are (x, y); y: (x, z); x: (y, z)."""
    put = {"z": lambda u, v, w: (u, v, w), "y": lambda u, v, w: (u, w, v), "x": lambda u, v, w: (w, u, v)}[axis]
    bm = bmesh.new()
    lo = [bm.verts.new(put(u, v, a)) for u, v in poly]
    hi = [bm.verts.new(put(u, v, b)) for u, v in (poly_b or poly)]
    bm.faces.new(lo)
    bm.faces.new(hi)
    for i in range(len(poly)):
        j = (i + 1) % len(poly)
        bm.faces.new((lo[i], lo[j], hi[j], hi[i]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new("p")
    bm.to_mesh(me)
    bm.free()
    return bpy.data.objects.new("p", me)


def rect(x0, x1, y0, y1):
    return [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]


def box(x0, x1, y0, y1, z0, z1):
    return prism(rect(x0, x1, y0, y1), z0, z1)


def circle(x, y, d, n=48):
    return [(x + d / 2 * math.cos(2 * math.pi * i / n), y + d / 2 * math.sin(2 * math.pi * i / n)) for i in range(n)]


def slot(half, r, n=16):
    """The outline of a USB-C plug, centred: a rectangle with round ends."""
    return ([(half + r * math.cos(t), r * math.sin(t)) for t in [(-.5 + i / n) * math.pi for i in range(n + 1)]] +
            [(-half + r * math.cos(t), r * math.sin(t)) for t in [(.5 + i / n) * math.pi for i in range(n + 1)]])


def rounded(poly, r, n=10):
    """Round every corner of a polygon; r is one radius or one per corner. n above 10 left holes in the shell."""
    out = []
    for i, p in enumerate(poly):
        ri = r[i] if isinstance(r, (list, tuple)) else r
        p, a, b = Vector(p), Vector(poly[i - 1]), Vector(poly[(i + 1) % len(poly)])
        u, v = (a - p).normalized(), (b - p).normalized()
        half = u.angle(v) / 2
        if ri <= 0 or half > 1.56:
            out.append(tuple(p))
            continue
        t = ri / math.tan(half)
        c = p + (u + v).normalized() * (ri / math.sin(half))
        s, e = p + u * t - c, p + v * t - c
        for k in range(n + 1):
            f = k / n
            out.append(tuple(c + s.slerp(e, f).normalized() * ri))
    return out


def op(target, tools, kind):
    assert target.users_scene, "link it first: nothing is cut outside the scene"
    for t in tools if isinstance(tools, (list, tuple)) else [tools]:
        if not t.users_collection:
            bpy.context.scene.collection.objects.link(t)
        m = target.modifiers.new("b", "BOOLEAN")
        m.operation, m.object, m.solver = kind, t, "MANIFOLD"
        dg = bpy.context.evaluated_depsgraph_get()
        me = bpy.data.meshes.new_from_object(target.evaluated_get(dg))
        target.modifiers.clear()
        old, target.data = target.data, me
        bpy.data.meshes.remove(old)
        tm = t.data
        bpy.data.objects.remove(t)
        bpy.data.meshes.remove(tm)
    return target


def add(t, *tools): return show(op(t, tools, "UNION"))
def cut(t, *tools): return show(op(t, tools, "DIFFERENCE"))


def show(ob):
    """Redraw, so each step can be watched."""
    if not bpy.app.background:
        bpy.ops.wm.redraw_timer(type="DRAW_WIN_SWAP", iterations=1)
    return ob


def material(name, rgba, metallic=0.0, rough=0.5):
    m = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    m.diffuse_color, m.metallic, m.roughness = rgba, metallic, rough
    return m


def part(ob, name, col, mat):
    ob.name = ob.data.name = name
    ob.data.materials.append(mat)
    return link(ob, col)


def outline(shape, d=0.0):
    """A shape's rounded outline, moved in by d. Radii shrink on outside corners and grow on inside ones."""
    n, pts, rad = len(shape), [], []
    for i in range(n):
        p, a, b = (Vector(shape[k][:2]) for k in (i, i - 1, (i + 1) % n))
        u, v = (p - a).normalized(), (b - p).normalized()
        nu, nv = Vector((-u.y, u.x)), Vector((-v.y, v.x))        # inwards: the shapes run counterclockwise
        pts.append(tuple(p + (nu + nv) * (d / (1 + nu.dot(nv)))))
        turn = u.x * v.y - u.y * v.x
        rad.append(max(shape[i][2] - d, .3) if turn > 0 else shape[i][2] + d)
    return rounded(pts, rad)


def loft(rings):
    """A solid through (outline, z) rings that all have the same number of points."""
    bm = bmesh.new()
    vs = [[bm.verts.new((x, y, z)) for x, y in ring] for ring, z in rings]
    bm.faces.new(vs[0])
    bm.faces.new(vs[-1])
    for lo, hi in zip(vs, vs[1:]):
        for i in range(len(lo)):
            j = (i + 1) % len(lo)
            bm.faces.new((lo[i], lo[j], hi[j], hi[i]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new("p")
    bm.to_mesh(me)
    bm.free()
    return bpy.data.objects.new("p", me)


def bx(x): return BX + x
def by(y): return BY + y


def envelope():
    """The shell's outside, solid."""
    z0, turns = TOP - EDGE * math.sin(math.pi / 4), [math.pi / 4 * k / 6 for k in range(7)]
    b = loft([(outline(WHOLE), RIM - 1)] + [(outline(WHOLE, EDGE * (1 - math.cos(t))), z0 + EDGE * math.sin(t)) for t in turns])
    bpy.context.scene.collection.objects.link(b)
    # finger scoops: one 45 degree bevel along the lower edge and around the neck. It prints without support
    far = [(60, BODY_Y0, 1), (60, 90, 1), (-60, 90, 1), (-60, BODY_Y0, 1)]
    low, d = WHOLE[:3] + far + WHOLE[-1:], TOP + 1 - SCOOP_Z
    return op(b, loft([(outline(low), RIM - 2), (outline(low), SCOOP_Z), (outline(low, d), TOP + 1)]), "INTERSECT")


def build_shell(mat):
    """Walls, front face and the USB neck. Prints front face down."""
    b = envelope()
    for c in list(b.users_collection):
        c.objects.unlink(b)
    part(b, "shell", "case", mat)
    cut(b, prism(outline(BODY, WALL), RIM - 2, CEIL))
    k = BODY_Y0 - SCOOP_Z                    # the wall follows the scoops inside
    add(b, prism([(YI - .5, YI - .5 - k - 2.26), (CEIL + .5 + k + 2.26, CEIL + .5), (YI - .5, CEIL + .5)], -XI - .3, XI + .3, "x"))
    # the display and its flex cable sink into the face
    cut(b, box(bx(OLED[0] - .4), bx(OLED[1] + .4), by(-OLED[2] - .3), by(OLED[2] + .4), CEIL - 1, BZ + OLED[3] + .1))
    # plug pocket and mouth, both open towards the back plate, then the cable's way in
    cut(b, prism(slot(PLUG_HALF, PLUG_R_TOP), PLUG_Y0, PLUG_Y1, "y"),
        box(-PLUG_HALF - PLUG_R, PLUG_HALF + PLUG_R, PLUG_Y0, PLUG_Y1, RIM - 2, .3),
        prism(slot(PLUG_HALF + .3, 1.45), -1, PLUG_Y0 + 1, "y"),
        box(-4.3, 4.3, -1, PLUG_Y0 + 1, RIM - 2, 0),
        box(-PLUG_HALF, PLUG_HALF, PLUG_Y1 - 1, YI + 1, RIM - 2, 1.4))
    y0, y1 = by(-PCB_W / 2), by(PCB_W / 2)
    # feet the board's front rests on; the gap at x 7 to 20 is for the display's flex cable
    z = BZ + .05
    add(b, *[box(a, c, YI - .5, y0 + 1.2, z, CEIL + .5) for a, c in ((-16, -11), (23, 28))],
        *[box(a, c, y1 - 1.2, Y_LOW - WALL + .5, z, CEIL + .5) for a, c in ((-2, 3), (12, 17), (25, 30))])
    # stops at the USB end, and a ledge that the antenna end slides under
    stop = bx(PCB_X0) - .3
    add(b, *[box(stop - 1.6, stop, by(s * 9) - 1.6, by(s * 9) + 1.6, PCB_B - d, CEIL + .5)
             for s, d in ((-1, .2), (1, .8))])       # the USB cable passes behind the lower one
    add(b, prism([(XI - 1.7, PCB_B - .5), (XI + .5, PCB_B - .5), (XI + .5, PCB_B - 2.6), (XI, PCB_B - 2.6),
                  (XI - 1.7, PCB_B - 1.6)], by(-4), by(4), "y"))
    for x, y, d in SCREWS:
        if d:
            ex = -X1 + .9 if x < 0 else X1 - .9
            ey = BODY_Y0 + .9 if y < BY else (Y_HIGH if x < 0 else Y_LOW) - .9
            add(b, prism(circle(x, y, d), RIM - 1, CEIL + .5), box(min(x, ex), max(x, ex), y - 1, y + 1, RIM - 1, CEIL + .5),
                box(x - 1, x + 1, min(y, ey), max(y, ey), RIM - 1, CEIL + .5))
    show(op(b, envelope(), "INTERSECT"))      # nothing inside may show outside
    for x, y, d in SCREWS:
        cut(b, prism(circle(x, y, SCREW_PILOT, 24), RIM - 2, RIM + 6.3))
    cut(b, prism(circle(SMA[0], SMA[1], SMA_HOLE), Y_HIGH - WALL - 1, Y_HIGH + 1, "y"),
        prism(circle(SMA[0], SMA[1], 10.4), Y_HIGH - .4, Y_HIGH + 1, "y"))      # a flat seat for the nut
    # display window, wider at the front
    cx, cy, ww, wh = bx(WINDOW[0]), by(WINDOW[1]), WINDOW[2] / 2, WINDOW[3] / 2
    cut(b, prism(rounded(rect(cx - ww, cx + ww, cy - wh, cy + wh), 1), CEIL - 2, TOP + 1),
        prism(rounded(rect(cx - ww, cx + ww, cy - wh, cy + wh), 1), TOP - .6, TOP + .01,
              poly_b=rounded(rect(cx - ww - .6, cx + ww + .6, cy - wh - .6, cy + wh + .6), 1.6)))
    # PRG: a tongue cut on three sides. RST: a pinhole, so it is not pressed by accident
    px, py = bx(PRG[0]), by(PRG[1])
    x0, x1, h, s = px - 2.8, px + 11.5, 3.0, .6
    cut(b, box(x0 - s, x1, py - h - s, py - h, CEIL - 1, TOP + 1), box(x0 - s, x1, py + h, py + h + s, CEIL - 1, TOP + 1),
        box(x0 - s, x0, py - h - s, py + h + s, CEIL - 1, TOP + 1), box(x0 - .1, x1, py - h - .1, py + h + .1, CEIL - 1, CEIL + .6))
    add(b, prism(circle(px, py, 3.2, 32), BZ + BUTTON_H + .3, CEIL + 1))
    cut(b, prism(circle(bx(RST[0]), by(RST[1]), 1.8, 32), CEIL - 1, TOP + 1),
        prism(circle(px, py, 3.2, 32), TOP - .4, TOP + 1))                       # a dimple to find PRG by touch
    # grooves like the grip's, on the half without the display, around the key and the pinhole
    g0, g1, top = -X1 + 3.4, bx(OLED[0]) - 2.2, Y_HIGH - 2.6
    y = BODY_Y0 + TOP - SCOOP_Z + 1.7
    while y < top:
        runs = [(g0, g1 if y < Y_LOW - 2 else -18.6)]
        if py - h - 1.6 < y < py + h + 1.6:
            runs = [(g0, x0 - 1.8)]
        elif abs(y - by(RST[1])) < 1.7:
            runs = [(g0, bx(RST[0]) - 2.2), (bx(RST[0]) + 2.2, g1)]
        cut(b, *[box(a, c, y - GROOVE_W / 2, y + GROOVE_W / 2, TOP - GROOVE_D, TOP + 1) for a, c in runs])
        y += GROOVE_STEP
    return cut(b, box(-50, 50, -10, 70, RIM - 5, RIM))     # one flat rim


def build_back(mat):
    """The plate against the Brick, with a frame around its top edge and corners. Prints flat, frame up."""
    b = part(prism(outline(WHOLE), BRICK_BACK, FLOOR), "back", "case", mat)
    # the Brick's outline with room around it, open at the bottom
    w, y1 = BRICK_W / 2 + HOOK_GAP, BRICK_TOP + .6
    ring = lambda d: outline([(w, -40, 3), (w, y1, 3), (-w, y1, 3), (-w, -40, 3)], -d)
    z = BRICK_FRONT + .3                     # here the lip starts to lean over the front, around its soft edge
    end = BRICK_FRONT - 3.0
    x, y = PICTURE[0] + VIEW, PICTURE[1] + VIEW  # the opening: the lips lie on the metal edge and the black border
    view = lambda y0, r, d=0: outline([(x, y0, r), (x, y, 1), (-x, y, 1), (-x, y0, r)], d)      # same first corner as ring
    c = loft([(ring(HOOK - .8), FLOOR), (ring(HOOK), FLOOR - .8), (ring(HOOK), end + 1.4), (ring(HOOK - 1.4), end)])
    bpy.context.scene.collection.objects.link(c)
    cut(c, loft([(ring(0), BRICK_BACK), (ring(0), z), (view(-40, 1, .1), z - 2.1), (view(-40, 1, .1), end - 1)]))
    # the frame's ends lean like the shoulder keys
    lean = lambda a, d: [(-60, FLOOR + 1), (a, FLOOR + 1), (a + d, end - 1), (-60, end - 1)]
    cut(c, prism(lean(SLIDER_TOP + 1.2, 3.5), -60, 0, "x"), prism(lean(BODY_Y0 - 2.9, 3.5), 0, 60, "x"),
        box(0, w - .01, -60, BODY_Y0 + .01, BRICK_BACK - .01, FLOOR + 1))
    # volume side: a window around the keys, and a groove they pass through on the way down
    ky, kz = (KEYS_Y[0], KEYS_Y[1]), (KEYS_Z[0] - .8, KEYS_Z[1] + .8)
    cut(c, prism(rounded(rect(*ky, *kz), 2.4), w - 1, w + 9, "x"), box(w - 1, w + 1.1, 0, 46, *KEYS_Z))
    # the bezel goes on around the screen: a strip down each side and a bar below. The strips also hold the Brick's sides,
    # in front of the slider and the power key, and lean away from them to leave room for a finger
    low, out, lean_z = LOGO_TOP + .2, w + HOOK - .01, KEYS_Z[0] - .5
    yl, yr = SLIDER_TOP + 7, BODY_Y0 + 3     # up into the frame's sides
    hoop = [(-out, low, 5.4), (out, low, 5.4), (out, yr, .3), (0, yr, .3), (0, yl, .3), (-out, yl, .3)]
    hoop = loft([(outline(hoop, HOOK - .6), lean_z), (outline(hoop), lean_z - HOOK + .6), (outline(hoop), end + 1.4),
                 (outline(hoop, 1.4), end)])
    bpy.context.scene.collection.objects.link(hoop)
    cut(hoop, box(-w, w, -40, 60, BRICK_FRONT - .4, 0))                          # it slides over the glass, which is flush
    add(c, hoop)
    low = PICTURE[2] - VIEW                  # wide open towards the eye; the picture's corners are square
    cut(c, loft([(view(low, 1), BRICK_FRONT), (view(low, 1), end + .8), (view(low, 1, -1.9), end - .1)]))
    # a slot over the light bar. Its long edge is a bridge in the print: two thin posts hold it, to snip out afterwards
    lx, l0, l1 = LIGHT_W / 2 + 2, LIGHT_Z - .6, BRICK_BACK
    cut(c, prism(rounded(rect(-lx, lx, l0, l1), 2), 40, 60, "y"))
    add(c, *[box(x - .4, x + .4, y1 + .2, y1 + HOOK - .2, l0 - .5, l1 + .5) for x in (-7, 7)])
    add(b, c)
    # the board's battery socket sinks into the plate
    cut(b, box(bx(.9), bx(6.3), by(-3), by(3), FLOOR - POCKET - .1, FLOOR + 1))
    # room for the plug's lower half
    cut(b, box(-PLUG_HALF - 1.6, PLUG_HALF + 1.6, PLUG_Y0, PLUG_Y1, -PLUG_R, FLOOR + 1))
    for x, y, _ in SCREWS:
        cut(b, prism(circle(x, y, SCREW_HOLE, 32), BRICK_BACK - 1, FLOOR + 1),
            prism(circle(x, y, SCREW_HEAD + .4, 32), BRICK_BACK - .01, BRICK_BACK + .2 + (SCREW_HEAD - SCREW_HOLE) / 2,
                  poly_b=circle(x, y, SCREW_HOLE, 32)))
    return b


def reference_brick():
    """pocketforge-os/platform's Brick (MIT): x right, y up, z to the front, from the lower left corner."""
    turn = Matrix(((-1, 0, 0, 36.4), (0, 1, 0, -64.44), (0, 0, -1, 4.15), (0, 0, 0, 1)))
    looks = {"shell": material("brick metal", (.32, .33, .35, 1), .9, .35), "controls": material("brick keys", (.06, .06, .07, 1))}
    for n, m in looks.items():
        path = os.path.join(HERE, "ref", f"brick-{n}.stl")
        if os.path.exists(path):
            bpy.ops.wm.stl_import(filepath=path)
            o = bpy.context.view_layer.objects.active
            o.data.transform(turn)
            for v in o.data.vertices:        # the plastic Brick, brought to this one's size
                v.co.x *= BRICK_W / 72.8
                v.co.y += (BRICK_TOP - 46.31) * (v.co.y > 11 or v.co.z < -15.8 and v.co.y > -45)
            if n == "shell":                 # it draws the glass 0.5 mm proud; the real one is flush
                for v in o.data.vertices:
                    v.co.z = max(v.co.z, -15.85)
            if n == "controls":              # the Hammer's front keys sit elsewhere, read off straightened photos
                for v in o.data.vertices:
                    x, y, z = v.co
                    if z < -15.8 and y > -45:
                        v.co.y += -4.4 if y > -17 and -9 < x < 10.1 else 1.9 if x > 9 else -1.3
            if n == "shell":                 # it draws the back's screw heads raised, only to show them
                bm = bmesh.new()
                bm.from_mesh(o.data)
                bmesh.ops.delete(bm, geom=[v for v in bm.verts if v.co.z > -3.75 and v.co.y > 35 and abs(v.co.x) > 25])
                bm.to_mesh(o.data)
                bm.free()
            for c in list(o.users_collection):
                c.objects.unlink(o)
            part(o, "brick " + n, "brick", m)
    gx, gt, gb = GLASS
    px, pt, pb = PICTURE
    glass = part(prism(rounded(rect(-gx, gx, gb, gt), 2), -15.9, -15.8), "brick glass", "brick", material("brick glass", (.004, .005, .006, 1), 0, .1))
    cut(glass, box(-px, px, pb, pt, -17, -14))
    part(box(-px, px, pb, pt, -15.9, -15.8), "brick screen", "brick", material("brick screen", (.05, .09, .15, 1), 0, .1))


def reference_parts():
    """The board and bought parts, to look at and to check against. Not printed."""
    path = os.path.join(HERE, "ref", "heltec-v3.7.glb")
    if os.path.exists(path):
        before = set(bpy.data.objects)
        bpy.ops.import_scene.gltf(filepath=path)
        new = [o for o in bpy.data.objects if o not in before]
        meshes = [o for o in new if o.type == "MESH"]
        bpy.context.view_layer.update()
        for o in meshes:
            o.data = o.data.copy()
            o.data.transform(o.matrix_world)
            o.parent, o.matrix_world = None, Matrix()
        for o in new:
            if o.type != "MESH":
                bpy.data.objects.remove(o)
        with bpy.context.temp_override(active_object=meshes[0], selected_editable_objects=meshes, selected_objects=meshes):
            bpy.ops.object.join()
        o = meshes[0]
        xs = [v.co.x for v in o.data.vertices]
        k = 52.29 / (max(xs) - min(xs))      # glTF is in metres
        o.data.transform(Matrix.Translation((BX, BY, BZ)) @ Matrix.Scale(k, 4))
        for m in o.data.materials:           # show the STEP's colours in solid view
            n = m and m.node_tree and m.node_tree.nodes.get("Principled BSDF")
            if n:
                m.diffuse_color = n.inputs["Base Color"].default_value
        for c in list(o.users_collection):
            c.objects.unlink(o)
        o.name = "heltec v3"
        link(o, "parts")
    clear, black = material("oled frame", (.8, .85, .9, 1)), material("glass", (.01, .01, .015, 1), 0, .1)
    gold, steel = material("gold", (.8, .55, .15, 1), 1, .3), material("steel", (.55, .55, .58, 1), 1, .35)
    rubber = material("rubber", (.03, .03, .03, 1), 0, .7)
    x0, x1, hw, h = OLED
    part(box(bx(x0), bx(x1), by(-hw), by(hw), BZ + 1.4, BZ + h - .9), "oled frame", "parts", clear)
    part(box(bx(17.9), bx(45.2), by(-5.3), by(9.28), BZ + h - .9, BZ + h), "oled glass", "parts", black)
    # USB-C plug in the stem, and the angled plug in the board
    part(prism(slot(2.87, 1.2), -6.5, 2, "y"), "brick plug shell", "parts", steel)
    part(prism(slot(PLUG_HALF - .15, PLUG_R_TOP - .1), PLUG_Y0 + .1, PLUG_Y1 - .1, "y"), "brick plug", "parts", rubber)
    ux, uz = bx(-1.63), BZ + 1.2
    part(box(ux - 9.5, ux - .3, by(-6), by(6), uz - 3, uz + 3), "board plug", "parts", rubber)
    # SMA bulkhead, nut and an 868 MHz stub antenna
    sx, sz, yi = SMA[0], SMA[1], Y_HIGH - WALL
    hexa = lambda d: circle(sx, sz, d / math.cos(math.pi / 6), 6)
    part(prism(circle(sx, sz, 6.2), yi - .01, yi + 11, "y"), "sma thread", "parts", gold)
    part(prism(hexa(8), yi - 2, yi - .02, "y"), "sma hex", "parts", gold)
    part(prism(circle(sx, sz, 3.5), yi - 8, yi - 2, "y"), "sma tail", "parts", gold)
    part(prism(hexa(8), Y_HIGH + .5, Y_HIGH + 2.7, "y"), "sma nut", "parts", gold)
    part(prism(circle(sx, sz, 9.5), Y_HIGH + 3.2, Y_HIGH + 50, "y"), "antenna", "parts", rubber)
    # the pigtail: U.FL, along the gap above the display, to the SMA
    ch = by(OLED[2]) + 1.2
    tube("pigtail", .57, rubber, [
        (bx(49.1), by(0), BZ + 2.2), (bx(49.3), by(6), BZ + 2.4), (bx(47), ch, BZ + 2.4), (-9, ch, BZ + 2.4),
        (-15, ch + 1.4, 4), (-20, ch + 2.4, 1.2), (-27.4, ch, -.6), (-28.4, BODY_Y0 + 19.1, -.7), (-25, BODY_Y0 + 15.6, -.7),
        (sx, BODY_Y0 + 19.7, -.6), (sx, yi - 8.6, sz - .4), (sx, yi - 8, sz)])
    # the USB cable: from the Brick's plug up the neck, left behind the board's lower edge, into the side of the board's plug
    tube("usb cable", CABLE / 2, material("cable", (.75, .2, .05, 1), 0, .5), [
        (0, PLUG_Y1, 0), (0, 15, 0), (0, BODY_Y0 + 3.5, -.1), (-7, BODY_Y0 + 3.5, -.1), (-15, BODY_Y0 + 3.5, -.1), (-20, BODY_Y0 + 3.3, -.1), (-25, BODY_Y0 + 3.3, -.1), (-25, BODY_Y0 + 4.5, uz),
        (-25, by(-6), uz)])


def tube(name, r, mat, pts):
    cu = bpy.data.curves.new(name, "CURVE")
    cu.dimensions, cu.bevel_depth = "3D", r
    sp = cu.splines.new("NURBS")
    sp.points.add(len(pts) - 1)
    for p, q in zip(sp.points, pts):
        p.co = (*q, 1)
    sp.use_endpoint_u, sp.order_u = True, 3
    cu.materials.append(mat)
    ob = link(bpy.data.objects.new(name, cu), "parts")
    print(f"{name}: {sp.calc_length():.0f} mm")


def tidy(ob):
    """Merge the slivers the booleans leave, so the STL is watertight."""
    bm = bmesh.new()
    bm.from_mesh(ob.data)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=.002)
    bmesh.ops.dissolve_degenerate(bm, edges=bm.edges, dist=.002)
    bmesh.ops.triangulate(bm, faces=bm.faces)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=.002)
    bmesh.ops.delete(bm, geom=[e for e in bm.edges if not e.link_faces], context="EDGES")
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if not v.link_faces], context="VERTS")
    bm.to_mesh(ob.data)
    bm.free()


def volume(ob):
    bm = bmesh.new()
    bm.from_mesh(ob.data)
    v, bad = bm.calc_volume(), sum(not e.is_manifold for e in bm.edges)
    pieces, todo = 0, set(bm.verts)
    while todo:
        pieces, stack = pieces + 1, [todo.pop()]
        while stack:
            near = {e.other_vert(w) for w in [stack.pop()] for e in w.link_edges} & todo
            todo -= near
            stack.extend(near)
    bm.free()
    return v, bad, pieces


def collisions():
    """Pairs whose surfaces cross. The printed parts must clear each other, the board and the bought parts."""
    dg = bpy.context.evaluated_depsgraph_get()
    trees = {}
    for n in ("case", "parts", "brick"):
        for o in bpy.data.collections[n].objects:
            trees[o.name] = BVHTree.FromObject(o, dg)
    hits = {}
    for a in ("shell", "back"):
        for b, t in trees.items():
            if b != a and (b, a) not in hits:
                pairs = trees[a].overlap(t)
                if pairs:
                    dgm = bpy.data.objects[a].data.polygons
                    c = sum((dgm[i].center for i, _ in pairs), Vector()) / len(pairs)
                    hits[a, b] = (len(pairs), tuple(round(v, 1) for v in c))
    return hits


def slide_on(*parts):
    """Move the module down onto the Brick, from 60 mm up: the heights where something touches."""
    brick = [o for o in bpy.data.collections["brick"].objects]
    dg = bpy.context.evaluated_depsgraph_get()
    still = [(o.name, BVHTree.FromObject(o, dg)) for o in brick]
    hits = {}
    for up in range(120):
        for p in parts:
            bm = bmesh.new()
            bm.from_mesh(p.data)
            bm.transform(Matrix.Translation((0, up / 2, 0)))
            t = BVHTree.FromBMesh(bm)
            bm.free()
            for n, k in still:
                if t.overlap(k):
                    hits.setdefault((p.name, n), []).append(up / 2)
    return hits


def screw_access(back):
    """The smallest tilt at which a 1.3 mm hex key reaches each screw past the frame. None: it can't."""
    t = BVHTree.FromObject(back, bpy.context.evaluated_depsgraph_get())
    out = []
    for x, y, _ in SCREWS:
        def clear(d, z0, z1, m=Matrix()):
            o = prism(circle(x, y, d, 16), z0, z1)
            o.data.transform(m)
            bm = bmesh.new()
            bm.from_mesh(o.data)
            free = not t.overlap(BVHTree.FromBMesh(bm))
            bm.free()
            me = o.data
            bpy.data.objects.remove(o)
            bpy.data.meshes.remove(me)
            return free
        at = Matrix.Translation((x, y, BRICK_BACK))
        turns = ((a, at @ Matrix.Rotation(math.radians(k * 45), 4, "Z") @ Matrix.Rotation(math.radians(a), 4, "X") @ at.inverted())
                 for a in range(0, 13, 2) for k in range(8))
        head = clear(SCREW_HEAD, BRICK_BACK - 3, BRICK_BACK - .2)
        out.append(next((a for a, m in turns if clear(1.6, BRICK_BACK - 60, BRICK_BACK - .5, m)), None) if head else None)
    return out


def main():
    for n in ("case", "parts", "brick"):
        c = bpy.data.collections.get(n)
        for o in list(c.objects) if c else []:
            bpy.data.objects.remove(o)
    bpy.data.orphans_purge(do_recursive=True)    # or every rebuild leaves its meshes in memory
    dark, light = material("print dark", (.12, .12, .13, 1)), material("print gray", (.5, .5, .51, 1))
    shell, back = build_shell(light), build_back(dark)
    reference_parts()
    reference_brick()
    for o in (shell, back):
        tidy(o)
        v, bad, pieces = volume(o)
        print(f"{o.name}: {o.dimensions.x:.1f} x {o.dimensions.y:.1f} x {o.dimensions.z:.1f} mm, "
              f"{v / 1000:.1f} cm3, open edges {bad}, pieces {pieces}")
        assert v > 0 and bad == 0 and pieces == 1, o.name
        for q in bpy.context.selected_objects:
            q.select_set(False)
        o.select_set(True)
        bpy.context.view_layer.objects.active = o
        bpy.ops.wm.stl_export(filepath=os.path.join(HERE, o.name + ".stl"), export_selected_objects=True)
    # a slice of the back around the Brick's top corners, lying flat: the quick print that tells whether the size is right
    gauge = bpy.data.objects.new("fit", back.data.copy())
    bpy.context.scene.collection.objects.link(gauge)
    op(gauge, box(-60, 60, BRICK_TOP - 4.5, BRICK_TOP - .3, -40, 20), "INTERSECT")
    tidy(gauge)
    gauge.data.transform(Matrix.Rotation(math.pi / 2, 4, "X"))
    v, bad, pieces = volume(gauge)
    print(f"fit: {v / 1000:.1f} cm3, open edges {bad}, pieces {pieces}")
    assert bad == 0 and pieces == 1
    for q in bpy.context.selected_objects:
        q.select_set(False)
    gauge.select_set(True)
    bpy.ops.wm.stl_export(filepath=os.path.join(HERE, "fit.stl"), export_selected_objects=True)
    bpy.data.objects.remove(gauge)
    hits = collisions()
    print("collisions:", hits or "none")
    slide = slide_on(back, shell)
    print("sliding on:", slide or "free")
    access = screw_access(back)
    print("hex key tilt, degrees:", access)
    assert not hits and not slide and None not in access
    print(f"board top z {BZ:.2f}, ceiling {CEIL:.2f}, front {TOP:.2f}, top edge {Y_LOW:.1f}/{Y_HIGH:.1f}")


main()
