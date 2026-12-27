"""Capture the saved district with -RenderOffscreen -ExecutePythonScript."""
import unreal as u
from pathlib import Path
weather=u.load_asset('/Game/PCSP/Victoria/MPC_VictoriaWeather')


def set_rain(value):
    u.MaterialLibrary.set_scalar_parameter_value(sub.get_editor_world(),weather,'Rain',value)


sub=u.get_editor_subsystem(u.UnrealEditorSubsystem)
level=u.get_editor_subsystem(u.LevelEditorSubsystem)
if 'Portfolio_Visual' not in sub.get_editor_world().get_name():
    level.load_level('/Game/PCSP/Maps/Map_PCSPDistrict_Portfolio_Visual')
level.editor_set_game_view(True)
u.AutomationLibrary.finish_loading_before_screenshot()
u.EditorPythonScripting.set_keep_python_script_alive(True)
views=[('Overlook',54100,-14500,3690,104,-10),('Canal',44700,-8300,2830,86,-7),('Railway',51800,11200,2020,178,-5),('Court',56000,-1950,800,-135,10),('Spire',49900,-6700,3210,97,-8),('Arcade',47500,4590,430,36,8),('Quays',41700,700,2790,67,-7),
       ('River',40600,-6870,4390,65,-13),('Heights',56000,8800,4350,132,-12),
       ('Pavilion',34700,-450,3460,43,-9),('Avenue',49600,-12200,3880,105,-11),
       ('Bank',44900,-4950,386,85,2),('Cafe',25710,-13740,219,-128,7),
       ('Market',49030,940,164,5,3),('Tea',49140,908,156,29,4),
       ('RainMarket',49030,940,164,5,3),
       ('RainBank',44900,-4950,386,85,2),('Rain',54100,-14500,3690,104,-10),
       ('RainCourt',56000,-1950,800,-135,10)]

def tick(dt):
    global frames,task
    if task and not task.is_task_done():
        return
    frames+=1
    if frames==1:
        if not views:
            quit_editor()
            return
        name,x,y,z,yaw,pitch=views[0]
        set_rain(1. if name.startswith('Rain') else 0.)
        sub.set_level_viewport_camera_info(u.Vector(x,y,z),u.Rotator(pitch=pitch,yaw=yaw))
    if frames>=55:
        name=views.pop(0)[0]
        print('Rendering',name)
        path=str(Path(u.Paths.project_saved_dir()).resolve()/('Final'+name+'.png'))
        task=u.AutomationLibrary.take_high_res_screenshot(1920,1080,path)
        frames=0
def quit_editor():
    u.unregister_slate_post_tick_callback(handle)
    set_rain(-1.)
    u.EditorPythonScripting.set_keep_python_script_alive(False)
def run(dt):
    try:
        tick(dt)
    except Exception as exc:
        u.log_error('Capture issue '+repr(exc))
        quit_editor()
frames=0
task=None
handle=u.register_slate_post_tick_callback(run)
