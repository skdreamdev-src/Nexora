"""Build a boxer's animation clips from the scripted clip library.

    blender --background --python build_animations.py -- <character dir> [--no-previews]

Needs <id>.blend from build_character.py. Outputs, in the character directory:
    Export/Anims/A_<id>_<Clip>.fbx   one skeleton-only FBX per clip (30 fps)
    Export/anim_manifest.json        clip lengths, loop flags and sync markers for Unreal
    Previews/anim_contact_sheet.png  key frames of every clip, for review
"""
import json
import os
import sys
import time

import bpy

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "lib"))

import boxing_clips  # noqa: E402
import nexora_anim as na  # noqa: E402
import nexora_character as nc  # noqa: E402
import nexora_render as nr  # noqa: E402


def contact_sheet(rig, armature, clips, out_path, height):
    """Render review frames of every clip and tile them into one image."""
    import numpy as np
    scene = bpy.context.scene
    nr.setup_studio(resolution=(300, 400))
    scene.eevee.taa_render_samples = 16
    tiles = []
    tmp_dir = os.path.join(os.path.dirname(out_path), "_frames")
    os.makedirs(tmp_dir, exist_ok=True)
    s = height / 1.785
    views = {"front": ((0.55 * s, -2.7 * s, 1.45 * s), (0.0, -0.35 * s, 1.15 * s)),
             "side": ((-2.9 * s, -0.45 * s, 1.30 * s), (0.0, -0.40 * s, 1.15 * s))}
    for clip in clips:
        rig.bake_clip(clip)
        for t in boxing_clips.REVIEW_TIMES.get(clip.name, [0.0]):
            scene.frame_set(round(t * na.FPS))
            for view, (loc, target) in views.items():
                path = os.path.join(tmp_dir, f"{clip.name}_{t:.2f}_{view}.png")
                nr.shot(path, loc, target, 35.0)
                tiles.append((f"{clip.name} {t:.2f}s {view}", path))
    images = []
    for _, path in tiles:
        img = bpy.data.images.load(path)
        w, h = img.size
        px = np.empty(w * h * 4, dtype=np.float32)
        img.pixels.foreach_get(px)
        images.append(px.reshape(h, w, 4))
        bpy.data.images.remove(img)
    cols = 8
    rows = (len(images) + cols - 1) // cols
    h, w = images[0].shape[:2]
    sheet = np.zeros((rows * h, cols * w, 4), dtype=np.float32)
    sheet[..., 3] = 1.0
    for i, im in enumerate(images):
        r, c = divmod(i, cols)
        # Blender image rows start at the bottom.
        sheet[(rows - 1 - r) * h:(rows - r) * h, c * w:(c + 1) * w] = im
    out = bpy.data.images.new("ContactSheet", cols * w, rows * h, alpha=True)
    out.pixels.foreach_set(sheet.ravel())
    out.filepath_raw = out_path
    out.file_format = 'PNG'
    out.save()
    for _, path in tiles:
        os.remove(path)
    os.rmdir(tmp_dir)
    return [name for name, _ in tiles]


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    char_dir = os.path.abspath(argv[0])
    previews = "--no-previews" not in argv
    spec = nc.load_spec(os.path.join(char_dir, "character.json"))
    cid = spec["id"]
    started = time.time()
    bpy.ops.wm.open_mainfile(filepath=os.path.join(char_dir, f"{cid}.blend"))
    armature = bpy.data.objects["Armature"]
    meshes = [o for o in bpy.data.objects if o.type == 'MESH' and o.parent == armature]
    height = max((o.matrix_world @ v.co).z for o in meshes for v in o.data.vertices)

    rig = na.ControlRig(armature)
    lib = boxing_clips.Library(height, rig.ankle_rest["l"].z)
    clips = lib.all()

    anim_dir = os.path.join(char_dir, "Export", "Anims")
    os.makedirs(anim_dir, exist_ok=True)
    manifest = {"character": cid, "fps": na.FPS, "clips": []}
    for clip in clips:
        last = rig.bake_clip(clip)
        path = os.path.join(anim_dir, f"A_{cid}_{clip.name}.fbx")
        nc.export_fbx(path, armature, [], with_animation=True)
        manifest["clips"].append({
            "name": clip.name,
            "file": os.path.relpath(path, os.path.join(char_dir, "Export")).replace("\\", "/"),
            "frames": last,
            "seconds": round(last / na.FPS, 4),
            "loop": clip.loop,
            "markers": {k: round(v, 4) for k, v in clip.markers.items()},
        })
    with open(os.path.join(char_dir, "Export", "anim_manifest.json"), "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2)

    if previews:
        contact_sheet(rig, armature, clips, os.path.join(char_dir, "Previews", "anim_contact_sheet.png"), height)
    rig.bake_clip(lib.idle())
    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(char_dir, f"{cid}_Animation.blend"))
    print("NEXORA_ANIMATION_BUILD result=PASS", json.dumps({"id": cid, "clips": len(clips), "seconds": round(time.time() - started, 1)}))


try:
    main()
except Exception:
    import traceback
    traceback.print_exc()
    print("NEXORA_ANIMATION_BUILD result=FAIL")
    sys.exit(1)
