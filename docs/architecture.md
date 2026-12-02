# Architecture

The core is a caller-driven C11 library. Wired USB bulk and connected TCP streams share the byte transport interface. The Linux socket port owns an established connection. AOA handles USB control transfers before a wired receiver starts. The bounded RFCOMM wireless bootstrap requires platform Bluetooth, Wi-Fi and TCP adapters. See [the wireless profile](wireless.md).

```text
Product worker and resource owner
    AOA control port -> re-enumeration -> bulk endpoint binding
    Byte transport -> AAP parser -> per-channel plaintext assembly
                                -> TLS 1.2 record decrypt/encrypt
                                -> nanopb decode + session dispatch
                                -> platform H.264/PCM/microphone/input sinks
```

The parser accepts arbitrarily divided stream reads and bounds the ciphertext payload at 18,432 bytes. FIRST without LAST adds a big-endian 32-bit plaintext total. Reassembly is separate for each registered service and control; fragments from different channels may interleave. Each fragment is decrypted before being appended to that channel's assembly. Attribute changes, orphan continuations, overlapping FIRST frames, total mismatches and oversized messages fail the session.

`receiver.c` owns protocol state: IDLE, VERSION, TLS, DISCOVERY, CONNECTED, CLOSING, CLOSED and FAILED. A successful TLS handshake sends AuthComplete; only then may discovery and channel traffic proceed. The service registry drives both discovery advertisements and incoming ID lookup. Channel open, AV setup, AV start and streaming are separate states. A media ACK uses the current AV session ID rather than a constant zero.

`tls_mbedtls.c` owns one client-side mbedTLS context and two bounded byte queues. The application supplies identity bytes, a random callback and either a CA/hostname policy or an explicit fingerprint policy. No default certificate, random seed, production key or blanket verification bypass is embedded. The receiver's current profile requires one complete TLS application record per AAP fragment; it rejects leftover or incomplete records instead of mixing their channel identity.

Audio is PCM little-endian. Media uses 48 kHz/stereo/16-bit; System and Speech use 16 kHz/mono/16-bit. Sinks receive the actual data and timestamps. Their success means that the frame has been consumed or queued. A failure is fatal and is not acknowledged as success. Microphone transmission observes the peer's bounded unacked window and validates ACK session/count values.

Select the microphone open sequence for the peer explicitly. The default follows OpenAuto's session/value response. With `microphone_status_first = true`, a successful open sends status 0 in field 1 and the session ID in field 2 of `0x8006`, followed by `0x8001` with that session and configuration index 0. A duplicate open repeats the response and preserves outstanding credit. A close request or peer STOP ends capture. An omitted open window permits one outstanding packet locally. Senders must handle `RTAA_AGAIN` until a peer ACK arrives. There is no automatic profile selection by Android or AAP version.

The wire comparison uses OpenAuto `aa90412`, LIVI `83f80d5` and Open Android Auto `61eab61`. All three source files identify GPL-3.0-or-later. LIVI also references its project NOTICE. The SDK implements the state transitions independently. The Host TLS peer checks the response and START bytes, ACK backpressure, duplicate open, STOP, close and reopen. Phone capture, timing, and peers that omit ACKs require device testing. [OpenAuto sender](https://github.com/f1xpl/openauto/blob/aa90412bf93b5a5078495ea85ac9270c6297d369/src/autoapp/Service/AudioInputService.cpp) · [LIVI sender and fixture](https://github.com/f-io/LIVI/blob/83f80d558cc83fb11cbbf21f68ae89f981830d0c/native/crates/livi-aa-stack/src/channels/mic.rs) · [Open Android Auto response](https://github.com/mrmees/open-android-auto/blob/61eab61c5f9968154ff1a80faa8c0a427b208479/oaa/mic/MicrophoneOpenResponse.proto)

The core has no scheduling or device policy. It creates no thread and never calls a transport read/write with an infinite timeout. Terminal failure retires sinks and invokes cancel/close once. Reconnection requires a newly created object, transport and TLS session. Retry budget, USB bus arbitration and release-complete notification are product responsibilities that still need implementation.

All API calls and callbacks are serialized on the product worker. Calling an API recursively from its own callback is unsupported. Public snapshots must be copied or locked by the product if other threads need them. Firmware ports must keep configuration pointers, transport objects and callbacks alive until destruction.
