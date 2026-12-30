"""Import the prepared Canal sound bank into the always-cooked Canal directory."""
from pathlib import Path
import sys
import unreal as u
sys.path.insert(0, str(Path(__file__).resolve().parent))
from generate_canal_audio import CUES, LOOPS

root = "/Game/PCSP/Canal/Audio"
src = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir())) / "Canal/Audio/Master"
for name in CUES:
    file = src / f"SW_{name}.wav"
    if not file.exists():
        # Recordings stay local, so another machine only holds the takes it generated.
        assert u.EditorAssetLibrary.does_asset_exist(f"{root}/SW_{name}"), file
        continue
    job = u.AssetImportTask()
    job.set_editor_properties(dict(automated=True, filename=str(file), destination_path=root,
                                   replace_existing=True, save=False))
    u.AssetToolsHelpers.get_asset_tools().import_asset_tasks([job])
    (sound,) = job.get_objects()
    assert isinstance(sound, u.SoundWave)
    sound.set_editor_property("looping", name in LOOPS)
    assert u.EditorAssetLibrary.save_loaded_asset(sound, False)
    u.log("Canal audio saved " + sound.get_path_name())
