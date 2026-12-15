"""Deterministic CPU distillation of a bounded procedural terrain teacher."""
import os
for key in ("OPENBLAS_NUM_THREADS","OMP_NUM_THREADS","MKL_NUM_THREADS"):
    os.environ[key]="1"
import argparse, pathlib, struct, json
import numpy as np

def fit(root):
    rng=np.random.Generator(np.random.PCG64(893272))
    x=rng.uniform(0,1,(12288,8))
    x[:,0]=x[:,0]*2-1
    h,c,l,m,s,r,b,a=x.T
    # The coast term deepens underwater bays but strengthens exposed ridges.
    y=np.stack([.63*r*(1-.4*l)*(1-.3*b)-.64*b*(.25+.6*m)-.42*c*np.exp(-6*h*h),
       .62*(c-.45)*(1-l)+.48*b*(1-m)-.57*r*s-.22*l,
       .17+.47*a*(1-.75*s)+.16*c*(1-s)+.16*b*(1-.6*l)-.13*l-.12*r],axis=1)
    y[:,2]=(y[:,2]-.5)*2
    y=np.clip(y,-.96,.96)
    w=rng.normal(0,.22,(8,16)); d=np.zeros(16)
    v=rng.normal(0,.12,(16,3)); e=np.zeros(3)
    p=[w,d,v,e]
    mom=[np.zeros_like(i) for i in p]; sq=[np.zeros_like(i) for i in p]
    def fw(xx):
        z=xx@w+d
        q=z/(1+np.abs(z))
        return z,q,q@v+e
    for step in range(1,2501):
        ii=rng.integers(0,10000,256)
        xx=x[ii]
        z,q,result=fw(xx)
        a=2*(result-y[ii])/256
        dz=(a@v.T)/(1+np.abs(z))**2
        for j,g in enumerate([xx.T@dz,dz.sum(0),q.T@a,a.sum(0)]):
            mom[j]=.9*mom[j]+.1*g
            sq[j]=.999*sq[j]+.001*g*g
            p[j]-=.003*mom[j]/(1-.9**step)/(np.sqrt(sq[j]/(1-.999**step))+1e-8)
    expected=y[10000:]
    xval=x[10000:]
    mae=np.mean(np.abs(fw(xval)[2]-expected),axis=0)
    constant=np.mean(np.abs(y[:10000].mean(0)-expected),axis=0)
    report={"training":10000,"validation":2288,"mae_native_signed":mae.tolist(),"constant_baseline_mae":constant.tolist()}
    coeff=np.concatenate([i.ravel() for i in p])
    assets=root/"assets/planet"; assets.mkdir(exist_ok=True,parents=True)
    plain=coeff.astype("<f4")
    (root/"engine/planet/macro_weights.inc").write_text(",\n".join(f"{float(i):.9e}f" for i in plain)+"\n")
    def scalar(xx,a):
        w,d,v,e=a[:128].reshape(8,16),a[128:144],a[144:192].reshape(16,3),a[192:]
        q=[]
        for j in range(16):
            s=d[j]
            for i in range(8): s=np.float32(s+np.float32(xx[i]*w[i,j]))
            q.append(np.float32(s/(np.float32(1)+abs(s))))
        out=[]
        for j in range(3):
            s=e[j]
            for i in range(16): s=np.float32(s+np.float32(q[i]*v[i,j]))
            s=np.float32(np.clip(s,-1,1))
            out.append(s if j<2 else np.float32((s+np.float32(1))*np.float32(.5)))
        return out
    for bits,dtype in [(32,"<f4"),(16,"<f2")]:
        wp=coeff.astype(dtype)
        (assets/f"macro_fp{bits}.bin").write_bytes(struct.pack("<8sII",b"OMGMAC01",bits,len(coeff))+wp.tobytes())
        xx=xval[:64].astype(np.float32)
        ys=np.array([scalar(row,wp.astype(np.float32)) for row in xx],dtype="<f4")
        gold=np.column_stack([xx,ys]).astype("<f4")
        (assets/f"macro_golden_fp{bits}.bin").write_bytes(struct.pack("<8sI",b"OMGGLD01",len(gold))+gold.tobytes())
    (assets/"macro_training.json").write_text(json.dumps(report,indent=2)+"\n")
    print(json.dumps(report))
if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("--root",type=pathlib.Path,default=pathlib.Path(__file__).resolve().parents[1])
    fit(p.parse_args().root)
