# Victorian canal district

![Golden light across the tea carts and wet setts of the east boulevard](victorian-market.png)

Open `/Game/PCSP/Maps/Map_PCSPDistrict_Portfolio_Visual` in UE 5.9 and start Play to see the rooftop view. Allow shader and distance field compilation to finish on the first launch. The scene uses World Partition external actors. Keep the matching files in `Content/__ExternalActors__` and `Content/__ExternalObjects__` together with `Content/PCSP/Victoria`.

[Boulevard in rain](victorian-market-rain.png) · [Rooftop start](victorian-city.png) · [Arcade detail](victorian-arcade.png) · [Canal](victorian-bank.png) · [Canal in rain](victorian-rain.png)

To frame the street view above, set the editor camera to XYZ (49030, 940, 164), yaw 5° and pitch 3°. The capture script includes this view as `Market` and `RainMarket`.

## Art controls

- Edit the profiles, facade modules, window surrounds, roof details, tree crowns and ironwork in `tools/victorian_geometry.py`. Dimensions are in centimetres.
- Edit the palette choices, storey counts and placement in `tools/build_victorian_city.py`. Additional storefront locations are in `tools/victorian_lots.py`. The editor bakes 38 district meshes, nine district materials, shared parameter collections and the map actors. The game loads the saved packages directly.
- Edit the material graph builders and custom HLSL in `tools/victorian_materials.py`. `M_PaintedStone` reads linear RGB from the mesh and uses vertex alpha to distinguish masonry, panes, brass, canvas and wood. Keep the alpha values from `Mesh.face` when modifying the kit. `SUN_AZIMUTH` and `SUN_ELEVATION` control the saved light, façade shading and canal highlights together. The audit checks the resulting rotation. In Play, the Sunset preset in ACanalWeather uses the same orientation and updates MPC_Canal.ToSun. Press T twice from Day to see the golden-hour lighting.
- The promenade runs east along Y = 0. `promenade()` places eight tea carts, six pairs of standards with overhead festoons and six distant balloons. Each foot has its own collision and obstacle bounds. The spans and balloons are visual only. Keep their actor groups separate when moving the booths.
- `PCSP_City/Victoria/Vista`, `Skyline` and `Backdrop` contain scenery beyond the simulated blocks. Those meshes have collision and shadow casting disabled. Tree trunks and viaduct piers have separate simple collision. The 144 existing surface actors retain the road elevations, crossing widths, canal and bridge decks.
- The elevated railway and astronomical crown are static exterior scenery. Interaction markers remain available in the editor and are hidden in Game View and Play.

## Weather and lighting

[Snow at night](victoria-snow-night.png) · [Rain at sunset](victoria-rain-sunset.png)

In Play, **T** cycles Day, Morning, Sunset and Night. **Y** independently
cycles Auto, Clear, Rain and Snow. **V** enters street view. See the
[Canal ensemble guide](canal-cast.md) for controls and asset regeneration.
The atmosphere graph now also reads `/Game/PCSP/Canal/MPC_Canal`.

- `MPC_VictoriaWeather.Rain` is shared by all surface and atmosphere materials. The default of -1 gives a 240-second loop. A shower starts around 85 seconds, reaches full intensity around 107 seconds and ends around 155 seconds. Paving stays damp as the shower clears. In Blueprints use Set Scalar Parameter Value on the collection to force dry weather (0), a shower (1) or an intermediate intensity. Reset to -1 for the automatic cycle.
- In Play, `ACanalWeather` shows one depth-tested translucent mesh during showers and snowfall. Its vertex shader wraps three seeded volumes around the camera. Edit `tools/victorian_precipitation.py` and run `python tools/canal_build_mcp.py bake_weather` to regenerate it. Falling particles pass behind opaque geometry. There is no roof collision or indoor shelter test.
- Powder coverage uses world position, slope, joints and distance to tram rails. This is a material blend with the selected weather. There is no persistent snow depth or footprint simulation. Stone joints, puddles, ripples, reflections and moving foliage are shaded on the meshes. Reflections depend on on-screen geometry. The canal is a shaded surface without fluid simulation.
- `M_Linden` masks individual leaf silhouettes and bends weighted branch tips. `M_Steam` projects drifting puffs from recorded chimney pot positions. The lighting rig uses cloud shadows, volumetric fog, ambient occlusion and an unbound post-process volume. The automatic shower changes shading, tint and wind. The local Visual map rig changes sun direction, angular size, intensity, sky fill and fog. It reuses up to twelve warm lights on nearby bridge and street fixtures.
- The playable district includes 74 principal buildings, 26 pairs of café tables, 27 flower stalls, 268 trees and three decorated bridge crossings. The placement pass varies heights with a coordinate seed. Keep the 105 cm interaction clearance when moving a plot.

## Rebuild and check

Run from `ue/cnzoi` in PowerShell. The first commandlet overwrites generated meshes, materials, placement and lighting. To check the saved scene alone, run just the verification commandlet.

```powershell
$editor = 'E:/UE/UE_5.9/Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
& $editor "$PWD/cnzoi.uproject" -unattended -nop4 -nullrhi -run=pythonscript -script="$PWD/tools/build_victorian_city.py"
& $editor "$PWD/cnzoi.uproject" -unattended -nop4 -nullrhi -run=pythonscript -script="$PWD/tools/verify_victorian_city.py"
```

For sunset and wet paving previews with the saved settings, run the editor capture script. Images are written to `Saved/Final*.png`. Falling particles are visible in Play. The script sets transient weather values in the capture world and restores automatic weather on exit.

```powershell
& $editor "$PWD/cnzoi.uproject" -RenderOffscreen -unattended -nop4 -nosound -ExecutePythonScript="$PWD/tools/capture_victorian_city.py"
```

The placement code keys actors by group and coordinates. When changing those keys, check the retired external package names in `Saved/victoria-retired.txt` if emitted. A commandlet can leave old actor files on disk after an editor deletion. Review those packages before removing leftovers and rerun verification in a fresh process.

The audit writes `Saved/victoria-audit.json` and checks building and scenery counts, material references, navigation bounds and slot clearance. Run a rendered game with `-PCSP_CityRouteAudit` to check actual travel, then run `python tools/validate_mass_navigation.py <trajectory-directory>`. The older dieselpunk tools describe the removed kit and cannot rebuild this map.
