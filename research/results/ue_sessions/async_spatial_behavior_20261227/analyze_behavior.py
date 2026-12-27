import json,glob,re,sys,collections
import numpy as np, onnxruntime as ort
from pathlib import Path
R=Path("D:/pcsp-bench/ue/cnzoi"); SP=Path(sys.argv[1]); L=R/"Saved/PCSP/Logs"
E=json.load(open(R/"Content/PCSP/Data/persona_embeddings.json"))["embeddings"]
E={int(k):v for k,v in E.items()} if isinstance(E,dict) else {i+1:v for i,v in enumerate(E)}
so=ort.SessionOptions(); so.intra_op_num_threads=2
S=ort.InferenceSession(str(R/"Content/PCSP/Models/pcsp_actor.onnx"),so); names=[i.name for i in S.get_inputs()]
def logits(o,p):
    o=np.asarray(o,np.float32);p=np.asarray(p,np.float32)
    try: return S.run(None,{names[0]:o,names[1]:p})[0]
    except Exception: return np.vstack([S.run(None,{names[0]:a[None],names[1]:b[None]})[0] for a,b in zip(o,p)])
def sm(x): x=np.exp(x-x.max(1,keepdims=True)); return x/x.sum(1,keepdims=True)
tv=lambda a,b: .5*np.abs(a-b).sum(1)
def pick(p,u): return np.minimum((np.cumsum(p,1)<u[:,None]).sum(1),19)
rng=np.random.default_rng(0); out={}; beh=collections.defaultdict(list); 
pairs=collections.defaultdict(list)
for f in sorted(SP.glob("n*.json")):
    m=json.loads(f.read_text()); assert m['rc']==0 and len(m['session'])==1,m['tag']
    sh=collections.defaultdict(list)
    for line in open(m['log'],encoding='utf-8',errors='replace'):
        if 'PCSP_SHADOW ' in line:
            r=json.loads(line.split('PCSP_SHADOW ',1)[1]); sh[r['name']].append(r)
    ev=collections.Counter(); act=collections.Counter(); arr=collections.Counter(); dn=0; cat=collections.Counter()
    for a in (L/m['session'][0]).glob("agent_p*.jsonl"):
        nm=re.sub(r'^agent_p\d+_','',a.stem); rows=[json.loads(x) for x in open(a,encoding='utf-8')]
        dec=[r for r in rows if r.get('event')=='decision']; s=sh[nm]
        assert len(dec)==len(s),(m['tag'],nm,len(dec),len(s))
        for r in rows:
            ev[r['event']]+=1
            if r['event']=='interaction_complete': cat[r['category']]+=1
        for d,q in zip(dec,s):
            assert abs(d['t']-q['t'])<2e-3; act[d['action']]+=1
            pairs[(m['n'],m['on'])].append((d,q))
    occ=collections.Counter()
    for x in open(L/m['session'][0]/"zone_occupancy.jsonl"):
        z=json.loads(x)
        if z['t']>10: occ[z['category']]+=z['occupants']
    beh[(m['n'],m['on'])].append(dict(seed=m['seed'],ev=ev,act=act,cat=cat,occ=occ))
for k,ps in sorted(pairs.items()):
    A=np.array([d['obs'] for d,_ in ps]); G=np.array([q['obs'] for _,q in ps]); P=np.array([E[d['persona_id']] for d,_ in ps])
    log=np.array([d['logits'] for d,_ in ps]); la=logits(A,P); err=np.abs(la-log).max()
    oth=[i for i in range(33) if i!=19 and i<24]; assert np.array_equal(A[:,oth],G[:,oth])
    used=np.array([q['used'] for _,q in ps],bool); print("\n==",k,"decisions",len(ps),"used async",used.sum(),"| offline vs engine logits max err",round(float(err),4))
    if k[1]==0:
        print(" control: async off, neighbour/count inputs equal legacy shadow:",np.array_equal(A,G)); 
        F=G.copy();F[:,19]=np.clip(np.array([q['cnt_now'] for _,q in ps])/10,0,1); base=sm(logits(G,P)); late=np.array([d['t']>1.5 for d,_ in ps])
        t=tv(base,sm(logits(F,P)))[late]; print(" yardstick: legacy own 0-0.5s count staleness: count differs %.1f%%, mean TV %.4f"%(100*(np.abs(F[late,19]-G[late,19])>.05).mean(),t.mean())); continue
    A,G,P=A[used],G[used],P[used]; q=[x for u,(_,x) in zip(used,ps) if u]
    na=np.array([x['n_async'] for x in q]); miss=na<3
    nb_same=np.array([{tuple(a[24+3*i:26+3*i]) for i in range(3)}=={tuple(g[24+3*i:26+3*i]) for i in range(3)} for a,g in zip(A,G)])
    order=(A[:,24:]==G[:,24:]).all(1); stale=~miss&~nb_same
    pa,pg=sm(logits(A,P)),sm(logits(G,P)); fix=A.copy(); fix[miss,24:]=G[miss,24:]; pf=sm(logits(fix,P))
    cn=G.copy(); cn[:,19]=A[:,19]; pc=sm(logits(cn,P)); F=G.copy();F[:,19]=np.clip(np.array([x['cnt_now'] for x in q])/10,0,1); pF=sm(logits(F,P))
    u=rng.random((200,len(A)));  flip=lambda x,y:100*np.mean([(pick(x,v)!=pick(y,v)).mean() for v in u])
    t=tv(pa,pg)
    print(f" missing neighbour {100*miss.mean():.2f}% | same 3 {100*nb_same.mean():.1f}% exact order {100*order.mean():.1f}% | full but different {100*stale.mean():.1f}% | count(obs19) equal {100*(A[:,19]==G[:,19]).mean():.1f}%, mean abs diff {10*np.abs(A[:,19]-G[:,19]).mean():.3f} agents")
    print(f" TV async-legacy mean {t.mean():.4f} p95 {np.quantile(t,.95):.4f} max {t.max():.3f} | same-draw action flips {flip(pa,pg):.2f}% | argmax flips {100*(pa.argmax(1)!=pg.argmax(1)).mean():.2f}%")
    print(f"   within missing: TV {t[miss].mean() if miss.any() else 0:.4f} flips-share {t[miss].sum()/t.sum():.2f}; missing filled: TV {tv(pf,pg).mean():.4f} flips {flip(pf,pg):.2f}%; count only: TV {tv(pc,pg).mean():.4f}")
    print(f"   yardstick legacy fresh-count TV {tv(pF,pg).mean():.4f} flips {flip(pF,pg):.2f}%")
    dm=pa.mean(0)-pg.mean(0); i=np.abs(dm).argsort()[::-1][:4]; print("   mean action prob shift, pct points:",{int(j):round(100*float(dm[j]),2) for j in i},"aggregate TV",round(float(.5*np.abs(dm).sum()),5))
nz=lambda c:{k:v/sum(c.values()) for k,v in c.items()}
def d(a,b): a,b=nz(a),nz(b); return .5*sum(abs(a.get(k,0)-b.get(k,0)) for k in set(a)|set(b))
print("\nCLOSED LOOP")
for n in sorted({k[0] for k in beh}):
    off={b['seed']:b for b in beh[(n,0)]}; on={b['seed']:b for b in beh[(n,1)]}; ss=sorted(set(off)&set(on))
    for e in ('decision','interaction_complete','move_failed'):
        o=np.array([off[s]['ev'][e] for s in ss]);w=np.array([on[s]['ev'][e] for s in ss]); df=w-o
        print(n,e,'off',o.tolist(),'on',w.tolist(),'mean diff %.1f%%'%(100*df.mean()/max(o.mean(),1)),'paired t',round(float(df.mean()/(df.std(ddof=1)/len(df)**.5)),2) if len(ss)>1 and df.std() else '-')
    for w in ('act','cat','occ'):
        same=[d(on[s][w],off[s][w]) for s in ss]; oo=[d(off[a][w],off[b][w]) for a in ss for b in ss if a<b]
        po=sum((off[s][w] for s in ss),collections.Counter());pn=sum((on[s][w] for s in ss),collections.Counter())
        a,b=nz(po),nz(pn); print(n,w,'TV on-vs-off same seed',np.round(same,3).tolist(),'| off-vs-off other seeds mean',round(float(np.mean(oo)),3) if oo else '-','| pooled',round(d(po,pn),4), {k:(round(100*a.get(k,0),1),round(100*b.get(k,0),1)) for k,_ in po.most_common(6)})
