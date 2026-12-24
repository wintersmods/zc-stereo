"""Runs the speaker app in LuaJIT with a mocked CSP API. Usage: python3 test_speakers.py <speakers.lua> <output.png>"""
import os, sys
from lupa.luajit21 import LuaRuntime
from PIL import Image, ImageDraw, ImageFont
APP, OUT = sys.argv[1:3]
MOCK = '''
ffi=require('ffi') NOW=0 os.preciseClock=function() return NOW end
local V={} V.__index=V
V.__sub=function(a,b) return vec3(a.x-b.x,a.y-b.y,a.z-b.z) end
function V.dot(a,b) return a.x*b.x+a.y*b.y+a.z*b.z end
function V.clone(a) return vec3(a.x,a.y,a.z) end
function V.set(a,x,y,z) a.x,a.y,a.z=x,y,z return a end
function V.normalize(a) local l=math.sqrt(a:dot(a)) assert(l>0) return a:set(a.x/l,a.y/l,a.z/l) end
vec3=function(x,y,z) return setmetatable({x=x or 0,y=y or 0,z=z or 0},V) end
vec2=function(x,y) assert(x==x and y==y) return {x=x,y=y} end
rgbm=function(r,g,b,m) return {r=r,g=g,b=b,mult=m} end
local strict=function(n) return {__index=function(_,k) error('unknown '..n..'.'..tostring(k)) end} end
local at=vec3(100,5,200)
local M={side=vec3(1,0,0),up=vec3(0,1,0)}
function M:transformPoint(p) return vec3(p.x+at.x,p.y+at.y,p.z+at.z) end
function M:transformPointTo(d,p) d:set(p.x+at.x,p.y+at.y,p.z+at.z) end
function M:transformVectorTo(d,p) d:set(p.x,p.y,p.z) end
CAR={position=at,bodyTransform=M,velocity=vec3(),driverEyesPosition=vec3(-0.36*LEFT,1.1,-0.1),wheels={[0]={position=vec3(100+0.7*LEFT,5,201)}}}
EVENTS={} LAUNCHES={} INSIDE=true STORE={}
ac=setmetatable({getCar=function() return CAR end,getCarID=function() return 's13' end,dirname=function() return 'C:/apps/ZCStereo' end,
 AudioDSP={LowPass='lowpass',HighPass='highpass'},isInteriorView=function() return INSIDE end,
 currentlyPlaying=function() return {sourceID='AppleInc.AppleMusicWin_nzyj5cx40ttqa!App'} end,
 stringToFFIStruct=function(s,d,n) assert(#s<n) ffi.copy(d,s) end,onRelease=function(f) RELEASE=f end,
 storage=function(t,p) p=p or '' return setmetatable({},{__index=function(_,k) assert(t[k]~=nil,k) local v=STORE[p..k] if v==nil then v=t[k] end return v end,
   __newindex=function(_,k,v) assert(type(v)==type(t[k]),k) STORE[p..k]=v end}) end,
 writeMemoryMappedFile=function(n,l) assert(n=='ZCStereo.Control') MMF=ffi.new('struct {'..l..'}') assert(ffi.sizeof(MMF)==232) return MMF end},strict'ac')
ac.AudioEvent={fromFile=function(p) local e={params=p,dsp={},pos=vec3()} EVENTS[#EVENTS+1]=e
  function e:setVolumeMultipliers(...) e.mult={...} return e end
  function e:setDSPParameter(d,k,v) e.dsp[d..'/'..k]=v return e end
  function e:setPosition(p,d,u,v) e.pos=p:clone() e.dir=d:clone() return e end
  function e:dispose() e.gone=true end return e end}
os.runConsoleProcess=function(p,cb) LAUNCHES[#LAUNCHES+1]=p.filename assert(p.assignJob==false) CB=cb end
render=setmetatable({on=function(_,f) DRAW=f end,DepthMode={Off=2},setDepthMode=function() end,debugSphere=function(p,r,c) SPHERES=SPHERES+1 end},strict'render') SPHERES=0
local cur local id
CLICK=nil DRAG=nil DRAGX=0
ui=setmetatable({Alignment={Start=-1,Center=0,End=1},windowSize=function() return vec2(W,H) end,getCursorY=function() return 22 end,setCursor=function(p) cur=p end,
 invisibleButton=function(i,s) id=i emit('hit',i,cur.x,cur.y,cur.x+s.x,cur.y+s.y) return CLICK==i end,
 itemHovered=function() return false end,itemActive=function() return DRAG==id end,mouseLocalPos=function() return vec2(DRAGX,0) end,
 pushDWriteFont=function() end,popDWriteFont=function() end,
 dwriteDrawTextClipped=function(t,s,a,b,h,v,wr,c) emit('text',t,s,a.x,a.y,b.x,b.y,h,c) end,
 drawRectFilled=function(a,b,c,r) emit('rect',a.x,a.y,b.x,b.y,c,r or 0) end},strict'ui')
script={}'''
class App:
    def __init__(s, left=1, w=460, h=600):
        s.ops = []; s.w, s.h = w, h; s.L = LuaRuntime(unpack_returned_tuples=True); g = s.g = s.L.globals()
        g.LEFT, g.W, g.H = left, w, h; g.emit = lambda *a: s.ops.append(a); s.L.execute(MOCK); s.L.execute("package.path='%s/?.lua'" % os.path.dirname(os.path.abspath(APP))); g.SPEAKERS = s.L.eval("require('speakers')")
    def step(s, t=0.1, helper=True, n=1):
        for _ in range(n):
            s.g.NOW += t
            if helper: s.L.execute('MMF.helperBeat=MMF.helperBeat+1')
            s.g.script.update(t)
    def frame(s, click=None, drag=None, x=0):
        s.ops.clear(); s.g.CLICK, s.g.DRAG, s.g.DRAGX = click and '##' + click, drag and '##' + drag, x; s.g.script.windowSpeakers(.01); s.g.CLICK = s.g.DRAG = None
        for o in s.ops:
            b = o[2:6] if o[0] == 'hit' else o[3:7] if o[0] == 'text' else None
            if b: assert b[0] >= 0 and b[1] >= 22 and b[2] <= s.w + .01 and b[3] <= s.h + .01, o
    def mem(s, name): return s.L.eval('tonumber(MMF.%s)' % name)
    def events(s): return [e for e in s.g.EVENTS.values() if not e.gone]
    def said(s, part): return any(o[0] == 'text' and part in o[1] for o in s.ops)
    def draw(s):
        im = Image.new('RGB', (s.w, s.h), (20, 20, 20)); d = ImageDraw.Draw(im); col = lambda c: tuple(min(255, int(255 * v)) for v in (c.r, c.g, c.b))
        for o in s.ops:
            if o[0] == 'rect': d.rounded_rectangle(o[1:5], o[6], fill=col(o[5]))
            if o[0] == 'text':
                _, t, z, x1, y1, x2, y2, ha, c = o; F = ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf', max(1, round(z * .88))); l = F.getlength(t)
                d.text((x1 if ha == -1 else (x1 + x2 - l) / 2 if ha == 0 else x2 - l, (y1 + y2) / 2 - z * .55), t, font=F, fill=col(c))
        return im
# switched off: nothing is launched or captured
a = App(); a.g.SPEAKERS.setPauseOnQuit(False); a.frame('on'); a.step(n=100, helper=False); a.frame(); assert not len(a.g.LAUNCHES) and a.mem('enabled') == 0 and a.said('Off')
# on without the window ever being opened
b = App(); b.step(helper=False); assert len(b.g.LAUNCHES) == 1 and b.mem('enabled') == 1
# on: helper launched once, retried after 8 s, sound sources made only when it answers
a.frame('on'); a.step(helper=False, n=50); assert len(a.g.LAUNCHES) == 1 and not a.events() and a.mem('enabled') == 1; a.step(helper=False, n=40); assert len(a.g.LAUNCHES) == 2
a.step(n=5); ev = a.events(); assert len(ev) == 5 and [e.params.stream.name for e in ev] == ['ZCStereo.%d' % i for i in range(1, 6)] and ev[0].params.stream.size == 64 + 48 * 1024 * 4
assert a.L.eval('ffi.string(MMF.source)').startswith('AppleInc'); a.L.execute('MMF.state=3'); a.L.execute("ffi.copy(MMF.player,'applemusic')"); a.frame(); assert a.said('Playing applemusic'); shot = a.draw()
# left speakers are on the left whichever way the axis runs, and all face inwards
for left in (1, -1):
    b = App(left); b.step(n=5); e = b.events()
    for i, side in enumerate((1, -1, 1, -1)): dx = (e[i].pos.x - 100) * left; assert dx * side > 0.4 and e[i].dir.x * left * side < 0
    assert e[0].pos.z > e[2].pos.z
# outside the car it is muffled; tone buttons work
a.g.INSIDE = False; a.step(); assert ev[0].dsp['0/0'] == 700; a.g.INSIDE = True; a.frame('tone1'); a.step(); assert ev[0].dsp['0/0'] == 4500 and ev[0].dsp['1/0'] == 220
# moving one moves its partner, and it is kept
a.frame(drag='up', x=a.w - 10); a.step(); assert abs(ev[0].pos.y - ev[1].pos.y) < 1e-6 and ev[0].pos.y > 6.4 and abs(ev[0].pos.x + ev[1].pos.x - 200) < 1e-6
a.frame('speaker3'); a.frame(drag='own', x=0); a.step(); assert ev[2].volume == 0 and ev[3].volume == 0 and ev[0].volume > 0; a.frame('reset'); a.step(); assert ev[2].volume > 0
# beeps go round once and stop; the helper dying removes the sources; leaving switches the capture off
a.frame('test'); seen = []
for _ in range(150):
    a.step(); t = a.mem('testSpeaker')
    if not seen or seen[-1] != t: seen.append(t)
assert seen == [1, 2, 3, 4, 0], seen
a.step(helper=False, n=30); assert not a.events(); a.step(n=3); assert len(a.events()) == 5; a.g.SPEAKERS.setPauseOnQuit(True); a.step(); assert not a.mem('closing') and a.mem('pauseOnQuit') == 1; a.g.RELEASE(); assert a.mem('enabled') == 1 and a.mem('closing') == 1
a.g.SPEAKERS.setPauseOnQuit(False); a.step(); assert a.mem('pauseOnQuit') == 0; a.g.RELEASE(); assert a.mem('enabled') == 0
a.frame(); a.g.DRAW(); assert a.g.SPHERES == 4; a.g.NOW += 5; a.g.DRAW(); assert a.g.SPHERES == 4
for w, h in ((360, 480), (900, 1100), (700, 480), (360, 1000)): b = App(1, w, h); b.frame()
# the slider in the main window sets the same volume, and it is kept
a = App(); a.step(n=5); assert a.g.SPEAKERS.isOn(); a.g.DRAG, a.g.DRAGX = '##volume', 100
a.g.SPEAKERS.volumeSlider('Speaker volume', 0, 30, 400, 30); a.g.DRAG = None; a.step(); assert abs(a.events()[0].volume - .375) < .01 and abs(a.g.STORE.volume - .375) < .01
a.frame('on'); a.step(); assert not a.g.SPEAKERS.isOn()
# with the speakers off the helper still runs, to pause the music later
a = App(); a.frame('on'); a.step(helper=False); assert len(a.g.LAUNCHES) == 1 and a.mem('enabled') == 0; a.step(n=3); assert not a.events()
# subwoofer: silent until switched on, sits in the middle at the back, loud outside, moves alone, joins the test, per car
a = App(); a.step(n=5); e = a.events(); assert e[4].volume == 0 and e[0].volume > 0; a.g.SPHERES = 0; a.frame('subwoofer'); a.step(); a.g.DRAW(); assert a.g.SPHERES == 5
assert e[4].volume > .5 and e[4].pos.x == 100 and e[4].pos.z < e[2].pos.z and e[4].dir.z == 1 and e[4].mult[2] > .8 and e[4].dsp['1/0'] == 20
was = [e[i].pos.x for i in range(4)]; a.frame(drag='out', x=a.w); a.step(); assert e[4].pos.x > 101 and was == [e[i].pos.x for i in range(4)]
a.frame(drag='own', x=a.w); a.step(); assert abs(e[4].volume - 1.2) < .01 and e[2].volume < .5; assert a.said('Subwoofer volume'); shot = a.draw()
a.frame('test'); seen = set()
for _ in range(150): a.step(); seen.add(a.mem('testSpeaker'))
assert seen == {0, 1, 2, 3, 4, 5}; assert a.g.STORE['s13/subwoofer']
a.frame('reset'); a.step(); assert e[4].pos.x == 100; a.frame('subwoofer'); a.step(); assert e[4].volume == 0
shot.save(OUT); print('app checks passed')
