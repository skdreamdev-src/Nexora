"""Import Nexora audio into Unreal (runs in the editor's Python).

    powershell -ExecutionPolicy Bypass -File Scripts\\import_audio.ps1

* Voice: AudioAssets/Voice/<persona>/<line>.wav -> /Game/Nexora/Audio/Voice/<persona>/VO_<persona>_<line>,
  and the take manifest (durations, mouth envelopes) -> UnrealProject/Data/Personas/<persona>.voice.json.
* Mix (Phase I): sound classes, the settings mix and the dialogue duck in /Game/Nexora/Audio/Mix.
* Effects, ambience, interface and music (Phase I): AudioAssets/Build/<Kind>/*.wav (made by
  AudioAssets/build_audio.py from the licensed Sources) -> /Game/Nexora/Audio/<Kind>.

Re-running replaces everything, so the Unreal audio is reproducible from the repository.
"""
import json
import os
import shutil

import unreal

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
AUDIO_ROOT = os.path.join(REPO, "AudioAssets")
PERSONA_DATA = os.path.join(REPO, "UnrealProject", "Data", "Personas")
DEST = "/Game/Nexora/Audio"
MIX = f"{DEST}/Mix"

log = unreal.log
eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()

# Sound classes: name -> parent (None = root). Volumes are driven at runtime by SCM_Settings.
CLASSES = {
    "SC_Master": None,
    "SC_Music": "SC_Master",
    "SC_Ambience": "SC_Master",
    "SC_Dialogue": "SC_Master",
    "SC_Effects": "SC_Master",
    "SC_UI": "SC_Master",
}
# Folder under AudioAssets -> (destination folder, sound class, looping, streaming)
KINDS = {
    "Sfx": ("Sfx", "SC_Effects", False),
    "Ui": ("Ui", "SC_UI", False),
    "Ambience": ("Ambience", "SC_Ambience", True),
    "Music": ("Music", "SC_Music", True),
}


def set_props(obj, **props):
    for key, value in props.items():
        try:
            obj.set_editor_property(key, value)
        except Exception as exc:
            unreal.log_warning(f"[nexora] {type(obj).__name__}.{key}: {exc}")


def import_wav(filename, dest, name):
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", filename)
    task.set_editor_property("destination_path", dest)
    task.set_editor_property("destination_name", name)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", False)
    tools.import_asset_tasks([task])
    asset = eal.load_asset(f"{dest}/{name}")
    if not isinstance(asset, unreal.SoundWave):
        raise RuntimeError(f"import failed: {filename}")
    return asset


# --------------------------------------------------------------------------- mix

def build_mix():
    """Sound classes under SC_Master, SCM_Settings (player volumes) and SCM_DialogueDuck."""
    classes = {}
    for name in CLASSES:
        path = f"{MIX}/{name}"
        sc = eal.load_asset(path) if eal.does_asset_exist(path) else tools.create_asset(name, MIX, unreal.SoundClass, unreal.SoundClassFactory())
        classes[name] = sc
    for name, parent in CLASSES.items():
        if parent:
            set_props(classes[name], parent_class=classes[parent])
    children = [classes[n] for n, p in CLASSES.items() if p == "SC_Master"]
    set_props(classes["SC_Master"], child_classes=children)

    def mix(name, adjusters, fade_in, fade_out):
        path = f"{MIX}/{name}"
        m = eal.load_asset(path) if eal.does_asset_exist(path) else tools.create_asset(name, MIX, unreal.SoundMix, unreal.SoundMixFactory())
        adj = []
        for cls_name, volume in adjusters:
            a = unreal.SoundClassAdjuster()
            a.set_editor_property("sound_class_object", classes[cls_name])
            a.set_editor_property("volume_adjuster", volume)
            a.set_editor_property("pitch_adjuster", 1.0)
            a.set_editor_property("apply_to_children", False)
            adj.append(a)
        set_props(m, sound_class_effects=adj, fade_in_time=fade_in, fade_out_time=fade_out, duration=-1.0)
        return m

    # Player volume settings: one adjuster per class, values replaced at runtime.
    mix("SCM_Settings", [(n, 1.0) for n in CLASSES], 0.0, 0.0)
    # While the opponent speaks: music and ambience step back, effects stay mostly present.
    mix("SCM_DialogueDuck", [("SC_Music", 0.4), ("SC_Ambience", 0.6), ("SC_Effects", 0.85)], 0.15, 0.5)
    return classes


# --------------------------------------------------------------------------- voice

def import_voice(classes):
    results = {}
    voice_root = os.path.join(AUDIO_ROOT, "Voice")
    if not os.path.isdir(voice_root):
        return results
    for persona in sorted(os.listdir(voice_root)):
        src = os.path.join(voice_root, persona)
        manifest_path = os.path.join(src, "voice_manifest.json")
        if not os.path.isfile(manifest_path):
            continue
        manifest = json.load(open(manifest_path, encoding="utf-8"))
        dest = f"{DEST}/Voice/{persona}"
        if eal.does_directory_exist(dest):
            eal.delete_directory(dest)
        count = 0
        for line_id, take in sorted(manifest["lines"].items()):
            wave = import_wav(os.path.join(src, take["file"]), dest, f"VO_{persona}_{line_id}")
            set_props(wave, sound_class_object=classes["SC_Dialogue"], looping=False)
            count += 1
        eal.save_directory(dest, only_if_is_dirty=False, recursive=True)
        # The game reads takes (durations, mouth envelopes) next to the persona file.
        shutil.copyfile(manifest_path, os.path.join(PERSONA_DATA, f"{persona}.voice.json"))
        on_disk = sum(1 for f in os.listdir(os.path.join(REPO, "UnrealProject", "Content", "Nexora", "Audio", "Voice", persona)) if f.endswith(".uasset"))
        if on_disk != count:
            raise RuntimeError(f"voice {persona}: {count} imported but {on_disk} packages on disk")
        log(f"[nexora] voice {persona}: {count} takes imported")
        results[f"voice_{persona}"] = count
    return results


# --------------------------------------------------------------------------- effects, ambience, music

def import_kind(folder, classes):
    src = os.path.join(AUDIO_ROOT, "Build", folder)  # made by AudioAssets/build_audio.py
    if not os.path.isdir(src):
        return 0
    dest_folder, cls, looping = KINDS[folder]
    dest = f"{DEST}/{dest_folder}"
    if eal.does_directory_exist(dest):
        eal.delete_directory(dest)
    count = 0
    for f in sorted(os.listdir(src)):
        if not f.lower().endswith(".wav"):
            continue
        name = os.path.splitext(f)[0]
        wave = import_wav(os.path.join(src, f), dest, name)
        set_props(wave, sound_class_object=classes[cls], looping=looping)
        count += 1
    eal.save_directory(dest, only_if_is_dirty=False, recursive=True)
    log(f"[nexora] {folder}: {count} sounds imported")
    return count


def main():
    classes = build_mix()
    eal.save_directory(MIX, only_if_is_dirty=False, recursive=True)
    results = {"classes": len(classes)}
    results.update(import_voice(classes))
    for kind in KINDS:
        n = import_kind(kind, classes)
        if n:
            results[kind.lower()] = n
    log(f"NEXORA_AUDIO_IMPORT result=PASS {json.dumps(results)}")


try:
    main()
except Exception as exc:  # the wrapper script reads this line
    import traceback
    unreal.log_error(traceback.format_exc())
    unreal.log_error(f"NEXORA_AUDIO_IMPORT result=FAIL error={exc}")
