#!/usr/bin/env python3
"""回路全体の応答の参照値を、独立した回路シミュレータ SAX で出す。

    pip install sax
    python3 sax_reference.py      # test_circuit_files.cpp の testNetwork() の数値
"""
import os

import jax
import jax.numpy as jnp
import numpy as np
import sax
import yaml

jax.config.update("jax_enable_x64", True)
# 位相の規約は exp(+j) だが |S|² は同じ
def wg(*, wl=1.55, length=10.0, **kw):
    lam=wl*1e3; l0=1550.0; n0=2.44; ng=4.2
    n=n0+(n0-ng)*(lam-l0)/l0
    a=2.0*np.log(10)/10*100
    return sax.reciprocal({("in0","out0"):jnp.exp(2j*jnp.pi*n*length*1e-6/(lam*1e-9)-a*length*1e-6/2)})
def two(a,b):
    def f(*,wl=1.55,length=10.0):
        t=wg(wl=wl,length=length)[("in0","out0")]
        return sax.reciprocal({(a,b):t})
    return f
def split(*,wl=1.55):
    k=jnp.sqrt(0.5)*jnp.ones_like(wl); return sax.reciprocal({("o1","o2"):k,("o1","o3"):k})
def cpl(*,wl=1.55,ratio=0.5):
    o=jnp.ones_like(wl); t=jnp.sqrt(1-ratio)*o;k=1j*jnp.sqrt(ratio)*o
    return sax.reciprocal({("in1","out1"):t,("in2","out2"):t,("in1","out2"):k,("in2","out1"):k})
wl=np.array([1.54,1.5437,1.55,1.5562,1.56])
n=yaml.safe_load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'mzi.yml')))
inst={k:{"component":"split" if v["component"].startswith("mmi") else "two","settings":{} if v["component"].startswith("mmi") else {"length":float(v["info"]["length"])}} for k,v in n["instances"].items()}
net={"instances":inst,"nets":[{"p1":x["p1"],"p2":x["p2"]} for x in n["nets"]],"ports":n["ports"]}
c,_=sax.circuit(net,{"split":split,"two":two("o1","o2")})
s=sax.sdict(c(wl=wl)); print("mzi",["%.12g"%abs(x)**2 for x in np.broadcast_to(s[("o1","o2")],wl.shape)])
# 結合した 2 つのリング (アド・ドロップ) と、その後ろの分岐
I={"c1":{"component":"cpl","settings":{"ratio":0.2}},"c2":{"component":"cpl","settings":{"ratio":0.05}},"c3":{"component":"cpl","settings":{"ratio":0.2}},
 "a1":{"component":"two","settings":{"length":60.0}},"a2":{"component":"two","settings":{"length":70.0}},
 "b1":{"component":"two","settings":{"length":61.0}},"b2":{"component":"two","settings":{"length":72.0}},
 "y":{"component":"split"},"d":{"component":"two","settings":{"length":33.0}}}
N=["c1,out2:a1,o1","a1,o2:c2,in1","c2,out1:a2,o1","a2,o2:c1,in2","c2,out2:b1,o1","b1,o2:c3,in1","c3,out1:b2,o1","b2,o2:c2,in2","c3,out2:d,o1","d,o2:y,o1"]
net={"instances":I,"nets":[dict(p1=x.split(":")[0],p2=x.split(":")[1]) for x in N],"ports":{"in":"c1,in1","thru":"c1,out1","o2":"y,o2","o3":"y,o3","add":"c3,in2"}}
c,_=sax.circuit(net,{"split":split,"two":two("o1","o2"),"cpl":cpl})
s=sax.sdict(c(wl=wl))
for p in ("thru","o2","add"): print(p,["%.12g"%abs(x)**2 for x in np.broadcast_to(s.get(("in",p),0),wl.shape)])
