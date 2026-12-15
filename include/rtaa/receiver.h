/* SPDX-License-Identifier: GPL-3.0-only */
/**
 * @file receiver.h
 * @brief Android Auto receiver lifecycle, service callbacks and outbound events.
 *
 * Serialize calls on each receiver and never reenter it from a callback.
 * Except for destruction, calls borrow the receiver. Input buffers are borrowed
 * for the call unless stated otherwise. Event senders return RTAA_OK on success;
 * in addition to the listed validation errors, a send failure returns the
 * underlying error and terminates the session.
 */
#ifndef RTAA_RECEIVER_H
#define RTAA_RECEIVER_H
#include "rtaa/tls.h"
#include "rtaa/status.h"
/** Maximum simultaneous captured pointers. */
#define RTAA_MAX_TOUCH_CONTACTS 5
/** Highest supported minor version of AAP major version 1. */
#define RTAA_AAP_MAX_MINOR 7
#ifdef __cplusplus
extern "C"
{
#endif
/** Service index in the channel configuration, not a wire channel ID. */
typedef enum
{
    RTAA_VIDEO,
    RTAA_MEDIA,
    RTAA_SYSTEM,
    RTAA_SPEECH,
    RTAA_MIC,
    RTAA_INPUT,
    RTAA_SENSOR,
    RTAA_MEDIA_INFO,
    RTAA_NAVIGATION,
    RTAA_PHONE,
    RTAA_ROLE_COUNT
} rtaa_role;
/** Actual audio focus granted by the application in response to a peer request. */
typedef enum
{
    RTAA_AUDIO_FOCUS_GAIN = 1,
    RTAA_AUDIO_FOCUS_GAIN_TRANSIENT = 2,
    RTAA_AUDIO_FOCUS_LOSS = 3,
    RTAA_AUDIO_FOCUS_LOSS_TRANSIENT_CAN_DUCK = 4,
    RTAA_AUDIO_FOCUS_LOSS_TRANSIENT = 5,
    RTAA_AUDIO_FOCUS_GAIN_MEDIA_ONLY = 6,
    RTAA_AUDIO_FOCUS_GAIN_TRANSIENT_GUIDANCE_ONLY = 7
} rtaa_audio_focus_state;
/** Session lifecycle from idle through negotiation to a closed or failed terminal state. */
typedef enum
{
    RTAA_IDLE,
    RTAA_VERSION,
    RTAA_TLS,
    RTAA_DISCOVERY,
    RTAA_CONNECTED,
    RTAA_CLOSING,
    RTAA_CLOSED,
    RTAA_FAILED
} rtaa_state;
/** Opaque, single-session handle owned by the caller after successful creation. */
typedef struct rtaa_receiver rtaa_receiver;
/** Advertised sensor capabilities. Each bit position is the protocol sensor type ID. */
typedef enum
{
    RTAA_SENSOR_LOCATION = 1u << 1,
    RTAA_SENSOR_SPEED = 1u << 3,
    RTAA_SENSOR_NIGHT = 1u << 10,
    RTAA_SENSOR_DRIVING = 1u << 13
} rtaa_sensor_mask;
/**
     * @brief Geographic coordinates in ten-millionths of a degree.
     * Set the matching presence flags for accuracy (mm), altitude (cm),
     * nonnegative speed (mm/s) and bearing (microdegrees in [0, 360000000)).
     */
typedef struct
{
    int32_t latitude_e7, longitude_e7;
    bool has_accuracy, has_altitude, has_speed, has_bearing;
    uint32_t accuracy_mm;
    int32_t altitude_cm, speed_mm_s, bearing_microdegrees;
} rtaa_location_fix;
/** Playback update with optional state, UTF-8 source app (up to 255 bytes), position in seconds and playback modes. */
typedef struct
{
    bool has_state, has_source_app, has_position_seconds;
    bool has_shuffle, has_repeat, has_repeat_one;
    uint32_t state; /**< 0 unknown, 1 stopped, 2 playing, 3 paused, 4 error. */
    char source_app[256];
    uint32_t position_seconds;
    bool shuffle, repeat, repeat_one;
} rtaa_media_status;
/** Optional UTF-8 track fields, each at most 255 bytes plus NUL. Album art and unknown fields are skipped. */
typedef struct
{
    bool has_title, has_artist, has_album;
    char title[256], artist[256], album[256];
} rtaa_media_metadata;
/** Peer battery update with optional level, remaining time in seconds and critical flag. */
typedef struct
{
    bool has_level, has_time_remaining, has_critical;
    uint32_t level, time_remaining_s;
    bool critical;
} rtaa_battery_status;
/** Wire channel assignment and receive buffer budget for one service. */
typedef struct
{
    uint8_t id;              /**< Unique ID from 1 to 255, or zero to disable the service. */
    size_t message_capacity; /**< Reassembly capacity in bytes, 256 through 4 MiB when enabled. */
} rtaa_channel_config;
/**
     * @brief Synchronous application callbacks sharing the caller-owned context `ctx`.
     *
     * Payloads and nested pointers are borrowed only until return. Status and
     * metadata events are individual updates, not merged snapshots; check presence
     * flags before using optional fields. Unless noted, integer callbacks return
     * RTAA_OK or a negative error that terminates the session.
     *
     * Playback requires start, data and stop. Each enabled media information,
     * phone or navigation service requires all its update and reset callbacks.
     * Reset runs once per opened channel on close, failure or shutdown, even if
     * no update arrived. Navigation focus is independent of these updates.
     */
typedef struct
{
    void *ctx; /**< Application context passed unchanged to each callback. */
    /** Start playback. PCM format is rate in Hz, channel count and bits per sample; all three are zero for H.264. */
    int (*start)(void *ctx, rtaa_role role, uint32_t rate, uint8_t channels, uint8_t bits);
    /** Consume or copy size bytes of PCM or H.264 before acknowledging success. Timestamp is in microseconds or zero if absent. Errors suppress the ACK. */
    int (*data)(void *ctx, rtaa_role role, const uint8_t *payload, size_t size, uint64_t timestamp_us);
    /** Stop playback for the indicated stream, including during teardown. */
    void (*stop)(void *ctx, rtaa_role role);
    /** Resolve a peer request to an rtaa_audio_focus_state or negative error. Defaults to RTAA_AUDIO_FOCUS_LOSS. */
    int (*audio_focus)(void *ctx, unsigned request);
    /** Apply projected video focus gain or loss. Required when initial_video_focus is set. */
    int (*video_focus)(void *ctx, bool focused);
    /**
         * Open or close capture at rate Hz with requested echo cancellation (ec)
         * and noise cancellation (anc). Required for RTAA_MIC. With
         * microphone_status_first, return RTAA_ENOTSUP on open to reject only
         * this request; leave capture closed. Teardown ignores close errors.
         */
    int (*microphone)(void *ctx, bool open, uint32_t rate, bool ec, bool anc);
    /** Observe a session transition and its error code (zero for normal transitions). */
    void (*state)(void *ctx, rtaa_state state, int error);
    /** Resolve requested navigation focus to the actual owner (1 native, 2 projected) or a negative error. Defaults to native. */
    int (*navigation_focus)(void *ctx, unsigned requested);
    /** Observe the start or end of a peer voice session. */
    void (*voice_session)(void *ctx, bool started);
    /** Receive a peer battery report. */
    void (*battery_status)(void *ctx, const rtaa_battery_status *status);
    /** Start or update a sensor by type ID, not mask. The nonnegative peer interval is passed without conversion. Supply both sensor callbacks or neither. */
    int (*sensor_start)(void *ctx, uint32_t type, int64_t refresh_interval);
    /** Cancel scheduling for this subscribed type ID on channel or session teardown. */
    void (*sensor_stop)(void *ctx, uint32_t type);
    /** Apply one playback status update. */
    int (*media_status)(void *ctx, const rtaa_media_status *status);
    /** Apply one text-only track metadata update. */
    int (*media_metadata)(void *ctx, const rtaa_media_metadata *metadata);
    /** Clear cached playback status and track metadata. */
    void (*media_info_reset)(void *ctx);
    /** Apply a phone call and signal strength report. */
    int (*phone_status)(void *ctx, const rtaa_phone_status *status);
    /** Clear cached phone information. */
    void (*phone_reset)(void *ctx);
    /** Apply a guidance state change. */
    int (*navigation_state)(void *ctx, const rtaa_navigation_state *state);
    /** Apply upcoming route steps and destinations. */
    int (*navigation_notification)(void *ctx, const rtaa_navigation_notification *notification);
    /** Apply route progress and arrival estimates. */
    int (*navigation_position)(void *ctx, const rtaa_navigation_position *position);
    /** Apply a legacy turn instruction without icon data. */
    int (*navigation_turn)(void *ctx, const rtaa_navigation_turn *turn);
    /** Clear cached guidance and route information. */
    void (*navigation_reset)(void *ctx);
    /** Inspect the TLS handshake diagnostics when available. */
    void (*tls_diagnostics)(void *ctx, const rtaa_tls_diagnostics *diagnostics);
    /** Observe the wire channel ID and service role opened by the peer. */
    void (*channel_opened)(void *ctx, uint8_t channel_id, rtaa_role role);
    /** Inspect a sent or received frame and plain_size plaintext bytes. Outbound tracing precedes the transport write. */
    void (*trace_frame)(void *ctx, bool outbound, const rtaa_frame *wire, const uint8_t *plain,
                        size_t plain_size);
} rtaa_sink;
/**
     * @brief Session configuration, copied by value at creation.
     * Keep referenced strings, callback contexts and borrowed resources valid
     * until destruction. Geometry and advertised capabilities are immutable;
     * destroy and recreate to switch between FULLSCREEN and FUSION.
     */
typedef struct
{
    rtaa_allocator memory;
    rtaa_transport transport;
    rtaa_tls_config tls;
    rtaa_sink sink;
    rtaa_geometry geometry;
    rtaa_channel_config channels[RTAA_ROLE_COUNT]; /**< Indexed by role; enable at least one service. */
    /** Required NUL-terminated identity strings, each 1..95 bytes excluding NUL. */
    const char *name, *manufacturer, *model;
    /** Positive I/O timeout, session deadline and heartbeat interval in milliseconds. Heartbeat must be shorter than the session timeout. */
    uint32_t io_timeout_ms, session_timeout_ms, heartbeat_ms;
    /** Byte budget includes receiver buffers and TLS wrapper, excludes mbedTLS internal
         * allocations; the port must also enforce its own allocator budget. */
    size_t memory_limit;
    /** 0 requests 1.1. Accept MATCH for any supported AAP 1.1 through 1.7. */
    uint16_t protocol_minor;
    /** Optional real hardware key set (including 65536 for rotary), up to
         * 32 distinct positive values. Zero count preserves the legacy set. */
    uint32_t input_keycodes[32];
    uint8_t input_keycode_count; /**< Number of valid entries in input_keycodes. */
    /** Advertised semantic TURN_BY_TURN interval, 0 defaults to 1000 ms.
         * Nonnegative int32; no NEXT_TURN_IMAGE capability is advertised. */
    int32_t navigation_interval_ms;
    uint16_t video_dpi; /**< Display density in dots per inch; zero selects 160. */
    /** Advertise a touchscreen with no keycodes. Requires a zero key count. */
    bool input_touch_only;
    /** Local capture limit, 1..RTAA_MAX_TOUCH_CONTACTS. Zero defaults to one. */
    uint8_t max_touch_contacts;
    /** Send status/session in the mic open response and announce START.
         * Default uses the legacy session/value layout. Select per peer. */
    bool microphone_status_first;
    /** Bitwise combination of rtaa_sensor_mask values for RTAA_SENSOR.
         * Zero preserves the legacy Night and DrivingStatus advertisement. */
    uint32_t sensor_mask;
    uint32_t version_write_timeout_ms; /**< Version write timeout in ms; zero uses normal write timeout. */
    uint32_t write_timeout_ms;         /**< Write timeout in ms; zero uses io_timeout_ms. */
    uint8_t video_fps;                 /**< 30 or 60 frames per second; zero selects 60. */
    bool initial_video_focus;          /**< Request video focus during stream setup. */
    bool idle_ping_after_open;         /**< Ping only after a channel opens and reception is idle for heartbeat_ms. */
    /** Optional identity group: supply all four strings (1..95 bytes each) or none. */
    const char *vehicle_model, *vehicle_year, *vehicle_id, *software_build;
} rtaa_receiver_config;
/** Cumulative received messages, accepted playback bytes, sent microphone bytes, playback acknowledgments and session errors. */
typedef struct
{
    uint64_t messages, video_bytes, audio_bytes, microphone_bytes, acks, errors;
} rtaa_statistics;
/** Session state and counters copied by value. Role masks use bit `1u << role`; open microphone capture counts as streaming. */
typedef struct
{
    rtaa_state state;
    int error;
    uint16_t protocol_minor;
    uint32_t configured_roles, open_roles, streaming_roles;
    rtaa_statistics statistics;
} rtaa_snapshot;
/**
     * @brief Copy session state, role masks and counters in one call.
     * @param receiver Receiver to inspect.
     * @param[out] out Caller-owned snapshot, independent of receiver lifetime.
     * @return RTAA_OK or RTAA_EINVAL if either pointer is NULL.
     */
int rtaa_receiver_snapshot(const rtaa_receiver *receiver, rtaa_snapshot *out);
/**
     * @brief Allocate an idle receiver and its channel buffers.
     * @param config Configuration to shallow-copy. Transport ownership transfers
     * only on success, even before start. Terminal shutdown or destruction closes
     * it once; no transport callback runs after close.
     * @param[out] out Receives a handle to destroy with rtaa_receiver_destroy(), or NULL on failure.
     * @return RTAA_OK, RTAA_EINVAL for invalid configuration or output, RTAA_EBOUNDS
     * for capacity, allocation or budget failures or no enabled service, or a TLS error.
     */
int rtaa_receiver_create(const rtaa_receiver_config *config, rtaa_receiver **out);
/**
     * @brief Retire remaining services, close the transport and free receiver storage.
     * @param receiver Owned handle to invalidate, or NULL for no action.
     */
void rtaa_receiver_destroy(rtaa_receiver *receiver);
/**
     * @brief Send the version request to begin negotiation.
     * @param receiver Newly created idle receiver.
     * @return RTAA_OK, RTAA_ESTATE if not idle, or a send error.
     */
int rtaa_receiver_start(rtaa_receiver *receiver);
/**
     * @brief Process incoming wire bytes, retaining incomplete frames internally.
     * @param receiver Started, nonterminal receiver.
     * @param data Borrowed input bytes in transport order.
     * @param size Number of bytes available.
     * @return RTAA_OK even for partial frames, RTAA_ESTATE if inactive, or a
     * parsing, protocol, callback or I/O error that ends the session.
     */
int rtaa_receiver_feed(rtaa_receiver *receiver, const uint8_t *data, size_t size);
/**
     * @brief Check deadlines, service heartbeats and perform at most one read.
     * @param receiver Active receiver. Poll regularly even when using feed without a read callback.
     * @return RTAA_OK on success, RTAA_AGAIN for an empty read, RTAA_ESTATE if
     * inactive, RTAA_ETIMEOUT on session expiry, or a transport or feed error.
     */
int rtaa_receiver_poll(rtaa_receiver *receiver);
/**
     * @brief Ask the phone for a fresh keyframe by cycling video focus.
     * Call on the receiver owner thread outside callbacks. The native then
     * projected indications may interrupt video or trigger peer Stop/Start.
     * The call itself leaves local focus, input and stream callbacks untouched
     * on success. Continue processing incoming messages normally.
     * @param receiver Borrowed receiver with an active, projected video stream.
     * @return RTAA_OK if both indications were sent (no guarantee of an IDR),
     * RTAA_AGAIN within two seconds of the previous successful request on this
     * channel, RTAA_ESTATE for NULL or ineligible state, or a send error that
     * terminates the session. No retry is queued.
     */
int rtaa_receiver_request_keyframe(rtaa_receiver *receiver);
/**
     * @brief Map a touch to the projection viewport. An outside release uses the last valid position.
     * @param receiver Receiver with bound input.
     * @param action Press (0), release (1) or drag (2).
     * @param id Unique pointer ID, reused for the matching drag and release.
     * @param x Horizontal display coordinate in pixels.
     * @param y Vertical display coordinate in pixels.
     * @param us Event timestamp in microseconds.
     * @return RTAA_OK, RTAA_EINVAL for unknown actions, RTAA_EBOUNDS for an
     * outside press or drag, or RTAA_ESTATE for invalid binding, ID or contact count.
     */
int rtaa_receiver_touch(rtaa_receiver *receiver, uint8_t action, uint16_t id, uint16_t x, uint16_t y,
                        uint64_t us);
/**
     * @brief Release all captured pointers at their last accepted positions.
     * @param receiver Receiver with bound input.
     * @param us Release timestamp in microseconds.
     * @return RTAA_OK even with no gestures, RTAA_ESTATE if input is not bound, or a send error.
     */
int rtaa_receiver_touch_cancel(rtaa_receiver *receiver, uint64_t us);
/**
     * @brief Release captured pointers then held keys, stopping at the first error.
     * @param receiver Connected receiver.
     * @param us Shared release timestamp in microseconds.
     * @return RTAA_OK if nothing remains held, RTAA_ESTATE if disconnected, or the first release error.
     */
int rtaa_receiver_release_input(rtaa_receiver *receiver, uint64_t us);
/**
     * @brief Send one key transition. Each press requires a matching release.
     * @param receiver Receiver with bound input.
     * @param keycode Button acknowledged by InputBinding.
     * @param pressed True for press, false for release.
     * @param us Event timestamp in microseconds.
     * @return RTAA_OK, RTAA_ESTATE for unavailable input or duplicate transitions,
     * RTAA_ENOTSUP for unbound keys, or RTAA_EINVAL for the rotary axis.
     */
int rtaa_receiver_key(rtaa_receiver *receiver, uint32_t keycode, bool pressed, uint64_t us);
/**
     * @brief Repeat a held key without releasing it.
     * @param receiver Receiver with bound input.
     * @param keycode Held button to repeat.
     * @param us Repeat timestamp in microseconds.
     * @return RTAA_ESTATE if not held; otherwise the result codes of rtaa_receiver_key().
     */
int rtaa_receiver_key_repeat(rtaa_receiver *receiver, uint32_t keycode, uint64_t us);
/**
     * @brief Report a completed long press in one event. Do not send a release.
     * @param receiver Receiver with bound input.
     * @param keycode Idle button to report.
     * @param us Event timestamp in microseconds.
     * @return RTAA_ESTATE if held; otherwise the result codes of rtaa_receiver_key().
     */
int rtaa_receiver_key_long_press(rtaa_receiver *receiver, uint32_t keycode, uint64_t us);
/**
     * @brief Send relative rotary motion on axis 65536.
     * @param receiver Receiver with bound input.
     * @param delta Nonzero signed displacement.
     * @param us Event timestamp in microseconds.
     * @return RTAA_OK, RTAA_ESTATE for unavailable input, RTAA_ENOTSUP for an unbound axis, or RTAA_EINVAL for zero motion.
     */
int rtaa_receiver_rotary(rtaa_receiver *receiver, int32_t delta, uint64_t us);
/**
     * @brief Report day or night mode.
     * @param receiver Receiver with a night sensor subscription.
     * @param night True for night, false for day.
     * @return RTAA_OK, RTAA_ESTATE without an active subscription, or a send error.
     */
int rtaa_receiver_night(rtaa_receiver *receiver, bool night);
/**
     * @brief Report current driving restrictions.
     * @param receiver Receiver with a driving status subscription.
     * @param restrictions Protocol restriction bitmask forwarded unchanged.
     * @return RTAA_OK, RTAA_ESTATE without an active subscription, or a send error.
     */
int rtaa_receiver_driving(rtaa_receiver *receiver, uint32_t restrictions);
/**
     * @brief Send a geographic fix and its present optional measurements.
     * @param receiver Receiver with a location subscription.
     * @param fix Borrowed fix within latitude ±90 and longitude ±180 degrees.
     * @return RTAA_OK, RTAA_EINVAL for a missing fix or invalid coordinates, speed or bearing,
     * RTAA_ESTATE without an active subscription, or a send error.
     */
int rtaa_receiver_location(rtaa_receiver *receiver, const rtaa_location_fix *fix);
/**
     * @brief Report speed independently of location.
     * @param receiver Receiver with a speed subscription.
     * @param speed_mm_s Signed speed in millimeters per second.
     * @return RTAA_OK, RTAA_ESTATE without an active subscription, or a send error.
     */
int rtaa_receiver_speed(rtaa_receiver *receiver, int32_t speed_mm_s);
/**
     * @brief Send one microphone packet subject to the peer's acknowledgment window.
     * @param receiver Receiver with microphone capture open.
     * @param pcm Borrowed 16 kHz mono 16-bit PCM samples.
     * @param size Even byte count from 2 through 65518.
     * @param us Capture timestamp in microseconds.
     * @return RTAA_OK if sent, RTAA_AGAIN to retry when the window has space,
     * RTAA_ESTATE if closed, RTAA_EINVAL for invalid data or size, or a send error.
     */
int rtaa_receiver_microphone(rtaa_receiver *receiver, const uint8_t *pcm, size_t size, uint64_t us);
/**
     * @brief Request orderly shutdown. Continue polling or feeding until terminal, then destroy.
     * @param receiver Connected receiver; ownership stays with the caller.
     * @return RTAA_OK on entering RTAA_CLOSING, RTAA_ESTATE if not connected, or a send error.
     */
int rtaa_receiver_shutdown(rtaa_receiver *receiver);
/**
     * @brief Read the negotiated AAP minor version.
     * @param receiver Receiver to inspect.
     * @return Negotiated minor version, or zero before negotiation or for NULL.
     */
uint16_t rtaa_receiver_protocol_minor(const rtaa_receiver *receiver);
/**
     * @brief Explicitly report HFP call availability. No automatic update is sent.
     * @param receiver Connected receiver.
     * @param available Whether hands-free calling is available.
     * @return RTAA_OK, RTAA_ESTATE if not connected, or a send error.
     */
int rtaa_receiver_call_available(rtaa_receiver *receiver, bool available);
/**
     * @brief Start or stop cluster guidance (0x8001/0x8002). Reopening resets the state.
     * @param receiver Receiver with navigation open.
     * @param enabled True to start, false to stop.
     * @return RTAA_OK even if unchanged, RTAA_ESTATE if unavailable, or a send error.
     */
int rtaa_receiver_navigation(rtaa_receiver *receiver, bool enabled);
/**
     * @brief Send a phone cluster input (0x8002). Empty strings are present, NULL strings absent.
     * @param receiver Receiver with phone status open.
     * @param action D-pad action 0..7. CALL (7) is generic, not a verified answer, hangup or dial command.
     * @param caller_id Optional borrowed caller ID, at most 127 bytes excluding NUL.
     * @param display_name Optional borrowed display name, at most 127 bytes excluding NUL.
     * @return RTAA_OK, RTAA_ESTATE if unavailable, RTAA_EINVAL for invalid action,
     * RTAA_EBOUNDS for oversized text, or a send error.
     */
int rtaa_receiver_phone_input(rtaa_receiver *receiver, uint32_t action, const char *caller_id,
                              const char *display_name);
/**
     * @brief Close one service without synthesizing releases. Control and TLS remain open for peer renegotiation.
     * @param receiver Connected receiver.
     * @param role Open service to retire, not its channel ID.
     * @return RTAA_OK, RTAA_EINVAL for invalid role, RTAA_ESTATE if unavailable, or a send error.
     */
int rtaa_receiver_close_channel(rtaa_receiver *receiver, rtaa_role role);
/**
     * @brief Inspect the session lifecycle.
     * @param receiver Receiver to query.
     * @return Current state, or RTAA_FAILED for NULL.
     */
rtaa_state rtaa_receiver_state(const rtaa_receiver *receiver);
/**
     * @brief Inspect the error associated with the session state.
     * @param receiver Receiver to query.
     * @return Stored session error, zero if none, or RTAA_EINVAL for NULL.
     */
int rtaa_receiver_error(const rtaa_receiver *receiver);
/**
     * @brief Copy counters without resetting them. Does nothing if either argument is NULL.
     * @param receiver Receiver to inspect.
     * @param[out] out Caller-owned counter storage.
     */
void rtaa_receiver_statistics(const rtaa_receiver *receiver, rtaa_statistics *out);
/**
     * @brief Query the fixed receiver allocation for memory budgeting.
     * @return Size in bytes of the receiver object alone, excluding channel buffers and TLS allocations.
     */
size_t rtaa_receiver_storage_size(void);
#ifdef __cplusplus
}
#endif
#endif
