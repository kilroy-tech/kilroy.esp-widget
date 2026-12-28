# KilroySwarm

An application-lifetime ESP32 Arduino wrapper for topic discovery, topic
announcement, and encrypted peer streams. It does not depend on a display
or on the Kilroy message format.

Create one instance for the lifetime of the task, connect Wi-Fi, then call
`begin()` with a UTF-8 swarm name, a persistent random 32-byte identity seed,
the local IPv4 address, and callbacks. Call `poll()` frequently from that
same task. All callbacks run on that task; incoming data is a byte stream,
not necessarily complete application messages. The callback data is valid
only during the call. Peer callbacks report open and closed streams, not failed
connection attempts. Call `broadcast()` on the same task to queue a copy of
bytes for each open peer. Its result reports whether the arguments were valid,
how many peers were targeted, and how many writes were queued; it does not
confirm delivery. There is currently no stop/restart API.

After Wi-Fi reconnects or its IPv4 address changes, call `networkRestored()`
with the current address on that same task. It replaces the advertised local
address, closes stale streams, and schedules fresh bootstrap, topic lookup and
announcement. Topic lookups repeat every 10 seconds without peers (30 seconds
with peers), and bootstrap is refreshed every 30 seconds while no peer is open.
Having no open peers does not by itself
mean the device has failed to participate in the swarm.

The wrapper supports up to 8 concurrent peers, including pending connections.
Topic lookup retains up to 32 discovered keys, including the local key; it
logs a warning if the results may have been truncated. Capacity is not a
delivery guarantee, and 8 concurrent streams have not yet been validated on
the target board. It uses the SDK's libsodium,
and requires a 1 kHz FreeRTOS tick and at least a 20 KiB task stack (32 KiB
is used by the example). It has been tested with PlatformIO espressif32
6.12.0 and an original ESP32; other ESP32 configurations need validation.

## Upstream

The `src/hdht`, `src/uv_esp`, and `src/libudx` sources come from
[hyperdht-esp32](https://github.com/linyao0177/hyperdht-esp32), revision
`1c2f70c4750c5541525d9880295bb8305f8ed5fc`. That experimental project
originally targets ESP32-C3 and ESP-IDF 5.3 or later. This PlatformIO port
uses the original ESP32's Arduino/ESP-IDF 4.4 SDK; the on-device test is not
a general certification of that combination.

The upstream `stream.h` was renamed to `hdht_stream.h` to avoid colliding with
Arduino's `Stream.h` on case-insensitive filesystems. The uv compatibility
header supplies a missing IPv4-mapped IPv6 address check for the older SDK.
Upstream licensing and notices are in `UPSTREAM-LICENSE`, `UPSTREAM-NOTICE`,
and `src/libudx/libudx/`.
