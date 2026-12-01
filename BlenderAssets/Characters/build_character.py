"""Build one Nexora boxer: Blender source file, FBX for Unreal, textures and preview renders.

    blender --background --python build_character.py -- <character dir> [--no-previews]

Run through BlenderAssets\\build_characters.ps1, which sets up the Nexora Blender profile
(MPFB + CC0 MakeHuman assets; see setup_blender_tools.ps1).

Outputs, in the character directory:
    <id>.blend                 source scene (character in rest pose)
    Export/SK_<id>.fbx         skeletal mesh for Unreal (game_engine skeleton, cm)
    Textures/T_<id>_*.png      textures referenced by the Unreal materials
    Previews/*.png             renders for review
    build_report.json          mesh statistics and landmarks
"""
import json
import os
import sys
import time

import bpy

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "lib"))

import nexora_character as nc  # noqa: E402
import nexora_render as nr  # noqa: E402


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    if not argv:
        raise SystemExit("usage: build_character.py -- <character dir> [--no-previews]")
    char_dir = os.path.abspath(argv[0])
    previews = "--no-previews" not in argv
    spec = nc.load_spec(os.path.join(char_dir, "character.json"))
    cid = spec["id"]
    started = time.time()

    bpy.ops.wm.read_factory_settings(use_empty=True)
    nc.enable_mpfb()
    rig, body, parts = nc.create_human(spec)
    nc.bake_body(body)

    hands_removed = nc.remove_hands(body, rig)
    mats, textures = nc.build_materials(spec, rig, body, parts, os.path.join(char_dir, "Textures"))
    gloves = [nc.make_glove(rig, side, mats) for side in ("l", "r")]
    shorts, shorts_hidden = nc.make_shorts(body, rig, mats)
    boots, boots_hidden = nc.make_boots(body, rig, mats)

    mouth = nc.add_mouth_shape(body, parts, mats)
    nc.finalise_names(spec, rig, body, parts)
    meshes = [body, *parts.values(), *gloves, shorts, boots]
    lm = nc.Landmarks(rig)
    height = max((o.matrix_world @ v.co).z for o in meshes for v in o.data.vertices)

    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(char_dir, f"{cid}.blend"))
    fbx = os.path.join(char_dir, "Export", f"SK_{cid}.fbx")
    nc.export_fbx(fbx, rig, meshes)

    report = {
        "id": cid,
        "height_m": round(height, 3),
        "hip_z": round(lm.hip_z, 3),
        "knee_z": round(lm.knee_z, 3),
        "head_z": round(lm.p("head").z, 3),
        "bones": len(rig.data.bones),
        "removed_vertices": {"hands": hands_removed, "under_shorts": shorts_hidden, "under_boots": boots_hidden},
        "meshes": nc.mesh_stats(meshes),
        "total_tris": sum(s["tris"] for s in nc.mesh_stats(meshes).values()),
        "textures": sorted(os.path.basename(t) for t in textures.values()),
        "fbx": os.path.relpath(fbx, char_dir),
        "mouth_shape": mouth,
    }
    if previews:
        report["previews"] = [os.path.relpath(p, char_dir) for p in nr.character_sheet(os.path.join(char_dir, "Previews"), height, "rest_")]
        if mouth:
            # The mouth shape at full strength, for review (the game uses up to 85 %).
            for obj in meshes:
                if obj.data.shape_keys and "MouthOpen" in obj.data.shape_keys.key_blocks:
                    obj.data.shape_keys.key_blocks["MouthOpen"].value = 1.0
            face = os.path.join(char_dir, "Previews", "mouth_open.png")
            nr.shot(face, (0.35, -0.75, height * 0.925), (0.0, 0.0, height * 0.915), 85.0)
            report["previews"].append(os.path.relpath(face, char_dir))
            for obj in meshes:
                if obj.data.shape_keys and "MouthOpen" in obj.data.shape_keys.key_blocks:
                    obj.data.shape_keys.key_blocks["MouthOpen"].value = 0.0
    report["seconds"] = round(time.time() - started, 1)
    with open(os.path.join(char_dir, "build_report.json"), "w", encoding="utf-8") as f:
        json.dump(report, f, indent=2)
    print("NEXORA_CHARACTER_BUILD result=PASS", json.dumps({k: report[k] for k in ("id", "height_m", "total_tris", "seconds")}))


try:
    main()
except Exception:
    import traceback
    traceback.print_exc()
    print("NEXORA_CHARACTER_BUILD result=FAIL")
    sys.exit(1)
