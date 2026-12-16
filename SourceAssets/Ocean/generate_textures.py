from pathlib import Path
import numpy as np
from PIL import Image, ImageFilter
OUT = Path(__file__).resolve().parent
N = 512
def tile_noise(cells, seed):
    r = np.random.default_rng(seed); g = r.random((cells, cells))
    y, x = np.mgrid[0:N, 0:N].astype(np.float64) * cells / N
    xi, yi = np.floor(x).astype(int), np.floor(y).astype(int)
    fx, fy = x - xi, y - yi; fx = fx*fx*(3-2*fx); fy = fy*fy*(3-2*fy)
    a=g[yi%cells,xi%cells]; b=g[yi%cells,(xi+1)%cells]; c=g[(yi+1)%cells,xi%cells]; d=g[(yi+1)%cells,(xi+1)%cells]
    return (a*(1-fx)+b*fx)*(1-fy)+(c*(1-fx)+d*fx)*fy
def fbm(cells, octaves, seed, gain=.5):
    out=np.zeros((N,N)); amp=1.; norm=0.
    for i in range(octaves):
        out+=amp*tile_noise(cells*(2**i),seed+i*31); norm+=amp; amp*=gain
    return out/norm
# 1 seamless water normal map
y,x=np.mgrid[0:N,0:N].astype(np.float64)/N
h=.56*fbm(3,3,11,.5)+.29*fbm(7,3,87,.5)+.15*fbm(14,2,211,.5)+.04*np.sin(2*np.pi*(3*x+2*y))
dx=(np.roll(h,-1,1)-np.roll(h,1,1))*88.; dy=(np.roll(h,-1,0)-np.roll(h,1,0))*88.
nx,ny,nz=-dx,-dy,np.ones_like(dx); ln=np.sqrt(nx*nx+ny*ny+nz*nz)
nrm=np.stack([nx/ln*.5+.5,ny/ln*.5+.5,nz/ln*.5+.5],-1)
Image.fromarray(np.uint8(np.clip(nrm,0,1)*255),'RGB').save(OUT/'T_OceanNormal_A.png')
# 2 seamless caustic network
def caus(kx,ky,seed):
    r=np.random.default_rng(seed); ph=r.random(4)*6.283
    u=2*np.pi*(kx*x+ky*y)+ph[0]+0.62*np.sin(2*np.pi*(3*x-2*y)+ph[1])+0.25*np.sin(2*np.pi*(5*y+2*x)+ph[2])
    v=2*np.pi*(kx*y-ky*x)+ph[3]+0.62*np.sin(2*np.pi*(2*x+3*y)+ph[1])+0.25*np.sin(2*np.pi*(5*x-2*y)+ph[2])
    w=np.abs(np.sin(u)+np.sin(v))
    return np.exp(-w*4.8)
c=.55*caus(3,2,31)+.34*caus(5,-3,73)+.16*caus(7,4,127)
c=np.clip(c/1.05,0,1)
Image.fromarray(np.uint8(c*255),'L').filter(ImageFilter.GaussianBlur(.45)).save(OUT/'T_OceanCaustic.png')
# 3 foam / breakup mask
f1=fbm(8,4,503,.55); f2=fbm(20,3,701,.5); f3=fbm(6,3,909,.5)
foam=np.clip((f1*.65+f2*.35-.43)*3.1,0,1)
ridge=np.clip(1-np.abs(f2*2-1),0,1)**2.0
bub=np.clip((np.exp(-np.abs(np.sin(2*np.pi*(12*x+6*y)+f3*4)+np.sin(2*np.pi*(12*y-6*x)))*4.2)-.35)*1.7,0,1)
Image.fromarray(np.uint8(np.clip(np.stack([foam,ridge,bub],-1),0,1)*255),'RGB').save(OUT/'T_OceanFoamMask.png')
# 4 sparkle
sp=np.clip((fbm(32,3,1777,.58)-.36)*3.2,0,1)
Image.fromarray(np.uint8(sp*255),'L').save(OUT/'T_OceanSparkle.png')
print('generated')
