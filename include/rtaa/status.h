/* SPDX-License-Identifier: GPL-3.0-only */
/**
 * @file status.h
 * @brief Phone and navigation events delivered to receiver callbacks.
 *
 * Each event describes one message, not a merged snapshot. The receiver owns
 * the event and all nested strings until the callback returns. Deep-copy any
 * data needed later. Text is limited to 127 bytes excluding the terminator;
 * NULL means absent, while an empty string is present. Check the corresponding
 * `has_` flag before reading an optional value and use each array's count.
 */
#ifndef RTAA_STATUS_H
#define RTAA_STATUS_H
#include "rtaa/core.h"
/** Maximum calls per phone update. */
#define RTAA_PHONE_CALLS 4
/** Maximum steps per navigation notification. */
#define RTAA_NAV_STEPS 4
/** Maximum lanes per step. */
#define RTAA_NAV_LANES 6
/** Maximum directions per lane. */
#define RTAA_NAV_DIRECTIONS 3
/** Maximum road names per step. */
#define RTAA_NAV_ROADS 3
/** Maximum destinations per notification or position update. */
#define RTAA_NAV_DESTINATIONS 2
/** One call with required protocol state (0..6), duration in seconds and optional identity. */
typedef struct
{
    uint32_t state, duration_seconds;
    const char *number, *display_name, *contact_id;
} rtaa_phone_call;
/** Reported calls and optional raw signal strength, without conversion to bars. */
typedef struct
{
    size_t calls_count;
    rtaa_phone_call calls[RTAA_PHONE_CALLS];
    bool has_signal_strength;
    uint32_t signal_strength;
} rtaa_phone_status;
/** Guidance state update. An omitted state is distinct from unavailable. */
typedef struct
{
    bool has_state;
    uint32_t state; /**< 0 unavailable, 1 active, 2 inactive, 3 rerouting. */
} rtaa_navigation_state;
/** Maneuver with independently optional protocol type, exit number and turn angle. */
typedef struct
{
    bool has_type, has_exit_number, has_turn_angle;
    uint32_t type;
    int32_t exit_number, turn_angle;
} rtaa_nav_maneuver;
/** Lane direction with optional arrow shape and route recommendation. */
typedef struct
{
    bool has_shape, has_recommended;
    uint32_t shape;
    bool recommended;
} rtaa_nav_direction;
/** Directions available from a single lane at a navigation step. */
typedef struct
{
    size_t directions_count;
    rtaa_nav_direction directions[RTAA_NAV_DIRECTIONS];
} rtaa_nav_lane;
/** One route step with optional maneuver, instruction, lane guidance and road names. */
typedef struct
{
    bool has_maneuver, has_instruction, has_road_info;
    rtaa_nav_maneuver maneuver;
    const char *instruction;
    size_t lanes_count, road_names_count;
    rtaa_nav_lane lanes[RTAA_NAV_LANES];
    const char *road_names[RTAA_NAV_ROADS];
} rtaa_nav_step;
/** Destination address and optional charging station details, including maximum power in kW. */
typedef struct
{
    const char *address;
    bool has_charging_station, has_connector_count, has_available_count, has_max_power_kw;
    int32_t connector_count, available_count, max_power_kw;
} rtaa_nav_destination;
/** Upcoming route steps and destinations supplied together by the peer. */
typedef struct
{
    size_t steps_count, destinations_count;
    rtaa_nav_step steps[RTAA_NAV_STEPS];
    rtaa_nav_destination destinations[RTAA_NAV_DESTINATIONS];
} rtaa_navigation_notification;
/** Numeric distance and optional peer-formatted text for display. */
typedef struct
{
    bool has_value, has_unit;
    int32_t value;
    uint32_t unit; /**< Protocol code: 0 unknown, 1 m, 2 km, 3 km.1, 4 mi, 5 mi.1, 6 ft, 7 yd. */
    const char *display_text;
} rtaa_nav_distance;
/** Distance to one destination, arrival time text and remaining travel time in seconds. */
typedef struct
{
    bool has_distance, has_time_to_arrival;
    rtaa_nav_distance distance;
    const char *estimated_time_of_arrival;
    int64_t time_to_arrival_seconds;
} rtaa_nav_destination_distance;
/**
 * @brief Progress to the next step and each destination.
 * `has_step_distance` marks the enclosing message; distance and time to the
 * step (seconds) have separate presence flags. A current road may lack text.
 */
typedef struct
{
    bool has_step_distance, has_distance, has_time_to_step, has_current_road;
    rtaa_nav_distance distance;
    int64_t time_to_step_seconds;
    size_t destinations_count;
    rtaa_nav_destination_distance destinations[RTAA_NAV_DESTINATIONS];
    const char *current_road;
} rtaa_navigation_position;
/** Legacy 0x8004 turn update with optional road, maneuver, direction and distance in meters. Icon bytes are skipped. */
typedef struct
{
    const char *road_name;
    bool has_maneuver_type, has_turn_direction, has_distance_meters, has_distance_unit;
    uint32_t maneuver_type, turn_direction;
    int32_t distance_meters, distance_unit;
} rtaa_navigation_turn;
#endif
