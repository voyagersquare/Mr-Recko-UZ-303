"""
Mr. Recko UZ-303 -- procedural Blender model + UI renders.

Run with Blender's Python (either `blender -b -P blender_build.py -- [opts]`
or the `bpy` pip module: `python blender_build.py [opts]`).

Options:
  --preview         quick low-res, low-sample render
  --only off|on|knob

Outputs (into ../Resources):
  panel_off.png     full device, every LED off
  panel_on.png      full device, every LED lit (editor crops lit keys from it)
  knob_strip.png    101 frames of the knob (transparent, with shadow), 10 x 11 grid
  layout.json       projected screen geometry of every control
"""
import json
import math
import os
import sys

import bpy  # noqa: I001  (bpy must be imported before bmesh)
import bmesh
from mathutils import Vector

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import layout as L  # noqa: E402

ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
PREVIEW = "--preview" in ARGS
ONLY = ARGS[ARGS.index("--only") + 1] if "--only" in ARGS else None

BUILD = os.path.join(HERE, "build")
RES = os.path.join(HERE, "..", "Resources")
os.makedirs(RES, exist_ok=True)

K = L.MM_PER_PX
TILT = math.radians(16.0)           # camera tilt (shows the front face like the product shot)
YS = 1.0 / math.cos(TILT)           # Y stretch so projected plate matches panel px exactly
RENDER_SCALE = 1.0 if PREVIEW else 2.0
SAMPLES = 32 if PREVIEW else 160

KNOB_FRAMES = 101
KNOB_CELL = 150                     # panel px
KNOB_COLS = 10

PLATE_Z = 0.8                       # top of the aluminium plate (mm)


def W(px, py, z=0.0):
    """panel px -> world mm"""
    return Vector(((px - L.PANEL_W / 2) * K, (L.PANEL_H / 2 - py) * K * YS, z))


def srgb(c):
    def f(v):
        v /= 255.0
        return v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4
    return (f(c[0]), f(c[1]), f(c[2]), 1.0)


# ---------------------------------------------------------------------------
# scene setup
# ---------------------------------------------------------------------------
def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)


def setup_render(scene, w, h):
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = SAMPLES
    scene.cycles.use_denoising = True
    try:
        scene.cycles.denoiser = "OPENIMAGEDENOISE"
    except Exception:
        pass
    scene.cycles.max_bounces = 6
    scene.render.resolution_x = int(w)
    scene.render.resolution_y = int(h)
    scene.render.resolution_percentage = 100
    scene.render.film_transparent = True
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGBA"
    scene.render.image_settings.color_depth = "8"
    scene.view_settings.view_transform = "Standard"
    scene.view_settings.look = "None"
    scene.view_settings.exposure = 0.0


def world(scene):
    w = bpy.data.worlds.new("World")
    scene.world = w
    w.use_nodes = True
    bg = w.node_tree.nodes["Background"]
    bg.inputs["Color"].default_value = (0.62, 0.62, 0.64, 1)
    bg.inputs["Strength"].default_value = 0.22
    # the flat grey world must not show up in reflections: glossy surfaces only mirror the
    # softbox / lights, so black plastic stays deep black with a soft sheen
    try:
        w.visibility.glossy = False
    except AttributeError:
        w.cycles_visibility.glossy = False


def lights(coll):
    def area(name, loc, size, energy, color=(1, 1, 1)):
        ld = bpy.data.lights.new(name, "AREA")
        ld.shape = "DISK"
        ld.size = size
        ld.energy = energy
        ld.color = color
        o = bpy.data.objects.new(name, ld)
        o.location = loc
        d = Vector((0, 0, 0)) - Vector(loc)
        o.rotation_euler = d.to_track_quat("-Z", "Y").to_euler()
        coll.objects.link(o)
        return o
    # key light: soft box above, slightly to the left and toward the front
    area("Key", (-180, -120, 520), 300, 2.3e6, (1.0, 0.985, 0.96))
    # fill from the right
    area("Fill", (320, 60, 300), 300, 3.0e5, (0.95, 0.97, 1.0))
    # front light so the front face / jacks are readable
    area("Front", (0, -520, 120), 300, 2.0e5)
    reflection_softbox(coll)


def reflection_softbox(coll):
    """A large emitter placed exactly in the mirror direction of the (orthographic) camera.
    It is invisible to the camera and diffusely almost irrelevant, but every glossy surface
    (black plastic, keys, knobs) reflects it as a soft diagonal sheen."""
    centre = W(L.PANEL_W / 2, L.PANEL_H / 2, 0)
    mirror = Vector((0, math.sin(TILT), math.cos(TILT)))
    dist = 900.0
    size = 700.0
    me = bpy.data.meshes.new("Softbox")
    bm = bmesh.new()
    h = size / 2
    vs = [bm.verts.new(v) for v in ((-h, -h, 0), (h, -h, 0), (h, h, 0), (-h, h, 0))]
    face = bm.faces.new(vs)
    uv = bm.loops.layers.uv.new()
    for loop in face.loops:
        co = loop.vert.co
        loop[uv].uv = ((co.x + h) / size, (co.y + h) / size)
    bm.to_mesh(me)
    bm.free()
    o = bpy.data.objects.new("Softbox", me)
    o.location = centre + mirror * dist
    o.rotation_euler = (-mirror).to_track_quat("-Z", "Y").to_euler()
    o.visible_camera = False
    o.visible_shadow = False
    o.visible_diffuse = False
    coll.objects.link(o)
    m = bpy.data.materials.new("SoftboxMat")
    m.use_nodes = True
    nt = m.node_tree
    n = nt.nodes
    for x in list(n):
        if x.type != "OUTPUT_MATERIAL":
            n.remove(x)
    out = [x for x in n if x.type == "OUTPUT_MATERIAL"][0]
    tc = n.new("ShaderNodeTexCoord")
    # diagonal band: brighter towards the upper left, fading to nothing at the lower right
    grad = n.new("ShaderNodeTexGradient")
    grad.gradient_type = "LINEAR"
    mp = n.new("ShaderNodeMapping")
    mp.inputs["Rotation"].default_value = (0, 0, math.radians(-35))
    mp.inputs["Location"].default_value = (-0.15, 0.45, 0)
    nt.links.new(tc.outputs["UV"], mp.inputs["Vector"])
    nt.links.new(mp.outputs["Vector"], grad.inputs["Vector"])
    ramp = n.new("ShaderNodeValToRGB")
    e = ramp.color_ramp.elements
    e[0].position = 0.0
    e[0].color = (0.85, 0.85, 0.88, 1)
    e[1].position = 0.6
    e[1].color = (0.0, 0.0, 0.0, 1)
    nt.links.new(grad.outputs["Fac"], ramp.inputs["Fac"])
    em = n.new("ShaderNodeEmission")
    em.inputs["Strength"].default_value = 0.4
    nt.links.new(ramp.outputs["Color"], em.inputs["Color"])
    nt.links.new(em.outputs[0], out.inputs["Surface"])
    o.data.materials.append(m)
    return o


def camera(scene, coll, center_px=(L.PANEL_W / 2, L.PANEL_H / 2), span_px=L.PANEL_H, name="Cam"):
    cd = bpy.data.cameras.new(name)
    cd.type = "ORTHO"
    cd.ortho_scale = span_px * K
    cd.clip_start = 1
    cd.clip_end = 5000
    o = bpy.data.objects.new(name, cd)
    target = W(center_px[0], center_px[1], 0)
    D = 1500
    o.location = target + Vector((0, -D * math.sin(TILT), D * math.cos(TILT)))
    o.rotation_euler = (TILT, 0, 0)
    coll.objects.link(o)
    scene.camera = o
    return o


# ---------------------------------------------------------------------------
# materials
# ---------------------------------------------------------------------------
def planar_tex(nt, path, interp="Cubic"):
    """world-XY planar projection of a panel-sized texture"""
    n = nt.nodes
    geo = n.new("ShaderNodeNewGeometry")
    mp = n.new("ShaderNodeMapping")
    mp.vector_type = "POINT"
    mp.inputs["Scale"].default_value = (1.0 / (K * L.PANEL_W), 1.0 / (K * YS * L.PANEL_H), 1)
    sep = n.new("ShaderNodeSeparateXYZ")
    comb = n.new("ShaderNodeCombineXYZ")
    add_u = n.new("ShaderNodeMath"); add_u.operation = "ADD"; add_u.inputs[1].default_value = 0.5
    add_v = n.new("ShaderNodeMath"); add_v.operation = "ADD"; add_v.inputs[1].default_value = 0.5
    nt.links.new(geo.outputs["Position"], mp.inputs["Vector"])
    nt.links.new(mp.outputs["Vector"], sep.inputs[0])
    nt.links.new(sep.outputs[0], add_u.inputs[0])
    nt.links.new(sep.outputs[1], add_v.inputs[0])
    nt.links.new(add_u.outputs[0], comb.inputs[0])
    nt.links.new(add_v.outputs[0], comb.inputs[1])
    img = bpy.data.images.load(path, check_existing=True)
    tex = n.new("ShaderNodeTexImage")
    tex.image = img
    tex.interpolation = interp
    tex.extension = "CLIP"
    nt.links.new(comb.outputs[0], tex.inputs["Vector"])
    return tex


def mix_rgb(nt, a, b, fac):
    m = nt.nodes.new("ShaderNodeMix")
    m.data_type = "RGBA"
    m.blend_type = "MIX"
    nt.links.new(fac, m.inputs[0])
    for sock, val in ((m.inputs[6], a), (m.inputs[7], b)):
        if isinstance(val, tuple):
            sock.default_value = val
        else:
            nt.links.new(val, sock)
    return m.outputs[2]


def mix_val(nt, a, b, fac):
    m = nt.nodes.new("ShaderNodeMix")
    m.data_type = "FLOAT"
    nt.links.new(fac, m.inputs[0])
    m.inputs[2].default_value = a
    m.inputs[3].default_value = b
    return m.outputs[0]


def new_mat(name):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    bsdf = m.node_tree.nodes["Principled BSDF"]
    return m, m.node_tree, bsdf


def mat_plate():
    m, nt, b = new_mat("Plate")
    n = nt.nodes
    # brushed aluminium: noise stretched along X
    tc = n.new("ShaderNodeTexCoord")
    mp = n.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (0.015, 3.5, 1.0)
    nt.links.new(tc.outputs["Object"], mp.inputs["Vector"])
    noise = n.new("ShaderNodeTexNoise")
    noise.inputs["Scale"].default_value = 9.0
    noise.inputs["Detail"].default_value = 12.0
    noise.inputs["Roughness"].default_value = 0.65
    nt.links.new(mp.outputs["Vector"], noise.inputs["Vector"])
    ramp = n.new("ShaderNodeValToRGB")
    ramp.color_ramp.elements[0].position = 0.3
    ramp.color_ramp.elements[0].color = srgb((232, 229, 218))
    ramp.color_ramp.elements[1].position = 0.7
    ramp.color_ramp.elements[1].color = srgb((250, 248, 238))
    nt.links.new(noise.outputs["Fac"], ramp.inputs["Fac"])
    tex = planar_tex(nt, os.path.join(BUILD, "plate_print.png"))
    # "dark" = printed black areas (the big black panel, legends): deep, glossy plastic-like ink
    bw = n.new("ShaderNodeRGBToBW")
    nt.links.new(tex.outputs["Color"], bw.inputs[0])
    lum8 = n.new("ShaderNodeMath"); lum8.operation = "MULTIPLY"; lum8.inputs[1].default_value = 10.0
    lum8.use_clamp = True
    nt.links.new(bw.outputs[0], lum8.inputs[0])
    dark = n.new("ShaderNodeMath"); dark.operation = "SUBTRACT"; dark.inputs[0].default_value = 1.0
    nt.links.new(lum8.outputs[0], dark.inputs[1])
    darkA = n.new("ShaderNodeMath"); darkA.operation = "MULTIPLY"
    nt.links.new(dark.outputs[0], darkA.inputs[0])
    nt.links.new(tex.outputs["Alpha"], darkA.inputs[1])
    ink = mix_rgb(nt, tex.outputs["Color"], (0.0035, 0.0035, 0.0042, 1.0), dark.outputs[0])
    col = mix_rgb(nt, ramp.outputs["Color"], ink, tex.outputs["Alpha"])
    nt.links.new(col, b.inputs["Base Color"])
    # printed black is smooth (no broad highlight from the key light), other inks satin
    rough_print = mix_val(nt, 0.45, 0.1, darkA.outputs[0])
    rmix = n.new("ShaderNodeMix"); rmix.data_type = "FLOAT"
    nt.links.new(tex.outputs["Alpha"], rmix.inputs[0])
    rmix.inputs[2].default_value = 0.32
    nt.links.new(rough_print, rmix.inputs[3])
    nt.links.new(rmix.outputs[0], b.inputs["Roughness"])
    nt.links.new(mix_val(nt, 0.12, 0.0, tex.outputs["Alpha"]), b.inputs["Metallic"])
    nt.links.new(mix_val(nt, 0.5, 0.35, tex.outputs["Alpha"]), b.inputs["Specular IOR Level"])
    coat = n.new("ShaderNodeMath"); coat.operation = "MULTIPLY"; coat.inputs[1].default_value = 0.85
    nt.links.new(darkA.outputs[0], coat.inputs[0])
    nt.links.new(coat.outputs[0], b.inputs["Coat Weight"])
    b.inputs["Coat Roughness"].default_value = 0.16
    b.inputs["Coat IOR"].default_value = 1.5

    bump = n.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = 0.05
    bump.inputs["Distance"].default_value = 0.02
    nt.links.new(noise.outputs["Fac"], bump.inputs["Height"])
    nt.links.new(bump.outputs["Normal"], b.inputs["Normal"])
    return m


def mat_body():
    m, nt, b = new_mat("Body")
    n = nt.nodes
    tex = planar_tex(nt, os.path.join(BUILD, "body_print.png"))
    col = mix_rgb(nt, srgb((30, 30, 33)), tex.outputs["Color"], tex.outputs["Alpha"])
    nt.links.new(col, b.inputs["Base Color"])
    b.inputs["Roughness"].default_value = 0.48
    b.inputs["Coat Weight"].default_value = 0.25
    b.inputs["Coat Roughness"].default_value = 0.3
    noise = n.new("ShaderNodeTexNoise")
    noise.inputs["Scale"].default_value = 900.0
    bump = n.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = 0.08
    nt.links.new(noise.outputs["Fac"], bump.inputs["Height"])
    nt.links.new(bump.outputs["Normal"], b.inputs["Normal"])
    return m


def mat_key(name, base, lit=False, glow=(1.0, 0.18, 0.35), glow_strength=1.6, rough=0.42, label_col=True):
    m, nt, b = new_mat(name)
    tex = planar_tex(nt, os.path.join(BUILD, "labels.png"))
    col = mix_rgb(nt, srgb(base), tex.outputs["Color"], tex.outputs["Alpha"])
    nt.links.new(col, b.inputs["Base Color"])
    b.inputs["Roughness"].default_value = rough
    b.inputs["Specular IOR Level"].default_value = 0.5
    b.inputs["Subsurface Weight"].default_value = 0.12
    b.inputs["Subsurface Radius"].default_value = (1.0, 0.4, 0.4)
    b.inputs["Subsurface Scale"].default_value = 0.6
    b.inputs["Coat Weight"].default_value = 0.45
    b.inputs["Coat Roughness"].default_value = 0.22
    if lit:
        inv = nt.nodes.new("ShaderNodeMath")
        inv.operation = "SUBTRACT"
        inv.inputs[0].default_value = 1.0
        nt.links.new(tex.outputs["Alpha"], inv.inputs[1])
        mul = nt.nodes.new("ShaderNodeMath")
        mul.operation = "MULTIPLY"
        mul.inputs[1].default_value = glow_strength
        nt.links.new(inv.outputs[0], mul.inputs[0])
        b.inputs["Emission Color"].default_value = (*glow, 1)
        nt.links.new(mul.outputs[0], b.inputs["Emission Strength"])
    return m


def mat_simple(name, col, rough=0.4, metal=0.0, emit=None, emit_strength=0.0):
    m, nt, b = new_mat(name)
    b.inputs["Base Color"].default_value = col if len(col) == 4 else srgb(col)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Metallic"].default_value = metal
    if emit:
        b.inputs["Emission Color"].default_value = (*emit, 1)
        b.inputs["Emission Strength"].default_value = emit_strength
    return m


# ---------------------------------------------------------------------------
# geometry helpers
# ---------------------------------------------------------------------------
def rounded_rect_pts(x0, y0, x1, y1, r, seg=8):
    """world-space rounded rectangle (x0<x1, y0<y1), CCW"""
    r = min(r, (x1 - x0) / 2 - 1e-3, (y1 - y0) / 2 - 1e-3)
    pts = []
    corners = [(x1 - r, y0 + r, -90), (x1 - r, y1 - r, 0), (x0 + r, y1 - r, 90), (x0 + r, y0 + r, 180)]
    for cx, cy, a0 in corners:
        for i in range(seg + 1):
            a = math.radians(a0 + 90 * i / seg)
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def prism(name, pts, z0, z1, coll, mat, bevel=0.0, bevel_seg=4, smooth=True):
    me = bpy.data.meshes.new(name)
    bm = bmesh.new()
    bot = [bm.verts.new((x, y, z0)) for x, y in pts]
    top = [bm.verts.new((x, y, z1)) for x, y in pts]
    bm.faces.new(list(reversed(bot)))
    bm.faces.new(top)
    n = len(pts)
    for i in range(n):
        j = (i + 1) % n
        bm.faces.new((bot[i], bot[j], top[j], top[i]))
    bm.to_mesh(me)
    bm.free()
    o = bpy.data.objects.new(name, me)
    coll.objects.link(o)
    o.data.materials.append(mat)
    if smooth:
        for p in me.polygons:
            p.use_smooth = True
    if bevel > 0:
        md = o.modifiers.new("bevel", "BEVEL")
        md.width = bevel
        md.segments = bevel_seg
        md.limit_method = "ANGLE"
        md.angle_limit = math.radians(40)
        md.harden_normals = True
        md.profile = 0.6
    return o


def px_rect_world(r):
    a = W(r[0], r[3])
    b = W(r[2], r[1])
    return a.x, a.y, b.x, b.y


def cylinder_pts(r, n=64, cx=0.0, cy=0.0):
    return [(cx + r * math.cos(2 * math.pi * i / n), cy + r * math.sin(2 * math.pi * i / n)) for i in range(n)]


# ---------------------------------------------------------------------------
# device
# ---------------------------------------------------------------------------
KEY_COLORS = {
    "dsp": (138, 139, 170),
    "edit": (138, 139, 170),
    "key": (160, 162, 184),
    "pad": (196, 203, 209),
    "ext": (112, 114, 132),
}
KEY_LIT = {
    "dsp": (236, 82, 122),
    "edit": (236, 82, 122),
    "key": (240, 112, 146),
    "pad": (236, 160, 176),
    "ext": (150, 120, 150),
}
KEY_HEIGHT = {"dsp": 4.2, "edit": 4.2, "key": 4.4, "pad": 6.2, "ext": 6.2}


def build_device(coll):
    mats = {
        "plate": mat_plate(),
        "body": mat_body(),
        "dark": mat_simple("Dark", (14, 14, 16), 0.5),
        "gap": mat_simple("Gap", (3, 3, 4), 0.9),
        "metal": mat_simple("Metal", (180, 180, 185), 0.25, 1.0),
        "jackhole": mat_simple("JackHole", (4, 4, 5), 0.8),
        "led_off": mat_simple("LedOff", (60, 10, 12), 0.2),
        "led_on": mat_simple("LedOn", (255, 40, 40), 0.2, emit=(1.0, 0.05, 0.05), emit_strength=25),
    }
    off_mats, on_mats = {}, {}
    for st in KEY_COLORS:
        off_mats[st] = mat_key("Key_" + st, KEY_COLORS[st])
        on_mats[st] = mat_key("KeyLit_" + st, KEY_LIT[st], lit=True,
                              glow=(1.0, 0.06, 0.16) if st != "pad" else (1.0, 0.18, 0.28),
                              glow_strength=0.55 if st != "pad" else 0.35)

    # housing: top at z=0, front face visible through the camera tilt
    x0, y0, x1, y1 = px_rect_world(L.BODY)
    body = prism("Body", rounded_rect_pts(x0, y0, x1, y1, 5.0, 10), -L.BODY_FRONT_H_MM, 0.0, coll,
                 mats["body"], bevel=2.2, bevel_seg=6)

    # aluminium plate
    x0, y0, x1, y1 = px_rect_world(L.FACEPLATE)
    prism("Plate", rounded_rect_pts(x0, y0, x1, y1, L.FACEPLATE_R * K, 8), -0.2, PLATE_Z, coll,
          mats["plate"], bevel=0.35, bevel_seg=3)

    objects = {}
    # keys
    for bid, r, label, style, lit in L.BUTTONS:
        x0, y0, x1, y1 = px_rect_world(r)
        h = KEY_HEIGHT[style]
        rad = 1.3 if style not in ("pad", "ext") else 1.6
        o = prism("Key_" + bid, rounded_rect_pts(x0, y0, x1, y1, rad, 6), PLATE_Z - 0.5, PLATE_Z + h, coll,
                  off_mats[style], bevel=1.25 if style not in ("pad", "ext") else 1.8, bevel_seg=7)
        objects[bid] = (o, style, lit, h)
        # the opening in the plate around the key: a dark gap that sells the depth
        g = 0.55
        prism("Gap_" + bid, rounded_rect_pts(x0 - g, y0 - g, x1 + g, y1 + g, rad + g, 6), PLATE_Z - 0.6, PLATE_Z + 0.02,
              coll, mats["gap"], smooth=False)

    # PEAK led
    px, py, pr = L.PEAK_LED
    c = W(px, py)
    led = prism("PeakLed", cylinder_pts(pr * K, 24, c.x, c.y), PLATE_Z - 0.1, PLATE_Z + 0.5, coll,
                mats["led_off"], bevel=0.25, bevel_seg=3)

    # front face hardware (jacks, card slot, mic level knob)
    fy = W(0, L.BODY[3]).y
    def jack(px_x, r_mm=4.2):
        x = W(px_x, 0).x
        ring = prism("JackRing", cylinder_pts(r_mm, 40), 0, 1.2, coll, mats["metal"], bevel=0.3)
        ring.rotation_euler = (math.radians(90), 0, 0)
        ring.location = (x, fy - 0.0, -L.BODY_FRONT_H_MM * 0.45)
        hole = prism("JackHole", cylinder_pts(r_mm * 0.55, 32), 0, 1.4, coll, mats["jackhole"])
        hole.rotation_euler = (math.radians(90), 0, 0)
        hole.location = (x, fy - 0.05, -L.BODY_FRONT_H_MM * 0.45)
    jack(86)
    jack(662)
    # mic level knob
    x = W(556, 0).x
    mk = prism("MicKnob", cylinder_pts(4.5, 40), 0, 3.0, coll, mats["dark"], bevel=0.6)
    mk.rotation_euler = (math.radians(90), 0, 0)
    mk.location = (x, fy, -L.BODY_FRONT_H_MM * 0.45)
    # memory card slot cover
    cx0, cx1 = W(182, 0).x, W(474, 0).x
    cover = prism("CardCover", rounded_rect_pts(cx0, -L.BODY_FRONT_H_MM * 0.85, cx1, -L.BODY_FRONT_H_MM * 0.12, 2.0),
                  0, 3.0, coll, mats["body"], bevel=1.0)
    cover.rotation_euler = (math.radians(90), 0, 0)
    cover.location = (0, fy, 0)
    slot = prism("CardSlot", rounded_rect_pts(cx0 + 8, -L.BODY_FRONT_H_MM * 0.62, cx1 - 8, -L.BODY_FRONT_H_MM * 0.42, 1.0),
                 0, 3.2, coll, mats["dark"])
    slot.rotation_euler = (math.radians(90), 0, 0)
    slot.location = (0, fy, 0)

    return objects, led, off_mats, on_mats, mats


# ---------------------------------------------------------------------------
# knob
# ---------------------------------------------------------------------------
def lathe(name, profile, coll, mat, seg=128, smooth=True):
    """surface of revolution around Z from a (radius, z) profile (outside -> in, top closed at r=0)"""
    me = bpy.data.meshes.new(name)
    bm = bmesh.new()
    rings = []
    for r, z in profile:
        if r <= 1e-6:
            rings.append([bm.verts.new((0, 0, z))])
        else:
            rings.append([bm.verts.new((r * math.cos(2 * math.pi * i / seg), r * math.sin(2 * math.pi * i / seg), z))
                          for i in range(seg)])
    for ra, rb in zip(rings, rings[1:]):
        for i in range(seg):
            j = (i + 1) % seg
            if len(ra) == 1:
                bm.faces.new((ra[0], rb[j], rb[i]))
            elif len(rb) == 1:
                bm.faces.new((ra[i], ra[j], rb[0]))
            else:
                bm.faces.new((ra[i], ra[j], rb[j], rb[i]))
    if len(rings[0]) > 1:
        bm.faces.new(list(reversed(rings[0])))
    bm.normal_update()
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(me)
    bm.free()
    o = bpy.data.objects.new(name, me)
    coll.objects.link(o)
    o.data.materials.append(mat)
    if smooth:
        for p in me.polygons:
            p.use_smooth = True
    return o


def mat_gloss_black(name, col=(10, 10, 12), rough=0.3, coat=0.9, coat_rough=0.08):
    m, nt, b = new_mat(name)
    b.inputs["Base Color"].default_value = srgb(col)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Specular IOR Level"].default_value = 0.6
    b.inputs["Coat Weight"].default_value = coat
    b.inputs["Coat Roughness"].default_value = coat_rough
    return m


def build_knob(coll, loc=(0, 0, 0)):
    """Black knob like the original: a wide dished skirt with a raised rim, a narrow knurled
    column, a domed top with a cream pointer insert and a white line on the skirt."""
    black = mat_gloss_black("KnobBlack", (9, 9, 11), 0.28, 1.0, 0.06)
    skirt_m = mat_gloss_black("KnobSkirt", (7, 7, 8), 0.4, 0.35, 0.1)
    white = mat_simple("KnobWhite", (240, 237, 226), 0.28)
    wb = white.node_tree.nodes["Principled BSDF"]
    wb.inputs["Coat Weight"].default_value = 0.6
    wb.inputs["Coat Roughness"].default_value = 0.1
    wb.inputs["Subsurface Weight"].default_value = 0.15
    parts = []
    R = 57 * K                    # skirt radius (mm)
    C = R * 0.54                  # column radius
    H = 15.0                      # column top
    # skirt: outer wall, rounded rim lip, shallow dish that rises again to the column
    parts.append(lathe("KnobSkirt", [
        (R * 0.98, 0.0), (R, 0.25), (R, 1.3), (R * 0.995, 1.75), (R * 0.975, 2.05), (R * 0.95, 2.22),
        (R * 0.92, 2.25), (R * 0.89, 2.12), (R * 0.84, 1.92), (R * 0.72, 1.78), (C * 1.15, 1.85),
        (C * 1.04, 2.2), (C * 1.0, 2.6), (0, 2.6)], coll, skirt_m))
    # knurled column, slightly tapered
    teeth = 26
    me = bpy.data.meshes.new("KnobColumn")
    bm = bmesh.new()
    rings = []
    for z, sc in ((2.2, 1.06), (H - 0.6, 0.97)):
        ring = []
        for i in range(teeth * 4):
            a = 2 * math.pi * i / (teeth * 4)
            rr = C * sc * (1.0 if (i % 4) in (0, 1) else 0.9)
            ring.append(bm.verts.new((rr * math.cos(a), rr * math.sin(a), z)))
        rings.append(ring)
    n = len(rings[0])
    for i in range(n):
        j = (i + 1) % n
        bm.faces.new((rings[0][i], rings[0][j], rings[1][j], rings[1][i]))
    bm.faces.new(list(reversed(rings[0])))
    bm.faces.new(rings[1])
    bm.normal_update()
    bm.to_mesh(me)
    bm.free()
    col = bpy.data.objects.new("KnobColumn", me)
    coll.objects.link(col)
    col.data.materials.append(black)
    md = col.modifiers.new("bevel", "BEVEL")
    md.width = 0.22
    md.segments = 2
    md.limit_method = "ANGLE"
    md.angle_limit = math.radians(30)
    parts.append(col)
    # domed top
    Ct = C * 0.97
    parts.append(lathe("KnobTop", [
        (Ct * 0.98, H - 0.8), (Ct, H - 0.3), (Ct * 0.97, H + 0.25), (Ct * 0.9, H + 0.55), (Ct * 0.7, H + 0.75),
        (0, H + 0.85)], coll, black))
    # cream pointer insert: a short cylinder, off-centre toward the pointer, standing proud
    ins_r = C * 0.58
    ins_y = C * 0.33
    parts.append(prism("KnobInsert", cylinder_pts(ins_r, 64, 0, ins_y), H - 0.5, H + 1.7, coll, white,
                       bevel=0.35, bevel_seg=4))
    # white line on the skirt (dish) from the column to the rim
    parts.append(prism("KnobLine", rounded_rect_pts(-0.42, C * 1.12, 0.42, R * 0.93, 0.15), 1.6, 2.3, coll, white,
                       smooth=False))
    root = bpy.data.objects.new("KnobRoot", None)
    coll.objects.link(root)
    for p in parts:
        p.parent = root
    root.location = loc
    return root


# ---------------------------------------------------------------------------
# projection helpers
# ---------------------------------------------------------------------------
def project(scene, cam, p):
    from bpy_extras.object_utils import world_to_camera_view
    v = world_to_camera_view(scene, cam, p)
    return (v.x * L.PANEL_W, (1 - v.y) * L.PANEL_H)


def export_layout(scene, cam, objects):
    out = {"panel": [L.PANEL_W, L.PANEL_H], "buttons": {}, "knobs": {}}
    for bid, (o, style, lit, h) in objects.items():
        r = [b for b in L.BUTTONS if b[0] == bid][0][1]
        z = PLATE_Z + h
        p0 = project(scene, cam, W(r[0], r[1], z))
        p1 = project(scene, cam, W(r[2], r[3], z))
        q1 = project(scene, cam, W(r[2], r[3], PLATE_Z))
        out["buttons"][bid] = {
            "rect": [round(p0[0], 2), round(p0[1], 2), round(p1[0], 2), round(q1[1], 2)],
            "style": style, "lit": lit,
        }
    for k, (cx, cy, rad) in L.KNOBS.items():
        out["knobs"][k] = {"center": [cx, cy], "radius": rad}
    out["knob_strip"] = {"frames": KNOB_FRAMES, "cols": KNOB_COLS, "cell": KNOB_CELL,
                         "sweep_deg": L.KNOB_SWEEP_DEG}
    out["display"] = {"rect": list(L.DISPLAY), "digits": [list(d) for d in L.DISPLAY_DIGITS]}
    out["peak_led"] = list(L.PEAK_LED)
    with open(os.path.join(RES, "layout.json"), "w") as f:
        json.dump(out, f, indent=1)


# ---------------------------------------------------------------------------
# main
# ---------------------------------------------------------------------------
def main():
    reset()
    scene = bpy.context.scene
    scene.name = "Panel"
    setup_render(scene, L.PANEL_W * RENDER_SCALE, L.PANEL_H * RENDER_SCALE)
    world(scene)
    coll = scene.collection
    lights(coll)
    cam = camera(scene, coll)
    objects, led, off_mats, on_mats, mats = build_device(coll)
    bpy.context.view_layer.update()
    export_layout(scene, cam, objects)

    suffix = "_preview" if PREVIEW else ""
    if ONLY in (None, "off"):
        scene.render.filepath = os.path.join(RES if not PREVIEW else BUILD, f"panel_off{suffix}.png")
        bpy.ops.render.render(write_still=True)
        print("rendered", scene.render.filepath)
    if ONLY in (None, "on"):
        for bid, (o, style, lit, h) in objects.items():
            if lit:
                o.data.materials[0] = on_mats[style]
        led.data.materials[0] = mats["led_on"]
        scene.render.filepath = os.path.join(RES if not PREVIEW else BUILD, f"panel_on{suffix}.png")
        bpy.ops.render.render(write_still=True)
        print("rendered", scene.render.filepath)
        for bid, (o, style, lit, h) in objects.items():
            o.data.materials[0] = off_mats[style]
        led.data.materials[0] = mats["led_off"]

    if ONLY in (None, "knob"):
        render_knob_strip(suffix)


def render_knob_strip(suffix):
    # dedicated scene: knob + shadow catcher, same lights and camera tilt
    ks = bpy.data.scenes.new("Knob")
    cell = KNOB_CELL * (RENDER_SCALE if not PREVIEW else 1.0)
    setup_render(ks, cell, cell)
    world(ks)
    coll = ks.collection
    lights(coll)
    cam = camera(ks, coll, center_px=(L.PANEL_W / 2, L.PANEL_H / 2), span_px=KNOB_CELL, name="KnobCam")
    # put the knob at the panel centre so the camera geometry matches the panel camera
    centre = W(L.PANEL_W / 2, L.PANEL_H / 2, PLATE_Z)
    catcher = prism("Catcher", rounded_rect_pts(centre.x - 60, centre.y - 60, centre.x + 60, centre.y + 60, 1),
                    PLATE_Z - 0.1, PLATE_Z, coll, mat_simple("Catch", (200, 200, 200)))
    catcher.is_shadow_catcher = True
    root = build_knob(coll, centre)

    frames_dir = os.path.join(BUILD, "knob_frames")
    os.makedirs(frames_dir, exist_ok=True)
    n = KNOB_FRAMES if not PREVIEW else 5
    paths = []
    for i in range(n):
        t = i / (n - 1)
        ang = math.radians(L.KNOB_SWEEP_DEG / 2 - L.KNOB_SWEEP_DEG * t)  # +150 (CCW, 7 o'clock) .. -150
        root.rotation_euler = (0, 0, ang)
        ks.render.filepath = os.path.join(frames_dir, f"k{i:03d}.png")
        bpy.ops.render.render(write_still=True, scene=ks.name)
        paths.append(ks.render.filepath)
        print("knob frame", i)
    # assemble grid
    try:
        from PIL import Image
        imgs = [Image.open(p) for p in paths]
        cw, ch = imgs[0].size
        rows = (len(imgs) + KNOB_COLS - 1) // KNOB_COLS
        sheet = Image.new("RGBA", (cw * KNOB_COLS, ch * rows), (0, 0, 0, 0))
        for i, im in enumerate(imgs):
            sheet.paste(im, ((i % KNOB_COLS) * cw, (i // KNOB_COLS) * ch))
        sheet.save(os.path.join(RES if not PREVIEW else BUILD, f"knob_strip{suffix}.png"), optimize=True)
    except ImportError:
        print("PIL missing: assemble frames with tools/assemble_knob.py")


if __name__ == "__main__":
    main()
