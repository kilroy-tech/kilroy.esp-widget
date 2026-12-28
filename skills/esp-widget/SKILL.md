SKILL_ID esp-widget
SKILL_TEXT

# esp-widget: ESP and CYD Display Communication

Communicate with physical ESP32 widgets and the software-only `cyd-widget`
using the same `/ww.esp.*` protocol. Both current CYD implementations provide a
320 x 170 drawing canvas and four message buttons, with no named sensors.
Other ESP devices may have different capabilities; query status rather than
assuming a display or sensor exists.

## Identity and setup

Every device/widget on a swarm needs a distinct ID: 1-31 ASCII letters, digits,
underscores or hyphens. Target IDs match case-insensitively; command names,
drawing opcodes and template tokens use the exact spelling documented here.
There is no wildcard target.

- **Physical device:** its saved node name is the ID. Configure it using the
  settings URL shown at startup or returned by status.
- **Browser cyd-widget:** launch through Kilroy's managed WebWidget launcher at
  `/kilroypublic/webwidgets/cyd-widget/index.html`. Let the launcher supply
  bootstrap credentials; supply `id=kitchen` through `additional_search_args`
  when using the webwidget open tool. Saved settings override the launch ID;
  otherwise the default is `cyd-test-001`. Supply `id` only once. The ID is not
  the SDK process alias. Click the header ID to edit settings. Opening a settings
  URL alone does not provide the managed bootstrap needed for messaging.

## Commands and routing

When sending through the AI WebWidget bridge, emit only the command as one line:

```text
/wa /ww.esp.status kitchen
```

Do not add commentary, Markdown fences, surrounding quotes or manual escaping.
The bridge normally strips `/wa`; both implementations accept either one outer
`/wa` or an unwrapped command. Transport is `text/plain`. Ordinary chat, raw
JSON, other namespaces, result messages and commands for other IDs are ignored.

| Command | Arguments | Behavior |
|---|---|---|
| `/ww.esp.display` | `<id> <screen-json> [local]` | Apply incremental graphics and button updates. |
| `/ww.esp.text` | `<id> [--local] <plain text>` | Replace the canvas with wrapped white size-2 text on black; preserve buttons. |
| `/ww.esp.status` | `<id> [local]` | Report capabilities, limits and current state. |
| `/ww.esp.help` | `[id] [local]` | Return help; without an ID, all compatible participants may reply. |
| `/ww.esp.sensor` | `<id> <name> [local]` | Read an installed sensor; return ERR if unavailable. |
| `/ww.esp.ack` | `<id> <event-id> [local]` | Stop activity without changing the canvas; never reply, even for an invalid ack. |

Use targeted help to avoid replies from every widget. Missing targets are ignored
except for help. A final `local` omits `/wa` from results. For text, use only
leading `--local`; a trailing word `local` is literal message text.

## Results and sequencing

Addressed commands other than ack return the existing result format:

```text
/wa /ww.esp.results {"id":"kitchen","status":"OK","msg":"Display updated"}
/wa /ww.esp.results {"id":"kitchen","status":"ERR","msg":"invalid drawing command arguments"}
```

Results have exactly `id`, `status` (`OK` or `ERR`) and `msg`. Error wording may
vary. Status and sensor data are JSON-stringified objects inside `msg`.
Local results start with `/ww.esp.results` instead.

Wait for the matching ID's actual result before claiming success or sending the
next fragment. Keep one command outstanding per target. Transport acknowledgements
are not rendering results or delivery receipts. There is no request-ID cache,
duplicate suppression or multi-message transaction; retries can reapply drawing
and other peers' commands can interleave. Use an AI-side timeout for missing replies.

## Drawing

Send a version-1 object after `/ww.esp.display <id> `. `draw` and `buttons`
are optional arrays; empty arrays and button-only updates are valid, but explicit
`null` is not. No `type` field is required. Do not send `background`.
Compact the actual transmitted JSON to one line.

For larger scenes, send button definitions in a separate button-only display
message to leave more room for graphics. Wait for each result before continuing.
Combined drawing/button updates remain valid when they fit and should be used
when the changes need to apply together.

Example new screen:

```json
{
  "version": 1,
  "draw": [
    {"op":"clearScreen"},
    {"op":"text","x":12,"y":10,"text":"WEATHER","size":2,"color":"#FFFFFF"},
    {"op":"circle","x":48,"y":82,"radius":22,"fill":"#FFD000"},
    {"op":"text","x":90,"y":60,"text":"72 F","size":3,"color":"#FFFFFF"}
  ],
  "buttons": [
    {"slot":1,"label":"Refresh","send":"/wa Get weather for {{id}}. Reply with /wa /ww.esp.text {{id}} <summary>."},
    {"slot":2,"enabled":false},
    {"slot":3,"enabled":false},
    {"slot":4,"enabled":false}
  ]
}
```

After its OK result, this later display adds content without clearing pixels or
changing buttons:

```json
{
  "version": 1,
  "draw": [
    {"op":"text","x":12,"y":140,"text":"Humidity: 45%","color":"#A0C8FF"}
  ]
}
```

Drawing is additive, ordered and clipped to the canvas, never header indicators
or buttons. The origin is upper-left; x increases right and y increases down.
The physical device's startup settings URL occupies the canvas and may be erased.

### clearScreen

Start a new drawing with `{"op":"clearScreen"}`; omit it for incremental updates.
It clears the complete canvas to black, preserving buttons unless that display
also explicitly updates them. It executes at its position in `draw`: earlier
pixels are erased and later commands draw on black. Multiple clears are allowed
and count toward the 32-operation limit.

In the browser, `clearScreen` also starts a fresh restorable drawing context;
restoration is best-effort and does not affect command success.

```text
/wa /ww.esp.display kitchen {"version":1,"draw":[{"op":"clearScreen"}]}
```

The entire display is validated before any changes, including clears. Invalid
later drawing or button updates prevent the clear too. There is only the normal
single display result, emitted after drawing/button updates complete.

Use `fillRect` to paint, erase or redraw rectangular regions, including the whole
canvas when needed. For a nonblack new background, paint it after `clearScreen`;
`fillRect` is not the new-drawing marker. Both current implementations report
`clear_screen:true`; check status before using it on older implementations.

### Operations and bounds

Colors are exactly `#RRGGBB`, quantized to RGB565. Alpha and named colors are
unsupported. All numeric fields are integers.

| `op` | Fields besides `op` |
|---|---|
| `clearScreen` | None |
| `pixel` | `x,y,color` |
| `line` | `x1,y1,x2,y2,color` |
| `fillRect` | `x,y,w,h,color` |
| `rect` | `x,y,w,h,fill` and/or `stroke` |
| `roundRect` | Rectangle fields plus `radius` |
| `circle` | `x,y,radius,fill` and/or `stroke` |
| `ellipse` | `x,y,rx,ry,fill` and/or `stroke` |
| `triangle` | `x1,y1,x2,y2,x3,y3,fill` and/or `stroke` |
| `text` | `x,y,text,color`; optional `size,align` |

For the 320 x 170 canvas: x coordinates are -320 through 639; y coordinates
-170 through 339; widths 1-640; heights 1-340; circle radius 0-320; ellipse
`rx` 1-320 and `ry` 1-170. Rounded-rectangle radius is
0 through floor(min(w,h)/2). Shapes fill before outlining; bare `color` cannot
replace `fill`/`stroke`.

Drawing text is transparent, unwrapped printable ASCII, at most 255 bytes.
`size` is 1-4 (default 1); `align` is `left`, `center` or `right` (default left).
x is the alignment anchor and y is the top. The GLCD font advances six pixels
per character with eight-pixel line height at size 1. Draw separate lines with
separate commands. Raster edges may differ between browser and hardware.

## Plain text

```text
/wa /ww.esp.text kitchen The current temperature is 72 F.
/ww.esp.text kitchen --local This stays in the current swarm.
```

After the target and optional leading `--local`, separator whitespace is consumed
and the remaining text is literal: no JSON parsing, quote removal, template
expansion or Markdown interpretation. Internal whitespace and explicit line breaks
are preserved. Empty or whitespace-only messages return ERR.

Text clears the canvas to black, wraps words in white size-2 bitmap text, splits
overlong words and clips overflow without scrolling or pagination. Buttons remain
unchanged. Use ASCII for predictable display. Success returns `msg:"Text displayed"`.

## Buttons

Four fixed slots are numbered 1-4. Each display may update each slot at most once.
An enabled button requires a nonempty `label` of at most 10 printable ASCII
characters and nonempty `send` of at most 255 UTF-8 bytes. `enabled` defaults to
true and must be boolean when supplied. Disable with only
`{"slot":3,"enabled":false}`. Omitted slots are unchanged; disabled slots stay
blank and inactive without moving other buttons.

A button-only update leaves the drawing canvas unchanged:

```text
/wa /ww.esp.display kitchen {"version":1,"buttons":[{"slot":2,"label":"Forecast","send":"/wa Get tomorrow's forecast for {{id}}."}]}
```

Presses send the configured text **verbatim except token substitution**. No slash
prefix, device/button/event ID, prompt instructions or whitespace changes are
added. Include any `/wa` routing and desired response instructions yourself.
Ordinary text is not automatically routed to the AI.

Tokens are exact and case-sensitive, expanded once when pressed:

| Token | Physical device | Browser cyd-widget |
|---|---|---|
| `{{id}}` | Configured target ID | Configured target ID |
| `{{ip}}` | Current Wi-Fi IP | Unavailable: error, no send |
| `{{settings_url}}` | Device HTTP settings URL | Browser settings URL with ID and `#settings`, excluding bootstrap credentials |

Unknown/unclosed tokens and oversized expansions fail visibly without sending.
Substituted values are not expanded recursively. Templates may contain Unicode
and line breaks; drawing text has the stricter ASCII rules above. Keep tasks
concise: sending definitions separately leaves room in incoming display messages
but does not reduce the size of the outgoing task after token expansion.

A spinner runs without changing the canvas. It stops on the next addressed
command, a matching send failure, or 30 seconds after the latest press. Unrelated
traffic does not stop it. Buttons do not wait for replies; the timeout does not
cancel requests or establish delivery. No event ID is generated automatically.
If requesting an ack in a task, supply your own event ID.

Saved settings define defaults; remote updates do not overwrite them. Clear both
saved label/title and message to disable a default button.

## Platform differences

- **Physical device:** settings save restarts the device; reboot restores saved
  buttons and does not restore drawings. Wi-Fi strength and open swarm peers have
  separate indicators. Send failures set the red X and log to serial without
  replacing the canvas.
- **Browser:** settings save replaces active defaults without clearing pixels.
  Refresh restoration is a best-effort user convenience, separate from drawing
  and button command processing. Persistence overflow or storage failures must
  not prevent valid updates from appearing or turn a successful update into ERR;
  agents do not need to track storage budgets or reset drawings for persistence.
  Commands sent while the UI is absent are not rendered or replayed. Connection
  means SDK readiness, not confirmed peers. Errors have a dismissible overlay and
  red X. Startup, disconnection or settings saves may temporarily disable controls.

These persistence differences do not change the shared drawing command syntax.

## Status, limits and errors

Request `/wa /ww.esp.status <id>` and JSON-parse `msg`. Shared fields include
`id`, `display`, `text`, `touch`, `canvas_width`, `canvas_height`, `clear_screen`,
`max_message_bytes`, `max_draw_commands`, `connected`, `message_error`, `sensors`
and four `buttons` entries with `slot,label,enabled`.

Physical status also provides `max_peers` (currently 8), `ip` and `settings_url`;
the latter two are null without Wi-Fi. Browser `max_peers` and `ip` are null;
`settings_url` opens browser settings. Browser-only fields include
`connection_scope:"sdk-transport"`, `message_limit_scope:"command-text"`,
`drawing_context_active`, `max_drawing_context_bytes` and read-only `pdAlias`.

- At most **32 drawing operations**, including clears, and **four unique button
  updates** per display.
- Hardware limits each **complete escaped Kilroy envelope to 3047 UTF-8 bytes**;
  browser limits **command text to 3047 bytes**. Use the stricter hardware budget
  for shared messages: allow for prefix, ID, metadata and escaping. Compact JSON
  and split large drawings into acknowledged fragments.
- Malformed screens, unsupported versions, unknown operations, invalid arguments
  and duplicate slots reject the entire display without changing pixels/buttons.
  Addressed failures return ERR, except ack never replies. Oversized or malformed
  outer transport frames may have no recoverable target and no result.
- The next successfully processed command clears the red error indicator.
  There is no sender allowlist; use a trusted swarm.
