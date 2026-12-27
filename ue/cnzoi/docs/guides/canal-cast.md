# Victoria • Canal ensemble

Start Play in `Map_PCSPDistrict_Portfolio_Visual`. The rooftop observer and the live simulation start together. Click the three buttons in the top right or use the shortcuts below. The presets are local to this session.

| Control | Effect |
| --- | --- |
| T | Day → Morning → Sunset → Night |
| Y | Automatic showers → Clear → Rain → Snow |
| V | Enter third-person play on the central bridge, or return to the observer |
| W A S D, either Shift, Space | Move relative to the camera, hold to run, jump |
| Right mouse drag, Q / E | Orbit the street camera, or turn with keys |
| Mouse wheel | Zoom in or out |
| Tab, Shift+Tab, F | Inspect next, previous, or follow a citizen |
| H | Hide or restore the interface |

The time and weather controls work independently. The sun, sky fill, fog and nearby lamps fade between settings. Snow settles visually on upward-facing surfaces, leaving wet patches along the rails. The cover follows the preset and clears when the snow ends. Automatic weather retains the 240-second shower loop. Day plus Auto restores the default look.

## Street HUD and sound

The top ribbon shows the live population and policy. Click the time and weather pills to cycle their presets. Return switches to the observer. The compass in the lower left tracks your position on a north-up schematic of the canal, roads and bridges. The gold pointer follows the player. The map uses Victoria's world coordinates and needs updating if the district moves.

The game uses the nine saved Sound Waves under `Content/PCSP/Canal/Audio`. No API connection or key is needed for play. Rain follows the same intensity as the precipitation shader. The market murmur follows the nearby crowd, with a 5 Hz update using cached Mass positions. Each grounded stride selects a walking or running shoe sample and a separate cloth swish. Takeoff and landing replace footfalls in the air.

### Optional sound authoring

The [ElevenLabs sound-effects skill](https://github.com/elevenlabs/skills/tree/main/sound-effects) supplies the generation parameters. Running `python tools/generate_canal_audio.py` with `ELEVENLABS_API_KEY` in the process environment spends credits for missing recordings. It skips existing WAVs in `Saved/Canal/Audio`. Generated takes can vary. Keep the checked-in Sound Waves for exact playback.

With the recordings present, run `python tools/prepare_canal_audio.py` with NumPy and SciPy, then `python tools/canal_build_mcp.py bake_audio` to import the edited WAVs. Run `verify_cast` to check the saved assets and loop flags.

## Cast

![Citizen A, player and Citizen B in the Blender preview](canal-cast.png)

The player wears a wide hat and a blue cape. Citizen A wears a beret and carries a satchel. Citizen B wears a waistcoat and tie. The three skinned meshes, skeletons and 2048 × 2048 base-colour textures are saved in `Content/PCSP/Canal`.

The supplied rigs have no animation clips. `UCanalRig` animates the imported joints at runtime, blending breathing, head turns, alternating steps and arm swing with movement speed. The player also has a sprint, tucked jump and landing. Nearby citizens gesture during interactions. Clothing follows the original skin weights and can intersect limbs during wide strides.

In street view only, close rigs ease sideways when their course intersects the player. This is a visual offset of up to 95 cm at unit scale. Navigation, selection and telemetry use the underlying Mass transform. Use observer mode for positional comparisons. Dense crossings and sharp reversals can still cause overlaps.

The visual pool promotes up to 18 nearby Mass citizens and gives the selected citizen first priority. Even stable IDs use Citizen A and odd IDs use Citizen B. Distant citizens use two reduced meshes with the same UV atlases and GPU vertex motion, grouped by costume and movement. Their arm and leg weights are transferred from the bind pose during Blender decimation. The Actor/BT debug baseline stays unchanged. Set `pcsp.CanalCast 0` **before spawning** for the previous Mass representation when comparing performance. Changing the value after spawn adjusts the near budget only. A new rendered benchmark is necessary before comparing the default with earlier results.

## Rebuild

Run from `ue/cnzoi` in this worktree. Blender's generated interchange files go to `Saved/Canal`. The game only needs the saved Unreal assets. To rebuild them, put `pcsp_maincharacter`, `pcsp_civil_1` and `pcsp_civil_2` under Downloads with the original FBX and matching .fbm texture folder. For another parent directory append `-- 'E:/path/to/models'` to the prepare command. The cast bake updates player and citizen assets independently of weather.

```powershell
python tools/canal_build_mcp.py build_editor
& 'C:/Program Files/Blender Foundation/Blender 5.2/blender.exe' -b --factory-startup --python-exit-code 1 --python tools/prepare_street_cast.py
& 'C:/Program Files/Blender Foundation/Blender 5.2/blender.exe' -b --factory-startup --python-exit-code 1 --python tools/preview_canal.py
python tools/canal_build_mcp.py bake_cast
python tools/canal_build_mcp.py verify_cast
python -B tools/test_canal_build_mcp.py
```

### Editor-independent MCP

`tools/canal_build_mcp.py` without arguments is a Python 3.10+ stdio server. The project-local `.mcp.json` entry uses the project directory as working directory. For clients using TOML, use an absolute script path in the client's server configuration. The script resolves its project from its own path. The UE root defaults to `E:/UE/UE_5.9` and can be changed with the `CNZOI_UE_ROOT` environment variable.

```toml
[mcp_servers.cnzoi-build]
command = "python"
args = ["E:/Github/pcsp-third-person/ue/cnzoi/tools/canal_build_mcp.py"]
```

Call `ue_build_pipeline` with an `operation` of `build_editor`, `bake_cast`, `bake_audio`, `bake_weather` or `verify_cast`. Poll `status` on the same session for process ID, state, log path, tail and exit code. Each server tracks one child at a time. The one-argument CLI exercises the same initialization, tool discovery and calls over stdio and waits for completion. It works without an editor listening on port 8000.

For weather changes alone, skip Blender and `bake_cast`. Run `python tools/canal_build_mcp.py bake_weather` and then `verify_cast`. The weather bake replaces the generated materials, parameter collection and precipitation field without touching map actors or character assets.

### Game smoke

```powershell
& 'E:/UE/UE_5.9/Engine/Binaries/Win64/UnrealEditor-Cmd.exe' "$PWD/cnzoi.uproject" -game -RenderOffscreen -unattended -AudioMixer -DeterministicAudio -PCSP_AudioSmoke -nop4 -ResX=1280 -ResY=720 -windowed -PCSP_CanalSmoke -abslog="$PWD/Saved/Logs/CanalGame.log"
python tools/check_canal_smoke.py
```

The offline audio test writes `Saved/BouncedWavFiles/CanalMix.wav`. The checker rejects missing events, mid-air footsteps, a stale recording, silence and clipping. For a graphics-only pass, replace `-AudioMixer -DeterministicAudio -PCSP_AudioSmoke` with `-nosound`.

Inspect `Saved/Canal/Frame1.png`, `Frame3.png`, `Jump.png`, `Frame5.png`, `Backstep.png`, `Frame7.png` and the `CanalSmoke` log entries for the morning observer, walking and jumping in sunset rain, night snow, walking toward the camera and restored citizen follow view. The checker also verifies sprint speed, airborne and grounded states, and the directions of A, D and S relative to the camera.

Add `-PCSP_WeatherStudy` beside `-PCSP_CanalSmoke` to capture four more images on the bridge before returning to follow mode. The log checker also verifies `DaySnow`, `ClearDawn`, `ClearSunset` and `ClearNight` in this mode.

On a cold shader cache, add `"-ini:Engine:[DevOptions.Shaders]:bAllowAsynchronousShaderCompiling=False"` for the capture run. Otherwise the timer can fire before the foliage, precipitation and atmosphere shaders finish. Inspect the images as well as the logged preset checks.
