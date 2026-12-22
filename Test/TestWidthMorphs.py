"""Verify Genesis 9 width morphs in a dedicated editor. See WidthMorphs.md."""
import json
import math
import os
import time
import traceback
from pathlib import Path

import unreal as ue


NAMES = ("body_bs_ProportionChestWidth", "body_bs_ProportionShoulderWidth")
# Exercise SetMorphTarget first, then the combined Blueprint setter.
INDIVIDUAL = [(0, 0), (0.5, 0), (1, 0), (0, 0), (0, 0.5), (0, 1), (0, 0)]
STATES = INDIVIDUAL + [(0.5, 0.5), (1, 0.5), (0, 0.5), (0, 0), (0, 1), (0, 0)]


def read_offsets(dtu, name):
    """Compute absolute component-space targets independently of the importer's local offsets."""
    result = {}
    for link in dtu["MorphLinks"][name]["SubLinks"]:
        prop = link["Property"]
        if prop.endswith("Origin"):
            assert link["Type"] == link["Addend"] == 0
            axis = "xzy".index(prop[0])
            result.setdefault(link["Bone"], [None] * 3)[axis] = link["Scalar"]
    assert len(result) == 58 and all(None not in v for v in result.values())
    return result


def joint_positions(component):
    points = {}
    for index in range(component.get_num_bones()):
        bone = component.get_bone_name(index)
        p = component.get_socket_transform(bone, ue.RelativeTransformSpace.RTS_COMPONENT).translation
        points[str(bone)] = (p.x, p.y, p.z)
    return points


def surface(component):
    # Source model conversion uses the original bind matrices instead of the component override.
    lod = ue.GeometryScriptMeshReadLOD(lod_index=0, lod_type=ue.GeometryScriptLODType.RENDER_DATA)
    opts = ue.GeometryScriptCopyMeshFromComponentOptions(
        requested_lod=lod, want_normals=False, want_tangents=False
    )
    mesh = ue.DynamicMesh()
    _, _, outcome = ue.GeometryScript_SceneUtils.copy_mesh_from_component(component, mesh, opts, False)
    assert outcome == ue.GeometryScriptOutcomePins.SUCCESS, outcome
    return mesh


class WidthTest:
    def __init__(self):
        assert "-executepythonscript=" in ue.SystemLibrary.get_command_line().lower()
        project = Path(ue.Paths.convert_relative_path_to_full(ue.Paths.get_project_file_path()))
        assert project.resolve() == Path(os.environ["DAZ_TEST_PROJECT"]).resolve()
        dtu = json.loads(Path(os.environ["DAZ_TEST_DTU"]).read_text(encoding="utf-8-sig"))
        self.offsets = [read_offsets(dtu, name) for name in NAMES]
        self.report = Path(os.environ["DAZ_TEST_REPORT"])
        self.level = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
        self.editor = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
        assert not self.level.is_in_play_in_editor()
        assert self.level.load_level(os.environ["DAZ_TEST_MAP"])
        world = self.editor.get_editor_world()
        actor, = ue.GameplayStatics.get_all_actors_of_class(world, ue.SkeletalMeshActor)
        assert isinstance(actor, ue.DazMorphActor)
        mesh = actor.skeletal_mesh_component.skeletal_mesh_asset
        assert set(NAMES) <= set(map(str, mesh.get_all_morph_target_names()))

        # The comparison actor only exists in this unsaved editor session.
        actors = ue.get_editor_subsystem(ue.EditorActorSubsystem)
        other = actors.spawn_actor_from_class(
            ue.SkeletalMeshActor, actor.get_actor_location() + ue.Vector(0, 500, 0), actor.get_actor_rotation()
        )
        ref = other.skeletal_mesh_component
        ref.set_skeletal_mesh_asset(mesh)
        ref.set_animation_mode(ue.AnimationMode.ANIMATION_SINGLE_NODE)
        ref.set_editor_property(
            "visibility_based_anim_tick_option",
            ue.VisibilityBasedAnimTickOption.ALWAYS_TICK_POSE_AND_REFRESH_BONES,
        )
        self.results = []
        self.frames = 0
        self.done = False
        self.deadline = time.monotonic() + 360

    def start(self):
        self.level.editor_request_begin_play()
        ue.EditorPythonScripting.set_keep_python_script_alive(True)
        self.handle = ue.register_slate_post_tick_callback(self.tick)

    def finish(self):
        ue.unregister_slate_post_tick_callback(self.handle)
        ue.EditorPythonScripting.set_keep_python_script_alive(False)
        ue.SystemLibrary.quit_editor()

    def compare(self, weights):
        for component in (self.test, self.ref):
            assert tuple(component.get_morph_target(n) for n in NAMES) == weights
        points = joint_positions(self.test)
        if not self.results:
            self.base = points
            self.control = joint_positions(self.ref)
            assert all(offsets.keys() <= points.keys() for offsets in self.offsets)
        assert joint_positions(self.ref) == self.control
        errors = {}
        for bone, rest in self.base.items():
            expected = list(rest)
            for weight, offsets in zip(weights, self.offsets):
                if bone in offsets:
                    for axis, delta in enumerate(offsets[bone]):
                        expected[axis] += delta * weight
            errors[bone] = 10 * math.dist(points[bone], expected)
        worst = max(errors, key=errors.get)
        assert errors[worst] < 0.001, (weights, worst, errors[worst])
        opts = ue.GeometryScriptIsSameMeshOptions(epsilon=0.001, check_connectivity=False)
        _, same, info = surface(self.test).is_same_mesh_as(surface(self.ref), opts)
        assert same, (weights, info)
        self.results.append({
            "weights": weights,
            "left_upperarm_mm": 10 * (points["l_upperarm"][0] - self.base["l_upperarm"][0]),
            "max_joint_error_mm": errors[worst],
            "surface_matches": same,
        })

    def tick(self, dt):
        try:
            if time.monotonic() > self.deadline:
                raise TimeoutError("Width test timed out")
            if not self.level.is_in_play_in_editor():
                if self.done:
                    self.report.write_text(json.dumps(self.results, indent=2), encoding="utf-8")
                    ue.log("DazWidths PASS")
                    self.finish()
                return
            world = self.editor.get_game_world()
            if not world:
                return
            self.frames += 1
            if self.frames == 1:
                actor, = ue.GameplayStatics.get_all_actors_of_class(world, ue.DazMorphActor)
                pair = ue.GameplayStatics.get_all_actors_of_class(world, ue.SkeletalMeshActor)
                other, = [a for a in pair if a != actor]
                self.test = actor.skeletal_mesh_component
                self.ref = other.skeletal_mesh_component
                assert "UEDPIE_" in self.test.get_path_name()
                assert self.ref.skeletal_mesh_asset == self.test.skeletal_mesh_asset
            if self.frames < 35:
                return
            index, phase = divmod(self.frames - 35, 12)
            if index >= len(STATES):
                if not self.done:
                    self.done = True
                    self.level.editor_request_end_play()
                return
            weights = STATES[index]
            if phase == 0:
                if index >= len(INDIVIDUAL):
                    self.test.set_daz_widths(*weights)
                for name, value in zip(NAMES, weights):
                    if index < len(INDIVIDUAL):
                        self.test.set_morph_target(name, value, False)
                    self.ref.set_morph_target(name, value, False)
            elif phase == 7:
                self.compare(weights)
        except Exception:
            ue.log_error(traceback.format_exc())
            if self.level.is_in_play_in_editor():
                self.level.editor_request_end_play()
            self.finish()


test = WidthTest()
test.start()
