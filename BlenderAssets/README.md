# Nexora character pipeline (Blender)

Boxers are built entirely by script, from a `character.json` per character, using Blender 5.x
with MPFB (MakeHuman Plugin for Blender) and the CC0 MakeHuman assets. Nothing is modelled by hand.

```powershell
# One time: Nexora's own Blender profile with MPFB + the MakeHuman system assets (SHA-256 pinned).
powershell -ExecutionPolicy Bypass -File BlenderAssets\setup_blender_tools.ps1

# Build every character (or -Character Opponent01; -SkipAnimations; -NoPreviews).
powershell -ExecutionPolicy Bypass -File BlenderAssets\build_characters.ps1

# Bring them into Unreal (needs the editor target and the level material; -Only PlayerArms for one).
powershell -ExecutionPolicy Bypass -File Scripts\import_characters.ps1
```

The tool profile lives in `%LOCALAPPDATA%\NexoraTools` (override with `NEXORA_TOOLS`). Blender
runs with `BLENDER_USER_RESOURCES` pointing there, so your own Blender settings and add-ons are
untouched. The path is kept short on purpose: MPFB's data paths would exceed Windows' 260-character
limit inside this repository. Blender is found automatically; override it with `-Blender` or
`NEXORA_BLENDER`.

## Layout

| Path | What |
|---|---|
| `setup_blender_tools.ps1`, `blender_common.ps1` | Tool setup, helpers (run Blender headless with the Nexora profile) |
| `build_characters.ps1` | Builds characters and animations; retries once if Blender crashes in a preview render |
| `Characters/build_character.py` | Human (MPFB) → baked body → gloves, shorts, boots → materials → `.blend`, FBX, textures, previews |
| `Characters/build_animations.py` | Clip library → one FBX per clip, `anim_manifest.json`, contact sheet |
| `Characters/build_player_arms.py` | The player's first-person arms (`PlayerArms`, `"kind": "player_arms"`), see below |
| `Characters/lib/nexora_character.py` | Character building blocks |
| `Characters/lib/nexora_anim.py` | IK control rig, fighter-space poses |
| `Characters/lib/boxing_clips.py` | The clips (stance, guard, strikes, reactions, loops) |
| `Characters/lib/nexora_render.py` | Preview renders |
| `Characters/<id>/character.json` | The character: MPFB phenotype and targets, assets, colours |
| `Characters/<id>/<id>.blend`, `<id>_Animation.blend` | Built sources (Git LFS) |
| `Characters/<id>/Export/` | `SK_<id>.fbx`, `Anims/A_<id>_<Clip>.fbx`, `anim_manifest.json` (Git LFS) |
| `Characters/<id>/Textures/` | Textures the Unreal materials use (Git LFS) |
| `Characters/<id>/Previews/` | Renders for review |

## Conventions

- The skeleton is MPFB's `game_engine` rig, whose bone names match the Unreal mannequin
  (`pelvis`, `spine_01..03`, `upperarm_l`, `hand_l`, ...). The FBX armature object is named
  `Armature`.
- Blender works in metres and the FBX carries a unit scale of 100. In Unreal the root bone
  therefore has a scale of 100 while every other bone is in metres, so world positions come out
  in centimetres. It renders correctly; see PROJECT_STATUS.md before attaching anything to bones.
- Material slot names are stable (`M_Skin`, `M_Hair`, `M_GloveLeft`, `M_GloveRight`, ...). The
  Unreal import maps each slot to a material instance by name.
- Strike clips carry the `StrikeStart` (0.40 s) and `StrikeEnd` (0.567 s) markers, which become
  Unreal sync markers.
- Body, teeth and tongue carry a `MouthOpen` shape key (`add_mouth_shape`), imported as a morph
  target; the game drives it from each spoken line's loudness. Faces that open between the lips
  use `M_MouthInterior`. The build renders `Previews/mouth_open.png` for review.

## The player's arms (`Characters/PlayerArms`)

The arms and gloves the player sees in all eight games. They are cut from an MPFB human like the
opponent, so they are real forearms and gloves rather than engine shapes:

1. MPFB human from `character.json` (an athletic adult; skin `young_caucasian_male`, tinted), hands
   removed, gloves from `make_glove(..., first_person=True)`: the cuff narrows towards the forearm,
   its opening is dark, a stripe runs along the back of the hand.
2. Both arms are posed straight ahead with the thumbs up, and that becomes the rest pose. The game
   relies on it: every arm bone of the rest pose points the same way, "up" is the thumb side and
   the inside of the elbow. It turns each bone from there to the arm it draws.
3. Only the arms are kept (cut `shoulder_cut_cm` ahead of the shoulder joint, out of view in the
   game); weights are reduced to `upperarm`, `lowerarm`, `hand` per side.
4. The skeleton is `Root`, those three bones per side and a marker `fist_<side>` at the centre of
   each glove. The arms are scaled so shoulder to wrist is `reach_cm` (58 cm, the game's arm
   model) and the gloves keep their own size (`glove_scale`). Height 0.68 makes that scale about 1.

`Previews/fp_*.png` are first-person views posed with the game's own arm model (rest, guard,
punch, arms up); `model_*.png` show the model in its rest pose. In Unreal the mesh is
`/Game/Nexora/Characters/PlayerArms/SK_PlayerArms`; the game's `FNexoraPlayerArms` loads it and
falls back to basic shapes if it is missing (or with `-NexoraShapeArms`).

## Licences

- MPFB code is GPL-3.0-or-later and is downloaded by the setup script, not committed.
- MPFB's data and the MakeHuman system assets are CC0, and so are the outputs built from them
  (see `Assets/ASSET_MANIFEST.csv`).
- The scripts in this folder import MPFB's modules and Blender's `bpy`. To be safe they are
  offered under GPL-3.0-or-later, which is how Blender treats add-on scripts. The generated assets
  are not affected.
