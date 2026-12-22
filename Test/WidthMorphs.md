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

Use a private copy of the imported skeleton and mesh. In the Skeleton Tree, show retargeting options and set Translation Retargeting to **Skeleton** for all bones affected by either width channel. For the isolated arm trial we applied this recursively from the root. This also suppresses animated translations on other bones, so avoid changing a shared skeleton. The runtime never edits this setting.

Choose **Use Animation Asset** and a non-additive Animation Sequence on that same skeleton. Pause on a bent pose and vary both widths. The sequence supplies rotations while the component supplies the adjusted rest translations. With an incompatible sequence, a different translation mode on any affected bone, an animation graph or a post-process instance, only the surface morphs apply. The test does not implement pose correctives or dual-quaternion skinning.

## Compare captured poses

`CompareArmPoses.py` is an offline audit of paired local captures. Install NumPy and SciPy and run `python Test/CompareArmPoses.py <capture-folder> <path-to-Genesis9.dsf>`. This writes `pose_metrics.json` in the capture folder. The inputs are private and are not shipped with the plugin.

- Capture in pose-major order using the script's `POSES` and `WIDTHS` (chest, shoulder). Bake one sequence from the zero-width rotations, with reference translations. Reuse it for all widths. Each key is the pose name, an underscore and the zero-based width index.
- Daz `checked2.json` and `linearStates.json` contain arrays of records with `key` (pose name), `wi`, `weights`, `bones` (name to [position, quaternion]) and `correctives` (active arm controls). Supply the original and restored skin settings as `skin.json` and `restored.json`.
- For each key provide base-resolution XYZ triples in figure space (cm) as `<prefix>_<key>.json`. Use `daz` and `check2` for repeated native captures, `off2` for disabled arm correctives, `linear` for linear skinning and `linearOff` for both changes. Refresh the figure geometry after changing controls.
- UE `ue_states.json` and `reloaded.json` contain arrays with `key` (full key), `weights` and `bones` (name to component position in Daz axes, cm). The reload also contains `control` for the ordinary skeletal mesh actor. For each key write `ue_<key>.bin` and `control_<key>.bin` from the same LOD 0 body sections in consistent render order, as little-endian float32 XYZ triples in UE component space (cm).
- The audit checks joint agreement and repeatability. It pairs vertices once in the neutral pose and reports surface errors in mm. Joint checks can pass while the surface still differs.
