"""Runs the app in LuaJIT with a mocked CSP API, draws its window and clicks its buttons.
Usage: python3 test_app.py <ZCStereo.lua> <output.png>"""
import os, sys
from lupa.luajit21 import LuaRuntime
from PIL import Image, ImageDraw, ImageFont
APP, OUT = sys.argv[1:3]
CJK = '/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc'
def font(size, bold=False, text=''):
    p = CJK if any(ord(c) > 0x2fff for c in text) else '/usr/share/fonts/truetype/dejavu/DejaVuSans%s.ttf' % ('-Bold' if bold else '')
    try: return ImageFont.truetype(p, max(1, round(size)))
    except OSError: return ImageFont.load_default(max(1, round(size)))
def wrap(text, f, w):
    lines, cur = [], ''
    for word in text.split(' '):
        t = (cur + ' ' + word).strip()
        if cur and f.getlength(t) > w: lines.append(cur); cur = word
        else: cur = t
    return lines + [cur]
MOCK = '''
local V={} V.__index=V
vec2=function(x,y) assert(x==x and y==y,'NaN') return setmetatable({x=x,y=y or x},V) end
rgbm=function(r,g,b,m) return {r=r,g=g,b=b,mult=m} end
local strict=function(n) return {__index=function(_,k) error('unknown '..n..'.'..tostring(k)) end} end
NOW=0 os.preciseClock=function() return NOW end
local cur=vec2(0,0) local last=nil
CLICK=nil BUTTONS={}
OPEN={} SPEAKERS={on=false,volume=0.8,pause=true}
package.loaded.speakers={isOn=function() return SPEAKERS.on end,pausesOnQuit=function() return SPEAKERS.pause end,setPauseOnQuit=function(v) SPEAKERS.pause=v end,volumeSlider=function(t,x,y,w,h)
 SPEAKERS.volume=require('look').slider('volume',t,SPEAKERS.volume*100,0,150,'%.0f%%',x,y,w,h)/100 end}
DRAG=nil DRAGX=0
ac=setmetatable({setWindowOpen=function(id,v) OPEN[id]=v end,isWindowOpen=function(id) return OPEN[id] or false end,currentlyPlaying=function() return MUSIC end,
 mediaPlayPause=function() call('playpause') end,mediaNextTrack=function() call('next') end,mediaPreviousTrack=function() call('prev') end,
 ControlButton=function(id) local b={id=id} BUTTONS[id]=b
  function b:setAlwaysActive() return b end function b:onPressed(f) b.f=f end
  function b:control(s) emit('control',cur.x,cur.y,s.x,s.y) end return b end},strict'ac')
ui=setmetatable({Alignment={Start=-1,Center=0,End=1},ImageFit={Fit=2},
 windowSize=function() return vec2(W,H) end,getCursorY=function() return 22 end,setCursor=function(p) cur=p end,
 invisibleButton=function(id,s) ID=id last={cur.x,cur.y,cur.x+s.x,cur.y+s.y} emit('hit',id,cur.x,cur.y,cur.x+s.x,cur.y+s.y)
  return CLICK==id end,
 itemHovered=function() return false end,itemActive=function() return DRAG==ID end,mouseLocalPos=function() return vec2(DRAGX,0) end,
 image=function(m,s) assert(m==MUSIC) emit('image',cur.x,cur.y,s.x,s.y) end,
 pushDWriteFont=function(f) FONT=f end,popDWriteFont=function() FONT=nil end,
 measureDWriteText=function(t,s,w) assert(FONT) return vec2(0,measure(t,s,w,FONT)) end,
 dwriteDrawTextClipped=function(t,s,a,b,h,v,wr,c) assert(FONT) emit('text',t,s,a.x,a.y,b.x,b.y,h,v,wr,c,FONT) end,
 drawRectFilled=function(a,b,c,r) emit('rect',a.x,a.y,b.x,b.y,c,r or 0) end,
 drawTriangleFilled=function(a,b,c,col) emit('tri',a.x,a.y,b.x,b.y,c.x,c.y,col) end,
 drawCircleFilled=function(p,r,c) emit('circle',p.x,p.y,r,c) end},strict'ui')
script={}'''
class App:
    def __init__(s, w, h, **music):
        s.w, s.h, s.ops, s.calls = w, h, [], []
        s.L = LuaRuntime(unpack_returned_tuples=True); s.g = g = s.L.globals()
        g.W, g.H = w, h; g.emit = lambda *a: s.ops.append(a); g.call = s.calls.append
        def measure(t, size, mw, f):
            F = font(size, 'Bold' in f, t); return len(wrap(t, F, mw)) * size * 1.33
        g.measure = measure; s.L.execute(MOCK)
        m = dict(isPlaying=False, hasCover=False, title='', artist='', album='', trackDuration=-1, trackPosition=-1); m.update(music)
        g.MUSIC = s.L.table_from(m); s.L.execute("package.path='%s/?.lua'" % os.path.dirname(os.path.abspath(APP))); s.L.execute(open(APP, encoding='utf8').read())
    def frame(s, click=None):
        s.ops.clear(); s.g.CLICK = click; s.g.script.windowMain(0.01); s.g.CLICK = None
        for o in s.ops:  # nothing clickable or readable may leave the window
            b = o[2:6] if o[0] == 'hit' else o[3:7] if o[0] == 'text' else None
            if b: assert b[0] >= 0 and b[1] >= 22 and b[2] <= s.w + .01 and b[3] <= s.h + .01 and b[2] > b[0] and b[3] > b[1], o
        return s
    def texts(s): return [o[1] for o in s.ops if o[0] == 'text']
    def draw(s):
        im = Image.new('RGB', (s.w, s.h), (40, 60, 80)); d = ImageDraw.Draw(im)
        d.rectangle([0, 0, s.w, 21], fill=(20, 20, 20)); d.text((6, 4), 'ZC Stereo', fill=(200, 200, 200))
        col = lambda c: tuple(min(255, int(255 * v)) for v in (c.r, c.g, c.b))
        for o in s.ops:
            if o[0] == 'rect': d.rounded_rectangle(o[1:5], o[6], fill=col(o[5]))
            elif o[0] == 'tri': d.polygon(o[1:7], fill=col(o[7]))
            elif o[0] == 'circle': d.ellipse([o[1]-o[3], o[2]-o[3], o[1]+o[3], o[2]+o[3]], fill=col(o[4]))
            elif o[0] == 'image': d.rectangle([o[1], o[2], o[1]+o[3], o[2]+o[4]], fill=(150, 90, 160))
            elif o[0] == 'control':
                d.rounded_rectangle([o[1], o[2], o[1]+o[3], o[2]+o[4]], 3, fill=(60, 62, 70)); d.text((o[1]+10, o[2]+5), 'Click to assign (CSP draws this)', fill='white')
            elif o[0] == 'text':
                _, t, size, x1, y1, x2, y2, ha, va, wr, c, fn = o; F = font(size * .95, 'Bold' in fn, t)
                lines = wrap(t, F, x2 - x1) if wr else [t]; lh = size * 1.33; H = lh * len(lines)
                y = y1 if va == -1 else (y1 + y2 - H) / 2; lay = im.crop((int(x1), int(y1), int(x2), int(y2))); ld = ImageDraw.Draw(lay)
                for l in lines:
                    lw = F.getlength(l); x = 0 if ha == -1 else (x2 - x1 - lw) / 2 if ha == 0 else x2 - x1 - lw
                    ld.text((x, y - y1), l, font=F, fill=col(c)); y += lh
                im.paste(lay, (int(x1), int(y1)))
        return im
song = dict(isPlaying=True, hasCover=True, title='Asayake', artist='Casiopea', album='Mint Jams', trackDuration=275, trackPosition=83)
# buttons
a = App(460, 300, **song)
for b, c in (('##previous', 'prev'), ('##play', 'playpause'), ('##next', 'next')): a.frame(b); assert a.calls.pop() == c and not a.calls
# the icon follows a click at once, then falls back to what Windows says after 2 seconds
rects = lambda x: sum(o[0] == 'tri' for o in x.ops)
a = App(460, 300, **song); n = rects(a.frame()); a.frame('##play'); assert rects(a.frame()) == n + 1; a.g.NOW = 3; assert rects(a.frame()) == n
# bound keys work with the window never drawn
for i, c in (('Previous Track', 'prev'), ('Play or Pause', 'playpause'), ('Next Track', 'next')): a.g.BUTTONS['ZCStereo/' + i].f(); assert a.calls.pop() == c
# position counts on, stops when paused, follows the player, never passes the end
a = App(460, 300, **song); a.frame(); a.g.NOW = 10; assert '1:33' in a.frame().texts()
a.g.MUSIC.isPlaying = False; a.g.NOW = 20; assert '1:33' in a.frame().texts()
a.g.MUSIC.isPlaying = True; a.g.MUSIC.trackPosition = 5; a.g.NOW = 21; assert '0:05' in a.frame().texts()
a.g.NOW = 9999; assert a.frame().texts().count('4:35') == 2
# bindings page opens and closes
a = App(460, 300, **song); a.frame('##bindings'); a.frame(); assert sum(o[0] == 'control' for o in a.ops) == 3; bind = a.draw()
a.frame('##pauseOnQuit'); assert not a.g.SPEAKERS.pause and 'Pause on quit: off' in a.frame().texts()
a.frame('##done'); assert 'Asayake' in a.frame().texts()
# the speaker volume only shows while the speakers are on
a = App(460, 300, **song); assert 'Speaker volume' not in a.frame().texts(); a.g.SPEAKERS.on = True; assert '80%' in a.frame().texts()
a.g.DRAG, a.g.DRAGX = '##volume', 230; a.frame(); a.g.DRAG = None; assert abs(a.g.SPEAKERS.volume - .75) < .01; vol = a.frame().draw()
a.frame('##speakers'); assert a.g.OPEN.speakers; a.frame('##speakers'); assert not a.g.OPEN.speakers
shots = [vol, App(460, 300, **song).frame().draw(), App(460, 300).frame().draw(), bind,
  App(460, 300, **dict(song, isPlaying=False, hasCover=False, trackDuration=-1, title='Running in the 90s (Extended Eurobeat Remix) [Remastered]', artist='Max Coveri and the very long list of featured artists')).frame().draw(),
  App(460, 300, **dict(song, title='クリスマス・イブ', artist='山下達郎')).frame().draw(), App(240, 130, **song).frame().draw(), App(900, 560, **song).frame().draw(), App(300, 420, **song).frame().draw()]
for w in range(240, 1300, 53):
    for h in range(130, 900, 41):
        for m in (song, {}): x = App(w, h, **m) if w == 240 and h == 130 else x; x.w, x.h, x.g.W, x.g.H = w, h, w, h; x.frame()
        x.g.SPEAKERS.on = True; x.frame(); x.g.SPEAKERS.on = False
        x.frame('##bindings'); x.frame(); x.frame('##done')
S = Image.new('RGB', (1400, 1500), (90, 90, 90)); x = y = 5; rh = 0
for i in shots:
    if x + i.width > 1400: x, y, rh = 5, y + rh + 8, 0
    S.paste(i, (x, y)); x += i.width + 8; rh = max(rh, i.height)
S.crop((0, 0, 1400, y + rh + 5)).save(OUT); print('all checks passed')
