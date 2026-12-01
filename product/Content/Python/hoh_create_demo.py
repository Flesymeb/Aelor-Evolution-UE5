"""Run inside UE via hoh-unreal prepare-scene. A visual starter, not a game."""
import unreal

MAP = "/Game/Maps/HoHEntry"
if unreal.EditorAssetLibrary.does_asset_exist(MAP):
    raise RuntimeError("HoHEntry already exists; refusing to replace an existing level")
levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
if not levels.new_level(MAP):
    raise RuntimeError("Could not create HoHEntry")

def mesh(label, asset, location, scale):
    actor = actors.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(*location))
    actor.set_actor_label(label)
    actor.static_mesh_component.set_static_mesh(unreal.load_asset(asset))
    actor.set_actor_scale3d(unreal.Vector(*scale))
    return actor

mesh("Ground", "/Engine/BasicShapes/Cube.Cube", (0, 0, -50), (30, 30, 1))
mesh("MaterialPreview", "/Engine/BasicShapes/Sphere.Sphere", (0, 0, 100), (2, 2, 2))
mesh("Landmark", "/Engine/BasicShapes/Cube.Cube", (500, 300, 150), (2, 2, 3))
sun = actors.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0, 0, 800))
sun.set_actor_rotation(unreal.Rotator(-35, -25, 0), False)
actors.spawn_actor_from_class(unreal.SkyAtmosphere, unreal.Vector(0, 0, 0))
actors.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0, 0, 300))
actors.spawn_actor_from_class(unreal.PlayerStart, unreal.Vector(-500, 0, 120))
if not levels.save_current_level():
    raise RuntimeError("Could not save HoHEntry")
print("HOH_UNREAL_SCENE_CREATED=" + MAP)
