# Victoria • Canal ensemble

Start Play in `Map_PCSPDistrict_Portfolio_Visual`. The rooftop observer and the live simulation start together. Click the three buttons in the top right or use the shortcuts below. The presets are local to this session.

| Control | Effect |
| --- | --- |
| T | Day → Morning → Sunset → Night |
| Y | Automatic showers → Clear → Rain → Snow |
| V | Walk as Lyra from the central bridge, or return to the observer |
| W A S D, Shift, Space | Move, run, jump |
| Q / E | Orbit the street camera |
| Tab, Shift+Tab, F | Inspect next, previous, or follow a citizen |
| H | Hide or restore the interface |

The time and weather controls work independently. The sun, sky fill, fog and nearby lamps fade between settings. Snow settles visually on upward-facing surfaces, leaving wet patches along the rails. The cover follows the preset and clears when the snow ends. Automatic weather retains the 240-second shower loop. Day plus Auto restores the default look.

## Cast

![Lyra, Iris, Bram and Celia in a Blender studio render](canal-cast.png)

Lyra wears a two-tone ivory cape, long silver hair and compass clasp. Iris carries a satchel, Bram wears a tall hat and Celia has a pleated skirt. The mesh and 2048 × 2048 atlas of each character are saved under `Content/PCSP/Canal`. Atlas alpha controls roughness and the brass mask. Use `tools/preview_canal.py` for a studio render of the FBX exports.

The character component evaluates skeletal motion at runtime. It layers breathing, blinking, gaze, stride, opposite arm swing, interaction gesture, jump and landing, then drives two-joint hair and coat chains with damped springs. These are procedural poses with no cloth collision solver. The rear hair and hems can pass through nearby geometry. No authored AnimSequence or external character pack is required.

In street view only, close rigs ease sideways when their course intersects Lyra. This is a visual offset of up to 95 cm at unit scale. Navigation, selection and telemetry use the underlying Mass transform. Use observer mode for positional comparisons. Dense crossings and sharp reversals can still cause overlaps.

The visual pool promotes up to 18 nearby Mass citizens and gives the selected citizen first priority. Stable ID modulo three determines clothing throughout a session. Other citizens use three reduced meshes with the same UV atlases and GPU vertex motion, grouped by costume and movement. Their arm and leg weights are transferred from the bind pose during Blender decimation. The Actor/BT debug baseline stays unchanged. Set `pcsp.CanalCast 0` **before spawning** for the previous Mass representation when comparing performance. Changing the value after spawn adjusts the near budget only. A new rendered benchmark is necessary before comparing the default with earlier results.

## Rebuild

Run from `ue/cnzoi` in this worktree. Blender's generated interchange files go to `Saved/Canal`. The bake overwrites the generated assets and the Victoria atmosphere material. The game only needs the saved Unreal assets.

```powershell
python tools/canal_build_mcp.py build_editor
& 'C:/Program Files/Blender Foundation/Blender 5.2/blender.exe' -b --factory-startup --python-exit-code 1 --python tools/canal_models.py
& 'C:/Program Files/Blender Foundation/Blender 5.2/blender.exe' -b --factory-startup --python-exit-code 1 --python tools/preview_canal.py
python tools/canal_build_mcp.py bake_cast
python tools/canal_build_mcp.py bake_weather
python tools/canal_build_mcp.py verify_cast
python -B tools/test_canal_build_mcp.py
```

### Editor-independent MCP

`tools/canal_build_mcp.py` without arguments is a Python 3.10+ stdio server. The project-local `.mcp.json` entry uses the project directory as working directory. For clients using TOML, use an absolute script path in the client's server configuration. The script resolves its project from its own path. The UE root defaults to `E:/UE/UE_5.9` and can be changed with the `CNZOI_UE_ROOT` environment variable.

```toml
[mcp_servers.cnzoi-build]
command = "python"
args = ["E:/Github/pcsp-canal/ue/cnzoi/tools/canal_build_mcp.py"]
```

Call `ue_build_pipeline` with an `operation` of `build_editor`, `bake_cast`, `bake_weather` or `verify_cast`. Poll `status` on the same session for process ID, state, log path, tail and exit code. Each server tracks one child at a time. The one-argument CLI exercises the same initialization, tool discovery and calls over stdio and waits for completion. It works without an editor listening on port 8000.

For weather changes alone, skip Blender and `bake_cast`. Run `bake_weather` and `verify_cast`. The weather bake replaces the generated materials, parameter collection and precipitation field without touching map actors or character assets.

### Game smoke

```powershell
& 'E:/UE/UE_5.9/Engine/Binaries/Win64/UnrealEditor-Cmd.exe' "$PWD/cnzoi.uproject" -game -RenderOffscreen -unattended -nosound -nop4 -ResX=1280 -ResY=720 -windowed -PCSP_CanalSmoke -abslog="$PWD/Saved/Logs/CanalGame.log"
python tools/check_canal_smoke.py
```

Inspect `Saved/Canal/Frame1.png`, `Frame3.png`, `Frame5.png`, `Frame7.png` and the `CanalSmoke` log entries for the morning observer, sunset rain, night snow and restored citizen follow view.

Add `-PCSP_WeatherStudy` beside `-PCSP_CanalSmoke` to capture four more images on the bridge before returning to follow mode. The log checker also verifies `DaySnow`, `ClearDawn`, `ClearSunset` and `ClearNight` in this mode.

On a cold shader cache, add `"-ini:Engine:[DevOptions.Shaders]:bAllowAsynchronousShaderCompiling=False"` for the capture run. Otherwise the timer can fire before the foliage, precipitation and atmosphere shaders finish. Inspect the images as well as the logged preset checks.
