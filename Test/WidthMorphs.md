# Genesis 9 width morphs in UE 5.9

The bridge imports joint centres from DTU v4 for `body_bs_ProportionChestWidth` and `body_bs_ProportionShoulderWidth`. This trial covers the neutral single-node pose on the native Genesis 9 skeleton.

## Try it

1. Enable the rebuilt DazToUnreal plugin. Export both morphs with Daz Studio. Keep the native skeleton, default facing direction and centimetre scale. Leave post-process animation and AutoJCM off for this trial.
2. Enable **Use Internal Morph Name** for the test. Import the DTU with the new plugin, including for meshes imported before this change. Check the log for two `Imported width channel` messages. Save the skeletal mesh.
3. Place a **Daz Morph Actor** and assign the imported skeletal mesh. Keep **Use Animation Asset** selected with no animation asset. In Details, adjust **Chest Width** and **Shoulder Width** under **Daz → Shape** from 0 to 1.
4. In Play, call **Set Daz Widths** on the actor's mesh component, or use **Set Morph Target** with the imported names. Read joint positions after the next bone refresh. The actor properties hold the authored starting values.

The runtime component builds each rest pose from the original mesh and the current weights. It applies the translation relative to the parent joint, expressed in the parent's original local axes. The per-component reference pose updates the inverse bind matrices too. This preserves the deformation already present in the FBX. Setting both channels to zero releases the override. A plain Skeletal Mesh Actor continues to use the original skeleton.

The importer checks the exported joint centres against the mesh within 0.01 cm. A missing axis, duplicate axis, unmatched bone or unsupported linear term invalidates the affected channel. Bone end points do not supply a second translation. Animation clips, Animation Blueprints, post-process animation, non-native skeletons, bone reorientation and collision fitting are outside this trial. The component leaves another system's reference pose override alone.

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
