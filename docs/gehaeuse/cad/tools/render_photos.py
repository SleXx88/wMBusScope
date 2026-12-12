"""Photo-style renders of all six variants with real SMA jacks and antennas (Blender / Cycles).

  1. GLBs:    cad run src/assembly.py; cad run src/assembly_top.py; cad run src/assembly_wall.py
              cad model export <id> tmp/glb/<model>.glb --tolerance 0.02 --angle 6
  2. render:  cad run tools/render_photos.py [--draft] [shot ...]      -> renders/photo/<shot>.png

Looks are set here by part label; geometry and colours come from the CAD model.
"""
import math
import sys
import time
from pathlib import Path

import bpy
import numpy as np
from mathutils import Matrix, Vector

from cad.blender import load

ROOT = Path(__file__).resolve().parent.parent
GLB = ROOT / "tmp" / "glb"

V = {"v1_a": "assembly_a", "v1_b": "assembly_b", "v2_a": "assembly_a_top", "v2_b": "assembly_b_top",
     "v3_a": "assembly_a_wall", "v3_b": "assembly_b_wall"}
PORTRAIT, SQUARE, WIDE = (1500, 1900), (1600, 1600), (2400, 1350)
# shot: (models, size, camera direction, margin, lens, focus: None = everything, else label prefixes)
SHOTS = {}
for k in V:
    wall = k.startswith("v3")
    SHOTS[f"{k}_front"] = ([k], PORTRAIT, (0.62, -1, 0.30) if wall else (0.55, -1, 0.42), 1.06, 85, None)
    if not wall:
        SHOTS[f"{k}_rear"] = ([k], PORTRAIT, (0.75, 1, 0.35), 1.06, 85, None)
    SHOTS[f"{k}_case"] = ([k], WIDE, (0.35, -1, 0.35) if wall else (0.45, -1, 0.75), 1.25, 85, ("base", "lid"))
SHOTS["sma_v1"] = (["v1_b"], WIDE, (0.75, 1, 0.35), 2.4, 100, ("sma",))
SHOTS["jack_v1"] = (["v1_b"], WIDE, (0.6, 1, 0.35), 1.9, 100, ("sma",))          # without antennas
SHOTS["jack_v2"] = (["v2_b"], WIDE, (0.5, -1, 0.75), 1.9, 100, ("sma",))
SHOTS["sma_v2"] = (["v2_b"], WIDE, (0.8, -1, 0.55), 2.4, 100, ("sma",))
SHOTS["sma_v3"] = (["v3_b"], WIDE, (0.5, -1, 0.75), 2.4, 100, ("sma",))
SHOTS["lineup"] = (["v1_a", "v1_b", "v2_a", "v2_b", "v3_a", "v3_b"], WIDE, (0.12, -1, 0.22), 1.04, 85, None)


def material(name, color, rough, metal=0.0, coat=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*color, 1)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Metallic"].default_value = metal
    b.inputs["Coat Weight"].default_value = coat
    return m


def setup_looks():
    return {
        "black_asa": material("black_asa", (0.016, 0.016, 0.018), 0.55),
        "cream_asa": material("cream_asa", (0.78, 0.71, 0.56), 0.55),
        "gold": material("gold", (0.95, 0.74, 0.38), 0.22, 1.0),
        "rubber": material("rubber", (0.012, 0.012, 0.013), 0.48),
        "black_metal": material("black_metal", (0.02, 0.02, 0.022), 0.32, 0.6),
        "ptfe": material("ptfe", (0.9, 0.89, 0.85), 0.4),
        "cable": material("cable", (0.014, 0.014, 0.015), 0.45),
        "glass": material("glass", (0.004, 0.004, 0.006), 0.3),
    }


def look_for(path, looks):
    """Material by CAD label path, None = keep what the model gives."""
    top, last = path[0], path[-1]
    if top.startswith("base"):
        return looks["black_asa"]
    if top == "lid":
        return None
    if top == "usb_plug" or last.startswith("usb_plug"):
        return looks["cable"]
    if top == "sma":
        return looks["ptfe"] if "ptfe" in last else looks["cable"] if "heat" in last else looks["gold"]
    if top == "antennas":
        if last.endswith("_nut"):
            return looks["black_metal"]
        if last.startswith("plug_"):
            return looks["gold"]
        return None if last.endswith("_cable") else looks["rubber"]
    if "oled" in last.lower() or "glass" in last.lower():
        return looks["glass"]
    return None


def world_box(objs):
    pts = [o.matrix_world @ Vector(c) for o in objs for c in o.bound_box]
    return (Vector([min(p[i] for p in pts) for i in range(3)]), Vector([max(p[i] for p in pts) for i in range(3)]))


def labels(obj, root):
    out = []
    while obj is not None and obj != root:
        out.append(obj.name.split(".")[0])
        obj = obj.parent
    return out[::-1]


def add_variant(key, looks, origin=(0, 0, 0)):
    """Load one assembly; the wall variant is stood up (box +Y = up) with its floor on the plane y = 0."""
    m = load(GLB / f"{V[key]}.glb")
    bpy.context.view_layer.update()
    if key.startswith("v3"):
        m.root.matrix_world = Matrix.Rotation(math.pi / 2, 4, "X") @ m.root.matrix_world
    m.root.matrix_world = Matrix.Translation(origin) @ m.root.matrix_world
    bpy.context.view_layer.update()
    meshes = [o for o in m.root.children_recursive if o.type == "MESH"]
    groups = {}
    for o in meshes:
        p = labels(o, m.root)
        while len(p) > 1 and p[0] not in ("lid", "heltec_v4", "sma", "antennas", "usb_plug") and not p[0].startswith("base"):
            p = p[1:]
        groups.setdefault(p[0], []).append(o)
        lk = look_for(p, looks)
        if lk is not None:
            o.data.materials.clear()
            o.data.materials.append(lk)
    for mat in bpy.data.materials:                     # cream / black lid colours: matte ASA, not gloss
        if mat.name not in looks and mat.use_nodes and "Principled BSDF" in mat.node_tree.nodes:
            b = mat.node_tree.nodes["Principled BSDF"]
            b.inputs["Roughness"].default_value = max(b.inputs["Roughness"].default_value, 0.5)
    for o in meshes:                                   # lift the OLED glass 0.08 mm off coplanar vendor faces
        if labels(o, m.root)[-1].lower().endswith("oled"):
            n = max((o.matrix_world.to_3x3() @ p.normal for p in o.data.polygons),
                    key=lambda v: v.normalized().z - (v.normalized().y if key.startswith("v3") else 0)).normalized()
            o.matrix_world = Matrix.Translation(n * 0.00008) @ o.matrix_world
    looks["glass"].node_tree.nodes["Principled BSDF"].inputs["Specular IOR Level"].default_value = 0.12
    return m, groups


def usb_cable(groups, looks, wall):
    """A cable on the (cut off) plug, so it does not end in the air."""
    lo, hi = world_box(groups["usb_plug"])
    y, z, x = (lo.y + hi.y) / 2, (lo.z + hi.z) / 2, lo.x
    mm = 0.001
    if wall:
        pts = [(x + 2 * mm, y, z), (x - 8 * mm, y, z), (x - 24 * mm, y, z - 22 * mm), (x - 22 * mm, y, z - 120 * mm), (x - 22 * mm, y, z - 600 * mm)]
    else:
        f = 1.9 * mm
        pts = [(x + 2 * mm, y, z), (x - 8 * mm, y, z), (x - 36 * mm, y + 3 * mm, f), (x - 90 * mm, y + 18 * mm, f), (x - 600 * mm, y + 60 * mm, f)]
    c = bpy.data.curves.new("usb_cable", "CURVE")
    c.dimensions, c.bevel_depth, c.bevel_resolution, c.resolution_u = "3D", 1.75 * mm, 8, 32
    s = c.splines.new("BEZIER")
    s.bezier_points.add(len(pts) - 1)
    for b, p in zip(s.bezier_points, pts):
        b.co, b.handle_left_type, b.handle_right_type = p, "AUTO", "AUTO"
    o = bpy.data.objects.new("usb_cable", c)
    o.data.materials.append(looks["cable"])
    bpy.context.scene.collection.objects.link(o)


def backdrop(wall):
    """Invisible desk or wall that only catches shadows; the background is added afterwards."""
    rot = (math.pi / 2, 0, 0) if wall else (0, 0, 0)
    bpy.ops.mesh.primitive_plane_add(size=8, location=(0, 0, 0), rotation=rot)
    plane = bpy.context.object
    plane.data.materials.append(material("backdrop", (0.8, 0.81, 0.82), 0.9))
    plane.is_shadow_catcher = True


def on_background(path, top=(0.945, 0.953, 0.961), bottom=(0.882, 0.894, 0.906)):
    """Composite the transparent render on a soft vertical gradient, so all pictures match."""
    img = bpy.data.images.load(str(path))
    w, h = img.size
    px = np.array(img.pixels[:], dtype=np.float32).reshape(h, w, 4)       # row 0 = bottom, sRGB values
    t = np.linspace(0, 1, h, dtype=np.float32)[:, None, None]
    bg = np.array(bottom, np.float32) * (1 - t) + np.array(top, np.float32) * t
    a = px[..., 3:4]
    px[..., :3] = px[..., :3] * a + bg * (1 - a)
    px[..., 3] = 1
    img.pixels[:] = px.ravel()
    img.file_format = "PNG"
    img.filepath_raw = str(path)
    img.save()


def use_cycles(scene, samples):
    scene.render.engine = "CYCLES"
    prefs = bpy.context.preferences.addons["cycles"].preferences
    for kind in ("OPTIX", "CUDA", "HIP", "ONEAPI", "METAL"):
        try:
            prefs.compute_device_type = kind
        except TypeError:
            continue
        prefs.get_devices()
        if any(d.type == kind for d in prefs.devices):
            break
    for d in prefs.devices:
        d.use = d.type != "CPU"
    scene.cycles.device = "GPU" if any(d.use for d in prefs.devices) else "CPU"
    scene.cycles.samples = samples
    scene.cycles.use_denoising, scene.cycles.denoiser = True, "OPENIMAGEDENOISE"
    print("cycles on", scene.cycles.device, [d.name for d in prefs.devices if d.use], flush=True)


def shoot(shot, draft):
    models, (w, h), view, margin, lens, focus = SHOTS[shot]
    t0 = time.time()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    looks = setup_looks()
    wall = all(k.startswith("v3") for k in models)
    objs = []
    lineup = len(models) > 1
    for i, k in enumerate(models):
        origin = ((i * 0.115 + (0.03 if i >= 2 else 0) + (0.03 if i >= 4 else 0)), 0, 0) if lineup else (0, 0, 0)
        if lineup and k.startswith("v3"):
            origin = (origin[0], 0.03, 0)               # stood up as on the wall
        m, groups = add_variant(k, looks, origin)
        if lineup:                                      # everything stands on the desk
            low = world_box([o for g, os in groups.items() if g != "usb_plug" for o in os])[0].z
            m.root.matrix_world = Matrix.Translation((0, 0, -low)) @ m.root.matrix_world
            bpy.context.view_layer.update()
        if not lineup:
            usb_cable(groups, looks, wall)
        else:
            for o in groups["usb_plug"]:
                o.hide_render = True
        objs += [o for g, os in groups.items() for o in os
                 if g != "usb_plug" and (focus is None or any(g.startswith(f) for f in focus))]
    if shot.startswith("jack"):
        for o in bpy.data.objects:
            if "antennas" in labels(o, None):
                o.hide_render = True
    lo, hi = world_box(objs)
    centre = (lo + hi) / 2
    backdrop(wall)

    scene.render.resolution_x, scene.render.resolution_y = w, h
    scene.render.resolution_percentage = 50 if draft else 100
    cam = bpy.data.objects.new("camera", bpy.data.cameras.new("camera"))
    cam.data.lens, cam.data.clip_start, cam.data.clip_end = lens, 0.01, 50
    scene.collection.objects.link(cam)
    scene.camera = cam
    d = Vector(view).normalized()
    cam.rotation_euler = (-d).to_track_quat("-Z", "Y").to_euler()
    bpy.context.view_layer.update()
    # fit: project the part boxes' corners, centre them and back off until they fill the frame
    inv = cam.matrix_world.to_3x3().inverted()
    pts = [inv @ (o.matrix_world @ Vector(c) - centre) for o in objs for c in o.bound_box]
    half = math.tan(cam.data.angle / 2)
    tx, ty = (half, half * h / w) if w >= h else (half * w / h, half)
    dist, ox, oy = 1.0, 0.0, 0.0
    for _ in range(30):
        us = [(p.x - ox) / (dist - p.z) for p in pts]
        vs = [(p.y - oy) / (dist - p.z) for p in pts]
        ox += (max(us) + min(us)) / 2 * dist
        oy += (max(vs) + min(vs)) / 2 * dist
        need = max((max(us) - min(us)) / 2 / tx, (max(vs) - min(vs)) / 2 / ty) * margin
        dist *= need ** 0.9
    rot = cam.matrix_world.to_3x3()
    cam.location = centre + rot @ Vector((ox, oy, dist))
    aim = centre + rot @ Vector((ox, oy, 0))
    size = (hi - lo).length if focus is None else 0.16
    target = bpy.data.objects.new("aim", None)
    target.location = aim
    scene.collection.objects.link(target)

    def area(name, direction, power, extent, dist_l):
        l = bpy.data.lights.new(name, "AREA")
        l.energy, l.size = power * dist_l ** 2, extent * dist_l
        o = bpy.data.objects.new(name, l)
        o.location = aim + dist_l * Vector(direction).normalized()
        o.constraints.new("TRACK_TO").target = target
        scene.collection.objects.link(o)

    s = -1 if view[1] < 0 else 1                      # key and fill on the camera's side
    L = max(0.7, 2.2 * size)
    area("key", (-0.9, 0.8 * s, 1.0), 13, 0.7, L)
    area("fill", (1.1, 0.9 * s, 0.35), 5, 1.0, L)
    if not wall:
        area("rim", (0.5, -1.0 * s, 1.0), 9, 0.6, L)
    else:
        area("top", (0.4, -0.5, 1.4), 5, 0.5, L)
    scene.world = bpy.data.worlds.new("world")
    scene.world.use_nodes = True
    bg = scene.world.node_tree.nodes["Background"]
    bg.inputs["Color"].default_value, bg.inputs["Strength"].default_value = (0.95, 0.97, 1.0, 1), 0.45
    scene.view_settings.view_transform = "AgX"
    scene.view_settings.look = "AgX - Medium High Contrast"

    scene.render.film_transparent = True
    use_cycles(scene, 32 if draft else 160)
    out = (ROOT / "tmp" / "render" if draft else ROOT / "renders" / "photo") / f"{shot}.png"
    out.parent.mkdir(parents=True, exist_ok=True)
    scene.render.filepath = str(out)
    bpy.ops.render.render(write_still=True)
    on_background(out)
    print(f"{shot}: {time.time() - t0:.0f} s -> {out}", flush=True)


if __name__ == "__main__":
    args = sys.argv[1:]
    draft = "--draft" in args
    names = [a for a in args if not a.startswith("--")] or list(SHOTS)
    for n in names:
        shoot(n, draft)
