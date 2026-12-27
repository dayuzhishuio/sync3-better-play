#include "fbp_ford.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

typedef struct ford_snapshot {
    uint8_t valid;
    uint8_t maneuver_type;
    uint8_t driving_side;
    uint8_t has_exit_angle;
    uint8_t distance_display_units;
    int16_t exit_angle_deg;
    uint32_t distance_m;
    uint32_t remaining_distance_m;
    uint64_t remaining_time_s;
    uint32_t flags;
    char road[FBP1_MAX_TEXT_SIZE + 1u];
    char distance_display[FBP1_MAX_TEXT_SIZE + 1u];
} ford_snapshot;

typedef struct distance_key {
    uint8_t valid;
    fbp_ford_turn turn;
    uint32_t distance_m;
    fbp_ford_units units;
} distance_key;

typedef struct trip_key {
    uint8_t valid;
    uint32_t seconds;
    uint32_t meters;
    uint32_t minute_bucket;
    uint32_t ten_meter_bucket;
} trip_key;

struct fbp_ford_output {
    fbp_ford_frame_sink sink;
    void *user_data;
    uint8_t active;
    uint8_t active_snapshot_ready;
    uint8_t have_road;
    uint8_t have_distance;
    uint8_t active_tick_count;
    uint64_t last_road_at_us;
    int32_t previous_direction;
    char last_road[FBP1_MAX_TEXT_SIZE + 1u];
    distance_key distance;
    trip_key trip;
    ford_snapshot snapshot;
};

static void write_u16_le(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static void write_u32_le(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static void zero_message(uint8_t message[FBP_FORD_MESSAGE_SIZE])
{
    memset(message, 0, FBP_FORD_MESSAGE_SIZE);
}

static size_t utf8_copy_prefix(
    char *destination,
    size_t destination_size,
    const char *source
)
{
    size_t limit = destination_size - 1u;
    size_t size = strlen(source);
    size_t i;

    if (size > limit) {
        size = limit;
    }
    while (size != 0 && size < strlen(source) &&
           ((uint8_t)source[size] & 0xC0u) == 0x80u) {
        size--;
    }
    for (i = 0; i < size; i++) {
        destination[i] = source[i];
    }
    destination[size] = '\0';
    return size;
}

static int32_t modulo_360(int32_t value)
{
    int32_t remainder = value % 360;
    if (remainder < 0) {
        remainder += 360;
    }
    return remainder;
}

static int16_t roundabout_angle(
    uint8_t maneuver_type,
    int has_exit,
    int16_t exit_angle,
    int right_hand_traffic
)
{
    int32_t angle;

    if (!has_exit) {
        int32_t fallback = ((int32_t)maneuver_type - 27) * 90;
        if (fallback > 270) {
            fallback = 270;
        }
        return (int16_t)fallback;
    }
    angle = right_hand_traffic
                ? 180 - (int32_t)exit_angle
                : 180 + (int32_t)exit_angle;
    angle = modulo_360(angle);
    return (int16_t)(angle == 0 ? 360 : angle);
}

fbp_ford_turn fbp_ford_map_maneuver(
    uint8_t maneuver_type,
    uint8_t driving_side,
    int has_exit_angle,
    int16_t exit_angle
)
{
    fbp_ford_turn turn;
    int right_hand_traffic = driving_side != FBP1_DRIVE_LHT;
    uint8_t dynamic_side = (uint8_t)(right_hand_traffic ? 1 : 2);

    memset(&turn, 0, sizeof(turn));
    switch (maneuver_type) {
    case 1:
    case 20:
        turn.event = 4;
        turn.side = 1;
        break;
    case 2:
    case 21:
        turn.event = 4;
        turn.side = 2;
        break;
    case 47:
        turn.event = 5;
        turn.side = 1;
        break;
    case 48:
        turn.event = 5;
        turn.side = 2;
        break;
    case 49:
        turn.event = 3;
        turn.side = 1;
        break;
    case 50:
        turn.event = 3;
        turn.side = 2;
        break;
    case 4:
    case 18:
    case 26:
        turn.event = 6;
        turn.side = dynamic_side;
        break;
    case 0:
    case 3:
    case 5:
        /*
         * Ford's own NavigationNextTurnEvent mapping represents STRAIGHT as
         * ManeuverElement 0. Element 17 resolves to destination_ahead.ddb
         * and renders as a checkered flag on the CD4 IPC.
         */
        turn.event = 21;
        turn.side = 3;
        break;
    case 19:
        turn.event = 13;
        turn.side = (uint8_t)(right_hand_traffic ? 2 : 1);
        turn.has_angle = 1;
        turn.angle = has_exit_angle
                         ? roundabout_angle(maneuver_type, has_exit_angle,
                                            exit_angle, right_hand_traffic)
                         : 360;
        break;
    case 13:
        turn.event = 3;
        turn.side = 1;
        break;
    case 14:
        turn.event = 3;
        turn.side = 2;
        break;
    case 52:
        turn.event = 9;
        turn.side = 1;
        break;
    case 51:
    case 53:
        turn.event = 9;
        turn.side = 2;
        break;
    case 22:
        turn.event = 8;
        turn.side = 1;
        break;
    case 23:
        turn.event = 8;
        turn.side = 2;
        break;
    case 8:
        turn.event = 8;
        turn.side = (uint8_t)(right_hand_traffic ? 2 : 1);
        break;
    case 9:
        turn.event = 7;
        turn.side = (uint8_t)(right_hand_traffic ? 2 : 1);
        break;
    case 6:
        turn.event = 11;
        turn.side = (uint8_t)(right_hand_traffic ? 2 : 1);
        break;
    case 7:
        turn.event = 12;
        turn.side = (uint8_t)(right_hand_traffic ? 2 : 1);
        break;
    case 10:
    case 12:
    case 27:
        turn.event = 19;
        turn.side = 3;
        break;
    case 24:
        turn.event = 19;
        turn.side = 1;
        break;
    case 25:
        turn.event = 19;
        turn.side = 2;
        break;
    default:
        if (maneuver_type >= 28 && maneuver_type <= 46) {
            turn.event = 13;
            turn.side = (uint8_t)(right_hand_traffic ? 2 : 1);
            turn.has_angle = 1;
            turn.angle = roundabout_angle(maneuver_type, has_exit_angle,
                                          exit_angle, right_hand_traffic);
        }
        break;
    }
    return turn;
}

static int32_t parse_thousandths(const char *display)
{
    const char *p = display;
    int32_t whole = 0;
    int32_t fraction = 0;
    int fraction_digits = 0;
    int round_up = 0;
    int sign = 1;

    if (p == NULL) {
        return 0;
    }
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    if (*p == '+' || *p == '-') {
        if (*p == '-') {
            sign = -1;
        }
        p++;
    }
    while (*p >= '0' && *p <= '9') {
        if (whole <= (2147483 - 9) / 10) {
            whole = whole * 10 + (int32_t)(*p - '0');
        }
        p++;
    }
    if (*p == '.' || *p == ',') {
        p++;
        while (*p >= '0' && *p <= '9') {
            if (fraction_digits < 3) {
                fraction = fraction * 10 + (int32_t)(*p - '0');
                fraction_digits++;
            } else if (fraction_digits == 3) {
                round_up = *p >= '5';
                fraction_digits++;
            }
            p++;
        }
    }
    while (fraction_digits < 3) {
        fraction *= 10;
        fraction_digits++;
    }
    return sign * (whole * 1000 + fraction + (round_up ? 1 : 0));
}

fbp_ford_units fbp_ford_parse_units(
    const char *display,
    uint8_t iap_units
)
{
    static const uint8_t mapping[] = {2, 4, 1, 7, 6};
    uint8_t aa = iap_units < sizeof(mapping)
                     ? mapping[iap_units]
                     : 1;
    int32_t e3 = parse_thousandths(display);
    int32_t display_value;
    fbp_ford_units units;

    units.imperial = (uint8_t)(aa > 3);
    if (aa == 6 || aa == 7) {
        units.code = 7;
        display_value = e3 / 5000;
        if (aa == 7) {
            display_value *= 3;
        }
    } else if (aa == 4 || aa == 5) {
        units.code = 3;
        display_value = e3 / 100;
    } else if (aa == 2 || aa == 3) {
        units.code = 1;
        display_value = e3 / 100;
    } else {
        units.code = 5;
        display_value = e3 / 5000;
    }
    units.display = (uint16_t)display_value;
    return units;
}

void fbp_ford_build_symbol(
    const fbp_ford_turn *turn,
    int32_t previous_direction,
    uint8_t symbol[32],
    int32_t *next_direction
)
{
    int32_t direction = previous_direction;
    uint32_t id = 0;
    uint8_t byte13 = 0;
    int set_byte13 = 0;

    memset(symbol, 0, 32);
    write_u32_le(symbol + 28, (uint32_t)previous_direction);
    symbol[12] = 1;
    switch (turn->event) {
    case 3:
        if (turn->side == 1) {
            id = 7;
            byte13 = 32;
        } else if (turn->side == 2) {
            id = 1;
            byte13 = 0xF0;
        }
        set_byte13 = 1;
        break;
    case 4:
        if (turn->side == 1) {
            id = 6;
            byte13 = 64;
        } else if (turn->side == 2) {
            id = 2;
            byte13 = 0xC0;
        }
        set_byte13 = 1;
        break;
    case 5:
        if (turn->side == 1) {
            id = 5;
            byte13 = 96;
        } else if (turn->side == 2) {
            id = 3;
            byte13 = 0xA0;
        }
        set_byte13 = 1;
        break;
    case 6:
        id = 4;
        byte13 = 0xFF;
        set_byte13 = 1;
        if (turn->side == 1) {
            direction = 0;
        } else if (turn->side == 2) {
            direction = 1;
        }
        break;
    case 7:
    case 8:
        symbol[12] = 2;
        symbol[21] = 10;
        if (turn->side == 1) {
            id = 12;
            symbol[20] = 32;
        } else if (turn->side == 2) {
            id = 13;
            symbol[20] = 0xE0;
        }
        break;
    case 9:
        symbol[12] = 2;
        symbol[21] = 9;
        if (turn->side == 1) {
            id = 26;
            symbol[20] = 64;
        } else if (turn->side == 2) {
            id = 27;
            symbol[20] = 0xC0;
        }
        break;
    case 11:
        id = 20;
        if (turn->side == 1) {
            direction = 1;
        } else if (turn->side == 2) {
            direction = 0;
        }
        break;
    case 12:
        id = 20;
        if (turn->side == 1) {
            direction = 1;
            byte13 = 0xE0;
            set_byte13 = 1;
        } else if (turn->side == 2) {
            direction = 0;
            byte13 = 32;
            set_byte13 = 1;
        }
        break;
    case 13: {
        int32_t k;
        if (turn->side == 1) {
            direction = 1;
        } else if (turn->side == 2) {
            direction = 0;
        }
        if (turn->has_angle && turn->angle >= 0) {
            id = 20;
            k = ((int32_t)turn->angle + 22) / 45;
            if (k >= 6) {
                k = 6;
            }
            if (direction == 1) {
                k = 6 - k;
            }
            byte13 = (uint8_t)(32 * (k + 5));
            set_byte13 = 1;
        }
        break;
    }
    case 19:
        if (turn->side == 1) {
            id = 17;
            byte13 = 64;
        } else if (turn->side == 2) {
            id = 18;
            byte13 = 0xC0;
        } else {
            id = 19;
            byte13 = 0;
        }
        set_byte13 = 1;
        break;
    case 20:
        id = 17;
        break;
    case 21:
        /* Plain straight-ahead. */
        id = 0;
        break;
    default:
        break;
    }
    write_u32_le(symbol + 16, id);
    if (set_byte13) {
        symbol[13] = byte13;
    }
    write_u32_le(symbol + 28, (uint32_t)direction);
    if (next_direction != NULL) {
        *next_direction = direction;
    }
}

void fbp_ford_encode_active(
    uint8_t message[FBP_FORD_MESSAGE_SIZE],
    int active
)
{
    zero_message(message);
    write_u32_le(message, FBP_FORD_SUB_ACTIVE);
    message[8] = (uint8_t)(active ? 1 : 0);
}

void fbp_ford_encode_road(
    uint8_t message[FBP_FORD_MESSAGE_SIZE],
    const char *road
)
{
    char fitted[FBP1_MAX_TEXT_SIZE + 1u];
    size_t size;

    zero_message(message);
    write_u32_le(message, FBP_FORD_SUB_ROAD);
    if (road != NULL) {
        size = utf8_copy_prefix(fitted, sizeof(fitted), road);
        memcpy(message + 8, fitted, size);
    }
}

void fbp_ford_encode_distance(
    uint8_t message[FBP_FORD_MESSAGE_SIZE],
    uint32_t distance_m,
    const uint8_t symbol[32],
    fbp_ford_units units
)
{
    zero_message(message);
    write_u32_le(message, FBP_FORD_SUB_DISTANCE);
    write_u32_le(message + 8, distance_m);
    write_u32_le(message + 12, 0);
    memcpy(message + 16, symbol + 8, 24);
    message[40] = units.imperial;
    message[41] = units.code;
    write_u16_le(message + 42, units.display);
}

void fbp_ford_encode_trip(
    uint8_t message[FBP_FORD_MESSAGE_SIZE],
    uint32_t remaining_time_s,
    uint32_t remaining_distance_m
)
{
    zero_message(message);
    write_u32_le(message, FBP_FORD_SUB_TRIP);
    write_u32_le(message + 8, remaining_time_s);
    write_u32_le(message + 16, remaining_distance_m);
}

static void copy_view_to_buffer(
    char *destination,
    size_t capacity,
    const fbp1_text_view *view
)
{
    size_t size = view->size;
    if (size >= capacity) {
        size = capacity - 1u;
    }
    if (size != 0 && view->data != NULL) {
        memcpy(destination, view->data, size);
    }
    destination[size] = '\0';
}

static int trip_values(
    const ford_snapshot *snapshot,
    trip_key *out
)
{
    memset(out, 0, sizeof(*out));
    if (!(snapshot->flags & FBP1_DISPLAY_TRIP_VALID) ||
        snapshot->remaining_time_s < 1 ||
        snapshot->remaining_time_s > 359999 ||
        snapshot->remaining_distance_m < 1 ||
        snapshot->remaining_distance_m > 6553400) {
        return 0;
    }
    out->valid = 1;
    out->seconds = (uint32_t)snapshot->remaining_time_s;
    out->meters = snapshot->remaining_distance_m;
    out->minute_bucket = out->seconds / 60u;
    out->ten_meter_bucket = out->meters / 10u;
    return 1;
}

static int distance_key_equal(
    const distance_key *key,
    fbp_ford_turn turn,
    uint32_t distance,
    fbp_ford_units units
)
{
    return key->valid &&
           key->turn.event == turn.event &&
           key->turn.side == turn.side &&
           key->turn.has_angle == turn.has_angle &&
           key->turn.angle == turn.angle &&
           key->distance_m == distance &&
           key->units.imperial == units.imperial &&
           key->units.code == units.code &&
           key->units.display == units.display;
}

static fbp1_status send_message(
    fbp_ford_output *output,
    uint32_t submessage_type,
    const uint8_t message[FBP_FORD_MESSAGE_SIZE]
)
{
    if (output->sink == NULL) {
        return FBP1_OK;
    }
    return output->sink(submessage_type, FBP_FORD_ENVELOPE,
                        FBP_FORD_MESSAGE_SIZE, message,
                        output->user_data);
}

static fbp1_status set_active(fbp_ford_output *output, int active)
{
    uint8_t message[FBP_FORD_MESSAGE_SIZE];
    fbp1_status status;

    if (output->active == (uint8_t)(active ? 1 : 0)) {
        return FBP1_OK;
    }
    fbp_ford_encode_active(message, active);
    status = send_message(output, FBP_FORD_SUB_ACTIVE, message);
    if (status != FBP1_OK) {
        return status;
    }
    output->active = (uint8_t)(active ? 1 : 0);
    if (!active) {
        output->have_road = 0;
        output->have_distance = 0;
        memset(&output->distance, 0, sizeof(output->distance));
        memset(&output->trip, 0, sizeof(output->trip));
        output->previous_direction = 0;
        output->active_tick_count = 0;
        output->active_snapshot_ready = 0;
        memset(&output->snapshot, 0, sizeof(output->snapshot));
    }
    return FBP1_OK;
}

static fbp1_status update_active(
    fbp_ford_output *output,
    int force,
    uint64_t now_us
)
{
    uint8_t message[FBP_FORD_MESSAGE_SIZE];
    uint8_t symbol[32];
    fbp_ford_turn turn;
    fbp_ford_units units;
    trip_key trip;
    int32_t next_direction;
    fbp1_status status;
    const ford_snapshot *snapshot = &output->snapshot;

    if (!snapshot->valid) {
        return FBP1_OK;
    }
    turn = fbp_ford_map_maneuver(snapshot->maneuver_type,
                                 snapshot->driving_side,
                                 snapshot->has_exit_angle,
                                 snapshot->exit_angle_deg);
    if (turn.event == 0) {
        return FBP1_OK;
    }

    if (force || !output->have_road ||
        strcmp(snapshot->road, output->last_road) != 0 ||
        (output->last_road_at_us != 0 && now_us >= output->last_road_at_us &&
         now_us - output->last_road_at_us > 4000000ull)) {
        fbp_ford_encode_road(message, snapshot->road);
        status = send_message(output, FBP_FORD_SUB_ROAD, message);
        if (status != FBP1_OK) {
            return status;
        }
        strcpy(output->last_road, snapshot->road);
        output->have_road = 1;
        output->last_road_at_us = now_us;
    }

    units = fbp_ford_parse_units(snapshot->distance_display,
                                 snapshot->distance_display_units);
    if (force || !distance_key_equal(&output->distance, turn,
                                     snapshot->distance_m, units)) {
        fbp_ford_build_symbol(&turn, output->previous_direction,
                              symbol, &next_direction);
        fbp_ford_encode_distance(message, snapshot->distance_m, symbol, units);
        status = send_message(output, FBP_FORD_SUB_DISTANCE, message);
        if (status != FBP1_OK) {
            return status;
        }
        output->previous_direction = next_direction;
        output->distance.valid = 1;
        output->distance.turn = turn;
        output->distance.distance_m = snapshot->distance_m;
        output->distance.units = units;
        output->have_distance = 1;
    }

    if (trip_values(snapshot, &trip)) {
        if (!output->trip.valid ||
            output->trip.minute_bucket != trip.minute_bucket ||
            output->trip.ten_meter_bucket != trip.ten_meter_bucket) {
            fbp_ford_encode_trip(message, trip.seconds, trip.meters);
            status = send_message(output, FBP_FORD_SUB_TRIP, message);
            if (status != FBP1_OK) {
                return status;
            }
            output->trip = trip;
        }
    } else {
        memset(&output->trip, 0, sizeof(output->trip));
    }
    return FBP1_OK;
}

fbp1_status fbp_ford_output_create(
    fbp_ford_output **out_output,
    fbp_ford_frame_sink sink,
    void *user_data
)
{
    fbp_ford_output *output;

    if (out_output == NULL) {
        return FBP1_ERR_INTERNAL;
    }
    *out_output = NULL;
    output = (fbp_ford_output *)calloc(1, sizeof(*output));
    if (output == NULL) {
        return FBP1_ERR_BACKPRESSURE;
    }
    output->sink = sink;
    output->user_data = user_data;
    *out_output = output;
    return FBP1_OK;
}

fbp1_status fbp_ford_output_feed(
    fbp_ford_output *output,
    const fbp1_display_snapshot *snapshot,
    uint64_t now_us
)
{
    fbp1_status status;

    if (output == NULL || snapshot == NULL) {
        return FBP1_ERR_INTERNAL;
    }
    switch (snapshot->state) {
    case FBP1_STATE_ACTIVE:
    {
        uint8_t was_ready = output->active_snapshot_ready;
        status = set_active(output, 1);
        if (status != FBP1_OK) {
            return status;
        }
        output->snapshot.valid = 1;
        output->snapshot.maneuver_type = snapshot->maneuver_type;
        output->snapshot.driving_side = snapshot->driving_side;
        output->snapshot.has_exit_angle =
            (snapshot->flags & FBP1_DISPLAY_JUNCTION_ANGLE) != 0;
        output->snapshot.exit_angle_deg = snapshot->exit_angle_deg;
        output->snapshot.distance_display_units =
            snapshot->distance_display_units;
        output->snapshot.distance_m = snapshot->distance_m;
        output->snapshot.remaining_distance_m = snapshot->remaining_distance_m;
        output->snapshot.remaining_time_s = snapshot->remaining_time_s;
        output->snapshot.flags = snapshot->flags;
        copy_view_to_buffer(output->snapshot.road,
                            sizeof(output->snapshot.road), &snapshot->road);
        copy_view_to_buffer(output->snapshot.distance_display,
                            sizeof(output->snapshot.distance_display),
                            &snapshot->distance_display);
        output->active_snapshot_ready = 1;
        if (was_ready) {
            return update_active(output, 0, now_us);
        }
        return FBP1_OK;
    }
    case FBP1_STATE_HOLD:
    case FBP1_STATE_REROUTING:
    case FBP1_STATE_ENDING:
        return FBP1_OK;
    case FBP1_STATE_IDLE:
    case FBP1_STATE_DEGRADED:
    default:
        return set_active(output, 0);
    }
}

fbp1_status fbp_ford_output_tick(
    fbp_ford_output *output,
    uint64_t now_us
)
{
    uint8_t message[FBP_FORD_MESSAGE_SIZE];
    fbp1_status status;

    if (output == NULL) {
        return FBP1_ERR_INTERNAL;
    }
    if (!output->active) {
        return FBP1_OK;
    }
    output->active_tick_count++;
    if (output->active_tick_count % 3u == 0u) {
        fbp_ford_encode_active(message, 1);
        status = send_message(output, FBP_FORD_SUB_ACTIVE, message);
        if (status != FBP1_OK) {
            return status;
        }
    }
    return update_active(output, output->active_tick_count % 3u == 0u,
                         now_us);
}

fbp1_status fbp_ford_output_reset(
    fbp_ford_output *output,
    uint64_t now_us
)
{
    (void)now_us;
    if (output == NULL) {
        return FBP1_ERR_INTERNAL;
    }
    return set_active(output, 0);
}

int fbp_ford_output_is_active(const fbp_ford_output *output)
{
    return output != (const fbp_ford_output *)0 && output->active != 0u;
}

void fbp_ford_output_destroy(fbp_ford_output *output)
{
    free(output);
}
