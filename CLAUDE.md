# CLAUDE.md — Hawaii Dive (WaterBasic)

VR freediving / underwater photo game set in Hilo Bay, Hawaiʻi. Built for **Meta Quest 3** (OpenXR, Android) and
developed on a Mac in **Unreal Engine 5.9**. Repo: https://github.com/md85-web/Hawaii-Dive (branch `main`).

## Layout

- `WaterBasic.uproject`: single runtime module `WaterBasic`; plugins OpenXR, XRBase, PCG, ModelingToolsEditorMode.
- `Source/WaterBasic/`: all game C++ (flat folder, ~45 classes). Targets: `WaterBasic` (game), `WaterBasicEditor`.
- `Config/`: `DefaultEngine.ini` (Quest/Android settings, package `com.hilobay.waterbasic`, SDK 32–34),
  `DefaultGame.ini` (cook directories), `DefaultInput.ini`, `Android/AndroidEngine.ini`.
- `Content/`: assets (binary, Git LFS). Start map `/Game/Levels/Hub/L_Hub_MokuOla`. Main pawn `BP_VRSwimPawn`, game mode `GM_VRSwim`.
- `SourceArt/` (source models, `ProcFish/gen_fish.py`), `SourceAudio/`, `AUDIO_CREDITS.md`.
- Never commit `Binaries/ Intermediate/ DerivedDataCache/ Saved/` (already gitignored).

## Game systems (C++)

Most systems are **world subsystems**, so they work in any level with no placed actor.

| Area | Classes |
|---|---|
| Swimming | `AVRSwimPawn`, `USwimMovementComponent`, `UStrokeDetector` + `UHandMotionTracker` (arm-stroke propulsion), `USwimSettings` (Easy/Standard/Advanced, GameUserSettings.ini), `UVRComfortComponent` |
| Water & zones | `UZoneSubsystem`/`AZoneActor`/`UZoneSettings` (where is a point relative to water), `UWaterAtmosphereSubsystem` + `UWaterAtmosphereSettings` (fog/post-process by zone, depth, habitat), `AWaterHabitatMap` (baked from PCG), `UWaterHabitatSettings` |
| Breath & dive loop | `UBreathSubsystem` (gentle: out of air = carried up, never fail), `UDiveSubsystem` (dive → photograph → surface → summary), `UDiveTravelSettings`/travel (hub ↔ sites A–D) |
| Fish | `AFishBase` (plain actor, no AI controller), `UFishSteeringComponent` (Reynolds steering), `UFishRegistrySubsystem` (shared neighbour/diver queries), `AFishSpawner` + `HabitatPoints` (PCG-baked spawn points), `UFishSpeciesData` |
| Photography | `APhotoCamera`, `UPhotoCameraComponent` (scoring: value × rarity × centering × framing × calm), `UPhotoCameraSettings`, `UPhotoJournalSubsystem` + `UPhotoJournalSaveGame` (slot `PhotoJournal`), `USafariSubsystem` (3 goals per dive) |
| Progression & shop | `UProgressionSubsystem` (skill tree branches, milestones), `ASupplyShop`, `SupplyItems.h` (item table), `DiveGear` (grabbable gear) |
| Cave dive | `CaveContent` (treasure, traps, creatures), `CaveTools` (glow stick, harpoon) |
| VR UI | `ADiveMenu`, `ADiveSiteBoard`, `ADiveBoard`, `UDiveWristDisplay` (left wrist), `UWristWatch` (right wrist), `UHandTouchPad`, `DiveUIBuild` helpers. All world-space 3D text, no UMG HUD. |
| Audio | `UWaterSoundscape` (music, waves, ambience, bubbles, footsteps) |
| Debug | `SwimDebug` master switch |
| Retired | `UnderwaterSensor` (kept only so two old test levels load; do not use) |

Useful console commands: `Swim.Debug 0|1`, `Breath.Status`, `Breath.Fill`, `Dive.Go A|B|C|D|Hub`, `Dive.Quit`,
`WaterSound.Volume`, `WaterSound.Music`.

## Code conventions

- Header comments explain each class's purpose in plain language. Keep that style and update the comment when behaviour changes.
- Prefer world subsystems and data assets (`U*Settings` / `UDeveloperSettings`) over per-level placed actors.
- **Unity builds:** UE merges several `.cpp` files into one compile unit. Never put file-local constants in a bare
  anonymous namespace with common names (`Margin`, `PanelColor`, `TitleSize`...). Use a named namespace per file
  (e.g. `namespace SiteBoardLook`). Files with uncommitted changes compile alone ("adaptive non-unity"), so a clash
  can stay hidden until you commit. Do a clean build after committing.
- Warnings are errors for some checks (`-Wshadow`). Don't shadow outer names.
- Quest is the performance target: mobile renderer, no per-frame work on many actors when a shared subsystem query or a timer will do.
- Soft references in settings are **not cooked automatically**. Keep referenced assets in a folder listed under
  `DirectoriesToAlwaysCook` in `DefaultGame.ini` (`/Game/Materials`, `/Game/Tools`, `/Game/Audio/Playlist`, `/Game/Levels/WaterData`).

## Building

Engine: `/Users/Shared/Epic Games/UE_5.9`

```sh
# Editor build (Mac). Close the editor first, or it may hold the dylib.
"/Users/Shared/Epic Games/UE_5.9/Engine/Build/BatchFiles/Mac/Build.sh" WaterBasicEditor Mac Development \
  -Project="$PWD/WaterBasic.uproject" -WaitMutex

# Compile check without touching a running editor (game target, catches unity clashes if you drop -DisableUnity)
"/Users/Shared/Epic Games/UE_5.9/Engine/Build/BatchFiles/Mac/Build.sh" WaterBasic Mac Development \
  -Project="$PWD/WaterBasic.uproject" -WaitMutex

# Quest package (Android, ASTC). Not yet tested from this machine.
"/Users/Shared/Epic Games/UE_5.9/Engine/Build/BatchFiles/RunUAT.sh" BuildCookRun \
  -project="$PWD/WaterBasic.uproject" -platform=Android -cookflavor=ASTC -clientconfig=Development \
  -build -cook -stage -pak -package -archive -archivedirectory="$PWD/Saved/Packages"
```

Install on the headset: `adb install -r <apk>` (or Meta VR Developer Hub). Logs: `adb logcat -s UE`.

## Editing assets (Blueprints, levels, materials...)

`.uasset`/`.umap` files are binary. **Never edit or text-diff them directly.** Use the editor's **`unreal` MCP server**
(Unreal Assistant, `http://127.0.0.1:8000/mcp`), which is registered for this folder in Claude Code. It only works while
UE 5.9 has this project open. To open it:

```sh
open -a "/Users/Shared/Epic Games/UE_5.9/Engine/Binaries/Mac/UnrealEditor.app" --args "$PWD/WaterBasic.uproject"
```

Commit before large asset edits so they can be rolled back. Save assets in the editor before committing.

## Git

- Binary assets use **Git LFS** (`.uasset .umap .fbx .obj .glb .gltf .wav`...). Run `git lfs status` before committing big changes.
- Commit messages are short and lowercase (e.g. `add advanced swimming and gearshop`).
- Don't force-push `main`.

## Deep cave (Site E, `L_Site_E_Cave`)

- Rock is generated offline (Python SDF + marching cubes), not by PCG. Scripts and meshes live in the gitignored
  `Saved/ClaudeScripts/cave/`: `src/gen_cave_v4.py` (generator, v4), `mesh_v5/` (current meshes + `cave_layout.json`,
  goes to -1313 m), `update_v5.py` (imports chunks, places sockets/props in the level; destroys `Cave`-tagged actors on rerun).
- The v5 generator script itself is not on disk. Its grid was too small in places, so a few rooms were clipped flat
  (open walls into the void). `caps/caps.py` finds those planar holes and seals them with rock domes →
  `SM_Cave_caps` (actor `SM_Cave_caps`, folder Cave/Rock). If `update_v5.py` is rerun, re-place `SM_Cave_caps` afterwards.
  `caps/survey.py` ray-tests the whole cave for see-through spots; `caps/fix2.py` seals what it finds → `SM_Cave_caps2`
  (smaller edge gaps -124..-812 m). Both cap actors must keep max draw distance 0: they span hundreds of metres and the
  cull distance is measured to the mesh centre, so the 160 m cull used on other chunks would hide them.
- Quest shading: cave/tool/underwater materials use full float precision (world Z here is beyond half-float range, which
  renders black on device). Any material used on instanced meshes needs `bUsedWithInstancedStaticMeshes` or the cooked
  build shows the default checker. The torch also drives one unshadowed movable spotlight (`ADiveFlashlight::Beam`) for
  engine-lit meshes; keep it unshadowed and keep it the only dynamic light in the cave.
- All cave meshes use the unlit `M_CaveRock` (vertex colour = AO, alpha = daylight) and spawn at the mouth (28600, 34600, 0).
