# Testing

Tests link the actual production C sources, nanopb runtime and mbedTLS. USB and media devices are replaced only at their public seams. The TLS/session tests run a real mbedTLS server with public test-only identities and real entropy, handshake messages, certificates and encrypted application records. They do not replace the production parser/codec/dispatcher with a mock protocol implementation.

| CTest group | Coverage |
|---|---|
| core | Incremental stream parsing, big-endian framing, sticky parser error, bounded random headers, interleaved independent assemblies, orphan fragment and huge-total rejection; AOA control sequence and malformed descriptors; partial writes/zero progress; FULLSCREEN/FUSION touch edges |
| protobuf | Independent ChannelOpen golden bytes with zigzag priority, required fields, optional presence versus explicit zero, unknown fields, varint overflow, malformed length |
| tls | Real TLS 1.2 handshake, certificate pin verification and rejection, encrypted roundtrip, altered record rejection, invalid credential configuration |
| receiver | Actual byte-at-a-time framing through TLS and receiver dispatch, noncanonical service IDs, discovery, all three PCM audio roles, H.264 sink and session ACK, touch/key, night sensor, focus, microphone window/ACK, shutdown, timeout, sink error without false ACK |
| rtthread | Actual RT-Thread port implementation against a minimal OS seam: 32-bit tick wrap and zeroed allocation/free |
| linux_socket | POSIX socket transport, deadlines, cancellation and disconnect handling |
| lwip_socket | TCP exchange over a Host lwIP loopback with the production socket adapter |
| wireless | RFCOMM bootstrap state transitions, credential exchange, errors and timeout |

Public headers are compiled in separate C and C++ translation units. The Python protobuf oracle compiles pinned upstream schemas and compares 43 message fixtures against the SDK subset, including both unsolicited video focus indications, an indexed release in a five-contact event, both WPP version messages and a location/speed sensor report. The format check excludes unmodified third-party and generated code. Regeneration checks use pinned nanopb output byte-for-byte.

## Reproduction

```sh
cmake -S . -B build -DRTAA_MBEDTLS_SOURCE=/path/to/mbedtls-2.28.9 -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j4
ctest --test-dir build --output-on-failure
python scripts/check-format.py
python scripts/generate-proto.py --check
python scripts/verify-protocol.py --upstream /path/to/references/open-android-auto
```

For Linux ASan/UBSan, use a separate directory and `-DRTAA_SANITIZERS=ON`. Both SDK sources and the source-built TLS dependency are instrumented. For MinGW, use Ninja; MSVC CI uses Debug. A configured CMake build never fetches floating dependencies.

The supplied Windows D213 toolchain file uses the existing Luban-Lite c906fd flags: `rv64imafdc_xtheadc`, `lp64d`, `medany`. Example in PowerShell (quote each `-D` argument containing a path):

```powershell
cmake -S . -B build-d213 -G Ninja '-DCMAKE_TOOLCHAIN_FILE=C:/Project/Carplay/rt-androidauto/cmake/d213.cmake' '-DRTAA_D213_TOOLCHAIN=C:/Project/Carplay/luban-lite-carplay/toolchain' -DRTAA_TESTS=OFF -DRTAA_EMBEDDED_TLS_CONFIG=ON '-DRTAA_MBEDTLS_SOURCE=C:/Project/Carplay/references/mbedtls-aa' '-DRTAA_RTTHREAD_ROOT=C:/Project/Carplay/luban-lite-carplay/kernel/rt-thread' '-DRTAA_RTTHREAD_CONFIG=C:/Project/Carplay/luban-lite-carplay' -DCMAKE_BUILD_TYPE=MinSizeRel
cmake --build build-d213 -j8
```

This command builds the SDK, RT-Thread port and client-only mbedTLS static archives. For a complete D213 target build, use the Luban-Lite product profiles, which link the shared application and the BSP's mbedTLS implementation and verify the bootloader, NAND image and OTA CPIO. See the [product build and board acceptance guide](luban-lite-integration.md).

## Remaining validation

The current random input check is a bounded deterministic smoke test, not a long-running coverage-guided fuzz campaign. Additional corpus and fuzz work is needed for encrypted fragment interleaving, allocator failure at every allocation, all message-order permutations, optional enum behavior and modern extension traffic. No hardware timing, cache coherency, USB cancellation latency, H.264 recovery, full mode switching, audio mixing, call routing or wireless handoff is established by these tests.

Use `HOST_TEST_PASS` only for the completed host checks. Record standalone archive compilation separately as `SDK_CROSS_COMPILE_PASS`. `TARGET_BUILD_PASS` and `FIRMWARE_BUILD_PASS` require the integrated target and complete image checks. Always retain `ANDROID_PHONE_NOT_RUN`, `D213_HARDWARE_NOT_RUN` and `GOOGLE_DHU_NOT_RUN` until those specific validations happen. See `delivery-status.md` for this local run's results and log locations.

The 2026-11-17 [wired extension checkpoint](wired-extensions.md) adds real TLS
regressions for control notifications, service close/reopen, fragmented TX,
multi-record RX, configured key masks/rotary and sensor scheduler retirement.
These extend the receiver test executable; five CTest groups remain.
## D213 PCM playback checkpoint

Linux External Tree `0d8bd20` and Luban-Lite `2d465cd` both package Demo `9084997` with receiver SDK `2fe2a95`. On Linux the synthetic TLS peer opens Media, System and Speech in the packaged RISC-V executable. It sends distinct PCM samples across the application's packet boundary, checks each ACK and reads the expected samples from an ALSA recording. Run `python3 tests/test_androidauto_tcp.py RECEIVER /usr/bin/openssl --test-playback` in the Demo checkout with an ALSA-enabled native binary or its C906 QEMU wrapper. [Four Linux images and board receivers](https://github.com/boa-z/luban-carplay-external/actions/runs/46934584245)

On Luban-Lite the Host regression exercises whole-message queue admission and the actual mixer worker against a `sound0` device seam, including finite prompts shorter than an output period. The two D213 builds check the linked PCM adapter, bootloader, IMG and OTA CPIO. For physical acceptance, run `aa_video start IPV4 PORT audio` on RT-Thread or append `--playback default` to the Linux USB or developer TCP command. Record the firmware manifest, phone, audio route, timing of navigation over music, focus release and successful playback after a second connection. Physical results are pending. [Host and target tests](https://github.com/boa-z/rt-carplay-demo/actions/runs/46934545409) · [Luban-Lite images](https://github.com/boa-z/luban-lite-carplay/actions/runs/46934600465)

## D213 multi-contact and microphone validation

With Demo `9ccdd15`, run `make check-androidauto-usb check-lubanlite-usb SDK_ROOT=/path/to/luban-lite-carplay CC=clang` for the RT-Thread adapter and USB DMA regressions. These Host tests exercise AOA requests, accessory re-enumeration on the selected hub path, independent bulk data toggles, and DMA completion after cancellation fails. On a provisioned D213, run `aa_video usb BUS HUB PORT audio mic-status-first`, attach the phone when prompted, and record enumeration, projection, touch, assistant audio and teardown. Repeat with a different port and with an iPhone after teardown. Board and phone results are pending.

Product revisions `2ee5068` (Linux External Tree) and `258b0157` (Luban-Lite) pin Demo `3c17958` and SDK `7cfc9a3`. To reproduce five-contact routing and cancellation, run `make check-fusion-display SDK_ROOT=/path/to/luban-lite-carplay` in the Demo checkout with an initialized BSP. The SDK `receiver` CTest decodes encrypted contact reports, including a non-final lift at index 2 and subsequent lifts from the compacted list. The Python oracle checks the serialized repeated locations and action index against the pinned upstream schema. [Demo Host and target tests](https://github.com/boa-z/rt-carplay-demo/actions/runs/46941150051) · [Luban-Lite firmware and OTA](https://github.com/boa-z/luban-lite-carplay/actions/runs/46941328137)

For Linux duplex audio, run `python3 tests/test_androidauto_tcp.py RECEIVER /usr/bin/openssl --test-playback --test-capture --mic-status-first` in the Demo checkout. The fixture uses an ALSA file source, checks the first two microphone sample blocks across a delayed ACK, sends playback while the uplink window is full, and retries capture after an unsupported echo-cancellation request. The External Tree workflow runs the test under QEMU C906 on the application extracted from each board package. It also publishes the matching NAND IMG and its source manifest. [D213 RISC-V packages and images](https://github.com/boa-z/luban-carplay-external/actions/runs/46941304699) · [Generic Linux packages](https://github.com/boa-z/luban-carplay-external/actions/runs/46941304875)

Physical acceptance still requires a panel and phone. Record the maximum simultaneous contacts reported by evdev or the RT-Thread touch reader, then capture a two-finger pinch and an indexed lift with the remaining fingers moving. Repeat after a layout change and reconnect. On Linux enable `--capture PCM`, invoke and dismiss the assistant twice during music playback, and record the phone version, audio device and session logs.
