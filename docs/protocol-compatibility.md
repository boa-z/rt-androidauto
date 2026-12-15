# Protocol compatibility and limitations

## D213 discovery checks

On 2026-12-15, the D213 Linux `compat` profile negotiated AAP 1.7 and verified TLS 1.2 with a Redmi Note 8 running PixelOS Android 17 and Android Auto 18.1.664444-release. The first video ChannelOpen request followed the discovery response by 117 ms over USB and 170 ms over wireless in the supplied logs. USB opened video and media. Wireless opened all nine channels and the operator confirmed H.264 display and touch. `Connected` alone records a local response write.

| Wire field | Profile and evidence |
|---|---|
| AAP header | Channel 0 uses 0x03 for version, encapsulated TLS and AuthComplete, then 0x0b for encrypted single frames. ChannelOpen response on the service channel uses 0x0f. Setup, focus and service data use 0x0b. The big-endian message ID sits inside the application record. Header length counts the record and excludes the AAP header. |
| Discovery 1 | One descriptor per enabled transport ID. Video 1, media metadata 2, phone status 3, input 4, PCM 5–7, capture 8 and sensors 9 are Linux assignments. Audio requires an open backend. No Bluetooth, auxiliary display, vehicle controls or Wi-Fi services are inferred. |
| Discovery 2–12 | Name 2, left driver position 6, maker 7, model 8, version 10. Extended metadata adds model 3, year 4, lab identifier 5, build 9 and explicit false for native playback during voice recognition 11. |
| Discovery 13–17 | AAP 1.7 video uses mask 13 zero and display name 14 matching 2. HeadUnitInfo 17 carries maker, model and version in 5, 6 and 8. Extended metadata also fills 1–4 and 7. |
| Video and input | AV 1 is H.264 (3), 4 holds one video config, 6 and 7 explicitly select logical display 0 and MAIN (0). Input 5 targets the same display. Touchscreen 2 contains the video dimensions. USB display uses resolution 1, fps 2, zero margins, 160 DPI and codec 3 in field 10. No extra display or unmeasured physical parameters. |
| Audio and sensors | PCM type 1, audio roles 3/2/1, 48 kHz stereo or 16 kHz mono, 16-bit samples. Sensor entries are night 10 and driving 13. Capture is opt-in. |
| After discovery | Echo Ping timestamps, validate ChannelOpen target, answer AVSetup with OK (2), window 1 and config 0. `initial_video_focus` enables projected focus after video setup. Answer subsequent focus requests, acknowledge sensor subscriptions before events and support empty touch-only InputBinding. |

The Linux OpenSSL peer checks record type 23, version 0303 and lengths. For one AES-GCM record, subtract 4 AAP header bytes, 5 record header bytes, 8 explicit nonce bytes, 16 tag bytes and 2 message ID bytes. The 116, 142, 156 and 285 byte USB writes yield 81, 107, 121 and 250 byte protobuf bodies. These fixtures reconstruct configurations from logs. Length alone cannot recover actual device bytes. The C receiver tests compare decrypted output with independent MAIN fixtures with and without playback. Both 37-byte focus and channel responses are possible. Use the message ID to distinguish them.

Run `python scripts/verify-protocol.py --upstream /path/to/open-android-auto --legacy-aasdk /path/to/aasdk` after installing `requirements-dev.txt`. Add `--trace board.log` for a Linux 1.7 `AA_TRACE=1` log. The tool decodes the local discovery body, checks nested descriptors and rejects unknown fields or noncanonical output in this profile. The trace callback borrows frame and plaintext buffers only during the call. It runs before transport writes. Keep raw application payloads out of logs.

| Reference checkout | Reviewed material |
|---|---|
| [mrmees/open-android-auto](https://github.com/mrmees/open-android-auto/tree/61eab61c5f9968154ff1a80faa8c0a427b208479/oaa) | GPLv3 family, independent 16.x/17.x protobuf oracle and display routing notes. No claim of 18.1 schema equivalence. |
| [f1xpl/aasdk](https://github.com/f1xpl/aasdk/tree/046b3b381595509d0939fa84b14a90978f46ff63/aasdk_proto) | GPLv3 family, legacy oracle. FPS 2 means 60 here and 30 in the modern schema. |
| [opencardev/aasdk](https://github.com/opencardev/aasdk/tree/9bf6adf933665dee26532201719fac14a047ccf1) | GPLv3 family, control framing and modern media enums. |
| [opencardev/openauto](https://github.com/opencardev/openauto/tree/4cc739b813622739b09352655581072fc4d39280) | GPLv3 family, AndroidAutoEntity nested identity. |
| [JanRi3D/OpenAuto](https://github.com/JanRi3D/OpenAuto/tree/8aedc833fe057e3bf0e95b7e2a49ea784cfc3a5b) | MIT, channel open, sensor and initial video focus sequencing. |
| [mrmees/openauto-prodigy](https://github.com/mrmees/openauto-prodigy/tree/3afc5dd8bbacb5ce68e109189b18b14b251fabef) | GPLv3 family, ServiceDiscoveryBuilder display and codec fields. |
| [andreknieriem/open-headunit](https://github.com/andreknieriem/open-headunit/tree/cc94fb39645516118ef29603c63e5a9b4a6f4fd4) | AGPLv3 family, MAIN display and identity field comparison only. |
| [mretallack/AndroidAuto](https://github.com/mretallack/AndroidAuto/tree/84a28ab315f905d10ae208a8c90209734a9b047c) | GPLv3 family, Kotlin discovery builder comparison. |

Linux USB, loopback TCP and wireless defer the first local ping until a channel opens and one heartbeat interval passes without inbound traffic. The original inactivity deadline still applies. The four fixtures have protobuf sizes `baseline` 250 B, `identity` 358 B, `mic` 267 B and `compat` 375 B. Channel 8 adds only a 16 kHz mono 16-bit PCM input. The independent decoder removes this descriptor and compares the remaining bytes within both pairs. On the reported handset, `baseline` and USB `identity` stalled before ChannelOpen; `mic default` produced video and touch on both transports. Extended identity was not needed here. This is not evidence that every phone requires a microphone or that audio capture was verified.

These are source comparisons. No reference application, third-party credential or external protobuf runtime is embedded by these changes.

## Video recovery and mixed input

The reviewed AV message list contains no dedicated IDR request. Open Android Auto `61eab61` defines video service message `0x8008` in `oaa/av/AVChannelMessageIdsEnum.proto`. `VideoFocusIndicationMessage.proto` and `VideoFocusModeEnum.proto` in `oaa/video/` define field 1 (mode) and field 2 (unrequested). OpenAuto `8aedc83` reports a real phone restarting video after `VideoChannel.java` cycles focus in `needKeyframe()`. Its `VideoQueue.java` spaces retries by two seconds. The sender in AndroidAuto `84a28ab` also requests an encoder sync frame on focus regain in `VideoChannel.kt`.

Call `rtaa_receiver_request_keyframe()` from the receiver owner loop after decoder loss. It requires an open, streaming video channel with projected focus established by setup or a phone request. It sends two encrypted service messages on that channel, first NATIVE (`08 02 10 01`), then PROJECTED (`08 01 10 01`). Both carry `unrequested=true`. The SDK returns `RTAA_AGAIN` within two seconds and queues no retry. Either send failure ends the session. The cycle leaves local input and sink state intact on success. Process any subsequent peer Stop/Start normally.

The host TLS test checks ordering, payloads, eligibility, throttling and write failures. A phone may pause video or ignore the cycle. Verify a fresh decodable IDR on the target before claiming recovery. If a decoder only missed startup, a local cache can replay matching SPS/PPS and a complete IDR followed by the uninterrupted dependent frames. An old IDR alone cannot repair a later gap.

For mixed input, leave `input_touch_only` false and list supported keys in `input_keycodes` with `input_keycode_count` set to 1–32. Include 65536 for a rotary controller. Discovery retains the touchscreen. After InputBinding, send bound buttons via `rtaa_receiver_key()` and signed nonzero motion via `rtaa_receiver_rotary()`. Upstream `oaa/input/RelativeInputEventData.proto` defines scan code 1 and signed delta 2 as field numbers. A zero count selects the legacy eight keys unless touch-only mode is set. Host tests interleave rotary and button events during a touch. Physical hardware remains unverified.

## SDK coverage

The current code implements an experimental AAP receiver profile (1.1 by default, configurable 1.1–1.7 negotiation). No Android version, phone model or modern Android Auto APK version has been accepted through device testing. The reviewed Open Android Auto snapshot documents APK 16.1–17.3, including uncertainties and retractions; reading those definitions is not interoperability evidence.

| Surface | SDK implementation | Shared application and remaining work |
|---|---|---|
| USB AOA | Requests 51/52/53, six identities, accessory IDs, endpoint descriptor validation, detach and deadline | Linux re-enumerated the phone on route `1-1` in 1118 ms. Host tests exercise Linux libusb and RT-Thread CherryUSB. Throughput and disconnect timing remain open. |
| AAP framing | Big-endian headers, FIRST/MIDDLE/LAST, bounded stream parsing, per-channel plaintext reassembly | TX uses FIRST/MIDDLE/LAST with plaintext total size, bounded to 65,528 bytes including message ID; microphone PCM up to 65,518 bytes per ACK window slot |
| TLS | TLS 1.2 client, certificate/key load, CA or explicit fingerprint verification | Linux Android Auto CA verification passed on USB and wireless. A TLS record spanning AAP frames fails explicitly. |
| Session | Version, TLS, AuthComplete, discovery, dynamic registry, channel open, heartbeat, shutdown, terminal failure and optional bounded reconnect controller | Navigation focus request/response, voice notifications, battery notifications, explicit call-availability output, and legacy envelope-targeted channel close/reopen are implemented. Full modern feature negotiation and service updates remain absent; platform release acknowledgements remain host responsibilities |
| Video | H.264 capability, setup codec validation, start/session/config, stop, focus callback, timestamp, sink, ACK and byte statistics | Linux wireless displayed 800×480 video in Fusion. Frame latency and actual FPS remain unmeasured. |
| Audio | Media/System/Speech PCM capability, start/stop, timestamped sink, audio focus callback and ACK. Without a focus handler, reply to message 18 with state LOSS (3) in message 19 and continue the session. The value matches AASDK `046b3b3` and Open Android Auto `61eab61`. | Linux `--playback PCM` and Luban-Lite `aa_video start IPV4 PORT audio` share the app's playback workers, grant foreground focus and ACK whole payloads after queue admission. Linux has a synthetic TLS peer and PCM recording test. RT-Thread Host tests cover bounded packet admission and worker lifecycle. D213 speaker routing and phone timing await physical acceptance. |
| Microphone | 16 kHz mono PCM, open/close callback, EC/ANC forwarding, timestamped transmission, bounded ACK window | Linux `--capture PCM` queues four 20 ms blocks. A synthetic peer tests reopen and concurrent playback while withholding microphone ACKs. RT-Thread downsamples `dmic0` and retains one 10 ms block under backpressure. EC/ANC and real assistant/call acceptance remain open. |
| Input | Configurable one to five concurrent contacts, viewport mapping, release/cancel, key repeat, long press and rotary delta | Wireless touch worked on D213 Linux. Five-contact events and indexed lifts have Host coverage. Panel accuracy and physical buttons remain open. |
| Sensors | Selectable Location, CarSpeed, Night and DrivingStatus. Each stream requires its own subscription. | The Linux bench profile uses fixed Night and DrivingStatus values on channel 9. |
| Media information | Optional dynamic descriptor field 9, incoming status 0x8001 and text metadata 0x8003, typed callbacks and reset on channel retirement | Strings limited to 255 bytes; album art and metadata fields 5–7 are skipped. Cluster interaction 0x8002, media browsing and CarLocalMedia remain unsupported |
| Navigation status | Optional semantic descriptor field 8, explicit start/stop, state 0x8003, legacy text turn 0x8004, semantic steps/lanes/destinations 0x8006 and position/ETA 0x8007 | Bounded text/arrays; no icon bytes, legacy 0x8005 or energy forecast 0x8008; no NEXT_TURN_IMAGE capability or full modern CarInfo negotiation |
| Phone status | Optional empty descriptor field 10, call/signal notifications 0x8001, explicit d-pad/cluster input 0x8002 and reset callbacks | Four calls, 127-byte strings; contact photos skipped; Bluetooth HFP, dial/answer/hangup, DTMF, contacts sync and audio routing are separate and unimplemented |
| Wireless | RFCOMM startup, WPP 6.0, status, ping, rejection and deadline | Linux reached TCP after BlueZ pairing, HFP negotiation and WPP messages 5 and 7. Setup-info 11, SCO call routing and phone reconnect remain open. See [wireless.md](wireless.md). |
| Product | Independent C SDK with Linux and RT-Thread ports | Automatic cross-protocol handoff, RT-Thread board acceptance and DHU testing remain open. |

## Schema profile

For a GNSS-only receiver, configure `RTAA_SENSOR` with `sensor_mask = RTAA_SENSOR_LOCATION`. Publish valid fixes from the serialized receiver context with `rtaa_receiver_location`. Latitude and longitude use signed degrees × 10⁷. Optional accuracy, altitude, ground speed and bearing use millimetres, centimetres, mm/s and microdegrees. Omit unavailable measurements using the presence flags. A separate `RTAA_SENSOR_SPEED` subscription takes vehicle speed in mm/s. These encodings match the Open Android Auto sensor schemas and the unit conversions in [LIVI 83f80d5](https://github.com/f-io/LIVI/blob/83f80d558cc83fb11cbbf21f68ae89f981830d0c/native/crates/livi-aa-stack/src/sensors.rs). No upstream runtime code was imported.

Video discovery accepts landscape frames of 800×480, 1280×720 and 1920×1080. The application chooses a geometry its decoder and display can sustain. The same frame dimensions govern touchscreen discovery. `video_dpi` specifies the advertised density, with zero retaining the 160 DPI default. The Host receiver test decodes the discovery response for all three profiles. Actual rendering throughput and phone acceptance require device measurements.

The landscape resolution IDs 1–3 agree across the [AASDK schema at 046b3b3](https://github.com/f1xpl/aasdk/tree/046b3b381595509d0939fa84b14a90978f46ff63/aasdk_proto) and the [Open Android Auto schema at 61eab61](https://github.com/mrmees/open-android-auto/tree/61eab61c5f9968154ff1a80faa8c0a427b208479/oaa/video). Both sources use GPL-3.0-or-later. Their frame-rate enums disagree on the meanings of values 1 and 2. The SDK preserves its existing wire value 1 pending independent trace or phone evidence. Only protocol field values were consulted for these display changes.

`proto/aap.proto` is a bounded subset adapted from Open Android Auto at `61eab61c5f9968154ff1a80faa8c0a427b208479`. nanopb 0.4.9.1 supplies the real C wire codec. Required fields, optional presence bits, signed zigzag ChannelOpen priority, varint bounds, unknown field skipping and bounded repeated arrays are tested. The independent Python protobuf oracle compares 43 message fixtures with the unmodified upstream schema.

This is not a verbatim or complete upstream schema distribution. Message names are shortened, selected enum fields are represented as integer wire values with dispatch validation, unused fields are skipped, the repeated touchscreen capability is emitted as a single message, and arrays/strings have explicit static bounds. Unknown proto2 enum preservation and the full upstream enum semantics are not claimed. The input key list is limited to 32 entries (the legacy eight-key default is retained); discovery advertises at most ten services. A decoder rejects messages exceeding those bounds.

Important corrections carried into this profile: AV Setup field 1 is the media codec, not a configuration index; ChannelOpen priority is signed zigzag; AVStart carries required session and config; ACK uses that session; Speech=1, System=2, Media=3; VideoFocusRequest uses fields 2 and 3; InputEvent touch is field 3. Sensor request uses required sensor type and signed int64 interval. Video margins represent total width/height, not each edge.

Unsupported messages fail explicitly. Host session tests inject messages through an independent mbedTLS server. The board results above apply only to the observed services and phone version.

## Extension checkpoint

See [wired extension implementation and evidence](wired-extensions.md). A configured
version is a negotiation ceiling, not a statement of complete support for that
version. Default version and capabilities remain conservative. Product UI is
unchanged by these SDK additions. Wireless reference differences and remaining
work are recorded explicitly; no RFCOMM/Wi-Fi implementation is claimed here.
