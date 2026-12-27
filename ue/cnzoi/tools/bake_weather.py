"""Regenerate the shared Victoria weather assets without rebuilding the district or cast."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import victorian_materials as vm
import victorian_precipitation as precipitation

vm.make_materials(rebuild_steam=False)
field=vm.material('M_Precipitation',vm.weather_collection(),glow=vm.WEATHER+precipitation.COLOR,kind='field')
precipitation.build_field(vm.ROOT,field)
vm.u.log('Victoria weather bake PASS')
