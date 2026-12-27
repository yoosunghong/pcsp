"""Import the prepared Canal sound bank into the always-cooked Canal directory."""
from pathlib import Path
import unreal as u

root = "/Game/PCSP/Canal/Audio"
src = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir())) / "Canal/Audio/Master"
for name in ("Rain", "Crowd", "WalkL", "WalkR", "RunL", "RunR", "Jump", "Land", "Cloth"):
    file = src / f"SW_{name}.wav"
    assert file.exists(), file
    job = u.AssetImportTask()
    job.set_editor_properties(dict(automated=True, filename=str(file), destination_path=root,
                                   replace_existing=True, save=False))
    u.AssetToolsHelpers.get_asset_tools().import_asset_tasks([job])
    (sound,) = job.get_objects()
    assert isinstance(sound, u.SoundWave)
    sound.set_editor_property("looping", name in ("Rain", "Crowd"))
    assert u.EditorAssetLibrary.save_loaded_asset(sound, False)
    u.log("Canal audio saved " + sound.get_path_name())
