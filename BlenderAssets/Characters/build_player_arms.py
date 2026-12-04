"""Build the player's first-person arms: Blender source, FBX for Unreal, texture, previews.

    blender --background --python build_player_arms.py -- <PlayerArms dir> [--no-previews]

Run through BlenderAssets\\build_characters.ps1 (it picks this script for a character.json with
"kind": "player_arms").

The arms are cut from an MPFB human (CC0 MakeHuman assets), so they look like the opponent's
and not like engine shapes. Steps:
  1. MPFB human, shape keys baked, hands removed, boxing gloves skinned to the hands
     (nexora_character.make_glove, first-person: narrower cuff, dark opening, a stripe).
  2. The arms are posed straight ahead, thumbs up, and that pose becomes the rest pose. The game
     knows this pose (every arm bone points along the same "ahead", "up" is the thumb side and
     the inside of the elbow), so it can turn each bone from its rest pose to any arm it draws.
  3. Only the arms are kept: shoulder, chest and the rest of the body are cut away a few
     centimetres from the shoulder joint. Weights are reduced to upperarm / lowerarm / hand.
  4. The skeleton is reduced to Root, upperarm, lowerarm, hand (per side) plus a marker bone
     fist_<side> at the centre of each glove, which the game measures. The arms are scaled so
     shoulder to wrist is reach_cm, the length the game's arm model uses, and moved so the
     midpoint between the shoulders is the origin.

Outputs, in the PlayerArms directory:
    PlayerArms.blend, Export/SK_PlayerArms.fbx, Textures/T_PlayerArms_Skin_D.png,
    Previews/*.png (first-person views posed with the game's own arm model), build_report.json
"""
import json
import math
import os
import shutil
import sys
import time

import bpy
from mathutils import Matrix, Vector

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "lib"))

import nexora_character as nc  # noqa: E402
import nexora_render as nr  # noqa: E402

AHEAD = Vector((0.0, -1.0, 0.0))  # MPFB characters face -Y
UP = Vector((0.0, 0.0, 1.0))
SIDES = ("l", "r")
BONES = ("upperarm", "lowerarm", "hand")


def frame(x, z):
    """Rotation whose X axis is x and whose Z axis is z made perpendicular to x."""
    x = x.normalized()
    z = (z - x * z.dot(x))
    z = z.normalized() if z.length > 1e-6 else (UP - x * UP.dot(x)).normalized()
    return Matrix((x, z.cross(x), z)).transposed()


def perp(v, axis):
    a = axis.normalized()
    return v - a * v.dot(a)


def materials(spec, body, texture_dir):
    look = spec["look"]
    os.makedirs(texture_dir, exist_ok=True)
    src = None
    for slot in body.material_slots:
        if slot.material and slot.material.use_nodes:
            for n in slot.material.node_tree.nodes:
                if n.type == 'TEX_IMAGE' and n.image:
                    src = bpy.path.abspath(n.image.filepath)
                    break
        if src:
            break
    if not src or not os.path.exists(src):
        raise RuntimeError(f"skin texture missing: {src}")
    skin_tex = os.path.join(texture_dir, f"T_{spec['id']}_Skin_D{os.path.splitext(src)[1].lower()}")
    shutil.copyfile(src, skin_tex)
    m, b = nc._principled("M_Skin", roughness=look["skin"]["roughness"], specular=0.4)
    nc._texture(m, b, skin_tex, tint=look["skin"]["tint"])
    b.inputs["Subsurface Weight"].default_value = 0.08
    b.inputs["Subsurface Radius"].default_value = (1.0, 0.35, 0.2)
    b.inputs["Subsurface Scale"].default_value = 0.01
    g = look["gloves"]
    mats = {
        "skin": m,
        "glove_l": nc._principled("M_GloveLeft", tuple(g["color"]), g["roughness"])[0],
        "glove_r": nc._principled("M_GloveRight", tuple(g["color"]), g["roughness"])[0],
        "cuff": nc._principled("M_GloveCuffs", tuple(g["cuff_color"]), g["roughness"])[0],
        "accent": nc._principled("M_GloveAccents", tuple(g["accent_color"]), g["roughness"])[0],
        "inner": nc._principled("M_GloveInner", tuple(g["inner_color"]), 0.85)[0],
    }
    for mat in mats.values():
        mat.surface_render_method = 'DITHERED'
    body.data.materials.clear()
    body.data.materials.append(m)
    return mats, skin_tex


def set_pose(rig, side, chain):
    """chain: [(bone, head position, rotation 3x3 in the rest pose's terms), ...] parent first.

    rotation is the frame the bone should have, as a turn of the rest frame (ahead, up)."""
    rest = frame(AHEAD, UP)
    for name, head, rot in chain:
        pb = rig.pose.bones[f"{name}_{side}"]
        bone = rig.data.bones[f"{name}_{side}"]
        d = rot @ rest.inverted()
        pb.matrix = Matrix.Translation(head) @ (d @ bone.matrix_local.to_3x3()).to_4x4()
        bpy.context.view_layer.update()


def pose_to_rest(rig):
    """Arms straight ahead, thumbs up; then make that the rest pose."""
    b = rig.data.bones
    for side in SIDES:
        s, e, w = (b[f"{n}_{side}"].head_local.copy() for n in BONES)
        mid = b[f"middle_01_{side}"].head_local
        thumb = b[f"index_01_{side}"].head_local - b[f"pinky_01_{side}"].head_local
        rest_frames = {
            "upperarm": frame(e - s, perp(w - e, e - s)),  # up = the inside of the elbow
            "lowerarm": frame(w - e, thumb),               # up = the thumb side
            "hand": frame(mid - w, thumb),
        }
        lu, lf = (e - s).length, (w - e).length
        heads = {"upperarm": s, "lowerarm": s + AHEAD * lu, "hand": s + AHEAD * (lu + lf)}
        target = frame(AHEAD, UP)
        _activate(rig, 'POSE')
        for name in BONES:
            pb = rig.pose.bones[f"{name}_{side}"]
            d = target @ rest_frames[name].inverted()
            pb.matrix = Matrix.Translation(heads[name]) @ (d @ b[f"{name}_{side}"].matrix_local.to_3x3()).to_4x4()
            bpy.context.view_layer.update()


def _activate(obj, mode='OBJECT'):
    nc._activate(obj)
    if mode != 'OBJECT':
        bpy.ops.object.mode_set(mode=mode)


def apply_armature(obj):
    _activate(obj)
    names = [m.name for m in obj.modifiers]
    for mod in list(obj.modifiers):
        if mod.type == 'ARMATURE':
            if names.index(mod.name) != 0:
                raise RuntimeError(f"{obj.name}: armature modifier is not first: {names}")
            bpy.ops.object.modifier_apply(modifier=mod.name)


def keep_arms(body, rig, cut):
    """New object with only the arms: faces whose vertices mostly follow an arm bone and lie
    further than `cut` ahead of the shoulder joint."""
    weights = nc.bone_weights(body)
    verts = nc.world_verts(body)
    shoulders = {s: rig.data.bones[f"upperarm_{s}"].head_local.copy() for s in SIDES}
    keep = []
    for i, co in enumerate(verts):
        ok = False
        for s in SIDES:
            arm = sum(weights[i].get(f"{n}_{s}", 0.0) for n in BONES)
            if arm >= 0.5 and (co - shoulders[s]).dot(AHEAD) > cut:
                ok = True
        keep.append(ok)
    arms = nc.duplicate_region(body, "Arms", keep)
    # Only the three arm bones per side, normalised.
    names = {vg.index: vg.name for vg in arms.vertex_groups}
    new = []
    for v in arms.data.vertices:
        acc = {}
        for g in v.groups:
            n = names[g.group]
            for s in SIDES:
                for bone in BONES:
                    if n == f"{bone}_{s}":
                        acc[n] = acc.get(n, 0.0) + g.weight
        total = sum(acc.values())
        if total <= 0:
            raise RuntimeError(f"vertex {v.index} kept without arm weights")
        new.append({k: w / total for k, w in acc.items()})
    for vg in list(arms.vertex_groups):
        arms.vertex_groups.remove(vg)
    groups = {f"{b}_{s}": arms.vertex_groups.new(name=f"{b}_{s}") for s in SIDES for b in BONES}
    for i, ws in enumerate(new):
        for n, w in ws.items():
            groups[n].add([i], w, 'REPLACE')
    return arms


def reduce_skeleton(rig, xform, glove_centres):
    """Root + three bones per side + glove markers; move and scale everything by xform."""
    _activate(rig, 'EDIT')
    eb = rig.data.edit_bones
    keep = {"Root"} | {f"{b}_{s}" for s in SIDES for b in BONES}
    for s in SIDES:
        up = eb[f"upperarm_{s}"]
        up.use_connect = False
        up.parent = eb["Root"]
    for bone in list(eb):
        if bone.name not in keep:
            eb.remove(bone)
    for s in SIDES:
        m = eb.new(f"fist_{s}")  # not "glove_": FBX names are shared with the Glove_<side> meshes
        m.head = glove_centres[s]
        m.tail = glove_centres[s] + AHEAD * 0.03
        m.roll = 0.0
        m.parent = eb[f"hand_{s}"]
        m.use_deform = True
    for bone in eb:
        roll = bone.roll
        bone.head = xform @ bone.head
        bone.tail = xform @ bone.tail
        bone.roll = roll
    bpy.ops.object.mode_set(mode='OBJECT')


# --------------------------------------------------------------------------- the game's arm model

def solve_elbow(s, t, lu, lf, pole):
    """Two-bone IK in the plane of s, t and the pole (as the game does)."""
    d_vec = t - s
    d = min(max(d_vec.length, abs(lu - lf) + 1e-4), lu + lf - 1e-4)
    axis = d_vec.normalized()
    t = s + axis * d
    a = (lu * lu - lf * lf + d * d) / (2 * d)
    h = math.sqrt(max(lu * lu - a * a, 0.0))
    side = perp(pole - s, axis)
    side = side.normalized() if side.length > 1e-6 else perp(-UP, axis).normalized()
    return s + axis * a + side * h, t


def game_chain(rig, side, shoulder, glove, pole, ahead, twist):
    """Bone positions and frames for one arm, as the game computes them (Blender axes)."""
    b = rig.data.bones
    s0, e0, w0 = (b[f"{n}_{side}"].head_local for n in BONES)
    lu, lf = (e0 - s0).length, (w0 - e0).length
    g_off = (b[f"fist_{side}"].head_local - w0).length
    wrist = glove - ahead.normalized() * g_off
    elbow, wrist = solve_elbow(shoulder, wrist, lu, lf, pole)
    u = (elbow - shoulder).normalized()
    f = (wrist - elbow).normalized()
    h = ahead.normalized()
    q_u = frame(u, perp(wrist - elbow, u) - perp(pole - shoulder, u) * 0.25)
    q_f = u.rotation_difference(f).to_matrix() @ q_u
    q_h = f.rotation_difference(h).to_matrix() @ q_f
    q_f = Matrix.Rotation(twist * 0.5, 3, f) @ q_f
    q_h = Matrix.Rotation(twist, 3, h) @ q_h
    return [("upperarm", shoulder, q_u), ("lowerarm", elbow, q_f), ("hand", wrist, q_h)]


def previews(rig, out_dir):
    """First-person views posed like the game: eye behind and above the shoulders."""
    os.makedirs(out_dir, exist_ok=True)
    nr.setup_studio(resolution=(1280, 720))
    eye = Vector((0.0, 0.22, 0.33))
    left = Vector((1.0, 0.0, 0.0))

    def cam(x, y, z):  # game camera space (cm: X ahead, Y right, Z up) -> Blender (m)
        return eye + (AHEAD * x - left * y + UP * z) / 100.0

    poses = {
        # name: per side (glove target, elbow pole, ahead direction, extension 0..1)
        "fp_rest": lambda sg: (cam(46, sg * 22, -30), cam(6, sg * 32, -50), None, 0.0),
        "fp_guard": lambda sg: (cam(50, sg * 14, -19), cam(10, sg * 32, -50), None, 0.0),
        "fp_punch": lambda sg: (cam(82, sg * 5, -9) if sg > 0 else cam(50, sg * 14, -19),
                                cam(42, sg * 32, -50) if sg > 0 else cam(10, sg * 32, -50),
                                AHEAD if sg > 0 else None, 1.0 if sg > 0 else 0.0),
        "fp_arms_up": lambda sg: (cam(48, sg * 24, 22), cam(30, sg * 34, -20), None, 0.6),
    }
    shots = []
    for name, fn in poses.items():
        for side in SIDES:
            sg = -1.0 if side == "l" else 1.0
            glove, pole, ahead, ext = fn(sg)
            shoulder = cam(22, sg * 18, -33)
            if ahead is None:
                ahead = glove - pole
            twist = -sg * ext * math.radians(75)  # pronation: the thumb turns in (Blender is right-handed)
            set_pose(rig, side, game_chain(rig, side, shoulder, glove, pole, ahead, twist))
        path = os.path.join(out_dir, f"{name}.png")
        nr.shot(path, eye, eye + AHEAD, lens=19.6)
        shots.append(path)
    for pb in rig.pose.bones:
        pb.matrix_basis = Matrix.Identity(4)
    bpy.context.view_layer.update()
    # The model itself, from the side and front.
    nr.shot(os.path.join(out_dir, "model_side.png"), Vector((1.3, -0.35, 0.25)), Vector((0.0, -0.35, 0.0)), 50.0)
    nr.shot(os.path.join(out_dir, "model_front.png"), Vector((0.25, -1.7, 0.35)), Vector((0.0, -0.35, 0.0)), 50.0)
    shots += [os.path.join(out_dir, "model_side.png"), os.path.join(out_dir, "model_front.png")]
    return shots


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    if not argv:
        raise SystemExit("usage: build_player_arms.py -- <PlayerArms dir> [--no-previews]")
    char_dir = os.path.abspath(argv[0])
    with_previews = "--no-previews" not in argv
    spec = nc.load_spec(os.path.join(char_dir, "character.json"))
    cid = spec["id"]
    started = time.time()

    bpy.ops.wm.read_factory_settings(use_empty=True)
    nc.enable_mpfb()
    rig, body, parts = nc.create_human(spec)
    for obj in parts.values():
        bpy.data.objects.remove(obj, do_unlink=True)
    if any(abs(rig.matrix_world[i][j] - (1.0 if i == j else 0.0)) > 1e-6 for i in range(4) for j in range(4)):
        raise RuntimeError("expected the rig at the origin, unscaled")
    nc.bake_body(body)
    hands_removed = nc.remove_hands(body, rig)
    mats, skin_tex = materials(spec, body, os.path.join(char_dir, "Textures"))
    gloves = [nc.make_glove(rig, side, mats, first_person=True) for side in SIDES]

    # 2. Straight ahead, thumbs up, as the rest pose.
    pose_to_rest(rig)
    for obj in [body, *gloves]:
        apply_armature(obj)
    _activate(rig, 'POSE')
    bpy.ops.pose.armature_apply(selected=False)
    bpy.ops.object.mode_set(mode='OBJECT')

    # 3. Only the arms.
    b = rig.data.bones
    arms = keep_arms(body, rig, spec.get("shoulder_cut_cm", 7.0) / 100.0)
    arms.data.materials.append(mats["skin"])
    bpy.data.objects.remove(body, do_unlink=True)

    # 4. Skeleton, scale, origin.
    shoulders = [b[f"upperarm_{s}"].head_local.copy() for s in SIDES]
    lengths = {s: ((b[f"lowerarm_{s}"].head_local - b[f"upperarm_{s}"].head_local).length,
                   (b[f"hand_{s}"].head_local - b[f"lowerarm_{s}"].head_local).length) for s in SIDES}
    natural = sum(lu + lf for lu, lf in lengths.values()) / 2.0
    k = spec["reach_cm"] / 100.0 / natural
    xform = Matrix.Scale(k, 4) @ Matrix.Translation(-(shoulders[0] + shoulders[1]) * 0.5)
    # The gloves keep their own size (glove_scale) however much the arms are scaled to reach.
    g = spec.get("glove_scale", 1.0) / k
    for glove, side in zip(gloves, SIDES):
        wrist = b[f"hand_{side}"].head_local
        glove.data.transform(Matrix.Translation(wrist) @ Matrix.Scale(g, 4) @ Matrix.Translation(-wrist))
        glove.data.update()
    # Glove centre: the middle of the fist (make_glove's fist body), ahead of the wrist.
    centres = {s: b[f"hand_{s}"].head_local + AHEAD * 0.115 * g for s in SIDES}
    for obj in [arms, *gloves]:
        obj.data.transform(obj.matrix_world.inverted() @ xform @ obj.matrix_world)
        obj.data.update()
        mod = obj.modifiers.new("Armature", 'ARMATURE')
        mod.object = rig
    reduce_skeleton(rig, xform, centres)
    rig.name = "Armature"  # Unreal drops a root node named "Armature", keeping "Root" as the root bone
    rig.data.name = f"{cid}_Skeleton"
    meshes = [arms, *gloves]

    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(char_dir, f"{cid}.blend"))
    fbx = os.path.join(char_dir, "Export", f"SK_{cid}.fbx")
    nc.export_fbx(fbx, rig, meshes)

    b = rig.data.bones
    cm = lambda v: round(v * 100.0, 2)  # noqa: E731
    report = {
        "id": cid,
        "scale": round(k, 4),
        "bones": [bone.name for bone in b],
        "upperarm_cm": cm((b["lowerarm_l"].head_local - b["upperarm_l"].head_local).length),
        "lowerarm_cm": cm((b["hand_l"].head_local - b["lowerarm_l"].head_local).length),
        "wrist_to_glove_centre_cm": cm((b["fist_l"].head_local - b["hand_l"].head_local).length),
        "shoulder_width_cm": cm((b["upperarm_l"].head_local - b["upperarm_r"].head_local).length),
        "removed_vertices": {"hands": hands_removed},
        "meshes": nc.mesh_stats(meshes),
        "total_tris": sum(s["tris"] for s in nc.mesh_stats(meshes).values()),
        "textures": [os.path.basename(skin_tex)],
        "fbx": os.path.relpath(fbx, char_dir),
    }
    if with_previews:
        report["previews"] = [os.path.relpath(p, char_dir) for p in previews(rig, os.path.join(char_dir, "Previews"))]
    report["seconds"] = round(time.time() - started, 1)
    with open(os.path.join(char_dir, "build_report.json"), "w", encoding="utf-8") as f:
        json.dump(report, f, indent=2)
    print("NEXORA_CHARACTER_BUILD result=PASS", json.dumps({x: report[x] for x in ("id", "upperarm_cm", "lowerarm_cm", "total_tris", "seconds")}))


try:
    main()
except Exception:
    import traceback
    traceback.print_exc()
    print("NEXORA_CHARACTER_BUILD result=FAIL")
    sys.exit(1)
