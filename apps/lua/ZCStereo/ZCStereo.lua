-- ZC Stereo: controls whatever music player Windows is showing in its media controls.
-- Everything scales with the window, so in VR the window can be made as big as needed.

local look = require('look')
local speakers = require('speakers')

-- Controls ----------------------------------------------------------------------------------------

local wanted, wantedUntil = nil, 0  -- shows a click on play or pause at once, before Windows reports it

local function isPlaying(music)
  if wanted ~= nil and (wanted == music.isPlaying or os.preciseClock() > wantedUntil) then wanted = nil end
  if wanted ~= nil then return wanted end
  return music.isPlaying
end

local function playPause()
  wanted = not isPlaying(ac.currentlyPlaying())
  wantedUntil = os.preciseClock() + 2
  ac.mediaPlayPause()
end

local function previousTrack() ac.mediaPreviousTrack() end
local function nextTrack() ac.mediaNextTrack() end

local bindings = {
  { name = 'Previous', button = ac.ControlButton('ZCStereo/Previous Track'), action = previousTrack },
  { name = 'Play / pause', button = ac.ControlButton('ZCStereo/Play or Pause'), action = playPause },
  { name = 'Next', button = ac.ControlButton('ZCStereo/Next Track'), action = nextTrack }
}
for _, b in ipairs(bindings) do
  b.button:setAlwaysActive(true)
  b.button:onPressed(b.action)
end

-- Track position. Some players only report it now and then, so it is counted on in between -----------

local clock = { track = nil, reported = -1, position = 0, time = 0 }

local function trackPosition(music, playing)
  local now = os.preciseClock()
  local track = music.title .. '\n' .. music.artist
  if track ~= clock.track or music.trackPosition ~= clock.reported then
    clock.track, clock.reported, clock.position = track, music.trackPosition, music.trackPosition
  elseif playing then
    clock.position = clock.position + now - clock.time
  end
  clock.time = now
  return math.max(0, math.min(clock.position, music.trackDuration))
end

local function timeText(seconds)
  return string.format('%d:%02d', math.floor(seconds / 60), math.floor(seconds % 60))
end

-- Drawing -----------------------------------------------------------------------------------------

local fitted = {}

--- Biggest font size, up to the given one, that fits the wrapped text in the box.
local function fitText(slot, text, size, w, h)
  local key = string.format('%s|%.1f|%.0f|%.0f', text, size, w, h)
  local item = fitted[slot]
  if not item or item.key ~= key then
    local s, smallest = size, size * 0.55
    while s > smallest and ui.measureDWriteText(text, s, w).y > h do s = s * 0.93 end
    item = { key = key, size = s }
    fitted[slot] = item
  end
  return item.size
end

local function drawText(slot, text, font, size, x, y, w, h, color, vertical)
  ui.pushDWriteFont(font)
  ui.dwriteDrawTextClipped(text, fitText(slot, text, size, w, h), vec2(x, y), vec2(x + w, y + h),
    ui.Alignment.Start, vertical, true, color)
  ui.popDWriteFont()
end

local function triangle(cx, cy, s, dir, color)
  ui.drawTriangleFilled(vec2(cx - dir * s * 0.45, cy - s * 0.55), vec2(cx + dir * s * 0.55, cy),
    vec2(cx - dir * s * 0.45, cy + s * 0.55), color)
end

local icons = {
  play = function(cx, cy, s) triangle(cx, cy, s, 1, look.text) end,
  pause = function(cx, cy, s)
    ui.drawRectFilled(vec2(cx - s * 0.42, cy - s * 0.5), vec2(cx - s * 0.12, cy + s * 0.5), look.text, s * 0.05)
    ui.drawRectFilled(vec2(cx + s * 0.12, cy - s * 0.5), vec2(cx + s * 0.42, cy + s * 0.5), look.text, s * 0.05)
  end,
  previous = function(cx, cy, s)
    triangle(cx + s * 0.1, cy, s * 0.85, -1, look.text)
    ui.drawRectFilled(vec2(cx - s * 0.52, cy - s * 0.46), vec2(cx - s * 0.36, cy + s * 0.46), look.text)
  end,
  next = function(cx, cy, s)
    triangle(cx - s * 0.1, cy, s * 0.85, 1, look.text)
    ui.drawRectFilled(vec2(cx + s * 0.36, cy - s * 0.46), vec2(cx + s * 0.52, cy + s * 0.46), look.text)
  end
}

local function controls(x, y, w, h, gap, playing)
  local side = (w - gap * 2) * 0.31
  local middle = w - gap * 2 - side * 2
  local s = math.min(h * 0.46, side * 0.5)
  if look.box('previous', x, y, side, h) then previousTrack() end
  icons.previous(x + side / 2, y + h / 2, s)
  if look.box('play', x + side + gap, y, middle, h, true) then playPause() end
  icons[playing and 'pause' or 'play'](x + side + gap + middle / 2, y + h / 2, s * 1.15)
  if look.box('next', x + w - side, y, side, h) then nextTrack() end
  icons.next(x + w - side / 2, y + h / 2, s)
end

local function artwork(music, x, y, size)
  ui.drawRectFilled(vec2(x, y), vec2(x + size, y + size), look.art, size * 0.04)
  if music.hasCover then
    ui.setCursor(vec2(x, y))
    ui.image(music, vec2(size, size), ui.ImageFit.Fit)
  else
    -- a plain music note
    local s, cx, cy = size * 0.4, x + size / 2, y + size / 2
    ui.drawCircleFilled(vec2(cx - s * 0.2, cy + s * 0.38), s * 0.2, look.dim, 24)
    ui.drawRectFilled(vec2(cx - s * 0.08, cy - s * 0.55), vec2(cx, cy + s * 0.38), look.dim)
    ui.drawTriangleFilled(vec2(cx, cy - s * 0.55), vec2(cx + s * 0.4, cy - s * 0.1), vec2(cx, cy - s * 0.22), look.dim)
  end
end

local showBindings = false

local function bindingsPage(x, y, w, h, gap)
  local row = (h - gap * 3) / 4
  local size = math.min(row * 0.42, w * 0.05)
  for i, b in ipairs(bindings) do
    local ry = y + (i - 1) * (row + gap)
    look.label(b.name, size, x, ry, w * 0.38, row, ui.Alignment.Start, look.text)
    ui.setCursor(vec2(x + w * 0.4, ry))
    b.button:control(vec2(w * 0.6, row))
  end
  local ry = y + 3 * (row + gap)
  local half = (w - gap) / 2
  local pauses = speakers.pausesOnQuit()
  if look.box('pauseOnQuit', x, ry, half, row, pauses) then speakers.setPauseOnQuit(not pauses) end
  look.label(pauses and 'Pause on quit: on' or 'Pause on quit: off', size, x, ry, half, row, ui.Alignment.Center, look.text)
  if look.box('done', x + half + gap, ry, half, row) then showBindings = false end
  look.label('Done', size, x + half + gap, ry, half, row, ui.Alignment.Center, look.text)
end

local function playerPage(x, y, w, h, gap)
  local music = ac.currentlyPlaying()
  local playing = isPlaying(music)
  if h < 150 then
    controls(x, y, w, h, gap, playing)  -- small window: only the buttons
    return
  end

  local on = speakers.isOn()
  local slider = on and h * 0.13 or 0
  local buttons = h * (on and 0.29 or 0.36)
  local top = h - buttons - gap - (on and slider + gap or 0)
  if on then speakers.volumeSlider('Speaker volume', x, y + top + gap, w, slider) end
  controls(x, y + h - buttons, w, buttons, gap, playing)

  local found = music.title ~= '' or music.artist ~= ''
  local hasTime = found and music.trackDuration > 0 and music.trackPosition >= 0
  local bar = hasTime and math.max(16, h * 0.085) or 0
  local art = math.min(top - (hasTime and bar + gap or 0), w * 0.4)
  artwork(music, x, y, art)

  local tx = x + art + gap * 1.4
  local tw = x + w - tx
  local set = math.max(22, h * 0.12)
  if look.box('bindings', x + w - set * 2.6, y, set * 2.6, set) then showBindings = true end
  look.label('Settings', set * 0.45, x + w - set * 2.6, y, set * 2.6, set, ui.Alignment.Center, look.dim)
  if look.box('speakers', x + w - set * 5.2 - gap, y, set * 2.6, set) then
    ac.setWindowOpen('speakers', not ac.isWindowOpen('speakers'))
  end
  look.label('Speakers', set * 0.45, x + w - set * 5.2 - gap, y, set * 2.6, set, ui.Alignment.Center, look.dim)

  local ty = y + set + gap * 0.5
  local th = y + art - ty
  if found then
    drawText('title', music.title, look.bold, h * 0.105, tx, ty, tw, th * 0.62, look.text, ui.Alignment.Start)
    local line = music.artist ~= '' and music.artist or music.album
    drawText('artist', line, look.font, h * 0.075, tx, ty + th * 0.64, tw, th * 0.36, look.dim, ui.Alignment.Start)
  else
    drawText('title', 'Nothing playing', look.bold, h * 0.1, tx, ty, tw, th * 0.4, look.text, ui.Alignment.Start)
    drawText('artist', 'Start a song in Apple Music or Spotify, then control it from here.', look.font, h * 0.065,
      tx, ty + th * 0.42, tw, th * 0.58, look.dim, ui.Alignment.Start)
  end

  if hasTime then
    local position = trackPosition(music, playing)
    local by, label = y + art + gap, bar * 2.6
    look.label(timeText(position), bar * 0.72, x, by, label, bar, ui.Alignment.Start, look.dim)
    look.label(timeText(music.trackDuration), bar * 0.72, x + w - label, by, label, bar, ui.Alignment.End, look.dim)
    local x1, x2 = x + label, x + w - label
    local cy, thick = by + bar / 2, math.max(2, bar * 0.12)
    ui.drawRectFilled(vec2(x1, cy - thick), vec2(x2, cy + thick), look.hover, thick)
    ui.drawRectFilled(vec2(x1, cy - thick), vec2(x1 + (x2 - x1) * position / music.trackDuration, cy + thick), look.on, thick)
  end
end

function script.windowMain(dt)
  local size = ui.windowSize()
  local top = ui.getCursorY()  -- height of the title bar
  ui.drawRectFilled(vec2(0, top), size, look.back)
  local gap = math.max(6, math.min(size.x, size.y) * 0.03)
  local x, y, w, h = gap, top + gap, size.x - gap * 2, size.y - top - gap * 2
  local used = math.min(h, w * 0.75)  -- a tall window keeps the same shape, in the middle
  y, h = y + (h - used) / 2, used
  if showBindings then
    bindingsPage(x, y, w, h, gap)
  else
    playerPage(x, y, w, h, gap)
  end
end
