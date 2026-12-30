"""The art bake (Blender 5.x), after python tools/panel_paint.py:

    blender -b -P tools/render_plates.py -- --page QUARTZ [--lit] [--draft]      (one page a run; the pages are panel.TABS)
    (--page takes the slug too: lfopitch)

Writes tools/chassis/plate_<page>.png and, with --lit, platelit_<page>.png (the same page with every key's lamp and every
crystal alight); both are kept, the normal MPC build never runs Blender.

The instrument: a grained black plastic case with a rounded edge, black knobs with a satin collar, pale LCD read-outs, soft
rubber keys, and for the editing pages a grey computer monitor let into the panel. Positions come from panel_geom.py in screen
pixels; the camera is orthographic, tilted G.TILT degrees. All geometry is original.
"""
import json
import math
import sys
from pathlib import Path

import bmesh
import bpy
from mathutils import Vector

TOOLS = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS))
import panel_geom as G  # noqa: E402

ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
DRAFT = "--draft" in ARGS
PAGE = next(p for p in G.PAGES if G.slug(p) == G.slug(ARGS[ARGS.index("--page") + 1]))
LIT = "--lit" in ARGS
OUT = TOOLS / "chassis"
T = math.radians(G.TILT)
ST, CT = math.sin(T), math.cos(T)
Z = G.PANEL_Z

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.render.engine = "CYCLES"
scene.cycles.samples = 40 if DRAFT else 160
scene.cycles.use_denoising = True
prefs = bpy.context.preferences.addons["cycles"].preferences
for backend in ("OPTIX", "CUDA", "HIP", "METAL"):
    try:
        prefs.compute_device_type = backend
        prefs.refresh_devices()
        if any(dev.type == backend for dev in prefs.devices):
            for dev in prefs.devices:
                dev.use = dev.type == backend
            scene.cycles.device = "GPU"
            break
    except (TypeError, RuntimeError):
        continue
scene.render.resolution_x, scene.render.resolution_y = G.W, G.H
scene.render.resolution_percentage = 100
scene.render.image_settings.color_mode = "RGB"
scene.world = bpy.data.worlds.new("Dim studio")
scene.world.use_nodes = True
scene.world.node_tree.nodes["Background"].inputs[0].default_value = (0.14, 0.16, 0.22, 1)
scene.world.node_tree.nodes["Background"].inputs[1].default_value = 0.55
scene.view_settings.view_transform = "Standard"
scene.view_settings.look = "None"
scene.view_settings.exposure = 0.30


def wx(px):
    return (px - G.W / 2.0) / G.PPU


def wy(py, z):
    return ((G.H / 2.0 - py) / G.PPU - z * ST) / CT


def srgb(c):
    return tuple(((v / 255.0) / 12.92) if v / 255.0 <= 0.04045 else (((v / 255.0) + 0.055) / 1.055) ** 2.4 for v in c)


def material(name, color, metal=0.0, rough=0.4, coat=0.0, spec=None):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    p = m.node_tree.nodes["Principled BSDF"]
    p.inputs["Base Color"].default_value = (*color, 1)
    p.inputs["Metallic"].default_value = metal
    p.inputs["Roughness"].default_value = rough
    if coat:
        p.inputs["Coat Weight"].default_value = coat
        p.inputs["Coat Roughness"].default_value = 0.10
    if spec is not None:
        p.inputs["Specular IOR Level"].default_value = spec
    return m


def grain(m, scale, strength):
    nt = m.node_tree
    noise = nt.nodes.new("ShaderNodeTexNoise")
    noise.inputs["Scale"].default_value = scale
    bump = nt.nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = strength
    bump.inputs["Distance"].default_value = 0.01
    nt.links.new(noise.outputs["Fac"], bump.inputs["Height"])
    nt.links.new(bump.outputs["Normal"], nt.nodes["Principled BSDF"].inputs["Normal"])
    return m


PANEL = srgb(G.PANEL)
black = material("Knob black", (0.012, 0.012, 0.014), 0.0, 0.36, 0.25)
captop = material("Knob cap", (0.011, 0.011, 0.013), 0.0, 0.48, 0.0, 0.35)
collar = material("Collar", (0.78, 0.78, 0.76), 1.0, 0.24)
nickel = material("Nickel", (0.74, 0.74, 0.72), 1.0, 0.24)
rim = material("Window rim", (0.006, 0.006, 0.007), 0.0, 0.28, 0.4)
slot = material("Slot", (0.002, 0.002, 0.003), 0.0, 0.8)
glass = material("Read-out glass", (0.010, 0.004, 0.0035), 0.0, 0.42, 0.0, 0.05)
lens = material("Big display glass", (0.010, 0.004, 0.0035), 0.0, 0.42, 0.0, 0.05)
steel = material("Screw", (0.55, 0.55, 0.54), 1.0, 0.34)
base = material("Chassis", (0.010, 0.010, 0.011), 0.0, 0.6)
trim = material("Trim", (0.7, 0.7, 0.68), 1.0, 0.30)


def projected(m, picture, x0, y0, w, h, z, top_only=None, emit=0.0):
    """Project a screen-pixel picture straight down onto a top face at height z. picture covers screen x0, y0, w, h."""
    nt = m.node_tree
    bsdf = nt.nodes["Principled BSDF"]
    geo = nt.nodes.new("ShaderNodeNewGeometry")
    mp = nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (G.PPU / w, G.PPU * CT / h, 1)
    mp.inputs["Location"].default_value = ((G.W / 2.0 - x0) / w, 1.0 - (G.H / 2.0 - y0) / h + z * ST * G.PPU / h, 0)
    tex = nt.nodes.new("ShaderNodeTexImage")
    tex.image = bpy.data.images.load(str(OUT / picture))
    tex.extension = "EXTEND"
    tex.interpolation = "Cubic"
    nt.links.new(geo.outputs["Position"], mp.inputs["Vector"])
    nt.links.new(mp.outputs["Vector"], tex.inputs["Vector"])
    out = tex.outputs["Color"]
    if top_only is not None:                       # the walls stay the plain colour
        sep = nt.nodes.new("ShaderNodeSeparateXYZ")
        top = nt.nodes.new("ShaderNodeMapRange")
        top.inputs["From Min"].default_value, top.inputs["From Max"].default_value = 0.55, 0.90
        mix = nt.nodes.new("ShaderNodeMix")
        mix.data_type = "RGBA"
        mix.inputs["A"].default_value = (*top_only, 1)
        nt.links.new(geo.outputs["Normal"], sep.inputs["Vector"])
        nt.links.new(sep.outputs["Z"], top.inputs["Value"])
        nt.links.new(top.outputs["Result"], mix.inputs["Factor"])
        nt.links.new(out, mix.inputs["B"])
        out = mix.outputs["Result"]
    nt.links.new(out, bsdf.inputs["Base Color"])
    if emit:
        nt.links.new(out, bsdf.inputs["Emission Color"])
        bsdf.inputs["Emission Strength"].default_value = emit
    return m



KEY_Z = 0.12


def finish(o, name, mat, bevel=0.0, segments=4):
    o.name = name
    o.data.materials.append(mat)
    if bevel:
        mod = o.modifiers.new("Rolled edge", "BEVEL")
        mod.width, mod.segments = bevel, segments
        normal = o.modifiers.new("Machined normals", "WEIGHTED_NORMAL")
        normal.keep_sharp = True
    return o


def box(name, loc, dims, mat, bevel=0.03, segments=4):
    bpy.ops.mesh.primitive_cube_add(size=1, location=loc)
    o = bpy.context.object
    o.dimensions = dims
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    return finish(o, name, mat, bevel, segments)


def slab(name, x0, y0, x1, y1, z1, h, mat, bevel=0.03, segments=4):
    """A box whose TOP face covers the screen rectangle x0 y0 x1 y1 when its top is at height z1."""
    ya, yb = wy(y0, z1), wy(y1, z1)
    return box(name, (wx((x0 + x1) / 2.0), (ya + yb) / 2.0, z1 - h / 2.0), ((x1 - x0) / G.PPU, ya - yb, h), mat, bevel, segments)


def lathe(name, x, y, z0, profile, mat, flutes=0, depth=0.0, seg=240):
    """A turned part from (z, r, flute weight) rings; flutes > 0 cuts that many grooves where the weight is 1."""
    bm = bmesh.new()
    loops = []
    for zf, rf, kw in profile:
        loop = []
        for i in range(seg):
            a = i * math.tau / seg
            g = (0.5 - 0.5 * math.cos(flutes * a)) ** 1.6 if flutes else 0.0
            r = rf * (1.0 - depth * kw * g)
            loop.append(bm.verts.new((r * math.cos(a), r * math.sin(a), zf)))
        loops.append(loop)
    for la, lb in zip(loops, loops[1:]):
        for i in range(seg):
            j = (i + 1) % seg
            bm.faces.new((la[i], la[j], lb[j], lb[i]))
    bm.faces.new(loops[-1])
    bm.faces.new(list(reversed(loops[0])))
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    for f in me.polygons:
        f.use_smooth = len(f.vertices) == 4
    o = bpy.data.objects.new(name, me)
    o.location = (x, y, z0)
    scene.collection.objects.link(o)
    me.materials.append(mat)
    return o


def screw(px, py, r=0.075):
    x, y = wx(px), wy(py, Z)
    lathe("Screw", x, y, Z, [(0, r, 0), (0.02, r, 0), (0.035, 0.8 * r, 0), (0.04, 0.5 * r, 0), (0.04, 0.01, 0)], steel, seg=48)
    box("Screw slot", (x, y, Z + 0.04), (1.5 * r, 0.22 * r, 0.02), slot, 0)


def area(name, loc, power, color, size, height, aim=(0, 0, 0.3)):
    bpy.ops.object.light_add(type="AREA", location=loc)
    o = bpy.context.object
    o.name = name
    o.rotation_euler = (Vector(aim) - o.location).to_track_quat("-Z", "Y").to_euler()
    o.data.energy, o.data.color = power, color
    o.data.shape = "RECTANGLE"
    o.data.size, o.data.size_y = size, height



black = material("Knob black", (0.012, 0.012, 0.014), 0.0, 0.36, 0.25)
captop = material("Knob cap", (0.016, 0.017, 0.022), 0.0, 0.46, 0.0, 0.35)
collar = material("Collar", (0.36, 0.37, 0.39), 1.0, 0.36)
rim = material("Window rim", (0.006, 0.006, 0.009), 0.0, 0.28, 0.4)
slot = material("Slot", (0.002, 0.002, 0.003), 0.0, 0.8)
glass = material("Liquid crystal", srgb(G.LCD), 0.0, 0.50, 0.0, 0.10)
smoke = material("Smoked window", (0.0035, 0.0035, 0.004), 0.0, 0.22, 0.3)
putty = material("Monitor case", srgb((150, 147, 136)), 0.0, 0.62, 0.0, 0.2)
lens = material("Big display glass", (0.0030, 0.0042, 0.0085), 0.0, 0.34, 0.0, 0.08)
steel = material("Screw", (0.45, 0.47, 0.52), 1.0, 0.34)
base = material("Chassis", (0.010, 0.010, 0.013), 0.0, 0.6)


def window(q, frame=4, lift=0.045):
    """A read-out: dark glass a little below a thin black rim."""
    x0, y0, x1, y1 = q
    slab("Well", x0 - 2, y0 - 2, x1 + 2, y1 + 2, Z + 0.004, 0.02, slot, 0)
    slab("Glass", x0, y0, x1, y1, Z + 0.012, 0.02, glass, 0)
    w = frame
    for a in ((x0 - w, y0 - w, x1 + w, y0), (x0 - w, y1, x1 + w, y1 + w), (x0 - w, y0 - w, x0, y1 + w), (x1, y0 - w, x1 + w, y1 + w)):
        slab("Rim", *a, Z + lift, 0.06, rim, 0.014, 3)


def knob(px, py):
    """A knurled black knob on a nickel collar; its pointer is the skin's film strip."""
    x, y = wx(px), wy(py, Z)
    r = G.KNOB_R / G.PPU
    c = G.CAP_Z
    lathe("Collar", x, y, Z, [(0, r * 1.06, 0), (0.035, r * 1.05, 0), (0.05, r * 0.96, 0), (0.05, 0.01, 0)], collar, seg=96)
    lathe("Skirt", x, y, Z + 0.04, [(0, r * 0.97, 0), (0.05, r * 0.93, 0), (0.07, r * 0.80, 0), (0.07, 0.01, 0)], black, seg=120)
    lathe("Grip", x, y, Z + 0.09, [(0, r * 0.82, 1), (c - 0.13, r * 0.78, 1), (c - 0.10, r * 0.70, 0), (c - 0.095, 0.01, 0)], black, flutes=28, depth=0.09, seg=336)
    lathe("Cap", x, y, Z + c - 0.035, [(0, r * 0.66, 0), (0.025, r * 0.64, 0), (0.035, r * 0.56, 0), (0.035, 0.01, 0)], captop, seg=96)


# ---- the instrument -------------------------------------------------------------------------------------------------
slab("Chassis", -120, -120, G.W + 120, G.H + 160, 0.10, 0.4, base, 0)
panel_m = grain(projected(material("Panel", PANEL, 0.0, 0.58, 0.0, 0.22), "print_%s.png" % G.slug(PAGE), 0, 0, G.W, G.H, Z, top_only=PANEL),
                150.0, 0.16)
slab("Panel", G.CHEEK - 2, -60, G.W - G.CHEEK + 2, G.H + 90, Z, 0.30, panel_m, 0.02, 3)
case = grain(material("Case", srgb((44, 45, 48)), 0.0, 0.50, 0.0, 0.35), 150.0, 0.18)
slab("Case left", -60, -90, G.CHEEK - 3, G.H + 140, Z + 0.16, 0.6, case, 0.11, 8)
slab("Case right", G.W - G.CHEEK + 3, -90, G.W + 60, G.H + 140, Z + 0.16, 0.6, case, 0.11, 8)
slab("LCD window", *G.LCD_WELL, Z + 0.012, 0.03, smoke, 0.006, 2)
slab("LCD", *G.LCD_GLASS, Z + 0.018, 0.02, glass, 0)
for i, cell in G.cells(PAGE):
    if PAGE != "EDITOR":
        p = G.parts(cell)
        knob(*p["knob"])
        window(p["window"])
for q in G.screens(PAGE):                          # the monitor: its putty case, a dark step, the tube (the picture is the skin's)
    x0, y0, x1, y1 = q
    slab("Tube", x0 - 2, y0 - 2, x1 + 2, y1 + 2, Z + 0.012, 0.02, slot, 0)
    w = 8
    for a in ((x0 - w, y0 - w, x1 + w, y0), (x0 - w, y1, x1 + w, y1 + w), (x0 - w, y0 - w, x0, y1 + w), (x1, y0 - w, x1 + w, y1 + w)):
        slab("Monitor", *a, Z + 0.08, 0.10, putty, 0.022, 4)
for pid, val, _, (x0, y0, x1, y1), _ in G.keys(PAGE):
    colour = G.key_colours(pid)[1 if LIT else 0]
    wall = srgb(tuple(int(v * 0.8) for v in colour))
    # a key's face is printed where it lies on the screen, so its picture is projected at the key's own height
    face = projected(material("Rubber " + pid + str(val), wall, 0.0, 0.62, 0.0, 0.22), ("lit_%s.png" if LIT else "print_%s.png") % G.slug(PAGE), 0, 0, G.W, G.H,
                     Z + KEY_Z, top_only=wall, emit=0.16 if LIT else 0.0)
    slab("Key well", x0 - 3, y0 - 3, x1 + 3, y1 + 3, Z + 0.006, 0.02, slot, 0)
    slab("Key", x0, y0, x1, y1, Z + KEY_Z, KEY_Z, face, 0.035, 6)

area("Key softbox", (-8, 6, 15), 1150, (1.0, 0.98, 0.95), 9, 6)
area("Front fill", (2, -12, 9), 420, (1.0, 0.99, 0.97), 14, 4)
area("Right edge", (12, 2, 7), 240, (0.80, 0.90, 1.0), 4, 8)
area("Back strip", (0, 10, 7), 340, (1.0, 0.95, 0.88), 13, 1.2)

bpy.ops.object.camera_add(location=(0, -ST * 40, CT * 40), rotation=(T, 0, 0))
cam = bpy.context.object
cam.data.type = "ORTHO"
cam.data.ortho_scale = G.W / G.PPU
cam.data.clip_end = 500
scene.camera = cam

scene.render.filepath = str(OUT / ("plate" + ("lit" if LIT else "") + "_%s.png" % G.slug(PAGE)))
bpy.ops.render.render(write_still=True)
