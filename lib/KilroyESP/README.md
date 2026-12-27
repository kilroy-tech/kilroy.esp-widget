# KilroyESP

Transport-independent `/ww.esp` command parsing and webwidget-style results,
using ArduinoJson. Device IDs are positional arguments, not part of the command
namespace. `parse()` modifies a caller-owned text buffer and ignores unrelated
traffic, other targets and results. Its argument pointers remain valid only
while that buffer is alive.

Implement `Capabilities::status()` and override installed capabilities:
`display()`, `text()`, `sensor()` and `acknowledge()`. Unsupported display/text/sensor operations
return errors by default. Status must report only installed capabilities.
Call `execute()` on the device's execution/UI task. It validates display JSON,
invokes the capability, then encodes `/wa /ww.esp.results {id,status,msg}`.
`local` omits `/wa`. Text commands use `/ww.esp.text <id> [--local] <message>`;
the remaining message is literal and must be nonempty. `--local` must precede
text so a trailing word `local` is not mistaken for routing. Text results are
generated after the text capability returns. Status and sensor data are serialized into the `msg` string.
The caller must handle output-buffer failures and transport errors explicitly.

Ack commands do not generate results. Button text is sent verbatim after token
substitution, with no prefix removal/addition or prompt wrapping. Routing,
response instructions and any event IDs must be supplied in the configured text.
The CYD does not block buttons awaiting responses or impose a reply timeout.
`expandTask()` performs bounded, single-pass substitution of `{{id}}`, `{{ip}}`
and `{{settings_url}}` in action templates; unknown/unclosed tokens and overflow
return an error for the caller to report.

See [the sender skill](../../skills/esp-widget/SKILL.md) for the wire contract.
