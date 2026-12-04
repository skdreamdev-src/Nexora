"""Builds a Nexora boxer from a character.json spec (Blender 5.x + MPFB).

Pipeline (all scripted, reproducible):
  1. MPFB creates the human: phenotype, shape targets, game_engine rig with weights, eyes,
     eyebrows, eyelashes, teeth, tongue, hair, skin (CC0 MakeHuman core/system assets).
  2. The body's shape keys are baked and MPFB's helper geometry removed.
  3. Boxing kit is modelled procedurally: gloves (fused ellipsoids, skinned to the hand),
     shorts and boots (offset shells of the body's own faces, so they inherit its weights).
     Body faces hidden under the kit are deleted.
  4. PBR materials with stable slot names (M_Skin, M_Gloves, ...); textures are copied into
     the character's Textures/ folder so Unreal imports only from the repository.
"""
from __future__ import annotations

import json
import math
import os
import shutil

import bmesh
import bpy
from mathutils import Matrix, Vector

MPFB_MODULE = "bl_ext.user_default.mpfb"


# --------------------------------------------------------------------------- setup

def enable_mpfb():
    import addon_utils
    addon_utils.enable(MPFB_MODULE, default_set=True)
    from bl_ext.user_default.mpfb.services.humanservice import HumanService  # noqa: F401


def load_spec(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def create_human(spec):
    from bl_ext.user_default.mpfb.services.humanservice import HumanService
    m = spec["mpfb"]
    info = {
        "phenotype": m["phenotype"],
        "rig": m.get("rig", "game_engine"),
        "eyes": m.get("eyes", ""),
        "eyebrows": m.get("eyebrows", ""),
        "eyelashes": m.get("eyelashes", ""),
        "teeth": m.get("teeth", ""),
        "tongue": m.get("tongue", ""),
        "hair": m.get("hair", ""),
        "proxy": "",
        "targets": m.get("targets", []),
        "clothes": [],
        "skin_mhmat": m.get("skin_mhmat", ""),
        "skin_material_type": "GAMEENGINE",
        "eyes_material_type": "GAMEENGINE",
        "skin_material_settings": {},
        "eyes_material_settings": {},
        "alternative_materials": {},
        "color_adjustments": {},
        "expressions": [],
        "makeup": [],
    }
    settings = HumanService.get_default_deserialization_settings()
    settings["subdiv_levels"] = 0
    basemesh = HumanService.deserialize_from_dict(info, settings)
    rig = basemesh.parent
    if rig is None or rig.type != 'ARMATURE':
        raise RuntimeError("MPFB did not create a rig")
    parts = {}
    for child in rig.children:
        if child.type == 'MESH' and child is not basemesh:
            parts[classify_part(child.name)] = child
    return rig, basemesh, parts


def classify_part(name):
    n = name.lower()
    for key in ("eyebrow", "eyelash", "teeth", "tongue"):
        if key in n:
            return {"eyebrow": "eyebrows", "eyelash": "eyelashes"}.get(key, key)
    if "high-poly" in n or "low-poly" in n or n.endswith(".eyes"):
        return "eyes"
    return "hair"


def _activate(obj):
    if bpy.context.object and bpy.context.object.mode != 'OBJECT':
        bpy.ops.object.mode_set(mode='OBJECT')
    for o in bpy.context.view_layer.objects:
        o.select_set(False)
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj


def bake_body(body):
    """Bake shape keys into the mesh and delete MPFB's helper geometry."""
    _activate(body)
    if body.data.shape_keys:
        bpy.ops.object.shape_key_remove(all=True, apply_mix=True)
    for mod in list(body.modifiers):
        if mod.type == 'MASK':
            bpy.ops.object.modifier_move_to_index(modifier=mod.name, index=0)
            bpy.ops.object.modifier_apply(modifier=mod.name)
    # Remove helper/joint vertex groups (not bones) so the export carries only bone weights.
    bone_names = {b.name for b in body.parent.data.bones}
    for vg in list(body.vertex_groups):
        if vg.name not in bone_names:
            body.vertex_groups.remove(vg)


# --------------------------------------------------------------------------- mesh helpers

def bone_weights(obj):
    """Per-vertex {bone name: weight} for the object's vertex groups."""
    names = {vg.index: vg.name for vg in obj.vertex_groups}
    out = []
    for v in obj.data.vertices:
        out.append({names[g.group]: g.weight for g in v.groups if g.group in names})
    return out


def world_verts(obj):
    mw = obj.matrix_world
    return [mw @ v.co for v in obj.data.vertices]


def delete_verts(obj, predicate):
    """Delete vertices (and their faces) for which predicate(index) is true."""
    me = obj.data
    bm = bmesh.new()
    bm.from_mesh(me)
    bm.verts.ensure_lookup_table()
    doomed = [v for v in bm.verts if predicate(v.index)]
    bmesh.ops.delete(bm, geom=doomed, context='VERTS')
    bm.to_mesh(me)
    bm.free()
    me.update()
    return len(doomed)


def shrink_selection(obj, selected, rings):
    """Shrink a vertex selection (set of indices) by `rings` edge rings."""
    me = obj.data
    neighbours = [[] for _ in me.vertices]
    for e in me.edges:
        a, b = e.vertices
        neighbours[a].append(b)
        neighbours[b].append(a)
    sel = set(selected)
    for _ in range(rings):
        sel = {i for i in sel if all(n in sel for n in neighbours[i])}
    return sel


def duplicate_region(body, name, vert_selected):
    """New object made of the body faces whose vertices are all selected (keeps weights)."""
    obj = body.copy()
    obj.data = body.data.copy()
    obj.name = name
    obj.data.name = name
    for mod in list(obj.modifiers):
        if mod.type != 'ARMATURE':
            obj.modifiers.remove(mod)
    body.users_collection[0].objects.link(obj)
    me = obj.data
    bm = bmesh.new()
    bm.from_mesh(me)
    bm.faces.ensure_lookup_table()
    drop = [f for f in bm.faces if not all(vert_selected[v.index] for v in f.verts)]
    bmesh.ops.delete(bm, geom=drop, context='FACES')
    loose = [v for v in bm.verts if not v.link_faces]
    bmesh.ops.delete(bm, geom=loose, context='VERTS')
    bm.to_mesh(me)
    bm.free()
    me.materials.clear()
    return obj


def offset_shell(obj, offset_fn):
    """Move each vertex along its normal by offset_fn(world_co) (world-space metres)."""
    me = obj.data
    me.update()
    mw = obj.matrix_world
    inv = mw.inverted()
    for v in me.vertices:
        co = mw @ v.co
        n = (mw.to_3x3() @ v.normal).normalized()
        v.co = inv @ (co + n * offset_fn(co, n))
    me.update()


def apply_solidify(obj, thickness):
    _activate(obj)
    mod = obj.modifiers.new("Solidify", 'SOLIDIFY')
    mod.thickness = thickness
    mod.offset = -1.0
    mod.use_even_offset = False
    bpy.ops.object.modifier_move_to_index(modifier=mod.name, index=0)
    bpy.ops.object.modifier_apply(modifier=mod.name)


def assign_material_by_face(obj, materials, chooser):
    """materials: list of bpy materials; chooser(face_center_world) -> material index."""
    me = obj.data
    me.materials.clear()
    for m in materials:
        me.materials.append(m)
    mw = obj.matrix_world
    for p in me.polygons:
        p.material_index = chooser(mw @ p.center)


def smoothstep(e0, e1, x):
    t = min(1.0, max(0.0, (x - e0) / (e1 - e0)))
    return t * t * (3 - 2 * t)


# --------------------------------------------------------------------------- landmarks

class Landmarks:
    def __init__(self, rig):
        mw = rig.matrix_world
        b = rig.data.bones
        self.p = lambda name: mw @ b[name].head_local
        self.t = lambda name: mw @ b[name].tail_local
        self.hip_z = (self.p("thigh_l").z + self.p("thigh_r").z) * 0.5
        self.knee_z = (self.p("calf_l").z + self.p("calf_r").z) * 0.5
        self.ankle_z = (self.p("foot_l").z + self.p("foot_r").z) * 0.5
        self.thigh_x = abs(self.p("thigh_l").x)


# --------------------------------------------------------------------------- kit

def remove_hands(body, rig):
    """Delete hand and finger geometry: the gloves replace it."""
    hand_bones = {b.name for b in rig.data.bones
                  if b.name.startswith(("hand_", "thumb_", "index_", "middle_", "ring_", "pinky_"))}
    weights = bone_weights(body)
    return delete_verts(body, lambda i: sum(w for n, w in weights[i].items() if n in hand_bones) > 0.5)


def _bisect(obj, x=None, y=None):
    """Cut the mesh along the plane x = const or y = const (clean, straight material borders)."""
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    co, no = (Vector((x, 0.0, 0.0)), Vector((1.0, 0.0, 0.0))) if x is not None else (Vector((0.0, y, 0.0)), Vector((0.0, 1.0, 0.0)))
    bmesh.ops.bisect_plane(bm, geom=bm.verts[:] + bm.edges[:] + bm.faces[:], plane_co=co, plane_no=no)
    bmesh.ops.triangulate(bm, faces=[f for f in bm.faces if len(f.verts) > 4])
    bm.to_mesh(obj.data)
    bm.free()
    obj.data.update()


def make_glove(rig, side, materials, first_person=False):
    """A boxing glove built from fused ellipsoids in the hand's frame, skinned to the hand.

    first_person: the player's own gloves, seen from close up and mostly from behind: the cuff
    narrows towards the forearm, its opening is dark (materials["inner"]) and a stripe runs along
    the back of the hand (materials["accent"])."""
    lm = Landmarks(rig)
    wrist = lm.p(f"hand_{side}")
    mid = lm.p(f"middle_01_{side}")
    index = lm.p(f"index_01_{side}")
    pinky = lm.p(f"pinky_01_{side}")
    x_axis = (mid - wrist).normalized()
    across = index - pinky
    across = (across - x_axis * across.dot(x_axis)).normalized()
    back = x_axis.cross(across).normalized()
    # In MakeHuman's rest pose the palms face the thighs, so the back of the hand faces away
    # from the body's centre line.
    if back.dot(Vector((math.copysign(1.0, wrist.x), 0.0, 0.0))) < 0:
        back = -back
    y_axis = back.cross(x_axis).normalized()
    thumb_side = 1.0 if (index - wrist).dot(y_axis) > 0 else -1.0
    frame = Matrix((x_axis, y_axis, back)).transposed().to_4x4()
    frame.translation = wrist

    parts = []

    def ellipsoid(center, radii, segments=32, rings=16):
        bpy.ops.mesh.primitive_uv_sphere_add(segments=segments, ring_count=rings, radius=1.0)
        o = bpy.context.active_object
        o.scale = radii
        o.location = center
        parts.append(o)

    def cylinder(x0, x1, radius, far_radius=None):
        if far_radius is None:
            bpy.ops.mesh.primitive_cylinder_add(vertices=40, radius=radius, depth=x1 - x0)
        else:  # a cone: far_radius at x0 (towards the elbow), radius at x1
            bpy.ops.mesh.primitive_cone_add(vertices=40, radius1=far_radius, radius2=radius, depth=x1 - x0)
        o = bpy.context.active_object
        o.rotation_euler = (0.0, math.pi / 2, 0.0)
        o.location = ((x0 + x1) / 2, 0.0, 0.0)
        parts.append(o)

    # Local glove frame: +X towards the knuckles, +Z back of the hand, thumb on +/-Y.
    # Roughly 14 oz proportions: ~27 cm long, 13-14 cm wide, 15 cm tall.
    ellipsoid((0.115, 0.0, 0.0), (0.108, 0.068, 0.074))           # fist body
    ellipsoid((0.168, 0.0, 0.014), (0.07, 0.066, 0.066))          # knuckle padding
    ellipsoid((0.10, thumb_side * 0.055, -0.03), (0.06, 0.03, 0.034))  # thumb
    cylinder(-0.115, 0.035, 0.054, 0.047 if first_person else None)  # cuff
    for o in parts:
        o.select_set(True)
    bpy.context.view_layer.objects.active = parts[0]
    bpy.ops.object.join()
    glove = bpy.context.active_object
    glove.name = f"Glove_{side}"
    glove.data.name = glove.name
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    # Fuse into one watertight surface, then soften the creases.
    rem = glove.modifiers.new("Remesh", 'REMESH')
    rem.mode = 'VOXEL'
    rem.voxel_size = 0.005
    smooth = glove.modifiers.new("Smooth", 'SMOOTH')
    smooth.factor = 0.6
    smooth.iterations = 12
    dec = glove.modifiers.new("Decimate", 'DECIMATE')
    dec.ratio = 0.35
    for mod in ("Remesh", "Smooth", "Decimate"):
        bpy.ops.object.modifier_apply(modifier=mod)
    bpy.ops.object.shade_smooth()

    # Material: leather glove, contrasting cuff band.
    if first_person:
        for x in (-0.004, -0.108, 0.03, 0.2):
            _bisect(glove, x=x)
        for y in (-0.018, 0.018):
            _bisect(glove, y=y)
    me = glove.data
    me.materials.clear()
    me.materials.append(materials[f"glove_{side}"])  # one slot per glove: the wind-up telegraph glows one
    me.materials.append(materials["cuff"])
    if first_person:
        me.materials.append(materials["accent"])
        me.materials.append(materials["inner"])
    for p in me.polygons:
        c = p.center
        p.material_index = 1 if c.x < -0.004 else 0
        if first_person and 0.03 < c.x < 0.2 and abs(c.y) < 0.018 and c.z > 0.03:
            p.material_index = 2
        if first_person and c.x < -0.108 and p.normal.x < -0.5:  # the cuff's opening
            p.material_index = 3

    # Skin: rigid to the hand, the cuff blends into the forearm.
    hand_vg = glove.vertex_groups.new(name=f"hand_{side}")
    arm_vg = glove.vertex_groups.new(name=f"lowerarm_{side}")
    for v in me.vertices:
        w_arm = 0.6 * smoothstep(0.0, -0.11, v.co.x)
        hand_vg.add([v.index], 1.0 - w_arm, 'REPLACE')
        if w_arm > 0:
            arm_vg.add([v.index], w_arm, 'REPLACE')
    # Move from the glove frame into place.
    me.transform(frame)
    me.update()
    glove.parent = rig
    glove.matrix_parent_inverse = rig.matrix_world.inverted()
    mod = glove.modifiers.new("Armature", 'ARMATURE')
    mod.object = rig
    return glove


def make_shorts(body, rig, materials):
    lm = Landmarks(rig)
    top = lm.hip_z + 0.105
    hem = lm.knee_z + 0.40 * (lm.hip_z - lm.knee_z)
    crotch = lm.hip_z - 0.13
    verts = world_verts(body)
    selected = [hem <= v.z <= top and abs(v.x) < 0.32 for v in verts]
    shorts = duplicate_region(body, "Shorts", selected)

    def offset(co, n):
        # Satin boxing shorts: snug at the waistband, loose and flared towards the hem.
        loose = smoothstep(top - 0.06, hem, co.z)
        return 0.010 + 0.022 * loose

    offset_shell(shorts, offset)
    # Fabric drapes over the anatomy: relax the front of the crotch.
    group = shorts.vertex_groups.new(name="_relax")
    mw0 = shorts.matrix_world
    for v in shorts.data.vertices:
        co = mw0 @ v.co
        w = (1.0 - smoothstep(0.05, 0.12, abs(co.x))) * (1.0 - smoothstep(lm.hip_z + 0.02, lm.hip_z + 0.08, co.z)) \
            * smoothstep(crotch - 0.08, crotch - 0.02, co.z) * (1.0 if co.y < 0.02 else 0.3)
        if w > 0.0:
            group.add([v.index], w, 'REPLACE')
    _activate(shorts)
    relax = shorts.modifiers.new("Relax", 'LAPLACIANSMOOTH')
    relax.iterations = 40
    relax.lambda_factor = 1.0
    relax.use_volume_preserve = True
    relax.vertex_group = group.name
    bpy.ops.object.modifier_move_to_index(modifier=relax.name, index=0)
    bpy.ops.object.modifier_apply(modifier=relax.name)
    stale = shorts.vertex_groups.get("_relax")  # the Python handle is invalid after the apply
    if stale is not None:
        shorts.vertex_groups.remove(stale)
    # Flare the leg openings outwards from each thigh's axis.
    mw = shorts.matrix_world
    inv = mw.inverted()
    for v in shorts.data.vertices:
        co = mw @ v.co
        if co.z < crotch:
            leg_x = math.copysign(lm.thigh_x, co.x)
            radial = Vector((co.x - leg_x, co.y, 0.0))
            if radial.length > 1e-6:
                co = co + radial.normalized() * 0.03 * smoothstep(crotch, hem, co.z)
                v.co = inv @ co
    shorts.data.update()
    # Trim bands measured from the openings (the hem is not level, so not by height).
    # Trim bands follow the mesh's edge loops from each opening (the hem is not level, so
    # not by height): a wide waistband and a narrow hem stripe. Assigned before solidify so the
    # inner shell and the rims inherit them.
    trim = faces_near_boundary(shorts, split_z=crotch, rings_above=4, rings_below=1)
    me = shorts.data
    me.materials.clear()
    me.materials.append(materials["shorts"])
    me.materials.append(materials["shorts_trim"])
    for p in me.polygons:
        p.material_index = 1 if p.index in trim else 0
    apply_solidify(shorts, 0.004)
    bpy.ops.object.shade_smooth()
    # Hide the body under the shorts (keep a margin at the edges).
    inner = shrink_selection(body, {i for i, s in enumerate(selected) if s}, 3)
    removed = delete_verts(body, lambda i: i in inner)
    return shorts, removed


def make_boots(body, rig, materials):
    lm = Landmarks(rig)
    top = lm.ankle_z + 0.17
    verts = world_verts(body)
    selected = [v.z <= top for v in verts]
    boots = duplicate_region(body, "Boots", selected)
    offset_shell(boots, lambda co, n: 0.006)
    apply_solidify(boots, 0.014)
    # Voxel remesh merges the toes into one boot shape; smoothing gives leather, not feet.
    _activate(boots)
    for vg in list(boots.vertex_groups):
        boots.vertex_groups.remove(vg)
    for mod in list(boots.modifiers):
        boots.modifiers.remove(mod)
    rem = boots.modifiers.new("Remesh", 'REMESH')
    rem.mode = 'VOXEL'
    rem.voxel_size = 0.006
    smooth = boots.modifiers.new("Smooth", 'SMOOTH')
    smooth.factor = 0.8
    smooth.iterations = 20
    dec = boots.modifiers.new("Decimate", 'DECIMATE')
    dec.ratio = 0.3
    for name in ("Remesh", "Smooth", "Decimate"):
        bpy.ops.object.modifier_apply(modifier=name)
    # Flat sole on the floor.
    mw = boots.matrix_world
    inv = mw.inverted()
    for v in boots.data.vertices:
        co = mw @ v.co
        if co.z < 0.004:
            co.z = 0.0
            v.co = inv @ co
    boots.data.update()
    transfer_weights(body, boots)
    mod = boots.modifiers.new("Armature", 'ARMATURE')
    mod.object = rig
    assign_material_by_face(boots, [materials["boots"], materials["boot_sole"], materials["boot_accent"]],
                            lambda c: 1 if c.z < 0.02 else (2 if c.z > top - 0.035 else 0))
    bpy.ops.object.shade_smooth()
    inner = shrink_selection(body, {i for i, s in enumerate(selected) if s}, 3)
    removed = delete_verts(body, lambda i: i in inner)
    return boots, removed


def transfer_weights(source, target):
    """Copy bone weights from the nearest source surface (for remeshed geometry)."""
    _activate(target)
    for vg in source.vertex_groups:
        if target.vertex_groups.get(vg.name) is None:
            target.vertex_groups.new(name=vg.name)
    dt = target.modifiers.new("WeightTransfer", 'DATA_TRANSFER')
    dt.object = source
    dt.use_vert_data = True
    dt.data_types_verts = {'VGROUP_WEIGHTS'}
    dt.vert_mapping = 'POLYINTERP_NEAREST'
    dt.layers_vgroup_select_src = 'ALL'
    dt.layers_vgroup_select_dst = 'NAME'
    bpy.ops.object.modifier_move_to_index(modifier=dt.name, index=0)
    bpy.ops.object.modifier_apply(modifier=dt.name)
    # Drop groups that received nothing.
    used = {g.group for v in target.data.vertices for g in v.groups if g.weight > 1e-4}
    for vg in list(target.vertex_groups):
        if vg.index not in used:
            target.vertex_groups.remove(vg)


def faces_near_boundary(obj, split_z, rings_above, rings_below):
    """Indices of faces within N face rings of the open boundary (above / below split_z)."""
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    bm.faces.ensure_lookup_table()
    mw = obj.matrix_world
    result = set()
    for upper, rings in ((True, rings_above), (False, rings_below)):
        frontier = {v for e in bm.edges if e.is_boundary for v in e.verts
                    if ((mw @ v.co).z > split_z) == upper}
        for _ in range(rings):
            ring_faces = {f for v in frontier for f in v.link_faces}
            result.update(f.index for f in ring_faces)
            frontier = {v for f in ring_faces for v in f.verts}
    bm.free()
    return result


def boundary_points(obj, split_z):
    """World positions of open-boundary vertices above / below split_z."""
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    mw = obj.matrix_world
    upper, lower = [], []
    for e in bm.edges:
        if e.is_boundary:
            for v in e.verts:
                co = mw @ v.co
                (upper if co.z > split_z else lower).append(co.copy())
    bm.free()
    return upper, lower


def nearest_distance(point, points):
    return min(((p - point).length for p in points), default=1e9)


# --------------------------------------------------------------------------- materials

def _principled(name, color=(0.8, 0.8, 0.8), roughness=0.5, metallic=0.0, specular=0.5):
    mat = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    bsdf.location = (-300, 0)
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])
    bsdf.inputs["Base Color"].default_value = (*color, 1.0)
    bsdf.inputs["Roughness"].default_value = roughness
    bsdf.inputs["Metallic"].default_value = metallic
    bsdf.inputs["Specular IOR Level"].default_value = specular
    return mat, bsdf


def _texture(mat, bsdf, path, tint=None, alpha=False, colorspace="sRGB"):
    nt = mat.node_tree
    tex = nt.nodes.new("ShaderNodeTexImage")
    tex.location = (-800, 0)
    tex.image = bpy.data.images.load(path, check_existing=True)
    tex.image.colorspace_settings.name = colorspace
    color_out = tex.outputs["Color"]
    if tint is not None:
        mix = nt.nodes.new("ShaderNodeMix")
        mix.data_type = 'RGBA'
        mix.blend_type = 'MULTIPLY'
        mix.inputs["Factor"].default_value = 1.0
        mix.location = (-550, 0)
        sock_in = {s.identifier: s for s in mix.inputs}
        sock_out = {s.identifier: s for s in mix.outputs}
        nt.links.new(color_out, sock_in["A_Color"])
        sock_in["B_Color"].default_value = (*tint, 1.0)
        color_out = sock_out["Result_Color"]
    nt.links.new(color_out, bsdf.inputs["Base Color"])
    if alpha:
        nt.links.new(tex.outputs["Alpha"], bsdf.inputs["Alpha"])
    return tex


def darken_iris(path, value):
    """Scale the brightness of saturated (iris) pixels; white sclera is unchanged."""
    import numpy as np
    img = bpy.data.images.load(path, check_existing=False)
    px = np.empty(img.size[0] * img.size[1] * 4, dtype=np.float32)
    img.pixels.foreach_get(px)
    px = px.reshape(-1, 4)
    rgb = px[:, :3]
    sat = rgb.max(axis=1) - rgb.min(axis=1)
    mask = np.clip((sat - 0.12) / 0.2, 0.0, 1.0)[:, None]
    tone = np.array([0.82, 0.92, 1.0], dtype=np.float32)  # pull the red/orange towards brown
    rgb[:] = rgb * (1.0 - mask) + rgb * value * tone * mask
    img.pixels.foreach_set(px.ravel())
    img.filepath_raw = path
    img.file_format = 'PNG'
    img.save()
    bpy.data.images.remove(img)


def build_materials(spec, rig, body, parts, texture_dir):
    """Create the export materials; copy textures to texture_dir with stable names."""
    os.makedirs(texture_dir, exist_ok=True)
    cid = spec["id"]
    look = spec["look"]

    def source_texture(obj):
        for slot in obj.material_slots:
            if slot.material and slot.material.use_nodes:
                for n in slot.material.node_tree.nodes:
                    if n.type == 'TEX_IMAGE' and n.image:
                        return bpy.path.abspath(n.image.filepath)
        return None

    def copy_tex(src, stem):
        if not src or not os.path.exists(src):
            raise RuntimeError(f"texture missing for {stem}: {src}")
        dst = os.path.join(texture_dir, f"T_{cid}_{stem}{os.path.splitext(src)[1].lower()}")
        shutil.copyfile(src, dst)
        return dst

    textures = {}
    mats = {}
    # Skin
    textures["Skin_D"] = copy_tex(source_texture(body), "Skin_D")
    m, b = _principled("M_Skin", roughness=look["skin"]["roughness"], specular=0.4)
    _texture(m, b, textures["Skin_D"], tint=look["skin"]["tint"])
    b.inputs["Subsurface Weight"].default_value = 0.08
    b.inputs["Subsurface Radius"].default_value = (1.0, 0.35, 0.2)
    b.inputs["Subsurface Scale"].default_value = 0.01
    mats["skin"] = m
    # Head parts with alpha
    alpha_parts = {"hair": ("Hair_D", look["hair"]["color"], look["hair"]["roughness"]),
                   "eyebrows": ("Eyebrows_D", look["eyebrows"]["color"], 0.6),
                   "eyelashes": ("Eyelashes_D", look["eyebrows"]["color"], 0.6)}
    for key, (stem, tint, rough) in alpha_parts.items():
        obj = parts.get(key)
        if obj is None:
            continue
        textures[stem] = copy_tex(source_texture(obj), stem)
        m, b = _principled(f"M_{key.capitalize()}", roughness=rough, specular=0.2)
        _texture(m, b, textures[stem], tint=tint, alpha=True)
        mats[key] = m
    if "hair" in parts:
        normal_src = os.path.join(os.path.dirname(source_texture(parts["hair"])), "short02_normal.png")
        if os.path.exists(normal_src):
            textures["Hair_N"] = copy_tex(normal_src, "Hair_N")
    for key, stem, rough in (("eyes", "Eyes_D", 0.08), ("teeth", "Teeth_D", 0.35), ("tongue", "Tongue_D", 0.45)):
        obj = parts.get(key)
        if obj is None:
            continue
        textures[stem] = copy_tex(source_texture(obj), stem)
        if key == "eyes":
            darken_iris(textures[stem], look.get("eyes", {}).get("iris_value", 0.55))
        m, b = _principled(f"M_{key.capitalize()}", roughness=rough)
        _texture(m, b, textures[stem], alpha=(key == "eyes"))
        mats[key] = m
    # Kit
    g, s, bo = look["gloves"], look["shorts"], look["shoes"]
    mats["glove_l"] = _principled("M_GloveLeft", tuple(g["color"]), g["roughness"])[0]
    mats["glove_r"] = _principled("M_GloveRight", tuple(g["color"]), g["roughness"])[0]
    mats["cuff"] = _principled("M_GloveCuffs", tuple(g["cuff_color"]), g["roughness"])[0]
    mats["shorts"] = _principled("M_Shorts", tuple(s["color"]), s["roughness"])[0]
    mats["shorts_trim"] = _principled("M_ShortsTrim", tuple(s["trim_color"]), s["roughness"])[0]
    mats["boots"] = _principled("M_Boots", tuple(bo["color"]), bo["roughness"])[0]
    mats["boot_sole"] = _principled("M_BootSoles", tuple(bo["sole_color"]), 0.8)[0]
    mats["boot_accent"] = _principled("M_BootAccents", tuple(bo["accent_color"]), bo["roughness"])[0]
    for mat in mats.values():
        mat.surface_render_method = 'DITHERED'

    def set_single(obj, mat):
        obj.data.materials.clear()
        obj.data.materials.append(mat)

    set_single(body, mats["skin"])
    for key, obj in parts.items():
        if key in mats:
            set_single(obj, mats[key])
    return mats, textures


# --------------------------------------------------------------------------- export

def finalise_names(spec, rig, body, parts):
    rig.name = "Armature"  # Unreal drops a root node named "Armature", keeping "Root" as the root bone
    rig.data.name = f"{spec['id']}_Skeleton"
    body.name = "Body"
    body.data.name = "Body"
    for key, obj in parts.items():
        obj.name = key.capitalize()
        obj.data.name = obj.name


def export_fbx(path, rig, meshes, *, with_animation=False, action=None):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    for o in bpy.context.view_layer.objects:
        o.select_set(False)
    rig.select_set(True)
    for m in meshes:
        m.select_set(True)
    bpy.context.view_layer.objects.active = rig
    if action is not None:
        rig.animation_data_create()
        rig.animation_data.action = action
    bpy.ops.export_scene.fbx(
        filepath=path,
        use_selection=True,
        object_types={'ARMATURE', 'MESH'},
        apply_unit_scale=True,
        apply_scale_options='FBX_SCALE_ALL',
        global_scale=1.0,
        axis_forward='-Z',
        axis_up='Y',
        use_mesh_modifiers=True,
        mesh_smooth_type='FACE',
        use_tspace=False,
        add_leaf_bones=False,
        primary_bone_axis='Y',
        secondary_bone_axis='X',
        use_armature_deform_only=True,
        armature_nodetype='NULL',
        bake_anim=with_animation,
        bake_anim_use_all_bones=True,
        bake_anim_use_nla_strips=False,
        bake_anim_use_all_actions=False,
        bake_anim_force_startend_keying=True,
        bake_anim_simplify_factor=0.0,
        path_mode='STRIP',
    )


def mesh_stats(objs):
    return {o.name: {"verts": len(o.data.vertices), "tris": sum(len(p.vertices) - 2 for p in o.data.polygons),
                     "materials": [m.name for m in o.data.materials if m]} for o in objs}


# --------------------------------------------------------------------------- face

def add_mouth_shape(body, parts, materials=None, angle_deg=8.0):
    """A "MouthOpen" shape key, driven in the game by each line's speech envelope.

    The jaw drops around a hinge in front of the ears (about 8.5 cm behind the front teeth).
    The teeth mesh locates the mouth; the lips meet about 3 mm above the teeth's midline.
    Height alone cannot tell the lips apart (the lower lip curls up to the upper one), so each
    lip's outer surface is found by a flood fill from its most forward vertex, staying in front
    of the inner lip surfaces, mirrored for symmetry: the upper lip is pinned, the lower lip
    moves fully. Other skin uses smooth weights that fade into the neck and the jaw angles.
    The lower teeth and the tongue move with the jaw. Faces between the lips that open up get
    a dark mouth-interior material instead of showing stretched skin. The face looks along -Y.
    """
    import bmesh
    from mathutils import kdtree

    teeth = parts.get("teeth")
    if teeth is None:
        return None
    tv = world_verts(teeth)
    front_y = min(p.y for p in tv)
    mid_z = (min(p.z for p in tv) + max(p.z for p in tv)) * 0.5
    stomion = mid_z + 0.003
    hinge = Vector((0.0, front_y + 0.085, stomion + 0.02))
    angle = math.radians(angle_deg)
    outer_y = front_y - 0.0055
    chin_z = stomion - 0.08
    mw = body.matrix_world

    def rotated(p, w):
        rel = p - hinge
        a = angle * w
        c, s = math.cos(a), math.sin(a)
        return hinge + Vector((rel.x, rel.y * c - rel.z * s, rel.y * s + rel.z * c))

    bm = bmesh.new()
    bm.from_mesh(body.data)
    bm.verts.ensure_lookup_table()
    pos = [mw @ v.co for v in bm.verts]

    def lip_region(z_lo, z_hi, depth):
        cands = [v for v in bm.verts if abs(pos[v.index].x) < 0.005 and z_lo < pos[v.index].z < z_hi]
        if not cands:
            return set()
        seed = min(cands, key=lambda v: pos[v.index].y)
        seen, todo = {seed.index}, [seed]
        while todo:
            v = todo.pop()
            for e in v.link_edges:
                o = e.other_vert(v)
                q = pos[o.index]
                if o.index not in seen and abs(q.x) < 0.045 and q.y < outer_y + depth and abs(q.z - stomion) < 0.02:
                    seen.add(o.index)
                    todo.append(o)
        return seen

    tree = kdtree.KDTree(len(pos))
    for i, q in enumerate(pos):
        tree.insert(q, i)
    tree.balance()

    def mirrored(ids):
        out = set(ids)
        for i in ids:
            q = pos[i]
            _co, j, d = tree.find(Vector((-q.x, q.y, q.z)))
            if d < 0.0015:
                out.add(j)
        return out

    upper = mirrored(lip_region(stomion + 0.002, stomion + 0.016, 0.0))
    lower = mirrored(lip_region(stomion - 0.016, stomion - 0.001, 0.003)) - upper
    bm.free()

    def skin_weight(i, p):
        if i in upper:
            return 0.0
        if i in lower:
            return smoothstep(0.045, 0.02, abs(p.x))
        if p.y > hinge.y + 0.01:
            return 0.0
        half = 0.0012 + 0.006 * smoothstep(0.0, 0.028, abs(p.x))
        below_lip = smoothstep(stomion + half, stomion - half, p.z)
        above_neck = smoothstep(chin_z - 0.045, chin_z, p.z)
        inside_jaw = smoothstep(0.078, 0.045, abs(p.x))
        forward = smoothstep(hinge.y, hinge.y - 0.05, p.y)
        return below_lip * above_neck * inside_jaw * forward

    def add_key(obj, weight_fn):
        if obj.data.shape_keys is None:
            obj.shape_key_add(name="Basis", from_mix=False)
        key = obj.shape_key_add(name="MouthOpen", from_mix=False)
        omw = obj.matrix_world
        inv = omw.inverted()
        moved, max_d = 0, 0.0
        for i, v in enumerate(obj.data.vertices):
            p = omw @ v.co
            w = weight_fn(i, p)
            if w <= 1e-4:
                continue
            q = rotated(p, w)
            key.data[i].co = inv @ q
            moved += 1
            max_d = max(max_d, (q - p).length)
        return key, {"vertices": moved, "max_cm": round(max_d * 100, 2)}

    body_key, body_report = add_key(body, skin_weight)
    report = {"body": body_report, "lips": {"upper": len(upper), "lower": len(lower)}}
    report["teeth"] = add_key(teeth, lambda i, p: 1.0 if p.z < mid_z else 0.0)[1]
    if parts.get("tongue") is not None:
        report["tongue"] = add_key(parts["tongue"], lambda i, p: 0.75)[1]

    # Dark mouth interior on the faces that open up between the lips.
    basis = body.data.shape_keys.key_blocks["Basis"]

    def area(coords):
        a = Vector((0.0, 0.0, 0.0))
        for k in range(1, len(coords) - 1):
            a += (coords[k] - coords[0]).cross(coords[k + 1] - coords[0])
        return a.length * 0.5

    interior, _ = _principled("M_MouthInterior", (0.045, 0.012, 0.012), roughness=0.55)
    body.data.materials.append(interior)
    slot = len(body.data.materials) - 1
    dark = 0
    for f in body.data.polygons:
        c = mw @ f.center
        if abs(c.x) > 0.024 or abs(c.z - stomion) > 0.014 or c.y > front_y + 0.02 or c.y < outer_y:
            continue
        if all(v in upper or v in lower for v in f.vertices):
            continue
        a0 = area([basis.data[v].co for v in f.vertices])
        a1 = area([body_key.data[v].co for v in f.vertices])
        if a0 > 0 and a1 / a0 > 2.0:
            f.material_index = slot
            dark += 1
    report["interior_faces"] = dark
    if materials is not None:
        materials["mouth_interior"] = interior
    report["hinge"] = [round(c, 3) for c in hinge]
    return report
