"""Paired sign-flip test: is the pooled on/off difference larger than swapping labels within seeds gives?"""
import json,sys,itertools,collections
from pathlib import Path
import numpy as np
SP=Path(sys.argv[1]); L=Path("D:/pcsp-bench/ue/cnzoi/Saved/PCSP/Logs"); D=collections.defaultdict(dict)
for f in SP.glob("n*.json"):
    m=json.loads(f.read_text()); c={'act':collections.Counter(),'cat':collections.Counter()}
    for a in (L/m['session'][0]).glob("agent_p*.jsonl"):
        for x in open(a,encoding='utf-8'):
            r=json.loads(x)
            if r['event']=='decision': c['act'][r['action']]+=1
            elif r['event']=='interaction_complete': c['cat'][r['category']]+=1
    D[(m['n'],m['seed'])][m['on']]=c
for n in (128,256,512,1024):
    ss=sorted(s for k,s in D if k==n)
    for w in ('act','cat'):
        ks=sorted({k for s in ss for o in (0,1) for k in D[(n,s)][o][w]})
        X=np.array([[[D[(n,s)][o][w][k] for k in ks] for o in (0,1)] for s in ss],float)
        def T(sg):
            a=sum(X[i][int(g)] for i,g in enumerate(sg)); b=sum(X[i][1-int(g)] for i,g in enumerate(sg)); return .5*abs(a/a.sum()-b/b.sum()).sum()
        obs=T([0]*len(ss)); al=[T(g) for g in itertools.product((0,1),repeat=len(ss))]
        print(n,w,'pooled TV',round(obs,4),'exact p',round(np.mean([x>=obs-1e-12 for x in al]),3),'(min possible %.3f)'%(2/len(al)))
        P=X/X.sum(2,keepdims=True); d=100*(P[:,1]-P[:,0])
        if n==128:
            for j in np.argsort(-abs(d.mean(0)))[:4]: print('   ',ks[j],'per-seed diff pp',d[:,j].round(1).tolist())
