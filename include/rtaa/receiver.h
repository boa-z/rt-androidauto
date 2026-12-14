/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef RTAA_RECEIVER_H
#define RTAA_RECEIVER_H
#include "rtaa/tls.h"
#include "rtaa/status.h"
#define RTAA_MAX_TOUCH_CONTACTS 5
#ifdef __cplusplus
extern "C"
{
#endif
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
    typedef struct rtaa_receiver rtaa_receiver;
    typedef enum
    {
        RTAA_SENSOR_LOCATION = 1u << 1,
        RTAA_SENSOR_SPEED = 1u << 3,
        RTAA_SENSOR_NIGHT = 1u << 10,
        RTAA_SENSOR_DRIVING = 1u << 13
    } rtaa_sensor_mask;
    typedef struct
    {
        int32_t latitude_e7, longitude_e7;
        bool has_accuracy, has_altitude, has_speed, has_bearing;
        uint32_t accuracy_mm;
        int32_t altitude_cm, speed_mm_s, bearing_microdegrees;
    } rtaa_location_fix;
    /* Text-only media information profile. Strings are UTF-8, at most 255
     * bytes plus NUL. Album art and fields of unknown meaning are skipped.
     * Optional presence is preserved; callbacks receive one update, not a
     * merged snapshot. Borrowed pointers expire when the callback returns. */
    typedef struct
    {
        bool has_state, has_source_app, has_position_seconds;
        bool has_shuffle, has_repeat, has_repeat_one;
        uint32_t state; /* 0 unknown, 1 stopped, 2 playing, 3 paused, 4 error */
        char source_app[256];
        uint32_t position_seconds;
        bool shuffle, repeat, repeat_one;
    } rtaa_media_status;
    typedef struct
    {
        bool has_title, has_artist, has_album;
        char title[256], artist[256], album[256];
    } rtaa_media_metadata;
    typedef struct
    {
        bool has_level, has_time_remaining, has_critical;
        uint32_t level, time_remaining_s;
        bool critical;
    } rtaa_battery_status;
    typedef struct
    {
        uint8_t id; /* 1..255, unique. 0 disables this service. Never fixed by role. */
        size_t message_capacity;
    } rtaa_channel_config;
    typedef struct
    {
        void *ctx;
        /* Sink start/data/stop must enqueue or consume real PCM/H264 data. Returning
         * an error closes the session; it is never ACKed as successful playback. */
        int (*start)(void *, rtaa_role, uint32_t rate, uint8_t channels, uint8_t bits);
        int (*data)(void *, rtaa_role, const uint8_t *, size_t, uint64_t timestamp_us);
        void (*stop)(void *, rtaa_role);
        /* Return a rtaa_audio_focus_state or a negative error. Without a
         * callback the receiver reports RTAA_AUDIO_FOCUS_LOSS. */
        int (*audio_focus)(void *, unsigned request);
        int (*video_focus)(void *, bool focused);
        /* With microphone_status_first, ENOTSUP on open rejects the request
         * without retiring other services. Leave capture closed on rejection. */
        int (*microphone)(void *, bool open, uint32_t rate, bool ec, bool anc);
        void (*state)(void *, rtaa_state, int error);
        /* Return actual navigation owner: native=1, projected=2. Without a
         * callback the receiver reports native, rather than claiming focus. */
        int (*navigation_focus)(void *, unsigned requested);
        void (*voice_session)(void *, bool started);
        void (*battery_status)(void *, const rtaa_battery_status *);
        /* Optional scheduler seam for advertised sensor type IDs. Start/update
         * receives the peer's exact nonnegative interval; stop retires it on
         * channel/session teardown. Supply both callbacks, or neither. */
        int (*sensor_start)(void *, uint32_t type, int64_t refresh_interval);
        void (*sensor_stop)(void *, uint32_t type);
        /* All three callbacks are required when MEDIA_INFO is enabled. Errors
         * retire the session. Reset clears application state once per opened
         * channel on close/failure/shutdown, including close before any update. */
        int (*media_status)(void *, const rtaa_media_status *);
        int (*media_metadata)(void *, const rtaa_media_metadata *);
        void (*media_info_reset)(void *);
        /* All callbacks for each enabled service are required. Callback errors
         * retire the session; reset is once per opened channel on retirement. */
        int (*phone_status)(void *, const rtaa_phone_status *);
        void (*phone_reset)(void *);
        int (*navigation_state)(void *, const rtaa_navigation_state *);
        int (*navigation_notification)(void *, const rtaa_navigation_notification *);
        int (*navigation_position)(void *, const rtaa_navigation_position *);
        int (*navigation_turn)(void *, const rtaa_navigation_turn *);
        void (*navigation_reset)(void *);
        void (*tls_diagnostics)(void *, const rtaa_tls_diagnostics *);
        void (*channel_opened)(void *, uint8_t channel_id, rtaa_role role);
        void (*trace_frame)(void *, bool outbound, const rtaa_frame *wire, const uint8_t *plain,
                            size_t plain_size);
    } rtaa_sink;
    typedef struct
    {
        rtaa_allocator memory;
        rtaa_transport transport;
        rtaa_tls_config tls;
        rtaa_sink sink;
        rtaa_geometry geometry;
        rtaa_channel_config channels[RTAA_ROLE_COUNT];
        const char *name, *manufacturer, *model;
        uint32_t io_timeout_ms, session_timeout_ms, heartbeat_ms;
        /* Includes receiver buffers and TLS wrapper, excludes mbedTLS internal
         * allocations; the port must also enforce its own allocator budget. */
        size_t memory_limit;
        /* 0 requests 1.1. Accept MATCH for any supported AAP 1.1 through 1.7. */
        uint16_t protocol_minor;
        /* Optional real hardware key set (including 65536 for rotary), up to
         * 32 distinct positive values. Zero count preserves the legacy set. */
        uint32_t input_keycodes[32];
        uint8_t input_keycode_count;
        /* Advertised semantic TURN_BY_TURN interval, 0 defaults to 1000 ms.
         * Nonnegative int32; no NEXT_TURN_IMAGE capability is advertised. */
        int32_t navigation_interval_ms;
        uint16_t video_dpi;
        /* Advertise a touchscreen with no keycodes. Requires a zero key count. */
        bool input_touch_only;
        /* Local capture limit, 1..RTAA_MAX_TOUCH_CONTACTS. Zero defaults to one. */
        uint8_t max_touch_contacts;
        /* Send status/session in the mic open response and announce START.
         * Default uses the legacy session/value layout. Select per peer. */
        bool microphone_status_first;
        /* Bitwise combination of rtaa_sensor_mask values for RTAA_SENSOR.
         * Zero preserves the legacy Night and DrivingStatus advertisement. */
        uint32_t sensor_mask;
        uint32_t version_write_timeout_ms;
        uint32_t write_timeout_ms;
        uint8_t video_fps;
        bool initial_video_focus;
        bool idle_ping_after_open;
        const char *vehicle_model, *vehicle_year, *vehicle_id, *software_build;
    } rtaa_receiver_config;
    typedef struct
    {
        uint64_t messages, video_bytes, audio_bytes, microphone_bytes, acks, errors;
    } rtaa_statistics;
    /* On successful creation the receiver owns the transport, including before
     * start. Destroy or terminal shutdown retires it once. On failure the caller
     * retains the transport. No transport callback runs after close. */
    int rtaa_receiver_create(const rtaa_receiver_config *, rtaa_receiver **);
    void rtaa_receiver_destroy(rtaa_receiver *);
    int rtaa_receiver_start(rtaa_receiver *);
    int rtaa_receiver_feed(rtaa_receiver *, const uint8_t *, size_t);
    int rtaa_receiver_poll(rtaa_receiver *);
    /* Per pointer: PRESS=0, RELEASE=1, DRAG=2. A press must begin inside
     * the viewport. Drags outside return EBOUNDS without forwarding coordinates;
     * an outside release ends the captured gesture at its last valid position.
     * ID must match the captured press. Calls must be serialized. */
    int rtaa_receiver_touch(rtaa_receiver *, uint8_t action, uint16_t id, uint16_t x, uint16_t y,
                            uint64_t us);
    /* Release all active pointers at their last accepted positions.
     * No active gesture is an idempotent success. */
    int rtaa_receiver_touch_cancel(rtaa_receiver *, uint64_t us);
    /* Only keys acknowledged by InputBinding may be sent. Each press requires
     * a matching release. Duplicate transitions are rejected. */
    int rtaa_receiver_key(rtaa_receiver *, uint32_t keycode, bool pressed, uint64_t us);
    /* Repeat an already held key, retaining its down state until the normal release. */
    int rtaa_receiver_key_repeat(rtaa_receiver *, uint32_t keycode, uint64_t us);
    /* Report a completed long press on an idle key in one event. No release follows. */
    int rtaa_receiver_key_long_press(rtaa_receiver *, uint32_t keycode, uint64_t us);
    int rtaa_receiver_rotary(rtaa_receiver *, int32_t delta, uint64_t us);
    int rtaa_receiver_night(rtaa_receiver *, bool night);
    int rtaa_receiver_driving(rtaa_receiver *, uint32_t restrictions);
    int rtaa_receiver_location(rtaa_receiver *, const rtaa_location_fix *);
    int rtaa_receiver_speed(rtaa_receiver *, int32_t speed_mm_s);
    int rtaa_receiver_microphone(rtaa_receiver *, const uint8_t *, size_t, uint64_t us);
    int rtaa_receiver_shutdown(rtaa_receiver *);
    /* The negotiated minor is available after VERSION, zero beforehand. */
    uint16_t rtaa_receiver_protocol_minor(const rtaa_receiver *);
    /* Explicitly notify actual HFP/call availability. Never sent automatically;
     * the application chooses whether to use this optional peer capability. */
    int rtaa_receiver_call_available(rtaa_receiver *, bool available);
    /* Explicit cluster start/stop (0x8001/0x8002); requires an opened service.
     * Repeating the current state is idempotent. Close/reopen clears it. */
    int rtaa_receiver_navigation(rtaa_receiver *, bool enabled);
    /* Phone-status input 0x8002: d-pad actions 0..7; CALL=7 is the reference's
     * generic cluster action, not a verified answer/hangup/dial operation.
     * NULL strings are absent, empty strings present; max 127 bytes each. */
    int rtaa_receiver_phone_input(rtaa_receiver *, uint32_t action, const char *caller_id,
                                  const char *display_name);
    /* Close only this service, preserving the control/TLS session. The peer
     * may reopen and renegotiate it later. Does not fabricate release events. */
    int rtaa_receiver_close_channel(rtaa_receiver *, rtaa_role);
    rtaa_state rtaa_receiver_state(const rtaa_receiver *);
    int rtaa_receiver_error(const rtaa_receiver *);
    void rtaa_receiver_statistics(const rtaa_receiver *, rtaa_statistics *);
    /* Geometry/capabilities are immutable during a session. To switch FULLSCREEN
     * and FUSION, close and destroy, then create with the requested geometry. */
    size_t rtaa_receiver_storage_size(void);
#ifdef __cplusplus
}
#endif
#endif
