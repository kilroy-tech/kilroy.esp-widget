# kilroy.esp-widget

`kilroy.esp-widget` is an ESP32-2432S028 Cheap Yellow Display client for Kilroy.
It connects to Wi-Fi, joins the configured swarm, and processes addressed
`/ww.esp.<command>` messages as a hardware webwidget. The app name is not a
swarm name or a device ID: the swarm name selects the swarm to join, and the
saved node name identifies this device within that swarm. Both names and the
four message buttons are configurable. The sender skill is named `esp-widget`.

## Hardware and display

The display configuration uses the ST7789 controller, verified on the board
with both micro-USB and USB-C ports. It uses SPI pins 14 (clock), 13 (MOSI),
12 (MISO), 15 (CS), 2 (DC), and 21 (backlight). Other CYD variants can use
different display controllers or wiring. Touch assumes an XPT2046 resistive
controller on pins 25 (clock), 32 (MOSI), 39 (MISO), and 33 (CS), using a
separate hardware SPI bus. TFT_eSPI's missing `TOUCH_CS` warning is expected;
touch is handled by the separate XPT2046 library.

The upper-right inverted triangle shows Wi-Fi signal strength, filling green
from the bottom as RSSI rises from -90 to -50 dBm. It is black when disconnected
and is refreshed every three seconds while connected. The adjacent circle is
green when Wi-Fi is connected and at least one swarm peer stream is open; it is
black otherwise. A black circle can simply mean no other peer is online,
not that the device failed to join. Before incoming content arrives, the status
shows `Connected to <swarm name> as <id>` when Wi-Fi is connected and a swarm
peer stream is open. Discovery is retried every 10 seconds without
peers (30 seconds with peers), and DHT bootstrap is refreshed every 30 seconds
while no peer is open. After
Wi-Fi reconnects or its IP address changes, the app refreshes its local address,
closes stale streams and refreshes bootstrap, discovery and announcement, including
after brief disconnections. In addition to SDK automatic reconnection, the app
retries Wi-Fi every 10 seconds offline and restarts the Wi-Fi driver every
60 seconds if recovery stalls, without erasing credentials or rebooting the app.
Runtime recovery continues indefinitely without entering the setup portal.
Disconnect reasons and recovery failures are logged to serial.
A red X to the left indicates an incoming message
processing error or truncation; it clears after the next successfully processed
command. Messages without a text argument and unrelated swarm traffic are ignored without setting the X.
The bottom buttons broadcast their configured text using
the configured node name. After a button press, a status-bar spinner runs without
changing the canvas. It stops on the next addressed command, a send failure, or
30 seconds after the most recent press. It is an activity indicator, not a
delivery receipt; unrelated swarm traffic does not stop it. Buttons
send their configured text verbatim except for token substitutions. The firmware
does not add/remove slash prefixes, trim text or append identities or instructions.
Configure any `/wa` routing and response instructions in the button text itself.
Buttons are not gated on a reply; the spinner timeout does not cancel a request.
Sending requires
an open peer and an NTP-synchronized clock for the envelope's Unix timestamp.
Send failures are indicated by the red X and logged to serial without replacing
the canvas. A queued write is not a delivery receipt.

## Slash command processing

The complete sender contract is in [the esp-widget skill](skills/esp-widget/SKILL.md).
All devices share the same command names and receive their target ID as a
positional argument; IDs are not embedded in command names.

| Command | Arguments | Behavior |
|---|---|---|
| `/ww.esp.display` | `<id> <screen-json> [local]` | Validate and apply additive drawing and temporary button updates. |
| `/ww.esp.text` | `<id> [--local] <plain text>` | Replace the canvas with word-wrapped text, keeping buttons unchanged. |
| `/ww.esp.status` | `<id> [local]` | Report installed capabilities, limits, button labels and current state. |
| `/ww.esp.sensor` | `<id> <name> [local]` | Read an installed named sensor; otherwise return ERR. |
| `/ww.esp.help` | `[id] [local]` | Return help; without an ID, all participating ESP devices may reply. |
| `/ww.esp.ack` | `<id> <event-id> [local]` | Receive a caller-defined acknowledgement; never reply to an ack. |

When sending through the AI webwidget bridge, output only the command, prefixed
with `/wa`, without commentary, Markdown fences or manual escaping. The bridge
normally strips `/wa`; the device accepts either wrapped or unwrapped commands
for direct same-swarm compatibility. Transport messages use `text/plain`.
Raw JSON, ordinary chat, other namespaces, commands for other IDs and result
messages are ignored without changing the canvas or emitting a reply. Missing
IDs are ignored except for help. Invalid addressed arguments and unsupported
commands or capabilities return ERR, except that ack never emits a result.

The display accepts incremental graphics and temporary button definitions
as `/ww.esp.display <id> <json>` in the text of ordinary Kilroy messages; no special
transport fields or MIME type are needed. Each screen message draws on the existing 320 × 170
canvas; start a new screen with `{"op":"clearScreen"}` to clear it to black.
Use `fillRect` to paint, erase or redraw rectangular regions, including the
entire canvas when needed; it is not the new-screen command.
Clear executes in drawing order, preserves buttons
unless explicitly updated, and counts toward the 32-command limit. Status reports
`clear_screen:true`. Remote button definitions last
until changed or restarted and do not alter saved settings. Unaddressed raw JSON and
ordinary chat no longer update the display. The complete sender syntax is in
[SKILL.md](skills/esp-widget/SKILL.md); the reusable graphics parser is in
[KilroyScreen](lib/KilroyScreen/). Any peer able to send to the device can
draw and change its temporary buttons; there is no sender allowlist.

For plain text responses, use `/ww.esp.text <id> [--local] <plain text>` (prepend
`/wa` when the AI sends through the bridge). It clears the canvas and displays
word-wrapped white monospaced text on black without changing the buttons, then
returns a `Text displayed` result. Text is literal, not JSON; a trailing `local`
is not a routing option. Empty text returns an error. Text beyond the canvas is
clipped without scrolling.

The saved node name is the command-routing device ID, compared case-insensitively.
Use a different ID on each device, with 1-31 ASCII letters, digits, underscores or hyphens.
There is no wildcard device mode.
Existing saved settings and button tasks are retained. If an old node name is not
a valid ID, use the settings page to change it; the device does not join until it
has a valid ID.

The shared [KilroyESP](lib/KilroyESP/) library handles addressed command parsing,
capability dispatch, result encoding and button-token substitution.
`status` reports capabilities and limits, `help` describes commands, and `sensor`
queries return explicit errors because no named sensors are installed on this CYD.
Future headless devices can implement sensor capabilities without a display.
Status includes the current IP address and settings URL. Button tasks support
`{{id}}`, `{{ip}}` and `{{settings_url}}`, expanded when pressed; malformed or
unknown tokens and oversized expanded tasks cause a visible error without sending.
Internal UI messages wrap at whitespace; an individual word longer than a line
is split. This does not change JSON drawing text, which remains unwrapped.
To disable a saved button, clear both its title and message, then save. This is
the saved-settings equivalent of remote `enabled:false`; the slot remains blank
and inactive rather than being removed from the layout.
After an addressed command completes, results use exactly `id`, `status`
(`OK` or `ERR`) and `msg`, matching other Kilroy webwidgets:

```text
/wa /ww.esp.results {"id":"kitchen","status":"OK","msg":"Display updated"}
```

For status and sensor data, `msg` is a JSON-stringified object. A final `local`
argument omits `/wa` from the result; text instead uses leading `--local`.
Display success results are queued only after rendering and button updates
complete. Keep only one command outstanding per device and wait for its matching
result before claiming success or sending the next fragment. There is no
request-ID cache or duplicate suppression; a retry may apply a drawing again.
Use an AI-side timeout for lost replies.
`ack` receives an acknowledgement for a caller-defined event and never replies,
avoiding loops. The firmware does not generate or track button event IDs.

The touch mapping uses approximate raw bounds of 200–3900 on both axes with
rotation 1. Panels vary: each initial touch is logged with its raw and mapped
coordinates to help adjust the bounds or orientation in `handleTouch()` if
the button does not line up.

## Configuration

On startup the device tries its saved Wi-Fi network for up to 30 seconds,
retrying failed or disconnected attempts at 10-second intervals. If it has no
saved credentials or still cannot connect, it starts a password-protected `Kilroy-XXXX`
setup hotspot. Join that hotspot using the password shown on the display.
The captive portal should open automatically; if it does not, browse to
`http://192.168.4.1` and select the Wi-Fi network. The setup password changes
on each boot. If saved credentials exist and the hotspot is unused for two
minutes, the device retries the saved network automatically. A device without
saved credentials, or one explicitly put into Wi-Fi setup, keeps the hotspot
open for configuration.

Once connected, open the settings URL initially displayed above the buttons from a
device on the same network. The URL is part of the drawing canvas: later
content can overwrite it, and control refreshes do not restore it. Request
`/ww.esp.status <id>` to retrieve `settings_url` after it disappears. Set the
node name, swarm name, and button titles
and messages, then save. Saving restarts the display to join the selected
swarm. Choose **Cancel** to discard unsaved changes without restarting. Both
confirmation pages provide a link to edit settings again; after saving, wait
for the display to restart before following it.
The default names are `esp_swarm` and `esp-test-001`. Button titles
are limited to 10 printable ASCII characters and messages to 255 UTF-8 bytes;
leave both title and message empty to disable a button. To change the Wi-Fi
network, choose **Change Wi-Fi** on the settings page and follow the setup
hotspot instructions after the restart. Previously saved Wi-Fi credentials
are not erased merely by requesting setup.

The settings page has **no login or TLS**: anyone who can reach the device
can read or change its settings. Use it only on a trusted network. The Wi-Fi
credentials and settings are stored in device flash, not compiled into the
firmware; the old `wifi_credentials.h`, if present, is no longer used. Flash
storage is not encrypted by this application.

The device generates a persistent swarm identity on first boot and stores its
seed in NVS. Erasing NVS changes the identity. The seed is not encrypted by
this application; device flash-encryption configuration is separate.

## Build and upload

Connect the board with a USB data cable, then run:

```sh
pio device list
pio run
pio run -t upload --upload-port /dev/cu.usbserial-PORT
pio device monitor --port /dev/cu.usbserial-PORT --baud 115200
```

Replace the example port with the board's actual serial port. Reset the board
after opening the monitor to see the startup messages.

If flashing fails to connect, close other serial monitors and use a known-good
data cable. Hold BOOT while starting the upload; if needed, press and release
RESET while holding BOOT, then release BOOT once the upload begins. No
whole-flash erase is needed for a normal upload.

On this machine, the Homebrew `pio` currently uses unsupported Python 3.15.
If it reports a Python version error, use `~/.platformio/penv/bin/pio` in place
of `pio`; that installation uses a supported Python version.

## KilroySwarm library and reuse in other ESP32 projects

[KilroySwarm](lib/KilroySwarm/) is a reusable ESP32 Arduino transport library
for topic discovery, announcement and encrypted peer streams. It does not
depend on the CYD display, `/ww.esp` commands or the Kilroy message envelope.
The topic is the SHA-256 hash of the configured swarm name's UTF-8 bytes.

To use it in another ESP32 project, copy `lib/KilroySwarm` into that project's
PlatformIO `lib` directory, including its bundled sources and license notices.
Connect Wi-Fi, create one application-lifetime instance, and call `begin()`
with the swarm name, a persistent random 32-byte identity seed, the local IPv4
address and callbacks. Call `poll()` frequently and `broadcast()` from the
same task. Callbacks run on that task; received bytes are a stream, not complete
messages, and callback data is valid only during the callback. The consuming
application must provide its own framing and message processing. A successful
broadcast queues bytes for open peers; it does not confirm delivery.
After Wi-Fi reconnects or its IPv4 address changes, call `networkRestored()`
with the current address from that same task to refresh discovery and close
stale streams.

The library currently supports eight concurrent peers, including pending
connections, and has no stop/restart API. It uses the SDK's libsodium and
requires a 1 kHz FreeRTOS tick and at least a 20 KiB task stack; this app uses
32 KiB. It has been exercised with PlatformIO espressif32 6.12.0 on an original
ESP32 with 4 MB flash and no external PSRAM. Other ESP32 configurations and
eight simultaneous live streams still need validation. See the
[library README](lib/KilroySwarm/README.md) for the API lifecycle and upstream
provenance. Projects that also need the ESP webwidget protocol can reuse
[KilroyESP](lib/KilroyESP/) and supply their own display or sensor capabilities.

## Limits

The current application supports up to 8 concurrent peers, including pending
connections. This capacity has not yet been validated with 8 live streams.
It accepts complete Kilroy JSON envelopes up to 3047 bytes and processes the first
text argument. This limit includes slash commands, IDs and escaped payloads.
Screen messages have additional
limits documented in the esp-widget skill. Errors and truncation are reported on serial.
Sender names are message claims, not verified identities. A swarm name is
not an access-control mechanism.

The library has been exercised on this original ESP32 with 4 MB flash and no
external PSRAM; other ESP32 variants have not yet been verified. The swarm
task reserves 32 KiB of stack. The Arduino SDK's UDP receive mailbox is smaller
than upstream recommends, so sustained traffic and packet-loss behavior need
further testing. Wi-Fi reconnection and larger swarms have not been verified.

Run the host-side screen, peer-management, framing, message, and touch tests with:

```sh
clang++ -std=c++17 -Wall -Wextra -Werror -I .pio/libdeps/esp32dev/ArduinoJson/src -I lib/KilroyScreen/src test/test_screens.cpp lib/KilroyScreen/src/KilroyScreen.cpp -o /tmp/test-screens
/tmp/test-screens
clang++ -std=c++17 -Wall -Wextra -Werror -I .pio/libdeps/esp32dev/ArduinoJson/src -I lib/KilroyScreen/src -I lib/KilroyESP/src test/test_esp.cpp lib/KilroyESP/src/KilroyESP.cpp lib/KilroyScreen/src/KilroyScreen.cpp -o /tmp/test-esp
/tmp/test-esp
clang++ -std=c++17 -Wall -Wextra -Werror -I test/stubs test/test_swarm_peers.cpp -o /tmp/test-swarm-peers
/tmp/test-swarm-peers
clang++ -std=c++17 -Wall -Wextra -Werror test/test_jsonframes.cpp -o /tmp/test-jsonframes
/tmp/test-jsonframes
clang++ -std=c++17 -Wall -Wextra -Werror -I .pio/libdeps/esp32dev/ArduinoJson/src test/test_controls.cpp -o /tmp/test-controls
/tmp/test-controls
```
