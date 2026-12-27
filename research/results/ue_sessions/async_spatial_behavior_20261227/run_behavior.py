"""Fixed-timestep closed-loop runs; frame speed cannot change simulated time, so runs may overlap."""
import subprocess,sys,json,time,threading
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
P=Path("D:/pcsp-bench/ue/cnzoi"); L=P/"Saved/PCSP/Logs"; O=Path(sys.argv[1]); O.mkdir(exist_ok=True)
FPS={128:30,256:30,512:20,1024:6}
cases=[tuple(map(int,c.split(','))) for c in sys.argv[3:]]  # count,seed,async
lock=threading.Lock()
def run(c):
    n,s,a=c; tag=f"n{n}_s{s}_a{a}"; log=O/f"{tag}.log"
    cmd=["E:/UE/UE_5.9/Engine/Binaries/Win64/UnrealEditor.exe",str(P/"cnzoi.uproject"),"/Game/PCSP/Maps/Map_PCSPDistrict_Portfolio",
     "-game","-WINDOWED","-ResX=320","-ResY=180","-Unattended","-NoSplash","-NoSound","-UseFixedTimeStep",f"-FPS={FPS[n]}",
     f"-PCSP_AgentCount={n}","-PCSP_MassEntityCount=0",f"-PCSP_SpawnSeed={s}","-PCSP_RunDurationSeconds=60","-PCSP_SpatialShadow",
     f"-abslog={log}",f"-ExecCmds=t.IdleWhenNotForeground 0, Slate.bAllowThrottling 0, r.VSync 0, t.MaxFPS 0, pcsp.AsyncSpatialQueries {a}"]
    with lock:
        before={p.name for p in L.iterdir()}; t=time.time(); pr=subprocess.Popen(cmd,cwd=P)
        while not (new:={p.name for p in L.iterdir()}-before) and pr.poll() is None and time.time()-t<180: time.sleep(.5)
        time.sleep(1.5)
    try: rc=pr.wait(900)
    except subprocess.TimeoutExpired: pr.kill(); rc='timeout'
    r=dict(tag=tag,n=n,seed=s,on=a,rc=rc,secs=round(time.time()-t),session=sorted(new),log=str(log),cmd=cmd)
    (O/f"{tag}.json").write_text(json.dumps(r)); print(tag,rc,r['secs'],r['session'],flush=True)
with ThreadPoolExecutor(int(sys.argv[2])) as ex: list(ex.map(run,cases))
