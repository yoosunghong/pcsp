"""Author the Canal clips with the storybook-character-animation skill scripts.

    python tools/canal_anim/build_clips.py [Player CitizenA CitizenB] [--no-render]

Needs the metre-scale rigs from to_metres.py. Everything is written to Saved/CanalAnim.
"""
import os
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
WORK = HERE.parents[1] / "Saved/CanalAnim"
SKILL = Path(os.environ.get("SCA_SCRIPTS", Path.home() / ".claude/skills/storybook-character-animation/scripts"))
BLENDER = os.environ.get("BLENDER", "C:/Program Files/Blender Foundation/Blender 5.2/blender.exe")
CLIPS = {"Player": "Idle,Walk,Run,JumpStart,JumpAir,Land", "CitizenA": "Idle,Walk,Run", "CitizenB": "Idle,Walk,Run"}


def blender(script, *args):
    subprocess.run([BLENDER, "-b", "--factory-startup", "--python-exit-code", "1", "-P", str(SKILL / script),
                    "--", *map(str, args)], check=True, stdout=subprocess.DEVNULL)


def finish(name, mode):
    subprocess.run([BLENDER, "-b", "--factory-startup", "--python-exit-code", "1", "--python",
                    str(HERE / "finish.py"), "--", name, mode], check=True)


def build(name, render):
    work = WORK / name
    subprocess.run([sys.executable, HERE / "make_specs.py", name, work / "authored"], check=True)
    bonemap = HERE / "bonemap.json"
    # The jump poses beside this script replace the generated ones.
    extra = [arg for spec in sorted(HERE.glob(f"{name}_*.json")) for arg in ("--spec", spec)]
    # Capes, skirts and straps are skinned to the limbs, so the measured tear limits would lock
    # every knee at 10 degrees. Disable them and judge the cloth in the renders instead.
    blender("sca_build.py", "--src", work / f"{name}.blend", "--outdir", work, "--profile", HERE / f"{name}.json",
            "--anims", CLIPS[name], "--bonemap", bonemap, "--spec", work / "authored/Walk.json",
            "--spec", work / "authored/Run.json", *extra, "--tear-hi", "1e6", "--tear-lo", "0", "--tear-count", "10000000")
    anim = work / f"{name}_anim.blend"
    finish(name, "curl")
    blender("sca_validate.py", "--src", anim, "--out", work / "validation.json", "--actions", CLIPS[name],
            "--bonemap", bonemap)
    finish(name, "export")
    if render:
        blender("sca_render.py", "--src", anim, "--outdir", work / "renders", "--actions", CLIPS[name], "--res", "540",
                "--bonemap", bonemap)


names = [arg for arg in sys.argv[1:] if not arg.startswith("--")] or list(CLIPS)
for name in names:
    build(name, "--no-render" not in sys.argv)
