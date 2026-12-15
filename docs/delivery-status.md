# Android Auto capability matrix / 功能与证据

The [D213 baseline](protocol-compatibility.md) is the operator's 2026-12-15 report for Linux, Redmi Note 8, PixelOS Android 17 and Android Auto 18.1.664444-release. It predates the current runtime changes. A role being open is not proof of a functioning backend.

下表区分协议、公开 API、参考应用和历史实机证据。所有新增改动均待重新上板；Host 通过不能替代硬件验收。

| Feature | Protocol / Host | Public API | Linux reference | D213 evidence |
|---|---|---|---|---|
| USB | AOA, framing, mock bulk | `rtaa_aoa_*` | libusb, route selection | USB video and touch; stale AOA recovery NOT_RUN |
| Wireless | WPP fixtures, TCP peer | `rtaa_wireless_*` | BlueZ, HFP HF, AP, DHCP | WPP 6.0, TCP, video and touch; SCO NOT_RUN |
| AAP / TLS | version, trust rejection, discovery fixtures | `rtaa_receiver_*`, `rtaa_tls_*` | shared USB/TCP profile | 1.7, TLS 1.2 CA verified |
| Video / input | focus, setup, ACK, binding | `rtaa_sink`, touch, key, rotary | H.264, Fusion, evdev | `mic default` video and touch; hardware keys NOT_RUN |
| PCM / microphone | three sink roles, capture window | media and microphone callbacks | ALSA | channel negotiation only; sound and capture NOT_RUN |
| Metadata / phone | bounded status messages | `rtaa/status.h`, sink callbacks | selected text and phone state | NOT_RUN; no claim of album art or call control |
| Navigation / sensors | bounded guidance, subscriptions | navigation callbacks, location/speed/night/driving senders | night and driving profile; no GNSS claim | NOT_RUN |
| Lifecycle | shutdown, bounded retries, role masks | `rtaa_connection_*`, `rtaa_receiver_snapshot` | supervisor and local read-only status | NOT_RUN |

See [porting](porting.md), [connection ownership](connection-lifecycle.md), [testing](testing.md) and [third-party notices](../THIRD_PARTY_NOTICES.md). DHU, RT-Thread hardware, long-duration reconnect, full-duplex voice and phone internet routing are not accepted by these results.
