"""Import the Blender-built boxers into Unreal (runs in the editor's Python).

    powershell -ExecutionPolicy Bypass -File Scripts\\import_characters.ps1

For every BlenderAssets/Characters/<id>/ with an Export/SK_<id>.fbx:
  * textures            -> /Game/Nexora/Characters/<id>/Textures
  * skeletal mesh       -> /Game/Nexora/Characters/<id>/SK_<id> (+ skeleton, no physics asset)
  * one material instance per mesh slot, parameters from character.json
  * animation clips     -> /Game/Nexora/Characters/<id>/Anims, with the sync markers from
                           Export/anim_manifest.json (StrikeStart / StrikeEnd)
A folder whose character.json has "kind": "player_arms" (PlayerArms) is the player's
first-person arms: mesh, skeleton and material instances only (the game poses the bones).
NEXORA_IMPORT_ONLY=<id>[,<id>...] limits the import to those folders.
Master materials are (re)built in /Game/Nexora/Materials. Re-running replaces everything,
so Unreal content is reproducible from the repository.
"""
import json
import os

import unreal

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
CHAR_ROOT = os.path.join(REPO, "BlenderAssets", "Characters")
DEST_ROOT = "/Game/Nexora/Characters"
MAT_DIR = "/Game/Nexora/Materials"

log = unreal.log
mel = unreal.MaterialEditingLibrary
eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def set_props(obj, **props):
    for key, value in props.items():
        try:
            obj.set_editor_property(key, value)
        except Exception as exc:  # report and continue: property names differ between versions
            unreal.log_warning(f"[nexora] {type(obj).__name__}.{key}: {exc}")


# --------------------------------------------------------------------------- master materials

def new_material(name):
    path = f"{MAT_DIR}/{name}"
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    return tools.create_asset(name, MAT_DIR, unreal.Material, unreal.MaterialFactoryNew())


def expr(mat, cls, x, y, **props):
    node = mel.create_material_expression(mat, cls, x, y)
    set_props(node, **props)
    return node


def texture_param(mat, name, x, y, default_path, sampler=None):
    node = expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, x, y, parameter_name=name,
                texture=unreal.load_asset(default_path))
    if sampler is not None:
        set_props(node, sampler_type=sampler)
    return node


def enable_skeletal_usage(mat):
    """Characters are skinned and have a MouthOpen morph target: compile these materials for
    skeletal meshes and morph targets up front (a packaged game cannot add a usage at runtime and
    would show the default material; the editor recompiles them on every launch)."""
    set_props(mat, used_with_skeletal_mesh=True, used_with_morph_targets=True)


def has_character_usage(mat):
    return bool(mat.get_editor_property("used_with_skeletal_mesh")) and bool(mat.get_editor_property("used_with_morph_targets"))


def build_masters():
    white = "/Engine/EngineResources/WhiteSquareTexture"
    flat = "/Engine/EngineMaterials/FlatNormal"
    MP = unreal.MaterialProperty

    # Skin: base colour map x tint, cheap subsurface for a soft skin response.
    m = new_material("M_NexoraSkin")
    enable_skeletal_usage(m)
    set_props(m, shading_model=unreal.MaterialShadingModel.MSM_SUBSURFACE)
    tex = texture_param(m, "BaseColorMap", -900, -200, white)
    tint = expr(m, unreal.MaterialExpressionVectorParameter, -900, 50, parameter_name="Tint",
                default_value=unreal.LinearColor(1, 1, 1, 1))
    mul = expr(m, unreal.MaterialExpressionMultiply, -500, -100)
    mel.connect_material_expressions(tex, "RGB", mul, "A")
    mel.connect_material_expressions(tint, "", mul, "B")
    mel.connect_material_property(mul, "", MP.MP_BASE_COLOR)
    for pname, default, prop, y in (("Roughness", 0.55, MP.MP_ROUGHNESS, 200), ("Specular", 0.4, MP.MP_SPECULAR, 300),
                                    ("SubsurfaceOpacity", 0.35, MP.MP_OPACITY, 400)):
        mel.connect_material_property(expr(m, unreal.MaterialExpressionScalarParameter, -500, y,
                                           parameter_name=pname, default_value=default), "", prop)
    sss = expr(m, unreal.MaterialExpressionVectorParameter, -500, 520, parameter_name="SubsurfaceColor",
               default_value=unreal.LinearColor(0.55, 0.12, 0.06, 1))
    mel.connect_material_property(sss, "", MP.MP_SUBSURFACE_COLOR)
    emissive = expr(m, unreal.MaterialExpressionVectorParameter, -500, 650, parameter_name="Emissive",
                    default_value=unreal.LinearColor(0, 0, 0, 1))
    mel.connect_material_property(emissive, "", MP.MP_EMISSIVE_COLOR)
    mel.recompile_material(m)
    eal.save_loaded_asset(m)

    # Cards (hair, eyebrows, eyelashes): alpha-tested, two-sided, tinted.
    m = new_material("M_NexoraCard")
    enable_skeletal_usage(m)
    set_props(m, blend_mode=unreal.BlendMode.BLEND_MASKED, two_sided=True, opacity_mask_clip_value=0.35)
    tex = texture_param(m, "BaseColorMap", -900, -200, white)
    tint = expr(m, unreal.MaterialExpressionVectorParameter, -900, 50, parameter_name="Tint",
                default_value=unreal.LinearColor(1, 1, 1, 1))
    mul = expr(m, unreal.MaterialExpressionMultiply, -500, -100)
    mel.connect_material_expressions(tex, "RGB", mul, "A")
    mel.connect_material_expressions(tint, "", mul, "B")
    mel.connect_material_property(mul, "", MP.MP_BASE_COLOR)
    mel.connect_material_property(tex, "A", MP.MP_OPACITY_MASK)
    normal = texture_param(m, "NormalMap", -900, 300, flat, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    mel.connect_material_property(normal, "RGB", MP.MP_NORMAL)
    for pname, default, prop, y in (("Roughness", 0.75, MP.MP_ROUGHNESS, 550), ("Specular", 0.25, MP.MP_SPECULAR, 650)):
        mel.connect_material_property(expr(m, unreal.MaterialExpressionScalarParameter, -500, y,
                                           parameter_name=pname, default_value=default), "", prop)
    mel.recompile_material(m)
    eal.save_loaded_asset(m)

    # Textured parts (eyes, teeth, tongue). Alpha-tested: the eyes' cornea shell and the gaps in
    # the teeth atlas are transparent in MakeHuman's textures.
    m = new_material("M_NexoraTextured")
    enable_skeletal_usage(m)
    set_props(m, blend_mode=unreal.BlendMode.BLEND_MASKED, opacity_mask_clip_value=0.35)
    tex = texture_param(m, "BaseColorMap", -900, -200, white)
    tint = expr(m, unreal.MaterialExpressionVectorParameter, -900, 50, parameter_name="Tint",
                default_value=unreal.LinearColor(1, 1, 1, 1))
    mul = expr(m, unreal.MaterialExpressionMultiply, -500, -100)
    mel.connect_material_expressions(tex, "RGB", mul, "A")
    mel.connect_material_expressions(tint, "", mul, "B")
    mel.connect_material_property(mul, "", MP.MP_BASE_COLOR)
    mel.connect_material_property(tex, "A", MP.MP_OPACITY_MASK)
    for pname, default, prop, y in (("Roughness", 0.4, MP.MP_ROUGHNESS, 200), ("Specular", 0.5, MP.MP_SPECULAR, 300)):
        mel.connect_material_property(expr(m, unreal.MaterialExpressionScalarParameter, -500, y,
                                           parameter_name=pname, default_value=default), "", prop)
    mel.recompile_material(m)
    eal.save_loaded_asset(m)
    # The kit (gloves, shorts, boots) uses the level's surface material: skinned too.
    surface = unreal.load_asset(f"{MAT_DIR}/M_NexoraSurface")
    if surface is None:
        raise RuntimeError("M_NexoraSurface missing: run Scripts/generate_level.ps1 first")
    if not has_character_usage(surface):
        enable_skeletal_usage(surface)
        mel.recompile_material(surface)
        eal.save_loaded_asset(surface)
    log("[nexora] master materials built: M_NexoraSkin, M_NexoraCard, M_NexoraTextured (+ skeletal and morph target usage on M_NexoraSurface)")


# --------------------------------------------------------------------------- imports

def import_textures(char_dir, dest):
    out = {}
    tex_dir = os.path.join(char_dir, "Textures")
    tasks = []
    for fname in sorted(os.listdir(tex_dir)):
        if not fname.lower().endswith((".png", ".jpg")):
            continue
        task = unreal.AssetImportTask()
        set_props(task, filename=os.path.join(tex_dir, fname), destination_path=f"{dest}/Textures",
                  automated=True, replace_existing=True, save=False)
        tasks.append(task)
    tools.import_asset_tasks(tasks)
    for fname in sorted(os.listdir(tex_dir)):
        stem = os.path.splitext(fname)[0]
        path = f"{dest}/Textures/{stem}"
        tex = unreal.load_asset(path)
        if tex is None:
            raise RuntimeError(f"texture import failed: {fname}")
        if stem.endswith("_N"):
            set_props(tex, srgb=False, compression_settings=unreal.TextureCompressionSettings.TC_NORMALMAP)
        else:
            set_props(tex, srgb=True)
        eal.save_loaded_asset(tex)
        out[stem.split("_", 2)[2]] = tex  # "T_<id>_Skin_D" -> "Skin_D"
    log(f"[nexora] imported {len(out)} textures into {dest}/Textures")
    return out


def interchange_import(filename, dest, skeleton=None, animations_only=False):
    p = unreal.InterchangeGenericAssetsPipeline()
    set_props(p, use_source_name_for_asset=True)
    common = p.get_editor_property("common_meshes_properties")
    set_props(common, force_all_mesh_as_type=unreal.InterchangeForceMeshType.IFMT_SKELETAL_MESH,
              recompute_normals=False, recompute_tangents=True)
    skel = p.get_editor_property("common_skeletal_meshes_and_animations_properties")
    set_props(skel, import_only_animations=animations_only)
    if skeleton is not None:
        set_props(skel, skeleton=skeleton)
    mesh = p.get_editor_property("mesh_pipeline")
    set_props(mesh, import_static_meshes=False, import_skeletal_meshes=not animations_only,
              create_physics_asset=False, import_morph_targets=True)  # MouthOpen (lip movement)
    anim = p.get_editor_property("animation_pipeline")
    set_props(anim, import_animations=animations_only)
    mat = p.get_editor_property("material_pipeline")
    set_props(mat, import_materials=False)
    params = unreal.ImportAssetParameters()
    set_props(params, is_automated=True, replace_existing=True)
    params.override_pipelines.append(unreal.SoftObjectPath(p.get_path_name()))
    source = unreal.InterchangeManager.create_source_data(filename)
    manager = unreal.InterchangeManager.get_interchange_manager_scripted()
    result = manager.import_asset(dest, source, params)
    objects = result[1] if isinstance(result, tuple) else result
    return [o for o in (objects or []) if o is not None]


def material_instance(name, dest, parent, scalars=None, vectors=None, textures=None):
    path = f"{dest}/{name}"
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    mi = tools.create_asset(name, dest, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, parent)
    for k, v in (scalars or {}).items():
        mel.set_material_instance_scalar_parameter_value(mi, k, float(v))
    for k, v in (vectors or {}).items():
        mel.set_material_instance_vector_parameter_value(mi, k, unreal.LinearColor(v[0], v[1], v[2], 1.0))
    for k, v in (textures or {}).items():
        mel.set_material_instance_texture_parameter_value(mi, k, v)
    eal.save_loaded_asset(mi)
    return mi


def build_instances(spec, dest, textures):
    look = spec["look"]
    skin = unreal.load_asset(f"{MAT_DIR}/M_NexoraSkin")
    card = unreal.load_asset(f"{MAT_DIR}/M_NexoraCard")
    textured = unreal.load_asset(f"{MAT_DIR}/M_NexoraTextured")
    surface = unreal.load_asset(f"{MAT_DIR}/M_NexoraSurface")
    mdir = f"{dest}/Materials"
    cid = spec["id"]
    inst = {}
    sk = look["skin"]
    inst["M_Skin"] = material_instance(f"MI_{cid}_Skin", mdir, skin,
                                       {"Roughness": sk["roughness"], "SubsurfaceOpacity": sk.get("subsurface_opacity", 0.8)},
                                       {"Tint": sk["tint"], "SubsurfaceColor": sk.get("subsurface_color", [0.3, 0.07, 0.035])},
                                       {"BaseColorMap": textures["Skin_D"]})
    inst["M_Hair"] = material_instance(f"MI_{cid}_Hair", mdir, card, {"Roughness": look["hair"]["roughness"]},
                                       {"Tint": look["hair"]["color"]},
                                       {"BaseColorMap": textures["Hair_D"], **({"NormalMap": textures["Hair_N"]} if "Hair_N" in textures else {})})
    inst["M_Eyebrows"] = material_instance(f"MI_{cid}_Eyebrows", mdir, card, {}, {"Tint": look["eyebrows"]["color"]},
                                           {"BaseColorMap": textures["Eyebrows_D"]})
    inst["M_Eyelashes"] = material_instance(f"MI_{cid}_Eyelashes", mdir, card, {}, {"Tint": look["eyebrows"]["color"]},
                                            {"BaseColorMap": textures["Eyelashes_D"]})
    inst["M_Eyes"] = material_instance(f"MI_{cid}_Eyes", mdir, textured, {"Roughness": 0.08, "Specular": 0.6}, {},
                                       {"BaseColorMap": textures["Eyes_D"]})
    inst["M_Teeth"] = material_instance(f"MI_{cid}_Teeth", mdir, textured, {"Roughness": 0.3}, {}, {"BaseColorMap": textures["Teeth_D"]})
    inst["M_Tongue"] = material_instance(f"MI_{cid}_Tongue", mdir, textured, {"Roughness": 0.45}, {}, {"BaseColorMap": textures["Tongue_D"]})
    g, s, b = look["gloves"], look["shorts"], look["shoes"]
    kit = {
        "M_GloveLeft": (g["color"], g["roughness"]), "M_GloveRight": (g["color"], g["roughness"]),
        "M_GloveCuffs": (g["cuff_color"], g["roughness"]), "M_Shorts": (s["color"], s["roughness"]),
        "M_ShortsTrim": (s["trim_color"], s["roughness"]), "M_Boots": (b["color"], b["roughness"]),
        "M_BootSoles": (b["sole_color"], 0.8), "M_BootAccents": (b["accent_color"], b["roughness"]),
        # Inside the mouth, seen when the jaw opens while he talks (MouthOpen morph target).
        "M_MouthInterior": ([0.045, 0.012, 0.012], 0.55),
    }
    for slot, (color, rough) in kit.items():
        inst[slot] = material_instance(f"MI_{cid}_{slot[2:]}", mdir, surface, {"Roughness": rough, "Metallic": 0.0},
                                       {"BaseColor": color})
    return inst


def add_sync_markers(seq, markers):
    if not markers:
        return
    lib = unreal.AnimationLibrary
    track = "Combat"
    if track not in [str(n) for n in lib.get_animation_notify_track_names(seq)]:
        lib.add_animation_notify_track(seq, track, unreal.LinearColor(1.0, 0.5, 0.1, 1.0))
    for name, seconds in markers.items():
        lib.add_animation_sync_marker(seq, name, float(seconds), track)


def import_character(char_dir):
    with open(os.path.join(char_dir, "character.json"), encoding="utf-8") as f:
        spec = json.load(f)
    cid = spec["id"]
    dest = f"{DEST_ROOT}/{cid}"
    export = os.path.join(char_dir, "Export")
    textures = import_textures(char_dir, dest)

    objs = interchange_import(os.path.join(export, f"SK_{cid}.fbx"), dest)
    meshes = [o for o in objs if isinstance(o, unreal.SkeletalMesh)]
    if not meshes:
        raise RuntimeError(f"no skeletal mesh imported for {cid}: {[o.get_name() for o in objs]}")
    mesh = meshes[0]
    skeleton = mesh.get_editor_property("skeleton")
    if skeleton is None:
        raise RuntimeError(f"{cid}: imported mesh has no skeleton")
    morphs = [m.get_name() for m in (mesh.get_editor_property("morph_targets") or [])]
    log(f"[nexora] {cid}: morph targets {morphs}")
    if "MouthOpen" not in morphs:
        raise RuntimeError(f"{cid}: the MouthOpen morph target was not imported")
    # Interchange creates the skeleton but does not save it: without this the mesh and every
    # clip reference a package that does not exist on disk in the next session.
    eal.save_loaded_asset(skeleton)
    bounds = mesh.get_bounds()
    log(f"[nexora] {cid}: mesh {mesh.get_path_name()} skeleton {skeleton.get_path_name()} "
        f"bounds origin {bounds.origin} extent {bounds.box_extent}")

    inst = build_instances(spec, dest, textures)
    # unreal.Array hands out copies of struct elements: edit a Python list and write it back.
    materials = list(mesh.get_editor_property("materials"))
    missing = []
    for i, sm in enumerate(materials):
        slot = str(sm.get_editor_property("material_slot_name"))
        if slot in inst:
            sm.set_editor_property("material_interface", inst[slot])
            materials[i] = sm
        else:
            missing.append(slot)
    if missing:
        raise RuntimeError(f"unmatched material slots {missing}")
    mesh.set_editor_property("materials", materials)
    eal.save_loaded_asset(mesh)
    # Verify what was actually stored.
    stored = {str(sm.get_editor_property("material_slot_name")): sm.get_editor_property("material_interface")
              for sm in mesh.get_editor_property("materials")}
    wrong = [slot for slot, mat in stored.items() if mat is None or mat != inst.get(slot)]
    if wrong:
        raise RuntimeError(f"material slots not stored: {wrong}")
    log(f"[nexora] {cid}: assigned and verified {len(stored)} material slots")
    no_usage = sorted({m.get_base_material().get_name() for m in stored.values() if not has_character_usage(m.get_base_material())})
    if no_usage:
        raise RuntimeError(f"{cid}: materials without skeletal mesh and morph target usage: {no_usage}")

    with open(os.path.join(export, "anim_manifest.json"), encoding="utf-8") as f:
        manifest = json.load(f)
    imported = 0
    for clip in manifest["clips"]:
        objs = interchange_import(os.path.join(export, clip["file"]), f"{dest}/Anims", skeleton=skeleton, animations_only=True)
        seqs = [o for o in objs if isinstance(o, unreal.AnimSequence)]
        if not seqs:
            raise RuntimeError(f"animation import failed: {clip['file']} -> {[o.get_name() for o in objs]}")
        seq = seqs[0]
        add_sync_markers(seq, clip["markers"])
        eal.save_loaded_asset(seq)
        length = seq.get_play_length()
        log(f"[nexora] {cid}: anim {seq.get_name()} {length:.3f}s (expected {clip['seconds']}) markers {list(clip['markers'])}")
        if abs(length - clip["seconds"]) > 0.05:
            raise RuntimeError(f"{seq.get_name()} length {length} != {clip['seconds']}")
        imported += 1
    # Save everything the import touched, then prove the packages are on disk.
    eal.save_directory(dest, only_if_is_dirty=False, recursive=True)
    content_dir = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir())
    expected = [skeleton, mesh] + [unreal.load_asset(f"{dest}/Anims/A_{cid}_{c['name']}") for c in manifest["clips"]]
    missing_files = []
    for asset in expected:
        package = asset.get_outermost().get_name()  # /Game/Nexora/...
        path = os.path.join(content_dir, package[len("/Game/"):] + ".uasset")
        if not os.path.isfile(path):
            missing_files.append(package)
    if missing_files:
        raise RuntimeError(f"{cid}: packages not saved to disk: {missing_files}")
    log(f"[nexora] {cid}: {len(expected)} packages verified on disk (skeleton, mesh, clips)")
    return {"id": cid, "mesh": mesh.get_path_name(), "anims": imported, "height_cm": round(bounds.box_extent.z * 2.0, 1)}


def import_player_arms(char_dir, spec):
    """The player's first-person arms (BlenderAssets/Characters/build_player_arms.py)."""
    cid = spec["id"]
    dest = f"{DEST_ROOT}/{cid}"
    textures = import_textures(char_dir, dest)
    objs = interchange_import(os.path.join(char_dir, "Export", f"SK_{cid}.fbx"), dest)
    meshes = [o for o in objs if isinstance(o, unreal.SkeletalMesh)]
    if not meshes:
        raise RuntimeError(f"no skeletal mesh imported for {cid}: {[o.get_name() for o in objs]}")
    mesh = meshes[0]
    skeleton = mesh.get_editor_property("skeleton")
    if skeleton is None:
        raise RuntimeError(f"{cid}: imported mesh has no skeleton")
    eal.save_loaded_asset(skeleton)
    look = spec["look"]
    skin = unreal.load_asset(f"{MAT_DIR}/M_NexoraSkin")
    surface = unreal.load_asset(f"{MAT_DIR}/M_NexoraSurface")
    mdir = f"{dest}/Materials"
    sk, g = look["skin"], look["gloves"]
    inst = {
        "M_Skin": material_instance(f"MI_{cid}_Skin", mdir, skin,
                                    {"Roughness": sk["roughness"], "SubsurfaceOpacity": sk.get("subsurface_opacity", 0.8)},
                                    {"Tint": sk["tint"], "SubsurfaceColor": sk.get("subsurface_color", [0.3, 0.07, 0.035])},
                                    {"BaseColorMap": textures["Skin_D"]}),
    }
    for slot, (color, rough) in {"M_GloveLeft": (g["color"], g["roughness"]), "M_GloveRight": (g["color"], g["roughness"]),
                                 "M_GloveCuffs": (g["cuff_color"], g["roughness"]), "M_GloveAccents": (g["accent_color"], g["roughness"]),
                                 "M_GloveInner": (g["inner_color"], 0.85)}.items():
        inst[slot] = material_instance(f"MI_{cid}_{slot[2:]}", mdir, surface, {"Roughness": rough, "Metallic": 0.0}, {"BaseColor": color})
    materials = list(mesh.get_editor_property("materials"))
    missing = []
    for i, sm in enumerate(materials):
        slot = str(sm.get_editor_property("material_slot_name"))
        if slot in inst:
            sm.set_editor_property("material_interface", inst[slot])
            materials[i] = sm
        else:
            missing.append(slot)
    if missing:
        raise RuntimeError(f"{cid}: unmatched material slots {missing}")
    mesh.set_editor_property("materials", materials)
    eal.save_loaded_asset(mesh)
    stored = {str(sm.get_editor_property("material_slot_name")): sm.get_editor_property("material_interface")
              for sm in mesh.get_editor_property("materials")}
    wrong = [slot for slot, mat in stored.items() if mat is None or mat != inst.get(slot)]
    if wrong:
        raise RuntimeError(f"{cid}: material slots not stored: {wrong}")
    eal.save_directory(dest, only_if_is_dirty=False, recursive=True)
    content_dir = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir())
    for asset in (skeleton, mesh):
        package = asset.get_outermost().get_name()
        if not os.path.isfile(os.path.join(content_dir, package[len("/Game/"):] + ".uasset")):
            raise RuntimeError(f"{cid}: package not saved to disk: {package}")
    bounds = mesh.get_bounds()
    log(f"[nexora] {cid}: mesh {mesh.get_path_name()} slots {sorted(stored)} bounds origin {bounds.origin} extent {bounds.box_extent}")
    return {"id": cid, "mesh": mesh.get_path_name(), "slots": len(stored)}


def main():
    results = []
    only = {x.strip() for x in os.environ.get("NEXORA_IMPORT_ONLY", "").split(",") if x.strip()}
    masters = [f"{MAT_DIR}/{n}" for n in ("M_NexoraSkin", "M_NexoraCard", "M_NexoraTextured")]
    if only and all(eal.does_asset_exist(m) for m in masters):
        log("[nexora] partial import: keeping the existing master materials")
    else:
        build_masters()
    for name in sorted(os.listdir(CHAR_ROOT)):
        char_dir = os.path.join(CHAR_ROOT, name)
        if only and name not in only:
            continue
        if os.path.isfile(os.path.join(char_dir, "Export", f"SK_{name}.fbx")):
            with open(os.path.join(char_dir, "character.json"), encoding="utf-8") as f:
                kind = json.load(f).get("kind", "boxer")
            if kind == "player_arms":
                with open(os.path.join(char_dir, "character.json"), encoding="utf-8") as f:
                    results.append(import_player_arms(char_dir, json.load(f)))
            else:
                results.append(import_character(char_dir))
    if not results:
        raise RuntimeError("no characters to import (build them with BlenderAssets\\build_characters.ps1)")
    log(f"NEXORA_CHARACTER_IMPORT result=PASS {json.dumps(results)}")


try:
    main()
except Exception as exc:
    unreal.log_error(f"NEXORA_CHARACTER_IMPORT result=FAIL error={exc}")
    raise
