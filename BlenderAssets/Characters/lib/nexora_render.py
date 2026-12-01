"""Preview renders for visual checks of characters and animations (Eevee, studio lighting)."""
from __future__ import annotations

import os

import bpy
from mathutils import Vector


def setup_studio(resolution=(900, 1200)):
    scene = bpy.context.scene
    scene.render.engine = 'BLENDER_EEVEE'
    scene.render.resolution_x, scene.render.resolution_y = resolution
    scene.render.film_transparent = False
    scene.view_settings.view_transform = 'AgX'
    world = bpy.data.worlds.get("NexoraStudio") or bpy.data.worlds.new("NexoraStudio")
    scene.world = world
    world.use_nodes = True
    bg = world.node_tree.nodes["Background"]
    bg.inputs[0].default_value = (0.20, 0.21, 0.23, 1.0)
    bg.inputs[1].default_value = 0.5

    def light(name, loc, energy, size, color=(1.0, 1.0, 1.0)):
        data = bpy.data.lights.get(name) or bpy.data.lights.new(name, 'AREA')
        data.energy = energy
        data.size = size
        data.color = color
        obj = bpy.data.objects.get(name) or bpy.data.objects.new(name, data)
        if obj.name not in scene.collection.objects:
            scene.collection.objects.link(obj)
        obj.location = loc
        obj.rotation_euler = (Vector((0.0, 0.0, 1.1)) - Vector(loc)).to_track_quat('-Z', 'Y').to_euler()

    light("Key", (2.2, -2.6, 2.8), 400, 2.0, (1.0, 0.96, 0.9))
    light("Fill", (-2.6, -1.8, 1.8), 140, 2.5, (0.9, 0.95, 1.0))
    light("Rim", (0.6, 2.8, 2.6), 300, 1.5)
    cam_data = bpy.data.cameras.get("PreviewCam") or bpy.data.cameras.new("PreviewCam")
    cam = bpy.data.objects.get("PreviewCam") or bpy.data.objects.new("PreviewCam", cam_data)
    if cam.name not in scene.collection.objects:
        scene.collection.objects.link(cam)
    scene.camera = cam
    return cam


def shot(path, location, target, lens=50.0):
    scene = bpy.context.scene
    cam = scene.camera
    cam.location = location
    cam.data.lens = lens
    cam.rotation_euler = (Vector(target) - Vector(location)).to_track_quat('-Z', 'Y').to_euler()
    scene.render.filepath = path
    bpy.ops.render.render(write_still=True)


def character_sheet(out_dir, height, prefix=""):
    """Front, three-quarter, back and face renders of a character standing at the origin."""
    os.makedirs(out_dir, exist_ok=True)
    setup_studio()
    mid = height * 0.52
    shots = [
        (f"{prefix}front.png", (0.0, -5.4, mid), (0.0, 0.0, mid), 50.0),
        (f"{prefix}three_quarter.png", (3.4, -4.2, mid + 0.2), (0.0, 0.0, mid), 50.0),
        (f"{prefix}back.png", (0.0, 5.4, mid), (0.0, 0.0, mid), 50.0),
        (f"{prefix}face.png", (0.5, -1.05, height * 0.93), (0.0, 0.0, height * 0.925), 85.0),
    ]
    for name, loc, target, lens in shots:
        shot(os.path.join(out_dir, name), loc, target, lens)
    return [os.path.join(out_dir, s[0]) for s in shots]
