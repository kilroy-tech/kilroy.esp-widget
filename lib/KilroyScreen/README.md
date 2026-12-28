# KilroyScreen

`KilroyScreen` validates version 1 Kilroy screen objects and passes drawing
commands and button updates to a caller-provided `Renderer`. It is independent
of TFT_eSPI and the swarm transport. The renderer's string pointers are valid
only while the input ArduinoJson document remains alive.

Implement `begin()`, `draw()`, `button()`, and `end()`, then pass the
parsed screen payload to `KilroyScreen::render()`. The library validates the
entire object before invoking the renderer and returns an error string on
failure. `begin()` must preserve existing canvas contents: screen messages are
incremental. `{"op":"clearScreen"}` clears the canvas to black at its position
in the drawing sequence without changing buttons. Renderers must handle
`Operation::ClearScreen` by clearing only the drawing surface, not controls.
Start new screens with `clearScreen`. Use `fillRect` to paint, erase or redraw
rectangular regions, including the entire canvas if needed. To use a nonblack
background on a new screen, paint it after `clearScreen`.

The ESP app now accepts screens only through addressed `/ww.esp.display` commands,
using [KilroyESP](../KilroyESP/). Its screen JSON is passed directly to `render()`.

The legacy helper `detectEmbedded()` recognizes a JSON screen payload sent as the text of an
ordinary message, as well as a legacy screen envelope. `screenObject()`
extracts the screen object from either parsed format. Other JSON text is not
interpreted as a screen.

The complete wire format, bounds, and examples for sending agents are in
[SKILL.md](../../skills/esp-widget/SKILL.md).
