# ESP Swarm

ESP32-2432S028 Cheap Yellow Display client for Kilroy. It connects to
Wi-Fi, joins the `esp-test-001` swarm, and processes addressed `/ww.esp` commands
as a hardware webwidget. The node name, swarm name, and four
message buttons are configurable; the topic is the SHA-256 hash of the
swarm name's UTF-8 bytes.

The display configuration uses the ST7789 controller, verified on the board
with both micro-USB and USB-C ports. It uses SPI pins 14 (clock), 13 (MOSI),
12 (MISO), 15 (CS), 2 (DC), and 21 (backlight). Other CYD variants can use
different display controllers or wiring. Touch assumes an XPT2046 resistive
controller on pins 25 (clock), 32 (MOSI), 39 (MISO), and 33 (CS), using a
separate hardware SPI bus. TFT_eSPI's missing `TOUCH_CS` warning is expected;
touch is handled by the separate XPT2046 library.

A green indicator in the upper-right means at least one peer stream is open;
it has a black fill otherwise. A red X to its left indicates an incoming message
processing error or truncation; it clears after the next successfully processed
command. Messages without a text argument and unrelated swarm traffic are ignored without setting the X.
The bottom buttons broadcast their configured text using
the configured node name. After a button press, the display shows "Working..."
until an addressed text/display/ack response or send error replaces it. Buttons
send their configured text verbatim except for token substitutions. The firmware
does not add/remove slash prefixes, trim text or append identities or instructions.
Configure any `/wa` routing and response instructions in the button text itself.
Buttons are not gated on a reply, and no automatic reply timeout is imposed. Sending requires
an open peer and an NTP-synchronized clock for the envelope's Unix timestamp.
Failure to send is shown on screen and logged to serial. A queued write is not
a delivery receipt.

The display accepts incremental graphics and temporary button definitions
as `/ww.esp.display <id> <json>` in the text of ordinary Kilroy messages; no special
transport fields or MIME type are needed. Each screen message draws on the existing 320 × 152
canvas; use an explicit `fillRect` to clear it. Remote button definitions last
until changed or restarted and do not alter saved settings. Unaddressed raw JSON and
ordinary chat no longer update the display. "Working..." replaces the current display. The complete sender syntax is in
[SKILL.md](skills/esp-widget/SKILL.md); the reusable parser is in
[KilroyScreen](lib/KilroyScreen/). Any peer able to send to the device can
draw and change its temporary buttons; there is no sender allowlist.

For plain text responses, use `/ww.esp.text <id> [--local] <plain text>` (prepend
`/wa` when the AI sends through the bridge). It clears the canvas and displays
word-wrapped white monospaced text on black without changing the buttons, then
returns a `Text displayed` result. Text is literal, not JSON; a trailing `local`
is not a routing option. Empty text returns an error. Text beyond the canvas is
clipped without scrolling. A successful text response replaces "Working...".

The saved node name is the command-routing device ID, compared case-insensitively.
Use a different ID on each device, with 1-31 letters, digits, underscores or hyphens.
Existing saved settings and button tasks are retained. If an old node name is not
a valid ID, use the settings page to change it; the device does not join until it
has a valid ID.

The shared [KilroyESP](lib/KilroyESP/) library handles addressed command parsing,
webwidget-style `/wa /ww.esp.results {id,status,msg}` responses and action formatting.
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
AI bridge output uses `/wa /ww.esp.display <id> ...`; the device accepts wrapped
or unwrapped commands. A final `local` argument omits `/wa` from the result.
Display success results are queued only after rendering completes. Wait for the
device result before sending the next fragment; no duplicate-request cache exists.
`ack` receives an acknowledgement for a caller-defined event and never replies,
avoiding loops. The firmware does not generate or track button event IDs.

The touch mapping uses approximate raw bounds of 200–3900 on both axes with
rotation 1. Panels vary: each initial touch is logged with its raw and mapped
coordinates to help adjust the bounds or orientation in `handleTouch()` if
the button does not line up.

## Configuration

On startup the device tries its saved Wi-Fi network. If it has no saved
credentials or cannot connect, it starts a password-protected `Kilroy-XXXX`
setup hotspot. Join that hotspot using the password shown on the display.
The captive portal should open automatically; if it does not, browse to
`http://192.168.4.1` and select the Wi-Fi network. The setup password changes
on each boot. If saved credentials exist and the hotspot is unused for two
minutes, the device retries the saved network automatically. A device without
saved credentials, or one explicitly put into Wi-Fi setup, keeps the hotspot
open for configuration.

Once connected, open the settings URL displayed above the buttons from a
device on the same network. Set the node name, swarm name, and button titles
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

## Limits

The current application supports up to 8 concurrent peers, including pending
connections. This capacity has not yet been validated with 8 live streams.
It accepts complete Kilroy JSON envelopes up to 3047 bytes and processes the first
text argument. This limit includes slash commands, IDs and escaped payloads.
Screen messages have additional
limits documented in the screen skill. Errors and truncation are reported on serial.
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
