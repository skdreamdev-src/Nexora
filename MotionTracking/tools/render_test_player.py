"""Renders a "test player" for the webcam tracker, with ground truth (run by render_test_player.ps1).

    blender --background --python render_test_player.py -- <character dir> <output dir>

A virtual 640x480 webcam films the MakeHuman character (CC0 assets) doing a scripted routine:
arms down, each arm out / up / forward, both arms, guard, punches, leans. Frames go to
<out>/frames/####.jpg, and <out>/truth.json holds for every frame the world positions of both
shoulders, elbows and wrists, the head and the neck in player axes (x = the player's right,
y = up, z = towards the camera; metres), plus the times of the punches, guards and leans.
The tracker never sees the truth file: tests compare what it measured from the pictures.
"""
import json
import os
import sys

import bpy
from mathutils import Vector

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "BlenderAssets", "Characters", "lib"))
import boxing_clips  # noqa: E402
import nexora_anim as na  # noqa: E402
import nexora_render as nr  # noqa: E402

argv = sys.argv[sys.argv.index("--") + 1:]
char_dir, out_dir = os.path.abspath(argv[0]), os.path.abspath(argv[1])
cid = json.load(open(os.path.join(char_dir, "character.json"), encoding="utf-8"))["id"]
bpy.ops.wm.open_mainfile(filepath=os.path.join(char_dir, f"{cid}.blend"))
arm = bpy.data.objects["Armature"]
meshes = [o for o in bpy.data.objects if o.type == 'MESH' and o.parent == arm]
height = max((o.matrix_world @ v.co).z for o in meshes for v in o.data.vertices)
rig = na.ControlRig(arm)
lib = boxing_clips.Library(height, rig.ankle_rest["l"].z)

# --- poses: fighter space, x = the player's LEFT, y = towards the camera, z = up (metres)
HANDS = {
    "down": (0.27, 0.06, 0.96), "out": (0.71, 0.03, 1.44), "up": (0.26, 0.08, 1.98), "fwd": (0.17, 0.56, 1.44),
    "low": (0.20, 0.42, 1.10), "cross": (-0.10, 0.28, 1.30), "guard": (0.10, 0.22, 1.50), "bent": (0.50, 0.15, 1.75),
    "punch": (0.06, 0.60, 1.50),
}


def fist(side, name):
    x, y, z = HANDS[name]
    s = 1.0 if side == "l" else -1.0
    if name == "down":
        fwd, back, pole = (0, 0.2, -1), (s, 0, 0), (s * 0.40, -0.30, 1.2)
    elif name in ("out",):
        fwd, back, pole = (s, 0.1, 0), (0, 0, 1), (s * 0.45, -0.35, 1.1)
    elif name in ("up", "bent"):
        fwd, back, pole = (0, 0.1, 1), (0, -1, 0), (s * 0.75, -0.10, 1.4)
    elif name == "guard":
        fwd, back, pole = (-s * 0.1, 0.25, 0.96), (s * 0.2, 1, 0), (s * 0.34, 0.12, 0.95)
    else:
        fwd, back, pole = (0, 1, 0), (0, 0, 1), (s * 0.40, 0.10, 0.95)
    return lib.fist((s * x, y, z), fwd, back, pole)


def pose(l, r, lean=0.0):
    off = (lean * lib.s, 0.0, -0.02 * lib.s)
    p = na.Pose(pelvis_offset=(off[0] * 0.45, 0, off[2]), pelvis=(0, lean * 18, 0), chest=(0, lean * 28, 0),
                foot_l=lib.foot(0.14, 0.0, -8), foot_r=lib.foot(-0.14, 0.0, 8))
    p.left, p.right = fist("l", l), fist("r", r)
    if lean:
        for f in (p.left, p.right):
            f.pos = (f.pos[0] + lean * 0.75, f.pos[1], f.pos[2] - abs(lean) * 0.06)
            f.pole = (f.pole[0] + lean * 0.6, f.pole[1], f.pole[2])
    return p


keys, marks = [], {"punches": [], "guards": [], "leans": []}


def add(t, l, r, lean=0.0):
    keys.append((t, pose(l, r, lean)))


add(0.0, "down", "down"); add(0.8, "down", "down")
for t, n in ((1.4, "out"), (2.0, "up"), (2.6, "fwd"), (3.2, "down")):
    add(t, "down", n)
for t, n in ((3.8, "out"), (4.4, "up"), (5.0, "fwd"), (5.6, "down")):
    add(t, n, "down")
add(6.2, "out", "out"); add(6.8, "up", "up"); add(7.4, "bent", "bent"); add(8.0, "low", "low"); add(8.6, "cross", "cross")
add(9.2, "guard", "guard"); add(10.4, "guard", "guard")
marks["guards"].append([9.2, 10.4])
t = 10.7
for side in "lrlrlr":
    add(t, "guard", "guard")
    add(t + 0.14, "punch" if side == "l" else "guard", "punch" if side == "r" else "guard")
    add(t + 0.20, "punch" if side == "l" else "guard", "punch" if side == "r" else "guard")
    add(t + 0.42, "guard", "guard")
    marks["punches"].append([round(t + 0.14, 3), side])
    t += 0.75
add(t + 0.2, "guard", "guard")
t += 0.6
for lean, side in ((0.34, "l"), (-0.34, "r")):
    add(t, "guard", "guard"); add(t + 0.3, "guard", "guard", lean); add(t + 0.6, "guard", "guard", lean); add(t + 0.95, "guard", "guard")
    marks["leans"].append([round(t + 0.3, 3), side])
    t += 1.5
add(t, "guard", "guard"); add(t + 0.6, "down", "down"); add(t + 1.0, "down", "down")
last = rig.bake_clip(na.Clip("TestPlayer", keys))

# --- the webcam
cam = nr.setup_studio(resolution=(640, 480))
scene = bpy.context.scene
scene.eevee.taa_render_samples = 8
bg = bpy.data.worlds["NexoraStudio"].node_tree.nodes["Background"]
bg.inputs[0].default_value = (0.42, 0.40, 0.37, 1.0)
bg.inputs[1].default_value = 0.8
cam.location = (0.0, -2.05, 1.45)
cam.data.sensor_width, cam.data.lens = 36.0, 30.0  # about 62 degrees wide, a typical webcam
cam.rotation_euler = (Vector((0, 0, 1.32)) - cam.location).to_track_quat('-Z', 'Y').to_euler()
scene.render.image_settings.file_format = 'JPEG'
scene.render.image_settings.quality = 92
os.makedirs(os.path.join(out_dir, "frames"), exist_ok=True)

NAMES = {"shoulder": "upperarm", "elbow": "lowerarm", "wrist": "hand"}
truth = {"fps": na.FPS, "size": [640, 480], "marks": marks, "frames": []}
for f in range(0, last + 1):
    scene.frame_set(f)
    dg = bpy.context.evaluated_depsgraph_get()
    ev = arm.evaluated_get(dg)
    row = {}
    for key, bone in NAMES.items():
        for side in "lr":
            p = ev.matrix_world @ ev.pose.bones[f"{bone}_{side}"].head
            row[f"{key}_{side}"] = [round(-p.x, 4), round(p.z, 4), round(-p.y, 4)]
    p = ev.matrix_world @ ev.pose.bones["head"].head
    row["head"] = [round(-p.x, 4), round(p.z, 4), round(-p.y, 4)]
    truth["frames"].append(row)
    scene.render.filepath = os.path.join(out_dir, "frames", f"{f:04d}.jpg")
    bpy.ops.render.render(write_still=True)
    if f % 60 == 0:
        print(f"TESTPLAYER frame {f}/{last}", flush=True)
json.dump(truth, open(os.path.join(out_dir, "truth.json"), "w", encoding="utf-8"))
print(f"TESTPLAYER done {last + 1} frames")
