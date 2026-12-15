/* SPDX-License-Identifier: GPL-3.0-only */
/** @file core.h
 * @brief Android Auto framing, transport, touch mapping and USB accessory negotiation.
 *
 * Callers own all objects and buffers and must serialize calls on each object.
 * Callbacks must not reenter the same object. Callback buffers are borrowed
 * only for the duration of the call. All sizes and capacities are in bytes.
 */
#ifndef RTAA_CORE_H
#define RTAA_CORE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C"
{
#endif

/** @brief Operation results. Transfer callbacks instead return byte counts or negative errors. */
typedef enum
{
    RTAA_OK = 0,
    RTAA_AGAIN = 1,
    RTAA_EINVAL = -1,
    RTAA_EBOUNDS = -2,
    RTAA_EPROTO = -3,
    RTAA_ESTATE = -4,
    RTAA_EIO = -5,
    RTAA_ETIMEOUT = -6,
    RTAA_ECANCEL = -7,
    RTAA_ESECURITY = -8,
    RTAA_ENOTSUP = -9
} rtaa_result;

/** @brief Wire flags combined in rtaa_frame::flags. */
enum
{
    RTAA_FIRST = 1,
    RTAA_LAST = 2,
    RTAA_CONTROL = 4,
    RTAA_ENCRYPTED = 8
};
/** Maximum wire payload in bytes, excluding the header. */
#define RTAA_FRAME_MAX 18432u
/** Maximum plaintext bytes per TLS write. */
#define RTAA_PLAIN_MAX 16384u
/** Channel table capacity. */
#define RTAA_CHANNEL_MAX 16u

/** @brief Borrowed view of one frame, without its wire header. */
typedef struct
{
    uint8_t channel, flags; /**< Channel ID and wire flags. */
    uint32_t total;         /**< Message length in plaintext bytes, present only on the first non-final frame. */
    const uint8_t *data;    /**< Borrowed payload. */
    size_t size;            /**< Payload length in bytes. */
} rtaa_frame;
/** @brief Handle a complete wire frame synchronously.
     * @param ctx Caller context passed to rtaa_parser_feed().
     * @param frame Parser-owned view and payload, valid only during this call.
     * @return RTAA_OK to continue. Any other result stops parsing until reset.
     */
typedef int (*rtaa_frame_fn)(void *ctx, const rtaa_frame *frame);
/** @brief Caller-owned stream parser. Initialize with rtaa_parser_reset(). */
typedef struct
{
    uint8_t bytes[RTAA_FRAME_MAX + 8];
    size_t used, needed;
    bool failed;
} rtaa_parser;
/** @brief Discard any partial frame and clear parser failure.
     * @param[out] parser Caller storage to initialize or reset; NULL is ignored.
     */
void rtaa_parser_reset(rtaa_parser *parser);
/** @brief Consume a stream chunk and deliver complete frames in order.
     * @param[in,out] parser Initialized parser holding any partial frame.
     * @param data Borrowed wire bytes; may be NULL for zero size.
     * @param size Number of input bytes.
     * @param callback Required synchronous frame handler.
     * @param ctx Borrowed context passed unchanged to the handler.
     * @return RTAA_OK even for partial input, RTAA_EINVAL for invalid arguments,
     * RTAA_ESTATE for invalid or failed state, RTAA_EPROTO for a malformed
     * header, or the handler's nonzero result. Reset after header or handler failure.
     */
int rtaa_parser_feed(rtaa_parser *parser, const uint8_t *data, size_t size, rtaa_frame_fn callback, void *ctx);
/** @brief Serialize a header and copy its payload without encryption.
     * @param frame Borrowed frame with nonempty payload. A first non-final
     * frame requires a total of at least two bytes.
     * @param[out] out Caller buffer separate from the payload.
     * @param capacity Available output bytes.
     * @param[out] written Bytes produced on success, including the 4- or 8-byte header.
     * @return RTAA_OK, RTAA_EINVAL for invalid arguments or frame fields,
     * or RTAA_EBOUNDS for an oversized payload or insufficient space.
     */
int rtaa_frame_encode(const rtaa_frame *frame, uint8_t *out, size_t capacity, size_t *written);

/** @brief Caller-owned per-channel message buffer and assembly state.
     * Set channel, data and capacity before resetting. Keep data writable
     * throughout assembly. On completion, the first used bytes hold the message.
     */
typedef struct
{
    uint8_t channel, attributes;
    uint8_t *data;
    size_t capacity, used, total;
    bool active;
} rtaa_assembly;
/** @brief Append a plaintext fragment to a message.
     * @param[in,out] assembly Initialized channel state. Reset after a failed append.
     * @param frame Borrowed fragment. Decrypt each frame separately and retain its flags.
     * @param[out] complete On success, true only when the final fragment completes the message.
     * @return RTAA_OK, RTAA_EINVAL for missing arguments or empty payload,
     * RTAA_EBOUNDS for invalid lengths or insufficient capacity, or RTAA_EPROTO
     * for inconsistent channel, flags, fragment order or final length.
     */
int rtaa_assembly_push(rtaa_assembly *assembly, const rtaa_frame *frame, bool *complete);
/** @brief Clear message progress without freeing or wiping the buffer.
     * @param[in,out] assembly Caller state to reset; NULL is ignored.
     */
void rtaa_assembly_reset(rtaa_assembly *assembly);

/** @brief Caller-provided stream operations. Keep the context alive through close.
     * Reads and writes must respect cancellation and the supplied time limit.
     */
typedef struct
{
    void *ctx; /**< Borrowed port context. */
    /** @brief Read from the stream.
         * @param ctx Port context.
         * @param[out] data Borrowed destination.
         * @param capacity Maximum bytes to read.
         * @param timeout_ms Maximum wait in milliseconds.
         * @return Bytes read, zero for no progress, or a negative error.
         */
    int (*read)(void *ctx, uint8_t *data, size_t capacity, uint32_t timeout_ms);
    /** @brief Write to the stream.
         * @param ctx Port context.
         * @param data Borrowed source.
         * @param size Maximum bytes to write.
         * @param timeout_ms Maximum wait in milliseconds.
         * @return Bytes written, zero for no progress, or a negative error.
         */
    int (*write)(void *ctx, const uint8_t *data, size_t size, uint32_t timeout_ms);
    /** @brief Read the port clock.
         * @param ctx Port context.
         * @return Monotonic time in milliseconds.
         */
    uint64_t (*now_ms)(void *ctx);
    /** @brief Interrupt pending I/O.
         * @param ctx Port context.
         */
    void (*cancel)(void *ctx);
    /** @brief Close the stream and release port resources.
         * @param ctx Port context.
         */
    void (*close)(void *ctx);
} rtaa_transport;
/** @brief Write an entire buffer under one deadline. Errors may follow partial writes.
     * @param transport Borrowed port with write and now_ms callbacks.
     * @param data Borrowed source; may be NULL for zero size.
     * @param size Bytes to send.
     * @param timeout_ms Nonzero total time budget in milliseconds.
     * @return RTAA_OK, RTAA_EINVAL for invalid arguments, RTAA_ETIMEOUT for
     * elapsed budget or zero progress, RTAA_EIO for an excessive byte count,
     * or the negative write error.
     */
int rtaa_write_all(const rtaa_transport *transport, const uint8_t *data, size_t size, uint32_t timeout_ms);

/** @brief Frame and display viewport in pixels. Each margin is the combined
     * width or height of two equal borders inside the video frame.
     */
typedef struct
{
    uint16_t frame_width, frame_height;
    uint16_t margin_width, margin_height;
    uint16_t viewport_x, viewport_y, viewport_width, viewport_height;
} rtaa_geometry;
/** @brief Check dimensions, margins and viewport coordinate range.
     * @param geometry Borrowed layout.
     * @return RTAA_OK or RTAA_EINVAL for NULL, zero dimensions, odd or
     * excessive margins, or viewport pixels outside the 16-bit coordinate range.
     */
int rtaa_geometry_validate(const rtaa_geometry *geometry);
/** @brief Scale a display touch into the active frame, excluding the LVGL strip.
     * @param geometry Borrowed layout.
     * @param x Display column in pixels.
     * @param y Display row in pixels.
     * @param[out] frame_x Frame column in pixels on success.
     * @param[out] frame_y Frame row in pixels on success.
     * @return RTAA_OK, RTAA_EINVAL for invalid layout or outputs, or
     * RTAA_EBOUNDS for touches outside the viewport.
     */
int rtaa_touch_map(const rtaa_geometry *geometry, uint16_t x, uint16_t y, uint16_t *frame_x, uint16_t *frame_y);

/** @brief Android Open Accessory (AOA) negotiation states. */
typedef enum
{
    RTAA_AOA_IDLE,
    RTAA_AOA_REENUMERATING,
    RTAA_AOA_READY,
    RTAA_AOA_FAILED,
    RTAA_AOA_DETACHED
} rtaa_aoa_state;
/** @brief USB control operations copied into the AOA state. */
typedef struct
{
    void *ctx; /**< Borrowed port context. */
    /** @brief Perform one synchronous USB control transfer.
         * @param ctx Port context.
         * @param type USB request type and direction.
         * @param request USB request code.
         * @param value Setup packet wValue.
         * @param index Setup packet wIndex.
         * @param[in,out] data Borrowed source for OUT or destination for IN; NULL for no data.
         * @param length Transfer length in bytes.
         * @param timeout_ms Maximum wait in milliseconds.
         * @return Bytes transferred or a negative error.
         */
    int (*control)(void *ctx, uint8_t type, uint8_t request, uint16_t value, uint16_t index,
                   uint8_t *data, uint16_t length, uint32_t timeout_ms);
    /** @brief Optionally cancel USB operations on detach.
         * @param ctx Port context.
         */
    void (*cancel)(void *ctx);
} rtaa_usb_control;
/** @brief Caller-owned AOA state. Zero-initialize before first use. */
typedef struct
{
    rtaa_aoa_state state;
    rtaa_usb_control usb;
    uint64_t deadline; /**< Absolute re-enumeration deadline in monotonic milliseconds. */
    uint16_t protocol;
    uint8_t interface_number, endpoint_in, endpoint_out;
} rtaa_aoa;
/** @brief Request accessory mode using a 1000 ms timeout per control transfer.
     * @param[in,out] aoa Idle or detached state.
     * @param usb Operations copied by value. Keep the context valid through detach,
     * including after a transfer failure.
     * @param strings Borrowed manufacturer, model, description, version, URI and serial,
     * in order. Each must contain 1 to 255 bytes followed by a NUL.
     * @param now_ms Monotonic time in milliseconds, starting the 10000 ms re-enumeration window.
     * @return RTAA_OK when waiting for re-enumeration, RTAA_EINVAL for missing
     * inputs, RTAA_ESTATE for wrong state, RTAA_EBOUNDS for string lengths,
     * RTAA_EPROTO for invalid version response length, RTAA_ENOTSUP for an
     * unsupported version, RTAA_EIO for other transfer length mismatches,
     * or a negative control error.
     */
int rtaa_aoa_begin(rtaa_aoa *aoa, const rtaa_usb_control *usb, const char * const strings[6], uint64_t now_ms);
/** @brief Check for a supported accessory ID pair, excluding audio-only devices.
     * @param vid USB vendor ID.
     * @param pid USB product ID.
     * @return True for a recognized accessory pair, not proof of device identity.
     */
bool rtaa_aoa_accessory(uint16_t vid, uint16_t pid);
/** @brief Record the accessory interface and bulk endpoints.
     * The port must match a re-enumerated device to the same physical USB route.
     * @param[in,out] aoa Idle, detached or re-enumerating state.
     * @param vid USB vendor ID.
     * @param pid USB product ID.
     * @param configuration_descriptor Borrowed USB configuration including subordinate descriptors.
     * @param size Available descriptor bytes.
     * @param now_ms Monotonic milliseconds on the clock used by rtaa_aoa_begin().
     * @return RTAA_OK when ready, RTAA_EINVAL for NULL inputs, RTAA_ESTATE for
     * wrong state, RTAA_ETIMEOUT for expired re-enumeration, RTAA_ENOTSUP for
     * unsupported IDs, or RTAA_EPROTO for malformed or unsuitable descriptors.
     */
int rtaa_aoa_bind(rtaa_aoa *aoa, uint16_t vid, uint16_t pid,
                  const uint8_t *configuration_descriptor, size_t size, uint64_t now_ms);
/** @brief Check the re-enumeration deadline without blocking.
     * @param[in,out] aoa Caller state, marked failed on timeout.
     * @param now_ms Monotonic milliseconds on the clock used by rtaa_aoa_begin().
     * @return RTAA_EINVAL for NULL, RTAA_AGAIN while waiting, RTAA_ETIMEOUT
     * on expiry, or RTAA_OK when not waiting (not necessarily ready).
     */
int rtaa_aoa_poll(rtaa_aoa *aoa, uint64_t now_ms);
/** @brief Invoke cancel if provided, forget the port and endpoints, and mark detached.
     * @param[in,out] aoa Caller state to detach; NULL is ignored.
     */
void rtaa_aoa_detach(rtaa_aoa *aoa);

#ifdef __cplusplus
}
#endif
#endif
