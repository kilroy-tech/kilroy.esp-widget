SKILL_ID esp-widget
SKILL_TEXT

# esp-widget: ESP WebWidget Communication

This Kilroy skill describes slash-command communication with ESP devices,
including CYD displays and future headless sensor devices.

All devices use `/ww.esp.<command>` with their ID as the first argument.
The CYD uses its saved node name as its ID. IDs are 1-31 ASCII letters, digits,
underscores or hyphens, compared case-insensitively. Each device in a swarm must
have a different ID. There is no wildcard device mode.

When the AI sends through the webwidget bridge, output only a single line:

```text
/wa /ww.esp.display kitchen {"version":1,"draw":[{"op":"text","x":12,"y":10,"text":"Hello","color":"#FFFFFF"}]}
```

Do not add commentary, Markdown fences, quotes or manual escaping to the actual
message. The bridge normally strips `/wa`; the device accepts either form so
a direct same-swarm pipeline also works. All transport messages are text/plain.
Raw JSON, ordinary chat, other namespaces, commands for other IDs and result
messages are ignored without changing the canvas or emitting a reply.

| Command | Arguments after the command | Behavior |
|---|---|---|
| `/ww.esp.display` | `<id> <screen-json> [local]` | Validate and apply additive drawing and button updates. |
| `/ww.esp.text` | `<id> [--local] <plain text>` | Replace the canvas with word-wrapped text, keeping buttons unchanged. |
| `/ww.esp.status` | `<id> [local]` | Report installed capabilities, limits, button labels and current state. |
| `/ww.esp.sensor` | `<id> <name> [local]` | Read a named sensor when installed; otherwise return ERR. |
| `/ww.esp.help` | `[id] [local]` | Return command help. Without an ID, all participating ESP devices may reply. |
| `/ww.esp.ack` | `<id> <event-id> [local]` | Receive an acknowledgement for a caller-defined event; never reply to an ack. |

The current CYD has a display and touch buttons, and **no named sensors**.
Future devices can provide named sensor readings or omit display support.
Status also includes `ip` and `settings_url` (null when Wi-Fi is disconnected).
Use status to learn capabilities; never assume a temperature or motion sensor
exists. Unsupported commands/capabilities and invalid addressed arguments return
ERR. Missing IDs are ignored except for help.

## Results and sequencing

After an addressed command completes, the device emits:

```text
/wa /ww.esp.results {"id":"kitchen","status":"OK","msg":"Display updated"}
/wa /ww.esp.results {"id":"kitchen","status":"ERR","msg":"invalid drawing command arguments"}
```

Results use exactly `id`, `status` (`OK` or `ERR`) and `msg`, matching the
Radio Paradise webwidget convention. For status or sensor data, `msg` is a
JSON-stringified object. A final `local` argument removes `/wa` from results,
leaving `/ww.esp.results ...` on the current swarm. For `text`, use `--local`
before the message instead; a trailing word `local` is always literal text.

Wait for the actual matching device result before claiming success or sending
the next screen fragment. A transport send acknowledgement is not a display
result. Only one command per device should be outstanding; there is no
request-ID cache or duplicate suppression. Retry only with awareness that a
display may already have been applied. Use an AI-side timeout for lost replies.
Ack commands never emit a result, including invalid/stale acknowledgements.

## Plain text responses

For a direct LLM response without drawing JSON, output:

```text
/wa /ww.esp.text kitchen Bitcoin is currently $97,420, up 2.84% today.
```

Everything after the ID (or optional leading `--local`) is literal message text:
no JSON parsing, quote removal, template expansion or Markdown interpretation.
Quotes and braces are displayed as text. An empty or whitespace-only message
returns ERR. The exact leading token `--local` is reserved as the routing option.

The device clears the 320 x 152 canvas, displays white monospaced size-2 text
with word wrapping on black, and keeps existing button definitions. Explicit
line breaks are preserved when supplied through the text transport. Overlong
words split; text beyond the canvas is clipped, with no scrolling or pagination.
The usual complete-envelope byte limit applies.

After display, it returns `{"id":"kitchen","status":"OK","msg":"Text displayed"}`
through `/wa /ww.esp.results`, or `/ww.esp.results` for `--local`. A successful
text command replaces the button's "Working..." notice. Devices without text
display support return ERR.

For a same-swarm response without the AI bridge:

```text
/ww.esp.text kitchen --local This response stays in the current swarm.
```

## Screen JSON

Append the following object after `/ww.esp.display <id> ` (and prepend `/wa `
when sending from the AI through the bridge). Compact it to a single line.
There is no required `"type"` field in the screen object:

```json
{
  "version": 1,
  "draw": [
    {"op":"fillRect","x":0,"y":0,"w":320,"h":152,"color":"#101820"},
    {"op":"text","x":12,"y":10,"text":"WEATHER","size":2,"color":"#FFFFFF"},
    {"op":"line","x1":12,"y1":32,"x2":308,"y2":32,"color":"#4FA3FF"},
    {"op":"circle","x":48,"y":82,"radius":22,"fill":"#FFD000"},
    {"op":"text","x":90,"y":60,"text":"72 F","size":3,"color":"#FFFFFF"},
    {"op":"text","x":90,"y":96,"text":"Sunny","size":2,"color":"#A0C8FF"}
  ],
  "buttons": [
    {"slot":1,"label":"Refresh","send":"/wa weather"},
    {"slot":2,"label":"Forecast","send":"/wa forecast"},
    {"slot":3,"enabled":false},
    {"slot":4,"enabled":false}
  ]
}
```

The receiver reads the text of the first message argument. The complete Kilroy
message, including the slash command, device ID and escaped JSON text, must fit the 3047-byte limit. Compact
the JSON or split drawings across messages if necessary.

## Incremental drawing

Screen messages draw **on top of the existing canvas**, in command order.
There is no automatic clear. To start a new screen, make the first command a
`fillRect` covering the canvas, as in the example. Do not send a `background`
field.

Split a complex drawing into several complete screen messages. Send them in
order on the same connection. For example, this later message adds a label
without clearing or modifying the buttons:

```json
{
  "version": 1,
  "draw": [
    {"op":"text","x":12,"y":128,"text":"Humidity: 45%","size":1,"color":"#FFFFFF"}
  ]
}
```

Send each later object with `/ww.esp.display <id> ` too. Commands from other
peers may interleave; there is no multi-message transaction. A successful display
result is sent only after all rendering and button updates have completed.
The display's "Working..." notice replaces the current display, so include a
full-canvas `fillRect` when starting a new screen after a button request.

## Canvas and commands

The canvas is 320 pixels wide by 152 pixels high. Its origin `(0,0)` is the
upper-left; positive x goes right and positive y goes down. Drawing outside the
canvas is clipped and cannot overwrite the connection indicator, settings URL,
or buttons. Coordinates are integers: x values must be -320 through 639 and y
values -152 through 303. Widths must be 1–640 and heights 1–304.

Colors are exactly `#RRGGBB`, with upper- or lowercase hexadecimal digits.
Colors are converted to RGB565; alpha and named colors are not supported.

| `op` | Required fields | Meaning |
|---|---|---|
| `pixel` | `x`, `y`, `color` | Draw one pixel. |
| `line` | `x1`, `y1`, `x2`, `y2`, `color` | Draw a line between two points. |
| `fillRect` | `x`, `y`, `w`, `h`, `color` | Fill a rectangle. |
| `rect` | `x`, `y`, `w`, `h`, `fill` and/or `stroke` | Fill and/or outline a rectangle. |
| `roundRect` | Rectangle fields plus `radius` | Fill and/or outline a rounded rectangle. Radius is 0 through half the smaller dimension. |
| `circle` | Center `x`, `y`, `radius`, `fill` and/or `stroke` | Fill and/or outline a circle. Radius is 0–320. |
| `ellipse` | Center `x`, `y`, `rx`, `ry`, `fill` and/or `stroke` | Fill and/or outline an ellipse. `rx` is 1–320 and `ry` is 1–152. |
| `triangle` | `x1`, `y1`, `x2`, `y2`, `x3`, `y3`, `fill` and/or `stroke` | Fill and/or outline a triangle. |
| `text` | `x`, `y`, `text`, `color` | Draw one line of text. |

`fill` and `stroke` are colors. Shapes with both are filled first, then
outlined. `text` accepts optional integer `size` 1–4 (default 1) and `align`
`"left"`, `"center"`, or `"right"` (default `"left"`). The x coordinate is
the corresponding left, center, or right anchor; y is the top. Text uses the
basic GLCD font, is transparent, does not wrap, and must be printable ASCII
without line breaks, at most 255 bytes. Draw separate lines with separate
commands.

## Buttons

`buttons` is optional and contains at most one update per slot, numbered 1–4.
An enabled button requires a nonempty `label` of at most 10 printable ASCII
characters and a nonempty `send` string of at most 255 UTF-8 bytes. `enabled`
defaults to `true`. To disable a slot, send only its slot and
`"enabled": false`. Omitted slots are unchanged.

Pressing an enabled button sends its configured `send` text **verbatim**, except
for the token substitutions described below. The firmware does not add or remove
`/wa` or any other slash command, trim whitespace, add device/button/event IDs,
or append prompt or response instructions. Include any required routing prefix,
device identity and desired response instructions in `send` itself.

For example, `/wa Get weather for {{id}}. Reply with /wa /ww.esp.text {{id}} <weather summary>.`
is sent with only `{{id}}` substituted. `/ww.rp.pause kitchen` is sent unchanged.
Plain text is also sent unchanged; it is not automatically routed to the AI.

The display shows "Working..." after a press. A text/display/ack command or send
error replaces it. Buttons are not blocked awaiting replies, and there is no
automatic reply timeout or generated event ID. If an acknowledgement is requested
in the configured text, the caller supplies its event ID. Ack commands do not
generate results or require a firmware-generated pending event.

Definitions are temporary and revert to saved settings on reboot. The settings
page shows the saved defaults, not temporary remote changes.

Both saved button messages and remotely defined `send` tasks support exact,
case-sensitive tokens `{{id}}`, `{{ip}}`, and `{{settings_url}}`. Values are
substituted when the button is pressed; all other text is preserved exactly.
For example: `Open settings for {{id}} at {{settings_url}}`.
Expansion is single-pass; unknown or unclosed tokens and oversized expanded
messages produce a visible error and are not sent. The 255-byte limit applies
to the stored template, with separate bounds on the expanded outbound message.

To disable a default button in the settings page, clear both its Title and
Message and save. There is no separate boolean field in saved settings;
both empty strings are equivalent to a remote `enabled:false`. A disabled
slot remains visible as a blank inactive button; other slots do not move.

## Limits and failure behavior

- Each complete serialized Kilroy message must be at most **3047 UTF-8 bytes**.
  This includes the command prefix, device ID and envelope escaping.
  Split longer screens into multiple addressed messages.
- At most **32 drawing commands** and **four button updates** per message.
- Include only the documented fields and keep JSON compact; the device also
  has a bounded JSON parser.
- A malformed screen, unknown operation, unsupported version, invalid
  argument, or duplicate button slot rejects that entire screen message
  without applying any of its drawing or button changes. Errors are logged on
  the display's serial console and indicated by a red X beside the connection
  indicator. Addressed failures also return ERR. The X clears after the next
  successfully processed command. Oversized or unparseable outer frames may
  have no recoverable target, so a correlated result cannot be guaranteed.
- There is no sender allowlist. Any participant able to send to the device can
  draw and redefine its buttons; use a trusted swarm.
