# Luban-Lite integration

The D213 product uses `application/rt-thread/rt-carplay-demo` for the shared launcher and Phone Hub. The `carplay` branch of `boa-z/luban-lite-carplay` owns board configuration, packages, image generation and OTA verification. The older `application/rt-thread/rtprojection` experiment at `feb066aed257683fa551dd9c6f7bd8c80ef79f1b` provides reference AOA, wireless bootstrap and media adapters. Its standalone images and tests cover a different application.

## SDK build

Initialize the product gitlinks with `git submodule update --init --recursive`. In a D213 RT-Thread product defconfig, enable `LPKG_USING_MBEDTLS` and `LPKG_USING_RT_ANDROIDAUTO`. The product supplies `RTAA_MBEDTLS_INCLUDE` from `packages/third-party/mbedtls/mbedtls/include`. The board package builds mbedTLS 2.28.1 using its `ports/inc/tls_config.h`. Keep the same configuration for headers and linked objects. The `packages/third-party/SConscript` scanner invokes the SDK's SConscript once. The default `RTAA_PORT_RTTHREAD` includes the allocator and clock adapter.

Apply the edited product defconfig and build with `scons -j8`. Luban-Lite reloads the named file in `target/configs/` during the build. Check the resulting `.config`, the `rt-androidauto/src/receiver.o` entry in `images/d21x.map`, and the final IMG. The linker can discard unused SDK functions until an application backend calls them. For the production profiles run `.ci/build-firmware.sh d213-demo128-nand-carplay-aic8800d40` or `.ci/build-firmware.sh d213-demo128-nand-carplay-rtl8733bs` to build the bootloader and validate the IMG, OTA CPIO and source manifest.

## Shared application and board acceptance

The shared UI and track model build on both RT-Thread profiles. Android Auto session activation, audio, video and input in that application still require platform integration. The USB host already calls the CarPlay implementation of CherryUSB's `usbh_get_hport_active_config_index`. Route Android accessory candidates through the same configuration selector and retain the physical USB route across AOA re-enumeration. On a handoff, wait for cancellation and outstanding DMA, decoder, playback and capture operations before granting devices to the next session.

For board acceptance, record the firmware manifest, phone model and OS, projection owner, USB route, open channels, media counts and last transport error. Verify cold start, unplug during TLS and playback, repeated reconnect, cross-protocol handoff, wireless pairing/AP/TCP bootstrap, Fullscreen and Fusion touch boundaries, microphone, assistant and return to the local UI. Keep provisioned keys, passphrases and certificates out of diagnostics.
