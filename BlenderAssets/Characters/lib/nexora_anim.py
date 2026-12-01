"""Scripted boxing animation for MPFB game_engine rigs.

A temporary control rig drives the skeleton while clips are keyed:
  * arms and legs: two-bone IK to wrist/ankle targets with pole targets (pole angles are
    computed from the rest pose, so the rest pose is reproduced exactly);
  * fists and feet: world-space orientation targets (Copy Rotation);
  * pelvis, spine, neck and head: world-space rotation deltas converted into each bone's
    rest frame and keyed directly.

Poses are written in *fighter space*: x = the boxer's left, y = forward (towards the
player), z = up, metres, origin on the floor under the boxer. The character faces -Y in
Blender, so fighter (x, y, z) is world (x, -y, z).

The FBX exporter samples the evaluated pose every frame, so the control rig never leaves
Blender: only the skeleton's animation is exported.
"""
from __future__ import annotations

import math
from dataclasses import dataclass, field

import bpy
from mathutils import Euler, Matrix, Quaternion, Vector

FPS = 30


def W(v):
    """Fighter-space vector -> world vector."""
    return Vector((v[0], -v[1], v[2]))


def fighter_rotation(pitch=0.0, roll=0.0, yaw=0.0):
    """World rotation from fighter-space angles in degrees.

    pitch > 0 leans forward (towards the player), roll > 0 leans to the boxer's left,
    yaw > 0 turns towards the boxer's left.
    """
    rx = Matrix.Rotation(math.radians(pitch), 3, 'X')
    ry = Matrix.Rotation(math.radians(roll), 3, 'Y')
    rz = Matrix.Rotation(math.radians(yaw), 3, 'Z')
    return rz @ ry @ rx


def _signed_angle(a, b, normal):
    ang = a.angle(b)
    return -ang if a.cross(b).dot(normal) < 0 else ang


@dataclass
class Fist:
    pos: tuple            # wrist, fighter space
    fwd: tuple            # knuckle direction, fighter space
    back: tuple           # back-of-hand direction, fighter space
    pole: tuple           # elbow hint, fighter space


@dataclass
class Foot:
    pos: tuple            # ankle, fighter space
    yaw: float = 0.0      # degrees, > 0 turns the toes towards the boxer's left
    pole: tuple = None    # knee hint; default in front of the knee


@dataclass
class Pose:
    pelvis_offset: tuple = (0.0, 0.0, 0.0)          # fighter space, metres
    pelvis: tuple = (0.0, 0.0, 0.0)                 # pitch, roll, yaw (deg)
    chest: tuple = (0.0, 0.0, 0.0)                  # spread over spine_01..03, relative to pelvis
    head: tuple = (0.0, 0.0, 0.0)                   # spread over neck_01 + head, relative to chest
    shoulder_l: tuple = (0.0, 0.0, 0.0)             # clavicle rotation (deg, fighter axes)
    shoulder_r: tuple = (0.0, 0.0, 0.0)
    left: Fist = None
    right: Fist = None
    foot_l: Foot = None
    foot_r: Foot = None

    def copy(self, **changes):
        data = {k: getattr(self, k) for k in self.__dataclass_fields__}
        data.update(changes)
        return Pose(**data)


class ControlRig:
    ARM = {"l": ("upperarm_l", "lowerarm_l", "hand_l"), "r": ("upperarm_r", "lowerarm_r", "hand_r")}
    LEG = {"l": ("thigh_l", "calf_l", "foot_l"), "r": ("thigh_r", "calf_r", "foot_r")}

    def __init__(self, armature):
        self.arm = armature
        self.mw = armature.matrix_world.copy()
        self.rest = {b.name: (self.mw @ b.matrix_local) for b in armature.data.bones}
        for pb in armature.pose.bones:
            pb.rotation_mode = 'QUATERNION'
        self.empties = {}
        self._pole_rest = {}
        self.pole_solve_error = {}
        self.glove_offset = {}
        self.ankle_rest = {}
        for side in ("l", "r"):
            self._setup_arm(side)
            self._setup_leg(side)
        self._solve_pole_angles()

    # ------------------------------------------------------------------ setup
    def _empty(self, name):
        obj = bpy.data.objects.get(name)
        if obj is None:
            obj = bpy.data.objects.new(name, None)
            obj.empty_display_size = 0.05
            bpy.context.scene.collection.objects.link(obj)
        obj.rotation_mode = 'QUATERNION'
        self.empties[name] = obj
        return obj

    def _head(self, bone):
        return self.rest[bone].translation.copy()

    def _tail(self, bone):
        b = self.arm.data.bones[bone]
        return self.mw @ b.tail_local

    def _pole_angle(self, base, ik, pole_loc):
        base_head, base_tail = self._head(base), self._tail(base)
        ik_tail = self._tail(ik)
        x_axis = self.rest[base].to_3x3() @ Vector((1, 0, 0))
        pole_normal = (ik_tail - base_head).cross(pole_loc - base_head)
        projected = pole_normal.cross(base_tail - base_head)
        return _signed_angle(x_axis, projected, base_tail - base_head)

    def glove_frame_rest(self, side):
        """Rest-pose glove frame (same construction as the glove mesh)."""
        p = self._head
        wrist, mid = p(f"hand_{side}"), p(f"middle_01_{side}")
        index, pinky = p(f"index_01_{side}"), p(f"pinky_01_{side}")
        x = (mid - wrist).normalized()
        across = index - pinky
        across = (across - x * across.dot(x)).normalized()
        back = x.cross(across).normalized()
        if back.dot(Vector((math.copysign(1.0, wrist.x), 0, 0))) < 0:
            back = -back
        y = back.cross(x).normalized()
        return Matrix((x, y, back)).transposed()

    def _setup_arm(self, side):
        upper, lower, hand = self.ARM[side]
        target = self._empty(f"CTRL_hand_{side}")
        pole = self._empty(f"CTRL_elbow_{side}")
        shoulder, elbow, wrist = self._head(upper), self._head(lower), self._head(hand)
        bend = (elbow - (shoulder + wrist) * 0.5)
        if bend.length < 1e-4:
            bend = Vector((0, 0.2, -0.2))
        pole_rest = elbow + bend.normalized() * 0.4
        ik = self.arm.pose.bones[lower].constraints.new('IK')
        ik.target, ik.pole_target = target, pole
        ik.chain_count, ik.use_tail = 2, True
        ik.pole_angle = self._pole_angle(upper, lower, pole_rest)
        self._pole_rest[pole.name] = pole_rest
        rot = self.arm.pose.bones[hand].constraints.new('COPY_ROTATION')
        rot.target = target
        rot.owner_space = rot.target_space = 'WORLD'
        # hand rotation = glove frame @ K^-1, K = glove frame relative to the hand bone
        self.glove_offset[side] = self.rest[hand].to_3x3().inverted() @ self.glove_frame_rest(side)

    def _setup_leg(self, side):
        thigh, calf, foot = self.LEG[side]
        target = self._empty(f"CTRL_foot_{side}")
        pole = self._empty(f"CTRL_knee_{side}")
        knee = self._head(calf)
        pole_rest = knee + Vector((0, -0.5, 0))
        ik = self.arm.pose.bones[calf].constraints.new('IK')
        ik.target, ik.pole_target = target, pole
        ik.chain_count, ik.use_tail = 2, True
        ik.pole_angle = self._pole_angle(thigh, calf, pole_rest)
        self._pole_rest[pole.name] = pole_rest
        rot = self.arm.pose.bones[foot].constraints.new('COPY_ROTATION')
        rot.target = target
        rot.owner_space = rot.target_space = 'WORLD'
        self.ankle_rest[side] = self._head(foot)

    def _solve_pole_angles(self):
        """Pick each IK pole angle numerically so the rest pose is reproduced exactly.

        With targets at the rest wrist/ankle and poles at their rest locations, the chain's
        root bone must keep its rest orientation; the angle with the smallest rotation error
        wins. (The closed-form formula is unreliable for MakeHuman's almost straight A-pose arms.)
        """
        chains = [(self.ARM[s][0], self.ARM[s][1], f"CTRL_hand_{s}", f"CTRL_elbow_{s}") for s in ("l", "r")]
        chains += [(self.LEG[s][0], self.LEG[s][1], f"CTRL_foot_{s}", f"CTRL_knee_{s}") for s in ("l", "r")]
        for root, lower, target, pole in chains:
            self.empties[target].location = self._tail(lower)
            self.empties[pole].location = self._pole_rest[pole]
        layer = bpy.context.view_layer
        for root, lower, target, pole in chains:
            ik = [c for c in self.arm.pose.bones[lower].constraints if c.type == 'IK'][0]
            rest_q = self.rest[root].to_quaternion()
            best = (1e9, 0.0)
            for coarse in (True, False):
                centre = best[1]
                candidates = [math.radians(a) for a in range(-180, 180, 5)] if coarse else                     [centre + math.radians(a * 0.25) for a in range(-20, 21)]
                for angle in candidates:
                    ik.pole_angle = angle
                    layer.update()
                    q = (self.mw @ self.arm.pose.bones[root].matrix).to_quaternion()
                    err = q.rotation_difference(rest_q).angle
                    err = min(err, 2 * math.pi - err)
                    if err < best[0]:
                        best = (err, angle)
            ik.pole_angle = best[1]
            self.pole_solve_error[root] = math.degrees(best[0])
        layer.update()

    # ------------------------------------------------------------------ posing
    def _set_bone_delta(self, name, delta3):
        """Key a pose bone so that its world rotation = (parent delta) @ delta @ rest."""
        r = self.rest[name].to_3x3()
        q = (r.inverted() @ delta3 @ r).to_quaternion()
        pb = self.arm.pose.bones[name]
        q.make_compatible(pb.rotation_quaternion)
        pb.rotation_quaternion = q

    def apply(self, pose):
        pb = self.arm.pose.bones
        # Pelvis: world offset and rotation (parent "Root" stays at rest).
        r = self.rest["pelvis"].to_3x3()
        pb["pelvis"].location = r.inverted() @ W(pose.pelvis_offset)
        self._set_bone_delta("pelvis", fighter_rotation(*pose.pelvis))
        for name in ("spine_01", "spine_02", "spine_03"):
            self._set_bone_delta(name, fighter_rotation(*[a / 3.0 for a in pose.chest]))
        for name in ("neck_01", "head"):
            self._set_bone_delta(name, fighter_rotation(*[a / 2.0 for a in pose.head]))
        self._set_bone_delta("clavicle_l", fighter_rotation(*pose.shoulder_l))
        self._set_bone_delta("clavicle_r", fighter_rotation(*pose.shoulder_r))
        for side, fist in (("l", pose.left), ("r", pose.right)):
            if fist is None:
                continue
            t = self.empties[f"CTRL_hand_{side}"]
            t.location = W(fist.pos)
            x = W(fist.fwd).normalized()
            z = W(fist.back)
            z = (z - x * z.dot(x)).normalized()
            y = z.cross(x)
            glove = Matrix((x, y, z)).transposed()
            q = (glove @ self.glove_offset[side].inverted()).to_quaternion()
            q.make_compatible(t.rotation_quaternion)
            t.rotation_quaternion = q
            self.empties[f"CTRL_elbow_{side}"].location = W(fist.pole)
        for side, foot in (("l", pose.foot_l), ("r", pose.foot_r)):
            if foot is None:
                continue
            t = self.empties[f"CTRL_foot_{side}"]
            t.location = W(foot.pos)
            q = (Matrix.Rotation(math.radians(foot.yaw), 3, 'Z') @ self.rest[f"foot_{side}"].to_3x3()).to_quaternion()
            q.make_compatible(t.rotation_quaternion)
            t.rotation_quaternion = q
            knee = foot.pole if foot.pole is not None else (foot.pos[0] * 1.3, foot.pos[1] + 0.6, 0.55)
            self.empties[f"CTRL_knee_{side}"].location = W(knee)

    def key(self, frame):
        for obj in self.empties.values():
            obj.keyframe_insert("location", frame=frame)
            obj.keyframe_insert("rotation_quaternion", frame=frame)
        for name in ("pelvis", "spine_01", "spine_02", "spine_03", "neck_01", "head", "clavicle_l", "clavicle_r"):
            pb = self.arm.pose.bones[name]
            pb.keyframe_insert("rotation_quaternion", frame=frame)
        self.arm.pose.bones["pelvis"].keyframe_insert("location", frame=frame)

    def clear(self):
        for obj in [self.arm, *self.empties.values()]:
            obj.animation_data_clear()
        for pb in self.arm.pose.bones:
            pb.location = (0, 0, 0)
            pb.rotation_quaternion = (1, 0, 0, 0)
            pb.scale = (1, 1, 1)
        for obj in self.empties.values():
            obj.rotation_quaternion = (1, 0, 0, 0)

    def bake_clip(self, clip):
        """Key a clip from frame 0; returns the last frame."""
        self.clear()
        last = 0
        for t, pose in clip.keys:
            frame = round(t * FPS)
            self.apply(pose)
            self.key(frame)
            last = max(last, frame)
        scene = bpy.context.scene
        scene.frame_start, scene.frame_end = 0, last
        scene.render.fps = FPS
        return last


@dataclass
class Clip:
    name: str
    keys: list                      # [(seconds, Pose)]
    loop: bool = False
    markers: dict = field(default_factory=dict)   # name -> seconds (Unreal sync markers)

    @property
    def length(self):
        return max(t for t, _ in self.keys)
