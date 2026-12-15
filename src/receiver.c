/* SPDX-License-Identifier: GPL-3.0-only */
#include "rtaa/receiver.h"
#include "rtaa/version.h"
#include "status.h"
#include "aap.pb.h"
#include <pb_decode.h>
#include <pb_encode.h>
#include <string.h>
#include <limits.h>

typedef struct
{
    rtaa_assembly assembly;
    bool open, setup, streaming, bound;
    int32_t session;
    uint32_t window, outstanding;
} channel;
struct rtaa_receiver
{
    rtaa_receiver_config c;
    rtaa_state state;
    int error;
    rtaa_tls *tls;
    rtaa_parser parser;
    channel channels[RTAA_ROLE_COUNT];
    rtaa_assembly control;
    uint8_t control_data[65536], plain[RTAA_PLAIN_MAX], wire[RTAA_FRAME_MAX + 8];
    uint8_t message[RTAA_PLAIN_MAX], cipher[RTAA_FRAME_MAX];
    uint64_t stage_time, last_rx, ping_time, ping_token;
    bool ping_pending, mic_open, closed, navigation_enabled, tls_diagnostics_reported;
    bool channel_opened;
    bool video_projected, keyframe_requested;
    uint64_t last_keyframe_request;
    uint32_t sensor_subscriptions;
    uint8_t touch_count;
    aap_TouchLocation contacts[RTAA_MAX_TOUCH_CONTACTS];
    uint32_t bound_keys, pressed_keys;
    uint16_t protocol_minor;
    rtaa_statistics stats;
};
static const uint32_t input_keys[] = { 3, 4, 5, 6, 19, 20, 21, 23 };
int rtaa_receiver_snapshot(const rtaa_receiver *r, rtaa_snapshot *out)
{
    if (!r || !out)
        return RTAA_EINVAL;
    *out = (rtaa_snapshot){ .state = r->state,
                            .error = r->error,
                            .protocol_minor = r->protocol_minor,
                            .statistics = r->stats };
    for (unsigned role = 0; role < RTAA_ROLE_COUNT; ++role)
    {
        uint32_t mask = UINT32_C(1) << role;
        if (r->c.channels[role].id)
            out->configured_roles |= mask;
        if (r->channels[role].open)
            out->open_roles |= mask;
        if (r->channels[role].streaming || (role == RTAA_MIC && r->mic_open))
            out->streaming_roles |= mask;
    }
    return RTAA_OK;
}
static uint32_t key_mask(const rtaa_receiver *r, uint32_t key)
{
    for (unsigned i = 0; i < r->c.input_keycode_count; ++i)
        if (r->c.input_keycodes[i] == key)
            return UINT32_C(1) << i;
    return 0;
}
size_t rtaa_receiver_storage_size(void)
{
    return sizeof(rtaa_receiver);
}
static uint64_t now(rtaa_receiver *r)
{
    return r->c.transport.now_ms(r->c.transport.ctx);
}
static int decode(const pb_msgdesc_t *fields, void *out, const uint8_t *data, size_t size)
{
    pb_istream_t in = pb_istream_from_buffer(data, size);
    return pb_decode(&in, fields, out) ? RTAA_OK : RTAA_EPROTO;
}
static void transition(rtaa_receiver *r, rtaa_state state, int error)
{
    r->state = state;
    if (!r->closed)
        r->stage_time = now(r);
    if (state == RTAA_CONNECTED)
        r->ping_time = r->stage_time;
    if (r->c.sink.state)
        r->c.sink.state(r->c.sink.ctx, state, error);
}
static void retire_channel(rtaa_receiver *r, rtaa_role role)
{
    channel *c = &r->channels[role];
    if (role == RTAA_VIDEO)
        r->video_projected = r->keyframe_requested = false;
    if (role == RTAA_MEDIA_INFO && c->open)
        r->c.sink.media_info_reset(r->c.sink.ctx);
    if (role == RTAA_PHONE && c->open)
        r->c.sink.phone_reset(r->c.sink.ctx);
    if (role == RTAA_NAVIGATION)
    {
        if (c->open)
            r->c.sink.navigation_reset(r->c.sink.ctx);
        r->navigation_enabled = false;
    }
    if (c->streaming && role != RTAA_MIC && r->c.sink.stop)
        r->c.sink.stop(r->c.sink.ctx, role);
    if (role == RTAA_MIC && r->mic_open)
    {
        r->c.sink.microphone(r->c.sink.ctx, false, 16000, false, false);
        r->mic_open = false;
    }
    if (role == RTAA_INPUT)
    {
        r->touch_count = 0;
        r->bound_keys = r->pressed_keys = 0;
    }
    if (role == RTAA_SENSOR)
    {
        if (r->c.sink.sensor_stop)
        {
            for (unsigned type = 0; type < 32; ++type)
                if (r->sensor_subscriptions & (UINT32_C(1) << type))
                    r->c.sink.sensor_stop(r->c.sink.ctx, type);
        }
        r->sensor_subscriptions = 0;
    }
    c->open = c->setup = c->streaming = c->bound = false;
    c->window = c->outstanding = 0;
    /* Keep session monotonically increasing across microphone reopens so a
     * delayed ACK for the previous stream cannot free the new stream window. */
    rtaa_assembly_reset(&c->assembly);
}
static unsigned video_resolution(const rtaa_geometry *geometry)
{
    if (geometry->frame_width == 800 && geometry->frame_height == 480)
        return 1;
    if (geometry->frame_width == 1280 && geometry->frame_height == 720)
        return 2;
    if (geometry->frame_width == 1920 && geometry->frame_height == 1080)
        return 3;
    return 0;
}

static void retire(rtaa_receiver *r)
{
    for (unsigned i = 0; i < RTAA_ROLE_COUNT; ++i)
        retire_channel(r, (rtaa_role)i);
    r->touch_count = 0;
    r->bound_keys = r->pressed_keys = 0;
    if (!r->closed)
    {
        if (r->c.transport.cancel)
            r->c.transport.cancel(r->c.transport.ctx);
        if (r->c.transport.close)
            r->c.transport.close(r->c.transport.ctx);
        r->closed = true;
    }
}
static void report_tls(rtaa_receiver *r)
{
    rtaa_tls_diagnostics diagnostics;
    if (r->c.sink.tls_diagnostics && !r->tls_diagnostics_reported &&
        !rtaa_tls_get_diagnostics(r->tls, &diagnostics))
    {
        r->tls_diagnostics_reported = true;
        r->c.sink.tls_diagnostics(r->c.sink.ctx, &diagnostics);
    }
}
static int fail(rtaa_receiver *r, int rc)
{
    if (r->state != RTAA_FAILED && r->state != RTAA_CLOSED)
    {
        ++r->stats.errors;
        r->error = rc;
        if (r->state == RTAA_TLS)
            report_tls(r);
        retire(r);
        transition(r, RTAA_FAILED, rc);
    }
    return rc;
}
static int raw_fragment(rtaa_receiver *r, uint8_t id, uint8_t flags, uint32_t total,
                        const uint8_t *data, size_t size, size_t plain_size)
{
    rtaa_frame f = { id, flags, total, data, size };
    size_t written;
    int rc = rtaa_frame_encode(&f, r->wire, sizeof(r->wire), &written);
    if (!rc && r->c.sink.trace_frame)
        r->c.sink.trace_frame(r->c.sink.ctx, true, &f, r->message, plain_size);
    uint32_t timeout = r->c.write_timeout_ms ? r->c.write_timeout_ms : r->c.io_timeout_ms;
    if (r->state == RTAA_VERSION && r->c.version_write_timeout_ms)
        timeout = r->c.version_write_timeout_ms;
    if (!rc)
        rc = rtaa_write_all(&r->c.transport, r->wire, written, timeout);
    return rc;
}
static int send_fragment(rtaa_receiver *r, uint8_t id, uint8_t flags, size_t total, size_t chunk)
{
    if (!(flags & RTAA_ENCRYPTED))
        return raw_fragment(r, id, flags, (uint32_t)total, r->message, chunk, chunk);
    int rc = rtaa_tls_encrypt(r->tls, r->message, chunk);
    size_t size;
    if (!rc)
        rc = rtaa_tls_output(r->tls, r->cipher, sizeof(r->cipher), &size);
    return rc ? rc : raw_fragment(r, id, flags, (uint32_t)total, r->cipher, size, chunk);
}
static int send_parts(rtaa_receiver *r, uint8_t id, uint16_t message, const uint8_t *prefix,
                      size_t prefix_size, const uint8_t *body, size_t size, bool encrypted,
                      bool control)
{
    /* Bounded scatter/gather avoids a message-sized copy or a large RTOS
     * stack buffer. Total is the plaintext size, including the message ID. */
    if (prefix_size > 65526 || size > 65526 - prefix_size)
        return RTAA_EBOUNDS;
    uint8_t header[2] = { (uint8_t)(message >> 8), (uint8_t)message };
    const uint8_t *parts[] = { header, prefix, body };
    const size_t lengths[] = { 2, prefix_size, size };
    size_t total = 2 + prefix_size + size;
    size_t offset = 0, part = 0, used = 0;
    while (offset < total)
    {
        size_t chunk = total - offset;
        if (chunk > sizeof(r->message))
            chunk = sizeof(r->message);
        for (size_t copied = 0; copied < chunk;)
        {
            if (used == lengths[part])
            {
                ++part;
                used = 0;
                continue;
            }
            size_t count = lengths[part] - used;
            if (count > chunk - copied)
                count = chunk - copied;
            memcpy(r->message + copied, parts[part] + used, count);
            copied += count;
            used += count;
        }
        uint8_t flags = (encrypted ? RTAA_ENCRYPTED : 0) | (id && control ? RTAA_CONTROL : 0);
        if (!offset)
            flags |= RTAA_FIRST;
        if (offset + chunk == total)
            flags |= RTAA_LAST;
        int rc = send_fragment(r, id, flags, total, chunk);
        if (rc)
            return rc; /* Never emit the tail of a failed message. */
        offset += chunk;
    }
    return RTAA_OK;
}
static int send_body(rtaa_receiver *r, uint8_t id, uint16_t message, const uint8_t *body,
                     size_t size, bool encrypted, bool control)
{
    return send_parts(r, id, message, NULL, 0, body, size, encrypted, control);
}
static int send_pb(rtaa_receiver *r, uint8_t id, uint16_t message, const pb_msgdesc_t *fields,
                   const void *value, bool encrypted, bool control)
{
    r->message[0] = (uint8_t)(message >> 8);
    r->message[1] = (uint8_t)message;
    pb_ostream_t out = pb_ostream_from_buffer(r->message + 2, sizeof(r->message) - 2);
    if (!pb_encode(&out, fields, value))
        return RTAA_EBOUNDS;
    uint8_t flags = RTAA_FIRST | RTAA_LAST | (encrypted ? RTAA_ENCRYPTED : 0) |
                    (id && control ? RTAA_CONTROL : 0);
    size_t total = 2 + out.bytes_written;
    return send_fragment(r, id, flags, total, total);
}
static int status(rtaa_receiver *r, uint8_t id, uint16_t message, bool control)
{
    aap_Status value = { 0 };
    return send_pb(r, id, message, aap_Status_fields, &value, true, control);
}
static int handshake(rtaa_receiver *r)
{
    int hs = rtaa_tls_handshake(r->tls);
    if (hs < 0)
        return hs;
    size_t n;
    int rc = rtaa_tls_output(r->tls, r->cipher, sizeof(r->cipher) - 2, &n);
    if (!rc && n)
        rc = send_body(r, 0, 3, r->cipher, n, false, true);
    if (rc)
        return rc;
    if (hs == RTAA_OK)
    {
        report_tls(r);
        aap_Status auth = { 0 };
        rc = send_pb(r, 0, 4, aap_Status_fields, &auth, false, true);
        if (!rc)
            transition(r, RTAA_DISCOVERY, 0);
    }
    return rc;
}
static void audio_format(rtaa_role role, uint32_t *rate, uint8_t *channels)
{
    *rate = role == RTAA_MEDIA ? 48000 : 16000;
    *channels = role == RTAA_MEDIA ? 2 : 1;
}
static void copy_string(char *out, const char *in)
{
    memcpy(out, in, strlen(in) + 1);
}
static int discovery(rtaa_receiver *r)
{
    aap_Discovery d = aap_Discovery_init_zero;
    d.has_head_unit_name = d.has_manufacturer = d.has_model = d.has_sw_version = true;
    copy_string(d.head_unit_name, r->c.name);
    copy_string(d.manufacturer, r->c.manufacturer);
    copy_string(d.model, r->c.model);
    copy_string(d.sw_version, RTAA_VERSION_STRING);
    d.has_driver_position = true;
    d.driver_position = 0;
    if (r->c.vehicle_model)
    {
        d.has_car_model = d.has_car_year = d.has_car_serial = d.has_sw_build = true;
        d.has_can_play_native_media_during_vr = true;
        d.can_play_native_media_during_vr = false;
        copy_string(d.car_model, r->c.vehicle_model);
        copy_string(d.car_year, r->c.vehicle_year);
        copy_string(d.car_serial, r->c.vehicle_id);
        copy_string(d.sw_build, r->c.software_build);
    }
    bool main_display = r->protocol_minor >= 7 && r->c.channels[RTAA_VIDEO].id;
    if (main_display)
    {
        d.has_session_configuration = d.has_display_name = d.has_headunit_info = true;
        d.session_configuration = 0;
        copy_string(d.display_name, d.head_unit_name);
        aap_HeadUnitInfo *info = &d.headunit_info;
        info->has_head_unit_make = info->has_head_unit_model =
            info->has_head_unit_software_version = true;
        copy_string(info->head_unit_make, d.manufacturer);
        copy_string(info->head_unit_model, d.model);
        copy_string(info->head_unit_software_version, d.sw_version);
        if (d.has_car_model)
        {
            info->has_make = info->has_model = info->has_year = info->has_vehicle_id = true;
            info->has_head_unit_software_build = true;
            copy_string(info->make, d.head_unit_name);
            copy_string(info->model, d.car_model);
            copy_string(info->year, d.car_year);
            copy_string(info->vehicle_id, d.car_serial);
            copy_string(info->head_unit_software_build, d.sw_build);
        }
    }
    for (unsigned i = 0; i < RTAA_ROLE_COUNT; ++i)
    {
        if (!r->c.channels[i].id)
            continue;
        aap_Channel *c = &d.channels[d.channels_count++];
        c->channel_id = r->c.channels[i].id;
        if (i <= RTAA_SPEECH)
        {
            c->has_av = true;
            c->av.has_stream_type = true;
            c->av.stream_type = i == RTAA_VIDEO ? 3 : 1;
            if (i == RTAA_VIDEO)
            {
                c->av.video_configs_count = 1;
                aap_VideoConfig *v = &c->av.video_configs[0];
                if (main_display)
                {
                    c->av.has_display_id = c->av.has_display_type = true;
                    c->av.display_id = c->av.display_type = 0;
                    v->has_codec = true;
                    v->codec = c->av.stream_type;
                }
                v->has_video_resolution = v->has_video_fps = v->has_margin_width =
                    v->has_margin_height = v->has_dpi = true;
                v->video_resolution = video_resolution(&r->c.geometry);
                v->video_fps = r->c.video_fps == 30 ? 2 : 1;
                v->margin_width = r->c.geometry.margin_width;
                v->margin_height = r->c.geometry.margin_height;
                v->dpi = r->c.video_dpi ? r->c.video_dpi : 160;
            }
            else
            {
                c->av.has_audio_type = true;
                c->av.audio_type = i == RTAA_MEDIA ? 3 : i == RTAA_SYSTEM ? 2
                                                                          : 1;
                c->av.audio_configs_count = 1;
                uint32_t rate;
                uint8_t channels;
                audio_format((rtaa_role)i, &rate, &channels);
                c->av.audio_configs[0] = (aap_AudioConfig){ rate, 16, channels };
            }
        }
        else if (i == RTAA_MIC)
        {
            c->has_av_input = true;
            c->av_input.has_stream_type = c->av_input.has_audio_config = true;
            c->av_input.stream_type = 1;
            c->av_input.audio_config = (aap_AudioConfig){ 16000, 16, 1 };
        }
        else if (i == RTAA_INPUT)
        {
            c->has_input = true;
            c->input.has_touchscreen = true;
            c->input.has_display_id = main_display;
            c->input.display_id = 0;
            c->input.touchscreen.width = r->c.geometry.frame_width;
            c->input.touchscreen.height = r->c.geometry.frame_height;
            c->input.keycodes_count = r->c.input_keycode_count;
            memcpy(c->input.keycodes, r->c.input_keycodes,
                   r->c.input_keycode_count * sizeof(uint32_t));
        }
        else if (i == RTAA_SENSOR)
        {
            c->has_sensor = true;
            for (unsigned type = 0; type < 32; ++type)
                if (r->c.sensor_mask & (UINT32_C(1) << type))
                    c->sensor.sensors[c->sensor.sensors_count++].type = type;
        }
        else if (i == RTAA_MEDIA_INFO)
            c->has_media_info = true;
        else if (i == RTAA_PHONE)
            c->has_phone = true;
        else if (i == RTAA_NAVIGATION)
        {
            c->has_navigation = true;
            c->navigation.minimum_interval_ms =
                r->c.navigation_interval_ms ? r->c.navigation_interval_ms : 1000;
            c->navigation.type = 1;
        }
    }
    return send_pb(r, 0, 6, aap_Discovery_fields, &d, true, true);
}
static int role_by_id(rtaa_receiver *r, uint8_t id)
{
    if (!id)
        return -1;
    for (unsigned i = 0; i < RTAA_ROLE_COUNT; ++i)
        if (r->c.channels[i].id == id)
            return (int)i;
    return -1;
}
static int control_message(rtaa_receiver *r, uint16_t message, const uint8_t *p, size_t n)
{
    if (message == 13 || message == 17 || message == 23)
    {
        if (r->state != RTAA_CONNECTED)
            return RTAA_ESTATE;
        if (message == 13)
        {
            aap_NavigationFocus v = aap_NavigationFocus_init_zero;
            int rc = decode(aap_NavigationFocus_fields, &v, p, n);
            if (rc || !v.has_type || (v.type != 1 && v.type != 2))
                return RTAA_EPROTO;
            int owner =
                r->c.sink.navigation_focus ? r->c.sink.navigation_focus(r->c.sink.ctx, v.type) : 1;
            if (owner < 0)
                return owner;
            if (owner != 1 && owner != 2)
                return RTAA_EINVAL;
            v.type = (uint32_t)owner;
            return send_pb(r, 0, 14, aap_NavigationFocus_fields, &v, true, true);
        }
        if (message == 17)
        {
            aap_VoiceSession v = aap_VoiceSession_init_zero;
            int rc = decode(aap_VoiceSession_fields, &v, p, n);
            if (rc || !v.has_session_type || (v.session_type != 1 && v.session_type != 2))
                return RTAA_EPROTO;
            if (r->c.sink.voice_session)
                r->c.sink.voice_session(r->c.sink.ctx, v.session_type == 1);
            return RTAA_OK; /* Notification, no fabricated ACK. */
        }
        aap_BatteryStatus v = aap_BatteryStatus_init_zero;
        int rc = decode(aap_BatteryStatus_fields, &v, p, n);
        if (rc || (v.has_battery_level && v.battery_level > 100))
            return RTAA_EPROTO;
        rtaa_battery_status battery = { v.has_battery_level, v.has_time_remaining_s,
                                        v.has_critical_battery, v.battery_level,
                                        v.time_remaining_s, v.critical_battery };
        if (r->c.sink.battery_status)
            r->c.sink.battery_status(r->c.sink.ctx, &battery);
        return RTAA_OK;
    }
    if (message == 5)
    {
        if (r->state != RTAA_DISCOVERY)
            return RTAA_ESTATE;
        /* DiscoveryRequest is an extensible phone identity message. Nanopb
         * checks unknown fields' wire lengths rather than ignoring raw bytes. */
        aap_Empty empty = aap_Empty_init_zero;
        int rc = decode(aap_Empty_fields, &empty, p, n);
        if (!rc)
            rc = discovery(r);
        if (!rc)
            transition(r, RTAA_CONNECTED, 0);
        return rc;
    }
    if (message == 11 || message == 12)
    {
        aap_Ping v = aap_Ping_init_zero;
        int rc = decode(aap_Ping_fields, &v, p, n);
        if (rc)
            return rc;
        if (message == 11)
            return send_pb(r, 0, 12, aap_Ping_fields, &v, true, true);
        if (!r->ping_pending || (uint64_t)v.timestamp != r->ping_token)
            return RTAA_EPROTO;
        r->ping_pending = false;
        return RTAA_OK;
    }
    if (message == 7)
    {
        if (r->state != RTAA_CONNECTED)
            return RTAA_ESTATE;
        aap_ChannelOpen open = aap_ChannelOpen_init_zero;
        int rc = decode(aap_ChannelOpen_fields, &open, p, n);
        if (rc || open.channel_id <= 0 || open.channel_id > 255)
            return RTAA_EPROTO;
        int role = role_by_id(r, (uint8_t)open.channel_id);
        if (role < 0 || r->channels[role].open)
            return RTAA_EPROTO;
        rc = status(r, (uint8_t)open.channel_id, 8, true);
        if (!rc)
        {
            r->channels[role].open = true;
            r->channel_opened = true;
            if (r->c.sink.channel_opened)
                r->c.sink.channel_opened(r->c.sink.ctx, (uint8_t)open.channel_id, (rtaa_role)role);
        }
        return rc;
    }
    if (message == 18)
    {
        aap_FocusRequest v = aap_FocusRequest_init_zero;
        int rc = decode(aap_FocusRequest_fields, &v, p, n);
        if (rc || !v.has_type || v.type < 1 || v.type > 4)
            return RTAA_EPROTO;
        int focus = r->c.sink.audio_focus ? r->c.sink.audio_focus(r->c.sink.ctx, v.type)
                                          : RTAA_AUDIO_FOCUS_LOSS;
        if (focus < 0)
            return focus;
        if (focus < 1 || focus > 7)
            return RTAA_EINVAL;
        aap_FocusResponse out = { (uint32_t)focus };
        return send_pb(r, 0, 19, aap_FocusResponse_fields, &out, true, true);
    }
    if (message == 15)
    {
        aap_Shutdown v = aap_Shutdown_init_zero;
        int rc = decode(aap_Shutdown_fields, &v, p, n);
        if (!rc)
            rc = send_body(r, 0, 16, NULL, 0, true, true);
        if (!rc)
        {
            retire(r);
            transition(r, RTAA_CLOSED, 0);
        }
        return rc;
    }
    if (message == 16 && r->state == RTAA_CLOSING)
    {
        aap_Empty empty = aap_Empty_init_zero;
        if (decode(aap_Empty_fields, &empty, p, n))
            return RTAA_EPROTO;
        retire(r);
        transition(r, RTAA_CLOSED, 0);
        return RTAA_OK;
    }
    return RTAA_ENOTSUP;
}
static int send_video_focus(rtaa_receiver *r, uint32_t mode, bool unrequested)
{
    aap_VideoFocus focus = { mode, true, unrequested };
    int rc = send_pb(r, r->c.channels[RTAA_VIDEO].id, 0x8008, aap_VideoFocus_fields, &focus,
                     true, false);
    if (!rc)
        r->video_projected = mode == 1;
    return rc;
}
static int av_message(rtaa_receiver *r, rtaa_role role, uint16_t message, const uint8_t *p,
                      size_t n)
{
    channel *c = &r->channels[role];
    uint8_t id = c->assembly.channel;
    if (message == 0x8000)
    {
        if (c->setup || c->streaming)
            return RTAA_ESTATE;
        aap_SetupRequest v = aap_SetupRequest_init_zero;
        int rc = decode(aap_SetupRequest_fields, &v, p, n);
        if (rc || v.codec != (role == RTAA_VIDEO ? 3u : 1u))
            return RTAA_ENOTSUP;
        aap_SetupResponse out = { 2, true, 1, 1, { 0 } };
        rc = send_pb(r, id, 0x8003, aap_SetupResponse_fields, &out, true, false);
        if (!rc)
            c->setup = true;
        if (!rc && role == RTAA_VIDEO && r->c.initial_video_focus)
        {
            rc = r->c.sink.video_focus(r->c.sink.ctx, true);
            if (!rc)
                rc = send_video_focus(r, 1, true);
        }
        return rc;
    }
    if (message == 0x8001)
    {
        if (!c->setup || c->streaming)
            return RTAA_ESTATE;
        aap_Start v = aap_Start_init_zero;
        int rc = decode(aap_Start_fields, &v, p, n);
        if (rc || v.config != 0)
            return RTAA_EPROTO;
        uint32_t rate;
        uint8_t channels;
        audio_format(role, &rate, &channels);
        rc = r->c.sink.start(r->c.sink.ctx, role, role == RTAA_VIDEO ? 0 : rate,
                             role == RTAA_VIDEO ? 0 : channels, role == RTAA_VIDEO ? 0 : 16);
        if (!rc)
        {
            c->streaming = true;
            c->session = v.session;
        }
        return rc;
    }
    if (message == 0x8002)
    {
        if (!c->streaming)
            return RTAA_ESTATE;
        aap_Empty empty = aap_Empty_init_zero;
        if (decode(aap_Empty_fields, &empty, p, n))
            return RTAA_EPROTO;
        if (r->c.sink.stop)
            r->c.sink.stop(r->c.sink.ctx, role);
        c->streaming = false;
        return RTAA_OK;
    }
    if (message == 0x8007 && role == RTAA_VIDEO)
    {
        aap_VideoFocusRequest v = aap_VideoFocusRequest_init_zero;
        int rc = decode(aap_VideoFocusRequest_fields, &v, p, n);
        if (rc || !v.has_mode || (v.mode != 1 && v.mode != 2))
            return RTAA_EPROTO;
        if (!r->c.sink.video_focus)
            return RTAA_ENOTSUP;
        if (v.mode == 2)
        {
            rc = rtaa_receiver_release_input(r, now(r) * 1000);
            if (rc)
                return rc;
        }
        rc = r->c.sink.video_focus(r->c.sink.ctx, v.mode == 1);
        if (rc)
            return rc;
        return send_video_focus(r, v.mode, false);
    }
    if (message == 0 || message == 1)
    {
        if (!c->streaming)
            return RTAA_ESTATE;
        uint64_t timestamp = 0;
        if (!message)
        {
            if (n < 8)
                return RTAA_EPROTO;
            for (unsigned i = 0; i < 8; ++i)
                timestamp = (timestamp << 8) | p[i];
            p += 8;
            n -= 8;
        }
        if (!n || (role != RTAA_VIDEO && n % (role == RTAA_MEDIA ? 4u : 2u)))
            return RTAA_EPROTO;
        int rc = r->c.sink.data(r->c.sink.ctx, role, p, n, timestamp);
        if (rc)
            return rc;
        if (role == RTAA_VIDEO)
            r->stats.video_bytes += n;
        else
            r->stats.audio_bytes += n;
        aap_Ack ack = aap_Ack_init_zero;
        ack.session_id = c->session;
        ack.has_ack_count = true;
        ack.ack_count = 1;
        rc = send_pb(r, id, 0x8004, aap_Ack_fields, &ack, true, false);
        if (!rc)
            ++r->stats.acks;
        return rc;
    }
    return RTAA_ENOTSUP;
}
static int service_message(rtaa_receiver *r, rtaa_role role, uint16_t message, const uint8_t *p,
                           size_t n)
{
    channel *c = &r->channels[role];
    uint8_t id = c->assembly.channel;
    if (!c->open || r->state != RTAA_CONNECTED)
        return RTAA_ESTATE;
    if (role <= RTAA_SPEECH)
        return av_message(r, role, message, p, n);
    if (role == RTAA_NAVIGATION || role == RTAA_PHONE)
        return rtaa_status_message(&r->c.sink, role, message, p, n);
    if (role == RTAA_MEDIA_INFO && message == 0x8001)
    {
        aap_MediaStatus v = aap_MediaStatus_init_zero;
        int rc = decode(aap_MediaStatus_fields, &v, p, n);
        if (rc || (v.has_state && v.state > 4))
            return RTAA_EPROTO;
        rtaa_media_status out = { 0 };
        out.has_state = v.has_state;
        out.has_source_app = v.has_source_app;
        out.has_position_seconds = v.has_position_seconds;
        out.has_shuffle = v.has_shuffle;
        out.has_repeat = v.has_repeat;
        out.has_repeat_one = v.has_repeat_one;
        out.state = v.state;
        copy_string(out.source_app, v.source_app);
        out.position_seconds = v.position_seconds;
        out.shuffle = v.shuffle;
        out.repeat = v.repeat;
        out.repeat_one = v.repeat_one;
        return r->c.sink.media_status(r->c.sink.ctx, &out);
    }
    if (role == RTAA_MEDIA_INFO && message == 0x8003)
    {
        aap_MediaMetadata v = aap_MediaMetadata_init_zero;
        int rc = decode(aap_MediaMetadata_fields, &v, p, n);
        if (rc)
            return rc;
        rtaa_media_metadata out = { 0 };
        out.has_title = v.has_title;
        out.has_artist = v.has_artist;
        out.has_album = v.has_album;
        copy_string(out.title, v.title);
        copy_string(out.artist, v.artist);
        copy_string(out.album, v.album);
        return r->c.sink.media_metadata(r->c.sink.ctx, &out);
    }
    if (role == RTAA_INPUT && message == 0x8002)
    {
        if (c->bound)
            return RTAA_ESTATE;
        aap_Binding v = aap_Binding_init_zero;
        int rc = decode(aap_Binding_fields, &v, p, n);
        uint32_t keys = 0;
        if (rc)
            return rc;
        for (pb_size_t i = 0; i < v.keycodes_count; ++i)
        {
            uint32_t mask = key_mask(r, v.keycodes[i]);
            if (!mask || (keys & mask))
                return RTAA_EPROTO;
            keys |= mask;
        }
        if (!rc)
            rc = status(r, id, 0x8003, false);
        if (!rc)
        {
            c->bound = true;
            r->bound_keys = keys;
        }
        return rc;
    }
    if (role == RTAA_SENSOR && message == 0x8001)
    {
        aap_SensorStart v = aap_SensorStart_init_zero;
        int rc = decode(aap_SensorStart_fields, &v, p, n);
        if (rc || v.refresh_interval < 0 || v.type >= 32 ||
            !(r->c.sensor_mask & (UINT32_C(1) << v.type)))
            return RTAA_EPROTO;
        if (r->c.sink.sensor_start)
            rc = r->c.sink.sensor_start(r->c.sink.ctx, v.type, v.refresh_interval);
        if (rc)
            return rc;
        /* Record ownership before ACK: a write failure must stop a scheduler
         * which was already started, even on its first subscription. */
        r->sensor_subscriptions |= UINT32_C(1) << v.type;
        return status(r, id, 0x8002, false);
    }
    if (role == RTAA_MIC && message == 0x8005)
    {
        aap_MicOpen v = aap_MicOpen_init_zero;
        int rc = decode(aap_MicOpen_fields, &v, p, n);
        if (v.open && !v.has_max_unacked && r->c.microphone_status_first)
            v.max_unacked = 1;
        if (rc || !v.has_open || (v.open && (v.max_unacked < 1 || v.max_unacked > 64)))
            return RTAA_EPROTO;
        if (!r->c.sink.microphone)
            return RTAA_ENOTSUP;
        bool changed = v.open != r->mic_open;
        if (!changed && !r->c.microphone_status_first)
            return RTAA_ESTATE;
        if (changed)
        {
            if (v.open && c->session == INT32_MAX)
                return RTAA_EBOUNDS;
            rc = r->c.sink.microphone(r->c.sink.ctx, v.open, 16000, v.ec, v.anc);
            if (rc == RTAA_ENOTSUP && v.open && r->c.microphone_status_first)
            {
                aap_MicStatusResponse rejected = { 1, false, 0 };
                return send_pb(r, id, 0x8006, aap_MicStatusResponse_fields, &rejected, true, false);
            }
            if (rc)
                return rc;
            r->mic_open = v.open;
            c->window = v.open ? (uint32_t)v.max_unacked : 0;
            c->outstanding = 0;
            if (v.open)
                ++c->session;
        }
        if (r->c.microphone_status_first)
        {
            aap_MicStatusResponse out = { 0, true, c->session };
            rc = send_pb(r, id, 0x8006, aap_MicStatusResponse_fields, &out, true, false);
            if (!rc && changed && v.open)
            {
                aap_Start start = { c->session, 0 };
                rc = send_pb(r, id, 0x8001, aap_Start_fields, &start, true, false);
            }
            return rc;
        }
        aap_MicResponse out = { true, c->session, true, 0 };
        return send_pb(r, id, 0x8006, aap_MicResponse_fields, &out, true, false);
    }
    if (role == RTAA_MIC && r->c.microphone_status_first && message == 0x8002)
    {
        aap_Empty stop = aap_Empty_init_zero;
        if (decode(aap_Empty_fields, &stop, p, n))
            return RTAA_EPROTO;
        if (!r->mic_open)
            return RTAA_OK;
        r->mic_open = false;
        c->window = c->outstanding = 0;
        return r->c.sink.microphone(r->c.sink.ctx, false, 16000, false, false);
    }
    if (role == RTAA_MIC && message == 0x8004)
    {
        aap_Ack ack = aap_Ack_init_zero;
        int rc = decode(aap_Ack_fields, &ack, p, n);
        uint32_t count =
            ack.receive_timestamps_count ? ack.receive_timestamps_count : ack.ack_count;
        if (rc || ack.session_id != c->session || !count || count > c->outstanding)
            return RTAA_EPROTO;
        c->outstanding -= count;
        return RTAA_OK;
    }
    return RTAA_ENOTSUP;
}
static int on_frame(void *ctx, const rtaa_frame *frame)
{
    rtaa_receiver *r = ctx;
    rtaa_frame f = *frame;
    bool encrypted = (f.flags & RTAA_ENCRYPTED) != 0;
    if (r->state == RTAA_FAILED || r->state == RTAA_CLOSED)
        return RTAA_ESTATE;
    if (encrypted)
    {
        if (!rtaa_tls_ready(r->tls))
            return RTAA_ESECURITY;
        int rc = rtaa_tls_ingest(r->tls, f.data, f.size);
        size_t n = 0;
        do
        {
            size_t count = 0;
            if (!rc && n < sizeof(r->plain))
                rc = rtaa_tls_decrypt(r->tls, r->plain + n, sizeof(r->plain) - n, &count);
            if (rc || !count)
                return RTAA_ESECURITY;
            n += count;
            if (n == sizeof(r->plain) && rtaa_tls_pending(r->tls))
                return RTAA_EBOUNDS;
        } while (rtaa_tls_pending(r->tls));
        /* Multiple complete TLS records may carry one AAP fragment. Never
         * associate a delayed partial record with a different channel. */
        f.data = r->plain;
        f.size = n;
    }
    else if (f.channel || r->state >= RTAA_DISCOVERY)
        return RTAA_ESECURITY;
    if (r->c.sink.trace_frame)
        r->c.sink.trace_frame(r->c.sink.ctx, false, frame, f.data, f.size);
    int role = role_by_id(r, f.channel);
    if (f.channel && role < 0)
        return RTAA_EPROTO;
    rtaa_assembly *a = f.channel ? &r->channels[role].assembly : &r->control;
    bool complete;
    int rc = rtaa_assembly_push(a, &f, &complete);
    if (rc || !complete)
        return rc;
    ++r->stats.messages;
    uint16_t message = (uint16_t)(((uint16_t)a->data[0] << 8) | a->data[1]);
    const uint8_t *p = a->data + 2;
    size_t n = a->used - 2;
    r->last_rx = now(r);
    if (!encrypted)
    {
        if (r->state == RTAA_VERSION && !f.channel && message == 2)
        {
            if (n != 6 || p[0] || p[1] != 1 || p[2] || p[3] < 1 || p[3] > RTAA_AAP_MAX_MINOR ||
                p[4] || p[5])
                return RTAA_EPROTO;
            r->protocol_minor = p[3];
            transition(r, RTAA_TLS, 0);
            return handshake(r);
        }
        if (r->state == RTAA_TLS && !f.channel && message == 3)
        {
            rc = rtaa_tls_ingest(r->tls, p, n);
            return rc ? rc : handshake(r);
        }
        return RTAA_ESTATE;
    }
    /* Control-flag messages (ChannelOpenRequest) can be carried on the target
     * channel, as in aasdk. Validate the requested ID against that envelope. */
    if (f.channel && message == 7)
    {
        aap_ChannelOpen v = aap_ChannelOpen_init_zero;
        rc = decode(aap_ChannelOpen_fields, &v, p, n);
        if (rc || v.channel_id != f.channel)
            return RTAA_EPROTO;
        return control_message(r, message, p, n);
    }
    if (message == 9)
    {
        /* Legacy transport control close has an empty protobuf body; the
         * target is its envelope channel, not an invented body field. */
        if (!f.channel || !(f.flags & RTAA_CONTROL) || r->state != RTAA_CONNECTED ||
            !r->channels[role].open)
            return RTAA_ESTATE;
        aap_Empty empty = aap_Empty_init_zero;
        rc = decode(aap_Empty_fields, &empty, p, n);
        if (!rc)
            retire_channel(r, (rtaa_role)role);
        return rc;
    }
    return f.channel ? service_message(r, (rtaa_role)role, message, p, n)
                     : control_message(r, message, p, n);
}
static bool valid_name(const char *p)
{
    if (!p)
        return false;
    for (size_t i = 0; i < 96; ++i)
        if (!p[i])
            return i != 0;
    return false;
}
int rtaa_receiver_create(const rtaa_receiver_config *config, rtaa_receiver **out)
{
    if (!out)
        return RTAA_EINVAL;
    *out = NULL;
    if (!config || !config->memory.allocate || !config->memory.release ||
        !config->transport.write || !config->transport.now_ms || !config->io_timeout_ms ||
        !config->session_timeout_ms || !config->heartbeat_ms ||
        config->heartbeat_ms >= config->session_timeout_ms ||
        rtaa_geometry_validate(&config->geometry) || !video_resolution(&config->geometry) ||
        (config->video_fps && config->video_fps != 30 && config->video_fps != 60) ||
        (config->initial_video_focus && !config->sink.video_focus) ||
        config->protocol_minor > RTAA_AAP_MAX_MINOR || config->navigation_interval_ms < 0 ||
        !valid_name(config->name) || (!!config->sink.sensor_start != !!config->sink.sensor_stop) ||
        !valid_name(config->manufacturer) || !valid_name(config->model))
        return RTAA_EINVAL;
    if ((config->vehicle_model || config->vehicle_year || config->vehicle_id ||
         config->software_build) &&
        (!valid_name(config->vehicle_model) || !valid_name(config->vehicle_year) ||
         !valid_name(config->vehicle_id) || !valid_name(config->software_build)))
        return RTAA_EINVAL;
    size_t total = sizeof(rtaa_receiver) + rtaa_tls_storage_size();
    if (config->input_keycode_count > 32 || config->max_touch_contacts > RTAA_MAX_TOUCH_CONTACTS)
        return RTAA_EBOUNDS;
    if (config->input_touch_only && config->input_keycode_count)
        return RTAA_EINVAL;
    if (config->sensor_mask & ~(uint32_t)(RTAA_SENSOR_LOCATION | RTAA_SENSOR_SPEED |
                                          RTAA_SENSOR_NIGHT | RTAA_SENSOR_DRIVING))
        return RTAA_EINVAL;
    for (unsigned i = 0; i < config->input_keycode_count; ++i)
    {
        if (!config->input_keycodes[i] || config->input_keycodes[i] > INT32_MAX)
            return RTAA_EINVAL;
        for (unsigned j = 0; j < i; ++j)
            if (config->input_keycodes[i] == config->input_keycodes[j])
                return RTAA_EINVAL;
    }
    bool any = false;
    for (unsigned i = 0; i < RTAA_ROLE_COUNT; ++i)
    {
        const rtaa_channel_config *c = &config->channels[i];
        if (!c->id)
            continue;
        any = true;
        if (c->message_capacity < 256 || c->message_capacity > 4u * 1024u * 1024u ||
            c->message_capacity > SIZE_MAX - total)
            return RTAA_EBOUNDS;
        total += c->message_capacity;
        for (unsigned j = 0; j < i; ++j)
            if (config->channels[j].id == c->id)
                return RTAA_EINVAL;
        if (i <= RTAA_SPEECH && (!config->sink.start || !config->sink.data || !config->sink.stop))
            return RTAA_EINVAL;
        if (i == RTAA_MIC && !config->sink.microphone)
            return RTAA_EINVAL;
        if (i == RTAA_MEDIA_INFO && (!config->sink.media_status || !config->sink.media_metadata ||
                                     !config->sink.media_info_reset))
            return RTAA_EINVAL;
        if (i == RTAA_PHONE && (!config->sink.phone_status || !config->sink.phone_reset))
            return RTAA_EINVAL;
        if (i == RTAA_NAVIGATION &&
            (!config->sink.navigation_state || !config->sink.navigation_notification ||
             !config->sink.navigation_position || !config->sink.navigation_turn ||
             !config->sink.navigation_reset))
            return RTAA_EINVAL;
    }
    if (!any || total > config->memory_limit)
        return RTAA_EBOUNDS;
    rtaa_receiver *r = config->memory.allocate(config->memory.ctx, sizeof(*r));
    if (!r)
        return RTAA_EBOUNDS;
    memset(r, 0, sizeof(*r));
    r->c = *config;
    if (!r->c.sensor_mask)
        r->c.sensor_mask = RTAA_SENSOR_NIGHT | RTAA_SENSOR_DRIVING;
    r->closed = true;
    if (!r->c.input_touch_only && !r->c.input_keycode_count)
    {
        r->c.input_keycode_count = sizeof(input_keys) / sizeof(input_keys[0]);
        memcpy(r->c.input_keycodes, input_keys, sizeof(input_keys));
    }
    r->control = (rtaa_assembly){ 0, 0, r->control_data, sizeof(r->control_data), 0, 0, false };
    for (unsigned i = 0; i < RTAA_ROLE_COUNT; ++i)
    {
        channel *c = &r->channels[i];
        c->assembly.channel = config->channels[i].id;
        if (!c->assembly.channel)
            continue;
        c->assembly.capacity = config->channels[i].message_capacity;
        c->assembly.data = config->memory.allocate(config->memory.ctx, c->assembly.capacity);
        if (!c->assembly.data)
        {
            rtaa_receiver_destroy(r);
            return RTAA_EBOUNDS;
        }
    }
    int rc = rtaa_tls_create(&config->tls, &r->tls);
    if (rc)
    {
        rtaa_receiver_destroy(r);
        return rc;
    }
    r->closed = false;
    *out = r;
    return RTAA_OK;
}
void rtaa_receiver_destroy(rtaa_receiver *r)
{
    if (!r)
        return;
    if (!r->closed)
        retire(r);
    rtaa_tls_destroy(r->tls);
    for (unsigned i = 0; i < RTAA_ROLE_COUNT; ++i)
    {
        if (r->channels[i].assembly.data)
            r->c.memory.release(r->c.memory.ctx, r->channels[i].assembly.data);
    }
    rtaa_allocator m = r->c.memory;
    memset(r, 0, sizeof(*r));
    m.release(m.ctx, r);
}
int rtaa_receiver_start(rtaa_receiver *r)
{
    if (!r || r->state != RTAA_IDLE)
        return RTAA_ESTATE;
    rtaa_parser_reset(&r->parser);
    r->last_rx = now(r);
    transition(r, RTAA_VERSION, 0);
    uint8_t version[] = { 0, 1, 0, r->c.protocol_minor ? (uint8_t)r->c.protocol_minor : 1 };
    int rc = send_body(r, 0, 1, version, sizeof(version), false, false);
    return rc ? fail(r, rc) : RTAA_OK;
}
int rtaa_receiver_feed(rtaa_receiver *r, const uint8_t *p, size_t n)
{
    if (!r || r->state == RTAA_IDLE || r->state == RTAA_CLOSED || r->state == RTAA_FAILED)
        return RTAA_ESTATE;
    int rc = rtaa_parser_feed(&r->parser, p, n, on_frame, r);
    return rc ? fail(r, rc) : RTAA_OK;
}
int rtaa_receiver_poll(rtaa_receiver *r)
{
    if (!r || r->state == RTAA_IDLE || r->state == RTAA_CLOSED || r->state == RTAA_FAILED)
        return RTAA_ESTATE;
    uint64_t t = now(r);
    if ((r->state != RTAA_CONNECTED && t - r->stage_time >= r->c.session_timeout_ms) ||
        (r->state == RTAA_CONNECTED && t - r->last_rx >= r->c.session_timeout_ms) ||
        (r->ping_pending && t - r->ping_time >= r->c.session_timeout_ms))
        return fail(r, RTAA_ETIMEOUT);
    bool ping_due = r->c.idle_ping_after_open
                        ? r->channel_opened && t - r->last_rx >= r->c.heartbeat_ms
                        : t - r->ping_time >= r->c.heartbeat_ms;
    if (r->state == RTAA_CONNECTED && !r->ping_pending && ping_due)
    {
        aap_Ping ping = { (int64_t)t };
        r->ping_token = t;
        int rc = send_pb(r, 0, 11, aap_Ping_fields, &ping, true, true);
        if (rc)
            return fail(r, rc);
        r->ping_pending = true;
        r->ping_time = t;
    }
    if (!r->c.transport.read)
        return RTAA_OK;
    uint8_t buffer[2048];
    int n = r->c.transport.read(r->c.transport.ctx, buffer, sizeof(buffer), r->c.io_timeout_ms);
    if (n < 0)
        return fail(r, n);
    if ((size_t)n > sizeof(buffer))
        return fail(r, RTAA_EIO);
    return n ? rtaa_receiver_feed(r, buffer, (size_t)n) : RTAA_AGAIN;
}
static bool ready(rtaa_receiver *r, rtaa_role role)
{
    return r && r->state == RTAA_CONNECTED && r->c.channels[role].id && r->channels[role].open;
}
int rtaa_receiver_request_keyframe(rtaa_receiver *r)
{
    if (!ready(r, RTAA_VIDEO) || !r->channels[RTAA_VIDEO].streaming || !r->video_projected)
        return RTAA_ESTATE;
    uint64_t timestamp = now(r);
    if (r->keyframe_requested && timestamp - r->last_keyframe_request < 2000)
        return RTAA_AGAIN;
    int rc = send_video_focus(r, 2, true);
    if (!rc)
        rc = send_video_focus(r, 1, true);
    if (rc)
        return fail(r, rc);
    r->last_keyframe_request = timestamp;
    r->keyframe_requested = true;
    return RTAA_OK;
}
static int touch_event(rtaa_receiver *r, uint8_t action, unsigned index, uint64_t us)
{
    aap_InputEvent v = aap_InputEvent_init_zero;
    _Static_assert(sizeof(v.touch.locations) == sizeof(r->contacts), "touch profile capacity");
    v.timestamp = us;
    v.has_touch = true;
    v.touch.locations_count = r->touch_count;
    memcpy(v.touch.locations, r->contacts, r->touch_count * sizeof(r->contacts[0]));
    v.touch.has_action = v.touch.has_action_index = true;
    v.touch.action = r->touch_count > 1 && action < 2 ? action + 5 : action;
    v.touch.action_index = v.touch.action >= 5 ? index : 0;
    int rc =
        send_pb(r, r->c.channels[RTAA_INPUT].id, 0x8001, aap_InputEvent_fields, &v, true, false);
    if (rc)
        return fail(r, rc);
    if (action == 1)
    {
        --r->touch_count;
        memmove(r->contacts + index, r->contacts + index + 1,
                (r->touch_count - index) * sizeof(r->contacts[0]));
    }
    return RTAA_OK;
}
int rtaa_receiver_touch(rtaa_receiver *r, uint8_t action, uint16_t id, uint16_t x, uint16_t y,
                        uint64_t us)
{
    if (!ready(r, RTAA_INPUT) || !r->channels[RTAA_INPUT].bound)
        return RTAA_ESTATE;
    if (action > 2)
        return RTAA_EINVAL;
    unsigned index = 0;
    while (index < r->touch_count && r->contacts[index].pointer_id != id)
        ++index;
    unsigned limit = r->c.max_touch_contacts ? r->c.max_touch_contacts : 1;
    if ((!action && (index < r->touch_count || index == limit)) ||
        (action && index == r->touch_count))
        return RTAA_ESTATE;
    uint16_t ox, oy;
    int rc = rtaa_touch_map(&r->c.geometry, x, y, &ox, &oy);
    if (rc == RTAA_EBOUNDS && action == 1)
        return touch_event(r, action, index, us);
    if (rc)
        return rc;
    if (!action)
        ++r->touch_count;
    r->contacts[index] = (aap_TouchLocation){ ox, oy, id };
    return touch_event(r, action, index, us);
}
int rtaa_receiver_touch_cancel(rtaa_receiver *r, uint64_t us)
{
    if (!ready(r, RTAA_INPUT) || !r->channels[RTAA_INPUT].bound)
        return RTAA_ESTATE;
    while (r->touch_count)
    {
        int rc = touch_event(r, 1, r->touch_count - 1, us);
        if (rc)
            return rc;
    }
    return RTAA_OK;
}
enum button_action
{
    BUTTON_UP,
    BUTTON_DOWN,
    BUTTON_REPEAT,
    BUTTON_LONG_PRESS
};
static int button_event(rtaa_receiver *r, uint32_t key, enum button_action action, uint64_t us)
{
    if (!ready(r, RTAA_INPUT) || !r->channels[RTAA_INPUT].bound)
        return RTAA_ESTATE;
    uint32_t mask = key_mask(r, key);
    if (!(r->bound_keys & mask))
        return RTAA_ENOTSUP;
    if (key == 65536)
        return RTAA_EINVAL; /* Rotary is a relative axis, not a button. */
    bool held = (r->pressed_keys & mask) != 0;
    if (held != (action == BUTTON_UP || action == BUTTON_REPEAT))
        return RTAA_ESTATE;
    aap_InputEvent v = aap_InputEvent_init_zero;
    v.timestamp = us;
    v.has_button = true;
    v.button.buttons_count = 1;
    v.button.buttons[0].keycode = key;
    v.button.buttons[0].pressed = action != BUTTON_UP;
    v.button.buttons[0].has_long_press = v.button.buttons[0].long_press =
        action == BUTTON_LONG_PRESS;
    int rc =
        send_pb(r, r->c.channels[RTAA_INPUT].id, 0x8001, aap_InputEvent_fields, &v, true, false);
    if (rc)
        return fail(r, rc);
    if (action == BUTTON_DOWN)
        r->pressed_keys |= mask;
    else if (action == BUTTON_UP)
        r->pressed_keys &= ~mask;
    return RTAA_OK;
}
int rtaa_receiver_key(rtaa_receiver *r, uint32_t key, bool pressed, uint64_t us)
{
    return button_event(r, key, pressed ? BUTTON_DOWN : BUTTON_UP, us);
}
int rtaa_receiver_release_input(rtaa_receiver *r, uint64_t us)
{
    if (!r || r->state != RTAA_CONNECTED)
        return RTAA_ESTATE;
    int rc = r->touch_count ? rtaa_receiver_touch_cancel(r, us) : RTAA_OK;
    for (unsigned index = 0; !rc && index < r->c.input_keycode_count; ++index)
        if (r->pressed_keys & (UINT32_C(1) << index))
            rc = rtaa_receiver_key(r, r->c.input_keycodes[index], false, us);
    return rc;
}
int rtaa_receiver_key_repeat(rtaa_receiver *r, uint32_t key, uint64_t us)
{
    return button_event(r, key, BUTTON_REPEAT, us);
}
int rtaa_receiver_key_long_press(rtaa_receiver *r, uint32_t key, uint64_t us)
{
    return button_event(r, key, BUTTON_LONG_PRESS, us);
}
int rtaa_receiver_rotary(rtaa_receiver *r, int32_t delta, uint64_t us)
{
    if (!ready(r, RTAA_INPUT) || !r->channels[RTAA_INPUT].bound)
        return RTAA_ESTATE;
    if (!(r->bound_keys & key_mask(r, 65536)))
        return RTAA_ENOTSUP;
    if (!delta)
        return RTAA_EINVAL;
    aap_InputEvent v = aap_InputEvent_init_zero;
    v.timestamp = us;
    v.has_relative = true;
    v.relative.events_count = 1;
    v.relative.events[0] = (aap_RelativeInput){ 65536, delta };
    int rc =
        send_pb(r, r->c.channels[RTAA_INPUT].id, 0x8001, aap_InputEvent_fields, &v, true, false);
    return rc ? fail(r, rc) : RTAA_OK;
}
static int sensor_event(rtaa_receiver *r, uint32_t mask, const aap_SensorEvent *event)
{
    if (!ready(r, RTAA_SENSOR) || !(r->sensor_subscriptions & mask))
        return RTAA_ESTATE;
    int rc = send_pb(r, r->c.channels[RTAA_SENSOR].id, 0x8003, aap_SensorEvent_fields, event, true,
                     false);
    return rc ? fail(r, rc) : RTAA_OK;
}
int rtaa_receiver_night(rtaa_receiver *r, bool night)
{
    aap_SensorEvent v = aap_SensorEvent_init_zero;
    v.night_count = 1;
    v.night[0].night = night;
    return sensor_event(r, RTAA_SENSOR_NIGHT, &v);
}
int rtaa_receiver_driving(rtaa_receiver *r, uint32_t restrictions)
{
    aap_SensorEvent v = aap_SensorEvent_init_zero;
    v.driving_count = 1;
    v.driving[0].status = restrictions;
    return sensor_event(r, RTAA_SENSOR_DRIVING, &v);
}
int rtaa_receiver_location(rtaa_receiver *r, const rtaa_location_fix *fix)
{
    if (!fix || fix->latitude_e7 < -900000000 || fix->latitude_e7 > 900000000 ||
        fix->longitude_e7 < -1800000000 || fix->longitude_e7 > 1800000000 ||
        (fix->has_speed && fix->speed_mm_s < 0) ||
        (fix->has_bearing &&
         (fix->bearing_microdegrees < 0 || fix->bearing_microdegrees >= 360000000)))
        return RTAA_EINVAL;
    aap_SensorEvent v = aap_SensorEvent_init_zero;
    v.location_count = 1;
    v.location[0] = (aap_Location){ .latitude = fix->latitude_e7,
                                    .longitude = fix->longitude_e7,
                                    .has_accuracy = fix->has_accuracy,
                                    .accuracy = fix->accuracy_mm,
                                    .has_altitude = fix->has_altitude,
                                    .altitude = fix->altitude_cm,
                                    .has_speed = fix->has_speed,
                                    .speed = fix->speed_mm_s,
                                    .has_bearing = fix->has_bearing,
                                    .bearing = fix->bearing_microdegrees };
    return sensor_event(r, RTAA_SENSOR_LOCATION, &v);
}
int rtaa_receiver_speed(rtaa_receiver *r, int32_t speed_mm_s)
{
    aap_SensorEvent v = aap_SensorEvent_init_zero;
    v.speed_count = 1;
    v.speed[0].speed = speed_mm_s;
    return sensor_event(r, RTAA_SENSOR_SPEED, &v);
}
int rtaa_receiver_microphone(rtaa_receiver *r, const uint8_t *pcm, size_t n, uint64_t us)
{
    if (!ready(r, RTAA_MIC) || !r->mic_open)
        return RTAA_ESTATE;
    channel *c = &r->channels[RTAA_MIC];
    if (!pcm || !n || n % 2 || n > 65518)
        return RTAA_EINVAL;
    if (c->outstanding >= c->window)
        return RTAA_AGAIN;
    uint8_t buffer[8];
    for (unsigned i = 0; i < 8; ++i)
        buffer[i] = (uint8_t)(us >> (56 - 8 * i));
    int rc = send_parts(r, c->assembly.channel, 0, buffer, sizeof(buffer), pcm, n, true, false);
    if (rc)
        return fail(r, rc);
    ++c->outstanding;
    r->stats.microphone_bytes += n;
    return RTAA_OK;
}
int rtaa_receiver_shutdown(rtaa_receiver *r)
{
    if (!r || r->state != RTAA_CONNECTED)
        return RTAA_ESTATE;
    aap_Shutdown v = { 1 };
    int rc = send_pb(r, 0, 15, aap_Shutdown_fields, &v, true, true);
    if (rc)
        return fail(r, rc);
    transition(r, RTAA_CLOSING, 0);
    return RTAA_OK;
}
rtaa_state rtaa_receiver_state(const rtaa_receiver *r)
{
    return r ? r->state : RTAA_FAILED;
}
uint16_t rtaa_receiver_protocol_minor(const rtaa_receiver *r)
{
    return r ? r->protocol_minor : 0;
}
int rtaa_receiver_call_available(rtaa_receiver *r, bool available)
{
    if (!r || r->state != RTAA_CONNECTED)
        return RTAA_ESTATE;
    aap_CallAvailability v = { true, available };
    int rc = send_pb(r, 0, 24, aap_CallAvailability_fields, &v, true, true);
    return rc ? fail(r, rc) : RTAA_OK;
}
int rtaa_receiver_close_channel(rtaa_receiver *r, rtaa_role role)
{
    if ((unsigned)role >= RTAA_ROLE_COUNT)
        return RTAA_EINVAL;
    if (!ready(r, role))
        return RTAA_ESTATE;
    int rc = send_body(r, r->c.channels[role].id, 9, NULL, 0, true, true);
    if (rc)
        return fail(r, rc);
    retire_channel(r, role);
    return RTAA_OK;
}
int rtaa_receiver_navigation(rtaa_receiver *r, bool enabled)
{
    if (!ready(r, RTAA_NAVIGATION))
        return RTAA_ESTATE;
    if (r->navigation_enabled == enabled)
        return RTAA_OK;
    aap_Empty v = aap_Empty_init_zero;
    int rc = send_pb(r, r->c.channels[RTAA_NAVIGATION].id, enabled ? 0x8001 : 0x8002,
                     aap_Empty_fields, &v, true, false);
    if (rc)
        return fail(r, rc);
    r->navigation_enabled = enabled;
    return RTAA_OK;
}
int rtaa_receiver_phone_input(rtaa_receiver *r, uint32_t action, const char *caller_id,
                              const char *display_name)
{
    if (!ready(r, RTAA_PHONE))
        return RTAA_ESTATE;
    if (action > 7)
        return RTAA_EINVAL;
    aap_PhoneInput v = aap_PhoneInput_init_zero;
    if ((caller_id && strlen(caller_id) >= sizeof(v.caller_id)) ||
        (display_name && strlen(display_name) >= sizeof(v.display_name)))
        return RTAA_EBOUNDS;
    v.input_type.action = action;
    if ((v.has_caller_id = caller_id != NULL))
        copy_string(v.caller_id, caller_id);
    if ((v.has_display_name = display_name != NULL))
        copy_string(v.display_name, display_name);
    int rc =
        send_pb(r, r->c.channels[RTAA_PHONE].id, 0x8002, aap_PhoneInput_fields, &v, true, false);
    return rc ? fail(r, rc) : RTAA_OK;
}
int rtaa_receiver_error(const rtaa_receiver *r)
{
    return r ? r->error : RTAA_EINVAL;
}
void rtaa_receiver_statistics(const rtaa_receiver *r, rtaa_statistics *out)
{
    if (r && out)
        *out = r->stats;
}
