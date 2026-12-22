#include "race_world.h"

/* Recovered USA waypoint progress, runtime 0x80027650..0x800291CC (ROM
 * 0x28250..0x29DCC). The vehicle update calls it on the game thread for the
 * car in now_vehicle and the racer in now_channel. It moves the racer to the
 * neighbouring waypoint when the car passes one, reports crossed track events,
 * warns a player driving the wrong way, measures the lap percentage, and finds
 * the pit lane when a player leaves the main route.
 * Evidence and contracts: docs/route-progress-source.md. */

#define EVENT_FINISH_LINE 1
#define EVENT_TUNNEL_IN 3
#define EVENT_TUNNEL_OUT 4
#define WRONG_WAY_TICKS 45
#define WRONG_WAY_REPEAT 20
#define PIT_SEARCH 30           /* waypoints searched at a pit route's end */

/* Constants stay at their ROM addresses, one for each use. */
#define OFFSET_X_SCALE F64_AT(0x8008dcc8u)      /* 0.01 */
#define OFFSET_Z_SCALE F64_AT(0x8008dcd0u)      /* 0.01 */
#define NEAR_X_SCALE F64_AT(0x8008dcd8u)        /* 0.01 */
#define NEAR_Z_SCALE F64_AT(0x8008dce0u)        /* 0.01 */

/* A guest array for each player, from the first; 0 while the notice is free. */
#define notice_blocked S16S(0x800987e8u)

#define this_route part_index
#define search_route D_8009870A
#define found to_waypoint

static s16 waypoint_after(s16 waypoint) {
    const s16 next = (s16)(waypoint + 1);
    return routes[this_route].last < next ? routes[routes[this_route].next].first : next;
}

static s16 waypoint_before(s16 waypoint) {
    const s16 previous = (s16)(waypoint - 1);
    return previous < routes[this_route].first ? routes[routes[this_route].previous].last : previous;
}

static void find_neighbours(void) {
    to_waypoint = waypoint_after(from_waypoint);
    reverse_waypoint = waypoint_before(from_waypoint);
}

/* The car's offset from its waypoint along the line between the neighbours. */
static f32 offset_along_route(void) {
    const Vehicle *vehicle = &vehicles[now_vehicle];
    local_x = vehicle->position_x - waypoints[from_waypoint].x * 100.0f;
    local_z = vehicle->position_z - waypoints[from_waypoint].z * 100.0f;
    tangent_x = waypoints[to_waypoint].x - waypoints[reverse_waypoint].x;
    tangent_z = waypoints[to_waypoint].z - waypoints[reverse_waypoint].z;
    return local_x * tangent_x + local_z * tangent_z;
}

/* viewport_port is the racer's zero-based channel; notice[] is one-based. */
static void warn_wrong_way(void) {
    if (!(vehicles[now_vehicle].channel < FIRST_COMPUTER_CHANNEL)) return;
    if (--racers[now_channel].wrong_way_delay >= 0) return;
    if (notice_blocked[viewport_port] != 0 || notice[viewport_port + 1] != 0 || race_mode == MODE_DEMO) return;
    racers[now_channel].wrong_way_delay = WRONG_WAY_REPEAT;
    notice[viewport_port + 1] = NOTICE_WRONG_WAY;
    notice_ticks[viewport_port + 1] = WRONG_WAY_TICKS;
    func_80066F84(SOUND_WRONG_WAY, 0.5f, FULL_PITCH, CENTER_PAN, 0);
}

/* Racing the right way: the event counts only at the furthest waypoint so far. */
static void cross_forward(s16 reached) {
    Racer *racer = &racers[now_channel];
    if (racer->next_waypoint == racer->waypoint) {
        racer->next_waypoint = reached;
        func_8002AE94(waypoints[from_waypoint].event, 1);
    } else {
        func_8002AE94(waypoints[from_waypoint].event, 0);
    }
}

/* Going back over the finish line takes a checkpoint lap away again. */
static void cross_backward(void) {
    if (waypoints[from_waypoint].event == EVENT_FINISH_LINE && racers[now_channel].checkpoint_lap != 0)
        --racers[now_channel].checkpoint_lap;
}

static void follow_waypoints(void) {
    Racer *racer = &racers[now_channel];
    if (offset_along_route() < 0.0f) {
        if (!(routes[this_route].first < from_waypoint)) racer->route = routes[this_route].previous;
        if (race_reversed == 0) warn_wrong_way();
        if (race_reversed != 0) cross_forward(reverse_waypoint);
        else cross_backward();
        racer->waypoint = reverse_waypoint;
        return;
    }
    reverse_waypoint = from_waypoint;
    from_waypoint = to_waypoint;
    to_waypoint = (s16)(reverse_waypoint + 2);
    if (routes[this_route].last < to_waypoint) {
        hits = routes[this_route].next;
        to_waypoint = (s16)(routes[hits].first + to_waypoint - routes[this_route].last - 1);
    }
    if (!(0.0f <= offset_along_route())) return;
    if (!(reverse_waypoint < routes[this_route].last)) racer->route = routes[this_route].next;
    if (race_reversed != 0) warn_wrong_way();
    if (race_reversed == 0) cross_forward(from_waypoint);
    else cross_backward();
    racer->waypoint = from_waypoint;
}

static void update_tunnel(void) {
    Racer *racer = &racers[now_channel];
    const s16 here = waypoints[from_waypoint].event, ahead = waypoints[to_waypoint].event;
    if (here == EVENT_TUNNEL_IN || ahead == EVENT_TUNNEL_OUT) racer->in_tunnel = 1;
    if (ahead == EVENT_TUNNEL_IN || here == EVENT_TUNNEL_OUT) racer->in_tunnel = 0;
    vehicles[now_vehicle].field_b6 = (s16)(player_count < 3 ? racer->in_tunnel : racer->in_tunnel + 2);
}

static void measure_progress(void) {
    Racer *racer = &racers[now_channel];
    const Vehicle *vehicle = &vehicles[now_vehicle];
    tangent_x = waypoints[to_waypoint].x - waypoints[reverse_waypoint].x;
    tangent_z = waypoints[to_waypoint].z - waypoints[reverse_waypoint].z;
    work = 1.0f / func_80075720(tangent_x * tangent_x + tangent_z * tangent_z);
    tangent_x = tangent_x * work;
    tangent_z = tangent_z * work;
    local_x = (f32)((f64)vehicle->position_x * OFFSET_X_SCALE - (f64)waypoints[from_waypoint].x);
    local_z = (f32)((f64)vehicle->position_z * OFFSET_Z_SCALE - (f64)waypoints[from_waypoint].z);
    racer->along = local_x * tangent_x + local_z * tangent_z;
    racer->across = local_x * tangent_z - local_z * tangent_x;

    tangent_x = waypoints[to_waypoint].x - waypoints[from_waypoint].x;
    tangent_z = waypoints[to_waypoint].z - waypoints[from_waypoint].z;
    work = func_80075720(tangent_x * tangent_x + tangent_z * tangent_z);
    counter = (s16)(routes[this_route].last - routes[this_route].first + 1);
    reach = (f32)routes[this_route].length_percent / (f32)counter;
    work = racer->along / work;
    if (1.0f < work) work = 1.0f;
    work_b = (f32)(racer->waypoint - routes[this_route].first);
    work = (f32)routes[this_route].start_percent + (work_b + work) * reach;
    racer->lap_percent = race_reversed == 0 ? work : 100.0f - work;
}

/* The nearest waypoint so far whose road the car is on goes to found. */
static void test_pit_waypoint(void) {
    local_x = near_x - waypoints[from_waypoint].x;
    local_z = near_z - waypoints[from_waypoint].z;
    work = func_80075720(local_x * local_x + local_z * local_z);
    if ((f64)work < (f64)waypoints[from_waypoint].width * 0.5 + 4.0 && work < work_b) {
        work_b = work;
        found = from_waypoint;
    }
}

static void enter_pit_route(void) {
    Racer *racer = &racers[now_channel];
    racer->next_waypoint = found;
    racer->waypoint = found;
    racer->route = search_route;
}

static void set_search_length(void) {
    const s32 length = routes[search_route].last - routes[search_route].first;
    scratch = (s16)(length < PIT_SEARCH ? length : PIT_SEARCH);
}

static void find_pit_route(void) {
    near_x = (f32)((f64)vehicles[now_vehicle].position_x * NEAR_X_SCALE);
    near_z = (f32)((f64)vehicles[now_vehicle].position_z * NEAR_Z_SCALE);
    delta_x = near_x - waypoints[from_waypoint].x;
    delta_z = near_z - waypoints[from_waypoint].z;
    reach = func_80075720(delta_x * delta_x + delta_z * delta_z);
    if (!(vehicles[now_vehicle].channel < FIRST_COMPUTER_CHANNEL)) return;
    if (!((f64)waypoints[from_waypoint].width * 0.5 + 8.0 < (f64)reach)) return;

    work_b = reach;
    found = -1;
    if (from_waypoint - routes[this_route].first < PIT_SEARCH) {
        search_route = routes[this_route].pit_forward;
        if (search_route != -1) {
            set_search_length();
            for (from_waypoint = routes[search_route].first;
                 from_waypoint < routes[search_route].first + scratch; ++from_waypoint)
                test_pit_waypoint();
            if (found >= 0) {
                enter_pit_route();
                racers[now_channel].wrong_way_delay += 10;
            }
            return;
        }
    }
    if (routes[this_route].last - from_waypoint < PIT_SEARCH) {
        search_route = routes[this_route].pit_reverse;
        if (search_route == -1) return;
        set_search_length();
        for (from_waypoint = routes[search_route].last;
             routes[search_route].last - scratch < from_waypoint; --from_waypoint)
            test_pit_waypoint();
        if (found >= 0) {
            enter_pit_route();
            racers[now_channel].wrong_way_delay = 10;
        }
    }
}

__attribute__((section(".recomp_patch")))
void func_80028250(void) {
    viewport_port = (s16)(now_channel - 1);
    this_route = racers[now_channel].route;
    from_waypoint = racers[now_channel].waypoint;
    find_neighbours();
    follow_waypoints();
    this_route = racers[now_channel].route;
    from_waypoint = racers[now_channel].waypoint;
    find_neighbours();
    update_tunnel();
    measure_progress();
    find_pit_route();
}
