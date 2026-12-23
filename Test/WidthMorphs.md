# Genesis 9 width morphs in UE 5.9

The bridge imports joint centres from DTU v4 for `body_bs_ProportionChestWidth` and `body_bs_ProportionShoulderWidth`. This trial covers the neutral pose and single-node rotation clips on the native Genesis 9 skeleton.

## Try it

1. Enable the rebuilt DazToUnreal plugin. Export both morphs with Daz Studio. Keep the native skeleton, default facing direction and centimetre scale. Leave post-process animation and AutoJCM off for this trial.
2. Enable **Use Internal Morph Name** for the test. Import the DTU with the new plugin, including for meshes imported before this change. Check the log for two `Imported width channel` messages. Save the skeletal mesh.
3. Place a **Daz Morph Actor** and assign the imported skeletal mesh. Keep **Use Animation Asset** selected with no animation asset. In Details, adjust **Chest Width** and **Shoulder Width** under **Daz → Shape** from 0 to 1.
4. In Play, call **Set Daz Widths** on the actor's mesh component, or use **Set Morph Target** with the imported names. Read joint positions after the next bone refresh. The actor properties hold the authored starting values.

The runtime component builds each rest pose from the original mesh and the current weights. It applies the translation relative to the parent joint, expressed in the parent's original local axes. The per-component reference pose updates the inverse bind matrices too. This preserves the deformation already present in the FBX. Setting both channels to zero releases the override. A plain Skeletal Mesh Actor continues to use the original skeleton.

The importer checks the exported joint centres against the mesh within 0.01 cm. A missing axis, duplicate axis, unmatched bone or unsupported linear term invalidates the affected channel. Bone end points do not supply a second translation. Animation Blueprints, post-process animation, non-native skeletons, bone reorientation and collision fitting are outside this trial. The component leaves another system's reference pose override alone.

## Verify the result

Use a saved test map containing one Daz Morph Actor at zero widths and no other skeletal mesh actors. Enable Geometry Scripting. Run in a separate editor process. The script starts and stops Play, adds a temporary comparison actor without saving the map and exits the process. Use a fresh report path.

```powershell
$env:DAZ_TEST_PROJECT = (Resolve-Path '.\Game.uproject').Path
$env:DAZ_TEST_MAP = '/Game/Tests/Studio_Widths'
$env:DAZ_TEST_DTU = (Resolve-Path '.\Local\Character.dtu').Path
$env:DAZ_TEST_REPORT = Join-Path $env:TEMP "DazWidths-$(Get-Date -Format yyyyMMddHHmmss).json"
$script = (Resolve-Path '.\Test\TestWidthMorphs.py').Path
& "$engine\Binaries\Win64\UnrealEditor-Cmd.exe" $env:DAZ_TEST_PROJECT -unattended -RenderOffscreen -EnablePlugins=PythonScriptPlugin "-ExecutePythonScript=$script"
```

Look for `DazWidths PASS` and 13 results in the new report. The test compares joint positions against the DTU for the two 58-bone channels. It also checks the unchanged control skeleton and compares the two LOD 0 render meshes at each weight. Source model conversion uses the original bind matrices and can report a spurious second displacement. Use **Render Data** for this comparison.

## Try a rotation clip

Use a private copy of the imported skeleton and mesh. In the Skeleton Tree, show retargeting options and set Translation Retargeting to **Skeleton** for all bones affected by either width channel. For the isolated arm trial we applied this recursively from the root. This also suppresses animated translations on other bones, so avoid changing a shared skeleton. The runtime never edits this setting. See the live-width trial below for the two optional relative tracks.

Choose **Use Animation Asset** and a non-additive Animation Sequence on that same skeleton. Pause on a bent pose and vary both widths. The sequence supplies rotations while the component supplies the adjusted rest translations. With an incompatible sequence, an unsupported translation mode on any affected bone, an animation graph or a post-process instance, only the surface morphs apply. The optional arm trial below adds pose correctives and enables dual-quaternion skinning separately.

## Compare captured poses

`CompareArmPoses.py` is an offline audit of paired local captures. Install NumPy and SciPy and run `python Test/CompareArmPoses.py <capture-folder> <path-to-Genesis9.dsf>`. This writes `pose_metrics.json` in the capture folder. The inputs are private and are not shipped with the plugin.

- Capture in pose-major order using the script's `POSES` and `WIDTHS` (chest, shoulder). Bake one sequence from the zero-width rotations, with reference translations. Reuse it for all widths. Each key is the pose name, an underscore and the zero-based width index.
- Daz `checked2.json` and `linearStates.json` contain arrays of records with `key` (pose name), `wi`, `weights`, `bones` (name to [position, quaternion]) and `correctives` (active arm controls). Supply the original and restored skin settings as `skin.json` and `restored.json`.
- For each key provide base-resolution XYZ triples in figure space (cm) as `<prefix>_<key>.json`. Use `daz` and `check2` for repeated native captures, `off2` for disabled arm correctives, `linear` for linear skinning and `linearOff` for both changes. Refresh the figure geometry after changing controls.
- UE `ue_states.json` and `reloaded.json` contain arrays with `key` (full key), `weights` and `bones` (name to component position in Daz axes, cm). The reload also contains `control` for the ordinary skeletal mesh actor. For each key write `ue_<key>.bin` and `control_<key>.bin` from the same LOD 0 body sections in consistent render order, as little-endian float32 XYZ triples in UE component space (cm).
- The audit checks joint agreement and repeatability. It pairs vertices once in the neutral pose and reports surface errors in mm. Joint checks can pass while the surface still differs.

## Genesis 9 arm correctives and GPU skinning

The optional editor import below adds twelve base arm targets to a **private copy** of a single-LOD mesh with width data. It requires the native vertex order with the Genesis 9 body first. At runtime the component reads the current single-node sequence pose, removes the rest axes and evaluates the arm controls. Six targets per side cover clavicle raise, upper-arm raise, forward motion, the combined raise/forward control and two elbow bends. The input file carries the six bone orientations and the actual morph deltas. There are no pose names, clip times or sampled control values in the driver.

1. Complete the rotation clip setup above. Keep AutoJCM and post-process animation off. Enable **Deformer Graph** in the project and restart the editor. Use a copy of the mesh that has no existing arm correctives.
2. In Daz Studio, capture the same figure at base resolution in its reference pose, both widths at zero, no posed joints and no world transform. Save a JSON array of 25,182 XYZ triples in cm in the order returned by the figure object's cached geometry. This is the `check2_neutral_0.json` input of the offline audit.
3. With NumPy and SciPy installed, run `python Test/PrepareArmSet.py "<library>/data/Daz 3D/Genesis 9/Base" <reference.json> <ArmSet.json>`. Keep the output and all geometry captures private. This adapter targets the Genesis 9 Base Correctives package used in the trial. It assumes the same control names, axes, curve keys and enabled base joint correctives.
4. Save the private project first. In the UE Python console, load the mesh and import the generated JSON using the example below. The importer checks all affected vertex positions before committing the new targets. Reimporting the original FBX can discard these changes.

```python
import unreal as ue
from pathlib import Path

mesh = ue.load_asset("/Game/Tests/PrivateFigure")
payload = Path("D:/Local/ArmSet.json").read_text(encoding="utf-8")
if not ue.DazArmImport.import_arm_set(mesh, payload):
    raise RuntimeError("Check width data, native body order, existing targets and reference positions")
ue.EditorAssetLibrary.save_loaded_asset(mesh)
```

5. On the actor's skeletal mesh component, enable **Daz Arm Correctives** and override **Mesh Deformer** with `/DeformerGraph/Deformers/DG_DualQuatSkin_Morph_Cloth`. Select `DG_LinearBlendSkin_Morph_Cloth` for the linear control. Changing the graph affects the entire component. Save the test map separately. The live controls are applied to the evaluated morph weights, so inspecting only manual Set Morph Target overrides misses them.

### Verify GPU results

Use `USkinnedMeshComponent::RequestReadbackRenderGeometry` in the editor after the pose settles. Copy the LOD 0 body sections from the async vertex array in render order. The CPU skinning path does not include Deformer Graph output. The test mesh has 27,092 render vertices in these sections.

`python Test/AuditGpu.py <Genesis9.dsf> <original-capture-folder> <gpu-folder>` reuses the Daz inputs above. Supply one `<key>.bin` per frame in UE component-space float32 XYZ, and a `samples.json` array with `key`, `bones` (Daz axes), `widths` and `weights` (all twelve applied morph weights). Prefix keys with `dqJ_`, `dq_`, `lb_` and `lbJ_` in that order. Each mode contains the 42 original states followed by a zero-width reference reset named e.g. `dqJ_reset`. The audit compares each mode to default Daz and to the corresponding Daz control.

Coverage is limited to the sampled key poses, widths from zero to one, and this native skeleton. The continuous trial below checks intermediate values for these transitions. Extreme rotations, other joint correctives, twist-specific shapes, arbitrary ERC expressions, animation graphs, cloth simulation, packaged builds and GPU cost have not been verified.

### Continuous motion at 30 Hz

For the continuous test set the Daz controls to linear key interpolation at 0, 1, 2, 3, 4, 5 and 6 seconds. Use rest, elbow bend, raise, forward, twist, combined and rest in that order. Keep the elbow response separate from the control interpolation. The first 75° elbow corrective is a two-key TCB curve with zero endpoint slopes. At 45° it should produce 0.648. The second corrective still uses the uneven key spacing of its three-key curve.

The seven source rotations alone let Unreal interpolate in a different rotation space from the Daz controls. Sample Daz world rotations at 30 Hz at zero widths. Bake the 181 samples into one 180-frame local rotation sequence at 30 fps. Keep the original local reference translations and scale. Do not key the widths, target positions or measured JCM weights. Reuse this sequence at all seven widths. This step belongs to the test fixture. The bridge does not automatically resample arbitrary animation imports.

Run Play with `-UseFixedTimeStep -FPS=30`. Stop once at the beginning of each pass, set the widths and allow the component to settle. Start non-looping playback and record all frames through the final rest key. When requesting GPU readback in a Slate post-tick callback, queue the next frame before the world advances. Name the callback output using the requested frame. Check the sequence position against frame / 30 on every tick. Slate callback wall time can differ from simulated time.

Run `python Test/AuditMotion.py <capture-folder> fixed` with NumPy and SciPy. Use `--report-only` for the sparse control. Supply these private files in the original width order.

- `refs_<width>.json` holds 181 Daz records with frame index `f`, width index `wi`, two weights `w`, joint positions `j` in Daz axes and active corrective weights `c` by name. `arm_<width>_<frame>.json` contains Daz positions in cm in the sorted vertex order returned by `CompareArmPoses.arm_indices`.
- `<label>/<width>/samples.json` holds corresponding UE records with `f`, `w`, `j`, all twelve weights `c` and clip time in seconds in `time`. Each `<label>/<width>/<frame>.bin` has the same GPU layout as the static test.

The audit checks one fixed vertex mapping across widths, joint positions, evaluated weights, surface distances and the difference between successive 3D displacement vectors. The regression limits are specific to this capture. Intermediate times between 30 Hz samples and playback at other tick rates remain untested.

### Width changes during playback

The live-width trial drives both channels before the mesh tick. It reuses the same six-second arm motion at unit play rate. In the arm fixture, the only bones that use **Animation Relative** instead of **Skeleton** for width offsets are `l_pectoral` and `r_pectoral`. These tracks carry extra motion from the clavicles. Absolute animation translations would replace the width-dependent rest translations. Set the two modes explicitly on the private skeleton. Leave other affected bones on **Skeleton**.

1. Prepare the input with `python Test/PreparePectoralTracks.py <Genesis9-Base-folder> <zero-width-refs_0.json> <PecTracks.json>`. It expects the Daz capture's `q` map of world quaternions, the zero-width pair `w` and `angles` in degrees. Each side, left then right, has five controls in order (upper arm twist, forward, raise, elbow bend, clavicle bend). The helper reads the two installed pec movement formulas. It assumes enabled base correctives and an unrotated spine.
2. Keep the rotation samples unchanged. While baking a fresh sequence, read `l_pectoral_delta` and `r_pectoral_delta` as XYZ displacements in Daz cm. Swap Y and Z, unrotate by the parent reference rotation in component space and add the resulting vector to the original local reference translation. Keep translation keys on the two bones. Set **Bone Compression Settings** on this clip to `/Engine/Animation/DefaultRecorderBoneCompression` for the measured configuration. The runtime does not reconfigure assets, sample Daz or read JSON.
3. For an editor-only fixture, copy `Test/LiveWidths/WidthMotionDriver.h` and `.cpp` to the editor module's private source directory and rebuild. Place a single driver in a test map, assign the Daz Morph Actor as **Target** and set **Samples** to the 181 (chest, shoulder) pairs for a profile from `AuditLiveWidths.curves()`. The explicit tick prerequisite makes the component see the current pair before evaluating the skeleton. Restart the driver clock with the sequence at time zero. Both run at the same fixed 30 Hz tick rate in the audit. The preview clock is intended for uninterrupted forward playback at 1×. It does not follow seeks, pauses or rate changes automatically.
4. Key the same widths in Daz on each frame. Record six profiles, then repeat the independent waves and abrupt switches in UE. Capture as for the continuous arm test. For both applications extend the joint list with `spine3`, `spine4`, `l_pectoral` and `r_pectoral`. After the arm vertices append the sorted unique Daz indices for the four corresponding polygon groups, excluding any already in the arm set. Store each Daz surface in `body_<profile>_<frame>.json` and metadata in `refs_<profile>.json`. For UE, store the requested weights in `w` and evaluated morph weights in `active`. Capture GPU positions and metadata under `play/<profile>/` and `repeat/<profile>/`.
5. Run `python Test/AuditLiveWidths.py <dynamic-Daz-folder> <fixed-width-Daz-folder> <UE-captures-folder>`. The original fixed-width captures allow a one-frame lag check at each abrupt switch while holding pose time constant. Use `--report-only` for comparison runs without relative tracks or with different compression. Regression limits apply to these captures only. Keep the output and all sampled geometry local.

### Torso and leg length during playback

This extension uses the same private single-LOD mesh and native skeleton as the arm trial. The two length channels and 35 corrective shapes are a separate sidecar import. The bridge does not discover arbitrary ERC graphs. The test drives torso length from −1 to +1 and leg length from −0.4 to +0.4. The units are morph weights.

1. With Python, NumPy and SciPy, run `python Test/LowerTracks.py <Genesis9.dsf> <private-scene.duf> "<figure label>" <new-folder>`. Start from the clothed transfer scene at rest, with the length and width morphs zeroed, no animation, and base correctives enabled. Run the generated `Capture.dsa` in an empty Daz Studio session. This writes six sets of samples and saves the independent waves as a separate scene. The script authors hip translation once from the original ankle paths. It does not solve foot contact.
2. Run `python Test/PrepareLowerBody.py <Genesis9-Base-folder> <rest-positions.json> <Shapes.json>`. Use all 25,182 neutral XYZ positions in Daz order and centimetres as in the arm preparation. Call `unreal.DazArmImport.import_lower_set(mesh, payload)` with the JSON text once, check the return value and save the mesh. The importer converts component-space centre differences to local translations and keeps the separate leg-driven hip lift. Use only a matching figure and installed morph set.
3. Bake the 181 world rotation samples from `refs_0.json` using the arm procedure. For the hip add `motion.json`'s `path` vectors to the rest translations after swapping Y and Z and unrotating by the parent reference orientation. Set **Animation Relative** for `hip`, in addition to the two pectorals, and use **Skeleton** for all other affected bones. Use recorder compression and the dual quaternion graph. The same six-second sequence runs for every profile.
4. Set `bLengths` on the test-only driver and populate `Samples` with the selected track in `plan.json`. Call `SetDazLengths` before the mesh tick. Its result is a vertical offset in cm for a unit-scale, upright actor. Add it once to the starting position each tick. Do not accumulate it or bake that lift into the shared animation. `bDazBodyCorrectives` toggles the new pose curves independently of arm correctives.
5. Use the same GPU format and playback clock as for widths. In `samples.json` store the two requested and active length weights, the 35 corrective weights and the actor's measured Z displacement in `lift`. Include this lift in joint Y in Daz axes. Keep GPU vertices component-local. Run `python Test/AuditLowerBody.py <capture-folder> <UE-folder>` on profiles 0–5 under `play` and 4–5 under `repeat`. For `--control`, also replay 4–5 after restarting the editor under `restart`, then record profiles 0, 4 and 5 with body correctives disabled under `off`.

The audit writes distances in mm to `audit.json`. Separate left and right sole heights are relative to each foot's lowest sampled vertex at rest. The minimum of the two indicates the gap under the lower foot. Matching Daz on this quantity does not imply planted feet. Regression limits apply to the captured figure, rig, fixed 30 Hz clock and GPU layout only. Keep the generated scripts, shapes, geometry and scene files local.

### Stance goals and walking

`UDazMorphMeshComponent::SetDazFootGoals(Left, Right, Support)` accepts component-space ankle locations in cm and left/right support weights in [0, 1]. Set the weights to zero to release both feet. Call before the mesh tick. Goals persist until replaced. Supply anchors in the current component frame, subtracting any leg-driven placement lift. For a moving actor convert the fixed world anchor through its current component transform each frame. This test assumes an upright, unit-scale figure, a horizontal floor, native Genesis 9 joint names and the single-node non-additive clips above.

The component shifts the hip vertically using the weighted ankle height errors and both reach limits. It solves the two segments in the animated knee plane, blends the foot towards its reference orientation and rebuilds descendants before pose finalization and corrective evaluation. Targets outside the available reach may remain unmet. This changes the final component pose only. No animation asset, bone length or actor trajectory is rewritten. Zero support leaves the source clip alone. No terrain detection, automatic support inference or physics integration is included.

To repeat on the matching private figure, keep the previous lower-body captures in `LowerMotion`. Use a fresh sibling directory `Grounding`. Keep all generated data local.

1. Run `python Test/GenerateWalk.py LowerMotion "<transfer.duf>" "<figure label>" Grounding/walk`. From an empty Daz Studio session run the generated script. It keys eight alternating steps over 280 cm at 30 Hz. It uses the original proportions to author one walk, then applies the four length profiles. Bake the neutral rotations and hip path as above.
2. The arm swing uses lowered arms. Run `python Test/PrepareArmSet.py <Genesis9-Base-folder> <rest-positions.json> <extra.json> --lowered`. After the arm set is installed, call `unreal.DazArmImport.import_lowered_arms(mesh, payload)` once with this JSON text and save the mesh. It adds four corrective shapes for downward arm rotation.
3. Run `python Test/FootTracks.py LowerMotion Grounding`. In the test driver enable `bLengths`, set `AnkleHeightPerUnit` from `ankle` in `goals.json` and use the selected length track as `Samples`. Split each frame's two XYZW vectors from `squat` or `walk` into `LeftGoals` and `RightGoals`. XYZ gives the ankle target before placement lift. W eases in and out of stance. Empty arrays disable grounding. The fixture clock and clip must start together. Test one pass at unit rate, including both endpoints.
4. Save the previous GPU and sample format under `Grounding/corrected/<trial>/<mode>/<profile>/`. Capture `squat/on` for the six lower-body tracks and reuse the original lower-body playback as the uncorrected baseline. Capture `walk/off` and `walk/on` for all four walking profiles, then `walk/repeat` and `walk/restart` for profiles 2 and 3, restarting the editor before the latter pair.
5. Run `python Test/AuditGrounding.py LowerMotion Grounding Grounding/corrected --restart`. The output contains mm measurements for Daz, raw UE and corrected UE in that order. Full support means W equals one. Height uses the lowest sampled vertex per foot relative to standing. Horizontal errors use the ankle and two fixed rest vertices, the lowest on the heel and the lowest in front of the coronal plane. The corrected pose intentionally differs from Daz. Only the raw pose is checked for direct transfer accuracy. Thresholds are specific to this fixture.

### Follower lengths and the walking surface

Use a separate copy of the clothed single-LOD mesh from the length trial. This procedure assumes 25,182 Genesis 9 body vertices followed by the same attached meshes in exactly the Daz scene order. It fills only the appended vertices of the existing two length channels. It does not import clothing simulation or general joint correctives for garments.

1. Export `rest.bin` from the UE mesh description in vertex ID order as little-endian float32 XYZ positions in UE cm. Run `python Test/PrepareFollowers.py <new-folder> --scene "<private-transfer.duf>" --figure "<figure label>"`. Run the generated script in an empty Daz Studio session. It uses base resolution, switches off mesh smoothing where available and records rest, torso +1 and leg +0.4. Use a fresh directory per capture.
2. Run `python Test/PrepareFollowers.py <folder> <rest.bin> <Shapes.json>` with the shape file from the lower-body trial. The helper subtracts the leg-driven lift before deriving deltas. A cached neutral hair pose may differ from the FBX. Hair can use the lift-corrected leg sample as rest only if every vertex matches within 0.0001 cm. This assumes the leg morph has no local effect on that hair. Check the printed counts and residuals. The file starts with ASCII `G9LF0001` and stores rest, torso delta and leg delta as nine little-endian floats per appended vertex.
3. Call `unreal.DazArmImport.import_length_followers(mesh, filename)` on the generated `Followers.bin` and save on success. Use a private copy. The importer requires matching rest positions and empty follower deltas. It stages the entire edit before committing the mesh description.
4. For the relaxed walk add `--relaxed` to the GenerateWalk command. Use a new capture folder and sequence. This changes the arm swing, elbow and fingers only. Keep the same hip path and foot goals. The earlier arm-down control hit the rig limit at 40 degrees and caused hand intersections on the test figure.
5. For a 280 cm walk, remove the plinth from the **test map**. Place the upright, unit-scale actor at yaw +90 and X = 140 cm. Use the actual floor top minus the lowest standing sole Z for its initial height. Keep the original plinth map separate. Film and measure in separate runs. Mixing two immediate SceneCapture2D captures with deformer readback in the same frame produced distorted poses on the test system.
6. Run `python Test/CheckWalkFloor.py LowerMotion Grounding <frames> <profile> <Genesis9.dsf> [--relaxed]` for profiles 0 and 2. Supply GPU buffers as in the previous trial and a 181-row `world.json` in the same directory. Each row has `f`, the floor top Z in `floor`, `bounds` as floor centre XY and half extents XY, world actor position XYZ in `root` and the two applied length weights in `controls`. All positions are in cm. The test checks the floor footprint and world sole heights. The relaxed comparison excludes the spine group from the surface regression because it contains the shoulder area. Hand clearance is the closest sampled vertex pair between the hands and the thighs or pelvis. It does not certify collision-free triangles or test fabric. Keep the measurements, videos and all generated files local.
