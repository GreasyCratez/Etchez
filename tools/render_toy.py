"""The toy in 3D (Blender 5.x, Cycles): the plates and the turning white knobs.

    python tools/desk_wood.py && python tools/toy_paint.py
    blender -b -P tools/render_toy.py -- --plates [--draft]
    blender -b -P tools/render_toy.py -- --knobs             (about 180 small renders)
"""
import math
import sys
from pathlib import Path

import bmesh
import bpy
from mathutils import Vector

TOOLS = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS))
import toy_geom as G  # noqa: E402

ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
DRAFT = "--draft" in ARGS
OUT = TOOLS / "chassis"
T = math.radians(G.TILT)
ST, CT = math.sin(T), math.cos(T)
TOP = G.BODY_H


def wx(px): return (px - G.W / 2.0) / G.PPU
def wy(py, z): return ((G.H / 2.0 - py) / G.PPU - z * ST) / CT
def srgb(c): return tuple((v / 255 / 12.92) if v / 255 <= 0.04045 else ((v / 255 + 0.055) / 1.055) ** 2.4 for v in c)


def scene_setup():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    s = bpy.context.scene
    s.render.engine = "CYCLES"
    s.cycles.samples = 40 if DRAFT else 200
    s.cycles.use_denoising = True
    prefs = bpy.context.preferences.addons["cycles"].preferences
    for backend in ("OPTIX", "CUDA", "HIP"):
        try:
            prefs.compute_device_type = backend
            prefs.refresh_devices()
            if any(d.type == backend for d in prefs.devices):
                for d in prefs.devices:
                    d.use = d.type == backend
                s.cycles.device = "GPU"
                break
        except (TypeError, RuntimeError):
            continue
    s.render.resolution_x, s.render.resolution_y = G.W, G.H
    s.render.image_settings.color_mode = "RGB"
    s.render.use_persistent_data = True
    s.world = bpy.data.worlds.new("room")
    s.world.use_nodes = True
    bg = s.world.node_tree.nodes["Background"]
    bg.inputs[0].default_value, bg.inputs[1].default_value = (0.20, 0.19, 0.20, 1), 0.55
    s.view_settings.view_transform, s.view_settings.look, s.view_settings.exposure = "Standard", "None", 0.55
    return s


def mat(name, color, rough=0.4, coat=0.0, spec=None, metal=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    p = m.node_tree.nodes["Principled BSDF"]
    p.inputs["Base Color"].default_value = (*color, 1)
    p.inputs["Roughness"].default_value, p.inputs["Metallic"].default_value = rough, metal
    if coat:
        p.inputs["Coat Weight"].default_value, p.inputs["Coat Roughness"].default_value = coat, 0.08
    if spec is not None:
        p.inputs["Specular IOR Level"].default_value = spec
    return m


def printed(m, picture, x0, y0, w, h, z, side):
    """Lay a flat picture on everything that faces up; the walls keep the plain colour."""
    nt = m.node_tree
    N, L, bsdf = nt.nodes, nt.links, nt.nodes["Principled BSDF"]
    geo, mp, tex = N.new("ShaderNodeNewGeometry"), N.new("ShaderNodeMapping"), N.new("ShaderNodeTexImage")
    mp.inputs["Scale"].default_value = (G.PPU / w, G.PPU * CT / h, 1)
    mp.inputs["Location"].default_value = ((G.W / 2.0 - x0) / w, 1.0 - (G.H / 2.0 - y0) / h + z * ST * G.PPU / h, 0)
    tex.image = bpy.data.images.load(str(OUT / picture))
    tex.extension, tex.interpolation = "EXTEND", "Cubic"
    sep, rng, mix = N.new("ShaderNodeSeparateXYZ"), N.new("ShaderNodeMapRange"), N.new("ShaderNodeMix")
    rng.inputs["From Min"].default_value, rng.inputs["From Max"].default_value = 0.8, 0.97
    mix.data_type = "RGBA"
    mix.inputs["A"].default_value = (*side, 1)
    L.new(geo.outputs["Position"], mp.inputs["Vector"]); L.new(mp.outputs["Vector"], tex.inputs["Vector"])
    L.new(geo.outputs["Normal"], sep.inputs["Vector"]); L.new(sep.outputs["Z"], rng.inputs["Value"])
    L.new(rng.outputs["Result"], mix.inputs["Factor"]); L.new(tex.outputs["Color"], mix.inputs["B"])
    L.new(mix.outputs["Result"], bsdf.inputs["Base Color"])
    return m


def rounded(q, r, n=20):
    x0, y0, x1, y1 = q
    pts = []
    for cx, cy, a0 in ((x1 - r, y0 + r, -90), (x1 - r, y1 - r, 0), (x0 + r, y1 - r, 90), (x0 + r, y0 + r, 180)):
        for i in range(n + 1):
            a = math.radians(a0 + 90.0 * i / n)
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def prism(name, q, r, z0, z1, m, bevel=0.0, seg=6, hole=None):
    """A rounded box whose TOP face covers the screen rectangle q; hole = (rect, radius) cut right through."""
    def ring(bm, pts, z):
        return [bm.verts.new((wx(px), wy(py, z1), z)) for px, py in pts]
    bm = bmesh.new()
    outer = rounded(q, r)
    a, b = ring(bm, outer, z0), ring(bm, outer, z1)
    n = len(outer)
    for i in range(n):
        bm.faces.new((a[i], b[i], b[(i + 1) % n], a[(i + 1) % n]))
    if hole:
        inner = rounded(*hole)
        c, d = ring(bm, inner, z0), ring(bm, inner, z1)
        for i in range(n):
            j = (i + 1) % n
            bm.faces.new((c[j], d[j], d[i], c[i]))
            bm.faces.new((b[i], d[i], d[j], b[j]))
    else:
        bm.faces.new(b)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me); bm.free()
    o = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(o)
    me.materials.append(m)
    if bevel:
        mod = o.modifiers.new("edge", "BEVEL")
        mod.width, mod.segments, mod.limit_method, mod.angle_limit = bevel, seg, "ANGLE", math.radians(40)
        for f in me.polygons:
            f.use_smooth = True
        w = o.modifiers.new("n", "WEIGHTED_NORMAL"); w.keep_sharp = False
    return o


def lathe(name, px, py, z0, profile, m, flutes=0, depth=0.0, seg=288):
    bm, loops = bmesh.new(), []
    for z, r, k in profile:
        loop = []
        for i in range(seg):
            a = i * math.tau / seg
            g = (0.5 - 0.5 * math.cos(flutes * a)) ** 1.3 if flutes else 0.0
            rr = r * (1 - depth * k * g)
            loop.append(bm.verts.new((rr * math.cos(a), rr * math.sin(a), z)))
        loops.append(loop)
    for a, b in zip(loops, loops[1:]):
        for i in range(seg):
            j = (i + 1) % seg
            bm.faces.new((a[i], a[j], b[j], b[i]))
    bm.faces.new(loops[-1])
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me); bm.free()
    for f in me.polygons:
        f.use_smooth = len(f.vertices) == 4
    o = bpy.data.objects.new(name, me)
    o.location = (wx(px), wy(py, z0), z0)
    bpy.context.scene.collection.objects.link(o)
    me.materials.append(m)
    return o


def white_knob(center, r_px, height, white, mark, mini):
    """The toy's white knob: scalloped edge, dished top. The big ones have a finger dimple, the small ones a red line."""
    R = r_px / G.PPU
    h = height
    knob = lathe("knob", *center, TOP, [
        (0.0, R * 0.99, 1), (h * 0.10, R, 1), (h * 0.70, R * 0.955, 1), (h * 0.86, R * 0.915, 0.8), (h * 0.95, R * 0.86, 0.35), (h, R * 0.79, 0),
        (h * 0.995, R * 0.74, 0), (h * 0.95, R * 0.66, 0), (h * 0.91, R * 0.52, 0), (h * 0.895, R * 0.3, 0), (h * 0.89, 0.004, 0)],
        white, flutes=18 if not mini else 14, depth=0.085)
    if mini:
        bpy.ops.mesh.primitive_cube_add(size=1, location=(0, R * 0.66, h * 0.985))
        m = bpy.context.object
        m.scale = (R * 0.10, R * 0.40, h * 0.10)
        bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
        b = m.modifiers.new("b", "BEVEL"); b.width, b.segments = 0.008, 3
    else:
        bpy.ops.mesh.primitive_uv_sphere_add(segments=48, ring_count=24, radius=R * 0.17, location=(0, R * 0.47, h * 0.915))
        m = bpy.context.object
        m.scale = (1, 1, 0.22)
        for f in m.data.polygons:
            f.use_smooth = True
    m.data.materials.append(mark)
    m.parent = knob
    return knob


def area(loc, power, color, sx, sy):
    bpy.ops.object.light_add(type="AREA", location=loc)
    o = bpy.context.object
    o.rotation_euler = (Vector((0, 0, 0.3)) - o.location).to_track_quat("-Z", "Y").to_euler()
    o.data.energy, o.data.color, o.data.shape, o.data.size, o.data.size_y = power, color, "RECTANGLE", sx, sy


def build(page):
    s = scene_setup()
    red = srgb(G.RED)
    # the desk
    wood = mat("desk", (0.2, 0.12, 0.07), 0.58, 0.08)
    nt = wood.node_tree
    geo, mp = nt.nodes.new("ShaderNodeNewGeometry"), nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value, mp.inputs["Location"].default_value = (1 / 18.0, 1 / 10.0, 1), (0.5, 0.5, 0)
    col, hgt, bump = nt.nodes.new("ShaderNodeTexImage"), nt.nodes.new("ShaderNodeTexImage"), nt.nodes.new("ShaderNodeBump")
    col.image, hgt.image = bpy.data.images.load(str(OUT / "desk_albedo.png")), bpy.data.images.load(str(OUT / "desk_height.png"))
    hgt.image.colorspace_settings.name = "Non-Color"
    bump.inputs["Strength"].default_value, bump.inputs["Distance"].default_value = 0.22, 0.012
    p = nt.nodes["Principled BSDF"]
    nt.links.new(geo.outputs["Position"], mp.inputs["Vector"])
    for t in (col, hgt):
        nt.links.new(mp.outputs["Vector"], t.inputs["Vector"])
    nt.links.new(col.outputs["Color"], p.inputs["Base Color"]); nt.links.new(hgt.outputs["Color"], bump.inputs["Height"]); nt.links.new(bump.outputs["Normal"], p.inputs["Normal"])
    bpy.ops.mesh.primitive_plane_add(size=1, location=(0, 0, 0))
    bpy.context.object.scale = (18, 10, 1)
    bpy.context.object.data.materials.append(wood)

    lcd = G.LCD_PLAY if page == "play" else G.LCD_BIG
    x0, y0, x1, y1 = lcd
    shell = printed(mat("red plastic", red, 0.30, 0.55, 0.45), "print_%s.png" % page, 0, 0, G.W, G.H, TOP, red)
    prism("frame", G.BODY, G.BODY_R, 0.03, TOP, shell, 0.10, 10, hole=((x0 - 7, y0 - 7, x1 + 7, y1 + 7), 22))
    lip = mat("red lip", tuple(v * 0.80 for v in red), 0.26, 0.6, 0.45)
    prism("lip", (x0 - 12, y0 - 12, x1 + 12, y1 + 12), 25, TOP - 0.25, TOP + 0.045, lip, 0.028, 5, hole=((x0, y0, x1, y1), 15))
    floor = mat("screen floor", (0.55, 0.55, 0.55), 1.0, 0.0, 0.0)
    prism("screen", (x0 - 6, y0 - 6, x1 + 6, y1 + 6), 18, TOP - 0.30, TOP - 0.13, floor)

    knobs = []
    if page == "play":
        white, grey = mat("white", srgb((240, 236, 226)), 0.30, 0.35, 0.4), mat("dimple", srgb((206, 200, 188)), 0.42, 0.1)
        redline = mat("red line", srgb((190, 26, 28)), 0.4)
        for c in (G.DIAL_X, G.DIAL_Y):
            knobs.append(white_knob(c, G.DIAL_R, 0.36, white, grey, False))
        for c in (G.MINI_L, G.MINI_R):
            knobs.append(white_knob(c, G.MINI_RAD, 0.24, white, redline, True))
        for name, q in G.KEYS.items():
            ivory = srgb((238, 232, 218))
            prism("well", (q[0] - 5, q[1] - 5, q[2] + 5, q[3] + 5), 17, TOP - 0.1, TOP + 0.004, mat("well", tuple(v * 0.25 for v in red), 0.6))
            m = printed(mat("cap", ivory, 0.36, 0.25, 0.4), "cap_%s.png" % name, q[0], q[1], q[2] - q[0], q[3] - q[1], TOP + 0.13, ivory)
            prism("key", q, 13, TOP, TOP + 0.13, m, 0.045, 7)

    area((-6, 7, 11), 520, (1.0, 0.97, 0.92), 7, 5)
    area((2, -11, 8), 170, (1.0, 0.98, 0.96), 12, 3)
    area((11, 2, 6), 130, (0.90, 0.95, 1.0), 3, 7)
    area((0, 9, 5), 150, (1.0, 0.95, 0.88), 13, 0.8)
    bpy.ops.object.camera_add(location=(0, -ST * 40, CT * 40), rotation=(T, 0, 0))
    cam = bpy.context.object
    cam.data.type, cam.data.ortho_scale, cam.data.clip_end = "ORTHO", G.W / G.PPU, 500
    s.camera = cam
    return s, knobs


def shoot(s, path):
    s.render.filepath = str(path)
    bpy.ops.render.render(write_still=True)


if "--plates" in ARGS:
    for page in ("play", "big"):
        s, _ = build(page)
        shoot(s, OUT / (("draft_" if DRAFT else "plate_") + page + ".png"))
if "--knobs" in ARGS:
    s, knobs = build("play")
    s.cycles.samples = 96
    s.render.use_border = s.render.use_crop_to_border = True
    frames = OUT / "frames"
    frames.mkdir(exist_ok=True)
    jobs = [("dialx", 0, G.DIAL_X, G.DIAL_BOX, G.DIAL_FRAMES, 540), ("dialy", 1, G.DIAL_Y, G.DIAL_BOX, G.DIAL_FRAMES, 540),
            ("minil", 2, G.MINI_L, G.MINI_BOX, G.MINI_FRAMES, 270), ("minir", 3, G.MINI_R, G.MINI_BOX, G.MINI_FRAMES, 270)]
    for name, k, c, size, n, sweep in jobs:
        x0, y0, x1, y1 = G.crop(c, size)
        r = s.render
        r.border_min_x, r.border_max_x = x0 / G.W, x1 / G.W
        r.border_min_y, r.border_max_y = 1 - y1 / G.H, 1 - y0 / G.H
        for i in range(n):
            knobs[k].rotation_euler[2] = -math.radians(sweep * i / (n - 1) - (135 if sweep == 270 else 0))
            shoot(s, frames / ("%s_%02d.png" % (name, i)))
