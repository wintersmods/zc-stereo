-- Plays the PC's music through 3D sound sources placed in the car.
-- ZCStereo.exe captures the music player and writes one live stream per speaker, see its source in helper.

local look = require('look')

local STREAM_SIZE = 64 + 48 * 1024 * 4  -- STREAM_BYTES in helper/audio.h
local STATE = { idle = 0, noPlayer = 1, silent = 2, playing = 3, testing = 4, failed = 5 }

-- Same fields in the same order as Control in helper/audio.h
local control = ac.writeMemoryMappedFile('ZCStereo.Control', [[
  uint32_t gameBeat;
  uint32_t enabled;
  uint32_t testSpeaker;
  uint32_t helperBeat;
  uint32_t state;
  uint32_t error;
  uint32_t levelMode;
  float peak;
  uint32_t pauseOnQuit;
  uint32_t closing;
  char source[128];
  char player[64];
]])

local car = ac.getCar(0)
local common = ac.storage({ enabled = true, volume = 0.8, markers = true, pauseOnQuit = true })

-- Speakers. Positions are in metres from the car's origin: x sideways, y up, z forward ------------------

-- which way is left along the car's x axis, taken from the front left wheel
local left = (car.wheels[0].position - car.position):dot(car.bodyTransform.side) > 0 and 1 or -1

local function defaults(sideways, rear)
  local eye = car.driverEyesPosition
  if sideways == 0 then return vec3(0, eye.y - 0.5, eye.z - 1.6) end  -- subwoofer, in the boot
  if rear then return vec3(sideways * left * 0.5, eye.y - 0.2, eye.z - 0.95) end
  return vec3(sideways * left * 0.68, eye.y - 0.6, eye.z + 0.45)
end

local speakers = {
  { name = 'Front left', side = 1, rear = false, volume = 1 },
  { name = 'Front right', side = -1, rear = false, volume = 1 },
  { name = 'Rear left', side = 1, rear = true, volume = 0.5 },
  { name = 'Rear right', side = -1, rear = true, volume = 0.5 },
  { name = 'Subwoofer', side = 0, rear = true, volume = 0.8 }  -- only gets the low notes from the helper
}
local SUB = #speakers
for i, s in ipairs(speakers) do
  s.saved = ac.storage({ position = defaults(s.side, s.rear), volume = s.volume }, ac.getCarID(0) .. '/' .. i .. '/')
end

local TONES = {
  { name = 'Old', low = 220, high = 4500 },
  { name = 'Standard', low = 70, high = 13000 },
  { name = 'Clear', low = 20, high = 22000 }
}
local carSettings = ac.storage({ tone = 2, subwoofer = false }, ac.getCarID(0) .. '/')
local OUTSIDE_HIGH = 700      -- what gets through the bodywork
local OUTSIDE_VOLUME = 0.35
local OUTSIDE_VOLUME_SUB = 0.9  -- low notes get out

local function createEvents()
  for i, s in ipairs(speakers) do
    s.event = ac.AudioEvent.fromFile({
      stream = { name = 'ZCStereo.' .. i, size = STREAM_SIZE },
      use3D = true, minDistance = i == SUB and 2 or 0.7, maxDistance = 60, dopplerEffect = 0,
      insideConeAngle = 360, outsideConeAngle = 360, outsideVolume = 1,
      dsp = { ac.AudioDSP.LowPass, ac.AudioDSP.HighPass }
    }, false)
    local outside = i == SUB and OUTSIDE_VOLUME_SUB or OUTSIDE_VOLUME
    s.event:setVolumeMultipliers(1, outside, outside)
  end
end

local function disposeEvents()
  for _, s in ipairs(speakers) do
    if s.event then s.event:dispose() end
    s.event = nil
  end
end

local position, direction, inward = vec3(), vec3(), vec3()
local function updateEvents()
  local tone = TONES[carSettings.tone] or TONES[2]
  local high = ac.isInteriorView() and tone.high or math.min(tone.high, OUTSIDE_HIGH)
  for i, s in ipairs(speakers) do
    car.bodyTransform:transformPointTo(position, s.saved.position)
    car.bodyTransform:transformVectorTo(direction, inward:set(-s.side * left, 0, i == SUB and 1 or 0))
    s.event:setDSPParameter(0, 0, high):setDSPParameter(0, 1, 1)
      :setDSPParameter(1, 0, i == SUB and 20 or tone.low):setDSPParameter(1, 1, 1)
    s.event:setPosition(position, direction:normalize(), car.bodyTransform.up, car.velocity)
    local silent = i == SUB and not carSettings.subwoofer
    s.event.volume = silent and 0 or common.volume * s.saved.volume
  end
end

-- Helper program ------------------------------------------------------------------------------------

local helperBeat, helperSeen, launched, launchError = 0, -10, -10, nil
local testing, testUntil = 0, 0

local function helperAlive() return os.preciseClock() - helperSeen < 2 end

local function launch()
  launched, launchError = os.preciseClock(), nil
  -- not tied to the game: it needs a moment after the game closes to put the player's volume back
  os.runConsoleProcess({ filename = ac.dirname() .. '/ZCStereo.exe', assignJob = false, terminateWithScript = false },
    function(err) if err then launchError = tostring(err) end end)
end

control.closing = 0
ac.onRelease(function()
  control.closing = 1
  -- otherwise the helper keeps the player turned down until the game is gone and the music is paused
  if not common.pauseOnQuit then control.enabled = 0 end
end)

function script.update(dt)
  local now = os.preciseClock()
  control.gameBeat = control.gameBeat + 1
  if control.helperBeat ~= helperBeat then helperBeat, helperSeen = control.helperBeat, now end

  if testing > 0 and now > testUntil then
    testing, testUntil = testing >= (carSettings.subwoofer and SUB or SUB - 1) and 0 or testing + 1, now + 1.8  -- once round all speakers
  end
  local on = common.enabled or testing > 0
  control.enabled = on and 1 or 0
  control.testSpeaker = testing
  control.pauseOnQuit = common.pauseOnQuit and 1 or 0
  if on then ac.stringToFFIStruct(ac.currentlyPlaying().sourceID or '', control.source, 128) end

  if (on or common.pauseOnQuit) and not helperAlive() and now - launched > 8 then launch() end
  local ready = on and helperAlive()
  if ready and not speakers[1].event then createEvents() end
  if not ready and speakers[1].event then disposeEvents() end
  if ready then updateEvents() end
end

local function statusText()
  if testing > 0 then return 'Beep from: ' .. speakers[testing].name, true end
  if not common.enabled then return 'Off. The music plays as normal.' end
  if launchError then return 'The helper program did not start: ' .. launchError end
  if not helperAlive() then return 'Starting…' end
  local player = ffi.string(control.player)
  if control.state == STATE.playing then return 'Playing ' .. player .. ' through the car', true end
  if control.state == STATE.silent then return 'Listening to ' .. player .. ', waiting for sound', true end
  if control.state == STATE.noPlayer then return 'No music player found. Start a song first.' end
  if control.state == STATE.failed then return string.format('Windows refused the capture (%08X)', tonumber(control.error)) end
  return 'Starting…'
end

-- Markers in the car --------------------------------------------------------------------------------

local selected, windowTime = 1, -10

render.on('main.track.transparent', function()
  if not common.markers or os.preciseClock() - windowTime > 0.5 then return end
  render.setDepthMode(render.DepthMode.Off)
  for i, s in ipairs(speakers) do
    if i ~= SUB or carSettings.subwoofer then
      render.debugSphere(car.bodyTransform:transformPoint(s.saved.position), i == selected and 0.07 or 0.045,
        (i == selected or i == testing) and rgbm(3, 0.8, 0.4, 1) or rgbm(0.4, 1.2, 3, 1))
    end
  end
end)

-- Window --------------------------------------------------------------------------------------------

local function button(id, text, x, y, w, h, on)
  local clicked = look.box(id, x, y, w, h, on)
  look.label(text, math.min(h * 0.42, w * 0.13), x, y, w, h, ui.Alignment.Center, look.text)
  return clicked
end

--- Volume of all speakers together, shown in both windows.
local function volumeSlider(text, x, y, w, h)
  common.volume = look.slider('volume', text, common.volume * 100, 0, 150, '%.0f%%', x, y, w, h) / 100
end

local function moveSelected(change)
  local s = speakers[selected]
  local p = s.saved.position:clone()
  change(p, s)
  s.saved.position = p
  if selected == SUB then return end
  local other = speakers[selected + s.side]  -- the one on the other side keeps mirroring it
  other.saved.position = vec3(-p.x, p.y, p.z)
end

function script.windowSpeakers(dt)
  windowTime = os.preciseClock()
  local size, top = ui.windowSize(), ui.getCursorY()
  ui.drawRectFilled(vec2(0, top), size, look.back)
  local gap = math.max(6, size.x * 0.018)
  local x, y, w = gap, top + gap, size.x - gap * 2
  local rows = 12
  local h = (size.y - top - gap * (rows + 1)) / rows
  local half = (w - gap) / 2
  local function nextRow() y = y + h + gap end

  local text, good = statusText()
  look.label(text, math.min(h * 0.44, w * 0.042), x, y, w, h, ui.Alignment.Start, good and look.text or look.dim, true)
  nextRow()
  if button('on', common.enabled and 'Speakers on' or 'Speakers off', x, y, half, h, common.enabled) then
    common.enabled = not common.enabled
  end
  if button('test', testing > 0 and 'Stop test' or 'Test each speaker', x + half + gap, y, half, h, testing > 0) then
    testing, testUntil = testing > 0 and 0 or 1, os.preciseClock() + 3.5  -- longer first time: the helper has to start
  end
  nextRow()
  volumeSlider('Volume', x, y, w, h)
  nextRow()
  local third = (w - gap * 2) / 3
  for i, tone in ipairs(TONES) do
    if button('tone' .. i, tone.name, x + (i - 1) * (third + gap), y, third, h, carSettings.tone == i) then carSettings.tone = i end
  end
  nextRow()
  for i = 1, SUB - 1 do
    if button('speaker' .. i, speakers[i].name, x + (1 - i % 2) * (half + gap), y, half, h, selected == i) then selected = i end
    if i % 2 == 0 then nextRow() end
  end
  if button('speaker' .. SUB, 'Subwoofer', x, y, half, h, selected == SUB) then selected = SUB end
  if button('subwoofer', carSettings.subwoofer and 'Subwoofer on' or 'Subwoofer off', x + half + gap, y, half, h, carSettings.subwoofer) then
    carSettings.subwoofer = not carSettings.subwoofer
    if carSettings.subwoofer then selected = SUB end
  end
  nextRow()

  local s = speakers[selected]
  local p, eye = s.saved.position, car.driverEyesPosition
  local side = selected == SUB and 1 or s.side  -- the subwoofer can go either way from the middle
  local out, a = look.slider('out', selected == SUB and 'To the left' or 'From the middle', p.x * side * left * 100, selected == SUB and -110 or 0, 110, '%.0f cm', x, y, w, h)
  if a then moveSelected(function(q) q.x = out / 100 * side * left end) end
  nextRow()
  local up, b = look.slider('up', 'Height from your eyes', (p.y - eye.y) * 100, -110, 40, '%+.0f cm', x, y, w, h)
  if b then moveSelected(function(q) q.y = eye.y + up / 100 end) end
  nextRow()
  local ahead, c = look.slider('ahead', 'Forward from your eyes', (p.z - eye.z) * 100, -250, 120, '%+.0f cm', x, y, w, h)
  if c then moveSelected(function(q) q.z = eye.z + ahead / 100 end) end
  nextRow()
  local volume, d = look.slider('own', selected == SUB and 'Subwoofer volume' or s.rear and 'Rear pair volume' or 'Front pair volume', s.saved.volume * 100, 0, selected == SUB and 150 or 100, '%.0f%%', x, y, w, h)
  if d then s.saved.volume, speakers[selected + s.side].saved.volume = volume / 100, volume / 100 end
  nextRow()
  if button('markers', common.markers and 'Markers shown' or 'Markers hidden', x, y, half, h, common.markers) then
    common.markers = not common.markers
  end
  if button('reset', 'Reset positions', x + half + gap, y, half, h, false) then
    for _, v in ipairs(speakers) do v.saved.position, v.saved.volume = defaults(v.side, v.rear), v.volume end
  end
end

return {
  isOn = function() return common.enabled end,
  volumeSlider = volumeSlider,
  pausesOnQuit = function() return common.pauseOnQuit end,
  setPauseOnQuit = function(value) common.pauseOnQuit = value end
}
