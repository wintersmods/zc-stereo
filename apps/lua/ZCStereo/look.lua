-- Colours, buttons and sliders shared by both windows.

local look = {
  font = 'Segoe UI',
  bold = 'Segoe UI;Weight=SemiBold',
  back = rgbm(0.055, 0.06, 0.075, 0.96),
  art = rgbm(0.13, 0.14, 0.17, 1),
  button = rgbm(0.15, 0.16, 0.195, 1),
  hover = rgbm(0.23, 0.245, 0.295, 1),
  on = rgbm(0.93, 0.33, 0.24, 1),
  onHover = rgbm(1, 0.43, 0.33, 1),
  text = rgbm(1, 1, 1, 1),
  dim = rgbm(0.68, 0.7, 0.76, 1)
}

--- One line of text, centred vertically in its box.
function look.label(text, size, x, y, w, h, align, color, bold)
  ui.pushDWriteFont(bold and look.bold or look.font)
  ui.dwriteDrawTextClipped(text, size, vec2(x, y), vec2(x + w, y + h), align, ui.Alignment.Center, false, color)
  ui.popDWriteFont()
end

--- Clickable box, coloured when on. Returns true when clicked.
function look.box(id, x, y, w, h, on)
  ui.setCursor(vec2(x, y))
  local clicked = ui.invisibleButton('##' .. id, vec2(w, h))
  local lit = ui.itemHovered() or ui.itemActive()
  local color = on and (lit and look.onHover or look.on) or lit and look.hover or look.button
  ui.drawRectFilled(vec2(x, y), vec2(x + w, y + h), color, math.min(w, h) * 0.12)
  return clicked
end

--- Wide slider with its own drawing, so that it is easy to grab with a mouse in VR.
--- Returns the value and whether it is being moved.
function look.slider(id, text, value, from, to, format, x, y, w, h)
  ui.setCursor(vec2(x, y))
  ui.invisibleButton('##' .. id, vec2(w, h))
  local active = ui.itemActive()
  if active then value = from + (to - from) * math.max(0, math.min(1, (ui.mouseLocalPos().x - x) / w)) end
  local part = math.max(0, math.min(1, (value - from) / (to - from)))
  ui.drawRectFilled(vec2(x, y), vec2(x + w, y + h), look.button, h * 0.12)
  if part > 0 then
    ui.drawRectFilled(vec2(x, y), vec2(x + w * part, y + h), active and look.on or look.hover, h * 0.12)
  end
  local size = math.min(h * 0.45, w * 0.05)
  look.label(text, size, x + h * 0.3, y, w * 0.6, h, ui.Alignment.Start, look.text)
  look.label(string.format(format, value), size, x + w * 0.6, y, w * 0.4 - h * 0.3, h, ui.Alignment.End, look.dim)
  return value, active
end

return look
