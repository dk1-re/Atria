"""Build the four small Vulkan 1.0 shaders offline, without requiring an SDK.

This file assembles only the SPIR-V instructions used by this experiment.
The names beside the opcodes identify their core 1.0 equivalents. No driver
binaries are embedded. Optional "validate" uses the SDK's spirv-val.
"""
from pathlib import Path
import sys, struct, subprocess, tempfile

def string(s):
    data=s.encode('ascii')+b'\0'
    data+=b'\0'*(-len(data)%4)
    return list(struct.unpack('<%dI'%(len(data)//4),data))


def ins(op,*args):
    return [((len(args)+1)<<16)+op,*args]


class Shader:
    def __init__(self,frag=False,light=False):
        self.current=0
        self.frag=frag
        self.io=[]
        self.header=ins(17,1)                      # OpCapability Shader
        if light:self.header+=ins(17,40)           # InputAttachment
        self.std=self.new()
        self.header+=ins(11,self.std,*string('GLSL.std.450'))+ins(14,0,1)
        self.decorate=[]
        self.types=[]
        self.code=[]
        self.pointers={}
        self.constants={}
        self.void=self.decl(19)
        self.fn=self.decl(33,self.void)
        self.f=self.decl(22,32)
        self.v3=self.decl(23,self.f,3)
        self.v4=self.decl(23,self.f,4)
        self.main=self.new()
        self.code+=ins(54,self.void,self.main,0,self.fn)+ins(248,self.new())

    def new(self):
        self.current+=1
        return self.current

    def decl(self,op,*args):
        result=self.new()
        self.types+=ins(op,result,*args)
        return result

    def op(self,op,kind,*args):
        result=self.new()
        self.code+=ins(op,kind,result,*args)
        return result

    def var(self,storage,kind,location=None):
        if (storage,kind) not in self.pointers:
            self.pointers[storage,kind]=self.decl(32,storage,kind)
        v=self.new()
        self.types+=ins(59,self.pointers[storage,kind],v,storage)
        if storage in (1,3):
            self.io.append(v)
            self.decorate+=ins(71,v,30,location) if location is not None else ins(71,v,11,0)
        return v

    def store(self,dest,value):
        self.code+=ins(62,dest,value)

    def load(self,src,kind=None):
        return self.op(61,kind or self.v4,src)

    def constant(self,x):
        if x not in self.constants:
            i=self.new()
            if isinstance(x,tuple):
                self.types+=ins(44,self.v3,i,*[self.constant(v) for v in x])
            else:
                u=struct.unpack('<I',struct.pack('<f',float(x)))[0]
                self.types+=ins(43,self.f,i,u)
            self.constants[x]=i
        return self.constants[x]

    def ext(self,kind,code,*args):
        return self.op(12,kind,self.std,code,*args)

    def finish(self):
        self.code+=ins(253)+ins(56)
        entry=ins(15,4 if self.frag else 0,self.main,*string('main'),*self.io)
        if self.frag:entry+=ins(16,self.main,7)       # OriginUpperLeft
        return [0x07230203,0x10000,0,self.current+1,0]+self.header+entry+self.decorate+self.types+self.code


def vertex(quad=False):
    s=Shader()
    s.store(s.var(3,s.v4),s.load(s.var(1,s.v4,0)))   # Position
    if not quad:
        for i in (0,1):
            s.store(s.var(3,s.v4,i),s.load(s.var(1,s.v4,i+1)))
    return s.finish()


def geometry():
    s=Shader(frag=True)
    for i in (0,1):
        s.store(s.var(3,s.v4,i),s.load(s.var(1,s.v4,i)))
    return s.finish()


def lighting():
    s=Shader(frag=True,light=True)
    integer=s.decl(21,32,1)
    i2=s.decl(23,integer,2)
    zero,coord=s.new(),s.new()
    s.types+=ins(43,integer,zero,0)+ins(44,i2,coord,zero,zero)
    image=s.decl(25,s.f,6,0,0,0,2,0)                # subpassInput
    def read(index):
        v=s.var(0,image)
        s.decorate+=ins(71,v,34,0)+ins(71,v,33,index)+ins(71,v,43,index)
        return s.op(98,s.v4,s.load(v,image),coord)   # subpassLoad
    def rgb(v):return s.op(79,s.v3,v,v,0,1,2)
    def scalar(v,index):return s.op(81,s.f,v,index)
    def scale(a,b):return s.op(142,s.v3,a,b)
    def mul(a,b):return s.op(133,s.v3,a,b)
    def add(a,b):return s.op(129,s.v3,a,b)
    def prod(a,b):return s.op(133,s.f,a,b)
    def dot(a,b):return s.ext(s.f,40,s.op(148,s.f,a,b),c(0.))   # max(dot,0)
    def pow2(a,count):
        for _ in range(count):a=prod(a,a)
        return a
    c=s.constant
    one=c((1.,1.,1.))
    material,surface=read(0),read(1)
    base=rgb(material)
    packed=scalar(material,3)
    def sub(a,b):return s.op(131,s.f,a,b)
    def clamp(a):return s.ext(s.f,43,a,c(0.),c(1.))
    visibility=clamp(prod(packed,c(4./3.)))
    glow=clamp(prod(sub(packed,c(.751)),c(4.)))
    normal=s.ext(s.v3,69,s.op(131,s.v3,scale(rgb(surface),c(2.)),one))
    metal=scalar(surface,3)
    # Three view-space softbox directions and a cool floor bounce.
    diffuse=c((.075,.11,.21))
    spec=c((0.,0.,0.))
    def unit(v):
        return tuple(x/(sum(t*t for t in v)**.5) for x in v)
    for v,power in [((-.76,.82,.52),(2.65,2.4,1.9)),
                    ((1.,.24,.25),(.40,.76,1.25)),
                    ((.12,.54,-1.),(.82,1.36,2.1))]:
        l=unit(v)
        half=unit((l[0],l[1],l[2]+1.))
        ndl=dot(normal,c(l))
        diffuse=add(diffuse,scale(c(power),ndl))
        ndh=dot(normal,c(half))
        broad=pow2(ndh,4)
        sharp=pow2(broad,3)
        shine=s.op(129,s.f,prod(broad,c(.12)),prod(sharp,c(4.3)))
        spec=add(spec,scale(c(power),prod(shine,ndl)))
    # A simple view-space strip light reflection on metals. No texture reads
    # beyond the two local input attachments.
    tint=add(c((.04,.04,.04)),scale(base,metal))
    ndv=dot(normal,c((0.,0.,1.)))
    reflected=s.op(131,s.v3,scale(normal,prod(ndv,c(2.))),c((0.,0.,1.)))
    for d,color in [((-.82,.21,.65),(3.9,4.3,4.7)),((.9,.18,-.48),(.64,1.22,2.83)),
                    ((.17,.94,.44),(.67,.95,1.26)),((-.28,-.85,.7),(.4,.27,.21))]:
        band=pow2(dot(reflected,c(unit(d))),5)
        spec=add(spec,scale(c(color),band))
    lambert=scale(mul(base,diffuse),sub(c(1.),prod(c(.905),metal)))
    direct=add(lambert,mul(tint,spec))
    rim=pow2(s.op(131,s.f,c(1.),dot(normal,c((0.,0.,1.)))),2)
    direct=add(direct,scale(c((.095,.14,.21)),rim))
    hdr=add(scale(direct,prod(visibility,visibility)),scale(base,prod(glow,c(7.))))
    mapped=s.ext(s.v3,31,s.op(136,s.v3,hdr,add(hdr,one)))       # sqrt(x/(1+x))
    s.store(s.var(3,s.v4,0),s.op(80,s.v4,mapped,c(1.)))
    return s.finish()


def generate():
    output=['// Generated by make_shaders.py. SPIR-V 1.0.','#pragma once','#include <cstdint>','namespace passes {']
    for name,data in [('sceneVert',vertex()),('gbufferFrag',geometry()),
                      ('screenVert',vertex(True)),('lightFrag',lighting())]:
        if 'validate' in sys.argv:
            with tempfile.TemporaryDirectory() as tmp:
                p=Path(tmp)/(name+'.spv')
                p.write_bytes(struct.pack('<%dI'%len(data),*data))
                subprocess.run(['spirv-val','--target-env','vulkan1.0',str(p)],check=True)
        output.append('inline constexpr std::uint32_t '+name+'[]={')
        for i in range(0,len(data),10):
            output.append('    '+','.join('0x%08x'%v for v in data[i:i+10])+',')
        output.append('};')
    output.append('} // namespace passes\n')
    return '\n'.join(output)


if __name__=='__main__':
    path=Path(__file__).with_name('passes.hpp')
    content=generate()
    if 'check' in sys.argv:
        if content!=path.read_text(encoding='ascii'):raise SystemExit('Regenerate passes.hpp')
    else:path.write_bytes(content.encode('ascii'))
