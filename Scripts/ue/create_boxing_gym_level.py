"""Generate the Nexora boxing gym level and its surface material.

Runs inside the Unreal Editor's Python (PythonScriptPlugin). Use the wrapper:

    powershell -ExecutionPolicy Bypass -File Scripts\\generate_level.ps1

Re-running regenerates the map from the C++ actors (ring, gym, opponent), so the
level is reproducible from source. The material is only created if missing.
"""
import unreal

MAP_PATH = "/Game/Nexora/Maps/L_BoxingGym"
MATERIAL_DIR = "/Game/Nexora/Materials"
MATERIAL_NAME = "M_NexoraSurface"

# Player and opponent stand this far either side of the ring centre (cm).
FIGHTER_OFFSET = 55.0
PLAYER_START_HEIGHT = 92.0  # player start capsule centre above the canvas

log = unreal.log


def ensure_surface_material():
    path = f"{MATERIAL_DIR}/{MATERIAL_NAME}"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        log(f"[nexora] material exists: {path}")
        return
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    mat = tools.create_asset(MATERIAL_NAME, MATERIAL_DIR, unreal.Material, unreal.MaterialFactoryNew())
    mel = unreal.MaterialEditingLibrary

    def vector_param(name, default, x, y, prop):
        node = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, x, y)
        node.set_editor_property("parameter_name", name)
        node.set_editor_property("default_value", default)
        mel.connect_material_property(node, "", prop)

    def scalar_param(name, default, x, y, prop):
        node = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, x, y)
        node.set_editor_property("parameter_name", name)
        node.set_editor_property("default_value", default)
        mel.connect_material_property(node, "", prop)

    vector_param("BaseColor", unreal.LinearColor(0.5, 0.5, 0.5, 1.0), -600, -200, unreal.MaterialProperty.MP_BASE_COLOR)
    scalar_param("Metallic", 0.0, -600, 0, unreal.MaterialProperty.MP_METALLIC)
    scalar_param("Roughness", 0.6, -600, 120, unreal.MaterialProperty.MP_ROUGHNESS)
    vector_param("Emissive", unreal.LinearColor(0.0, 0.0, 0.0, 1.0), -600, 260, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    log(f"[nexora] created material {path}")


def spawn(actor_class, location, yaw=0.0, label=None, folder=None):
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    actor = eas.spawn_actor_from_class(actor_class, location, unreal.Rotator(roll=0.0, pitch=0.0, yaw=yaw))
    if actor is None:
        raise RuntimeError(f"failed to spawn {actor_class}")
    if label:
        actor.set_actor_label(label)
    if folder:
        actor.set_folder_path(folder)
    return actor


def build_level():
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    if unreal.EditorAssetLibrary.does_asset_exist(MAP_PATH):
        # Rebuild in place (new_level refuses to overwrite an existing map).
        if not les.load_level(MAP_PATH):
            raise RuntimeError(f"load_level failed for {MAP_PATH}")
        old = [a for a in eas.get_all_level_actors() if not isinstance(a, unreal.WorldSettings)]
        eas.destroy_actors(old)
        log(f"[nexora] cleared {len(old)} actors from existing {MAP_PATH}")
    elif not les.new_level(MAP_PATH, False):
        raise RuntimeError(f"new_level failed for {MAP_PATH}")

    spawn(unreal.NexoraGymRoom, unreal.Vector(0, 0, 0), label="GymRoom", folder="Environment")
    ring = spawn(unreal.NexoraBoxingRing, unreal.Vector(0, 0, 0), label="BoxingRing", folder="Environment")
    canvas = ring.get_canvas_height()

    spawn(unreal.PlayerStart, unreal.Vector(-FIGHTER_OFFSET, 0, canvas + PLAYER_START_HEIGHT), yaw=0.0,
          label="PlayerStart", folder="Gameplay")
    spawn(unreal.NexoraOpponentBoxer, unreal.Vector(FIGHTER_OFFSET, 0, canvas), yaw=180.0,
          label="Opponent", folder="Gameplay")

    ppv = spawn(unreal.PostProcessVolume, unreal.Vector(0, 0, 300), label="PostProcess", folder="Environment")
    ppv.set_editor_property("unbound", True)
    settings = ppv.get_editor_property("settings")
    settings.set_editor_property("override_vignette_intensity", True)
    settings.set_editor_property("vignette_intensity", 0.45)
    settings.set_editor_property("override_bloom_intensity", True)
    settings.set_editor_property("bloom_intensity", 0.6)
    # Expose for the fighters under the ring light (~650 lux -> EV100 ~9). Without a
    # range, the dark ceiling and the space under the ring make auto exposure overexpose.
    settings.set_editor_property("override_auto_exposure_min_brightness", True)
    settings.set_editor_property("auto_exposure_min_brightness", 8.0)
    settings.set_editor_property("override_auto_exposure_max_brightness", True)
    settings.set_editor_property("auto_exposure_max_brightness", 10.0)
    ppv.set_editor_property("settings", settings)

    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    world.get_world_settings().set_editor_property("default_game_mode", unreal.NexoraBoxingGameMode.static_class())

    if not les.save_current_level():
        raise RuntimeError("save_current_level failed")
    log(f"[nexora] saved {MAP_PATH} (canvas height {canvas:.1f} cm)")


def main():
    ensure_surface_material()
    build_level()
    log("NEXORA_LEVEL_GENERATION result=PASS")


try:
    main()
except Exception as exc:  # report clearly in the log; the wrapper checks for PASS
    unreal.log_error(f"NEXORA_LEVEL_GENERATION result=FAIL error={exc}")
    raise
