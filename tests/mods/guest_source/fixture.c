/* Original developer fixture. Preserve game RAM around calls through the
 * original USA symbols, exercising runtime regeneration of compiled patches. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef signed short s16;
typedef unsigned int u32;
__attribute__((noinline, weak, used, section(".recomp_import.*")))
int lambo_log_v1(const char* message) { (void)message; return 0; }
extern void func_8003F40C(void), func_8003F56C(void), func_800427D4(void), func_80042270(void);
extern void func_80019D20(s16 first_vehicle);
static unsigned entries[78], returns[78];
#define HOOK(symbol, index) \
    __attribute__((retain, section(".recomp_hook." #symbol))) \
    void enter_##symbol(void) { ++entries[index]; } \
    __attribute__((retain, section(".recomp_hook_return." #symbol))) \
    void return_##symbol(void) { ++returns[index]; }
HOOK(func_8003F40C, 0)
HOOK(func_8003F56C, 1)
HOOK(func_800427D4, 2)
HOOK(func_80042270, 9)
__attribute__((retain, section(".recomp_hook.func_80019D20")))
void enter_vehicle_update(void) { ++entries[3]; }
__attribute__((retain, section(".recomp_hook.func_8002D37C")))
void enter_race_ai(void) { ++entries[4]; }
__attribute__((retain, section(".recomp_hook_return.func_8002D37C")))
void return_race_ai(void) { ++returns[4]; }
__attribute__((retain, section(".recomp_hook.func_80050860")))
void enter_hud_dispatch(void) { ++entries[6]; }
/* The race helpers: object pools, car pose, ground queries and readouts. Those
 * a one-player race always reaches must have completed by the third 2D layer,
 * and no entry may be left without its return. */
HOOK(func_80011710, 20)
HOOK(func_80011ADC, 21)
HOOK(func_80012E7C, 22)
HOOK(func_800131A8, 23)
HOOK(func_80013328, 24)
HOOK(func_80029DCC, 25)
HOOK(func_8002A070, 26)
HOOK(func_8002807C, 27)
HOOK(func_80014D50, 28)
HOOK(func_80037780, 29)
HOOK(func_80037BC0, 30)
HOOK(func_8000637C, 31)
HOOK(func_80010ED4, 32)
HOOK(func_80014100, 33)
HOOK(func_80014390, 34)
HOOK(func_8005A7B0, 35)
HOOK(func_800583B8, 36)
HOOK(func_80058614, 37)
HOOK(func_80058770, 38)
HOOK(func_8006D6C0, 39)
HOOK(func_8006D8A4, 40)
HOOK(func_8006E26C, 41)
HOOK(func_8006E450, 42)
HOOK(func_80070E48, 43)
HOOK(func_800389A4, 44)
HOOK(func_80006018, 45)
HOOK(func_800256C0, 46)
HOOK(func_800400EC, 47)
HOOK(func_800401F0, 48)
HOOK(func_80041538, 49)
HOOK(func_80025834, 50)
HOOK(func_8002A228, 51)
HOOK(func_800657CC, 52)
HOOK(func_8003CD84, 53)
HOOK(func_800152BC, 54)
HOOK(func_800165FC, 55)
HOOK(func_8000F068, 56)
HOOK(func_800102D8, 57)
HOOK(func_80036854, 58)
HOOK(func_8004384C, 59)
HOOK(func_8004C070, 60)
HOOK(func_80054FFC, 61)
HOOK(func_80059C2C, 62)
HOOK(func_80066F84, 63)
HOOK(func_800670BC, 64)
HOOK(func_800671F8, 65)
HOOK(func_800673A0, 66)
HOOK(func_80066EB4, 67)
HOOK(func_8003E998, 68)
HOOK(func_8003EA34, 69)
HOOK(func_80044E2C, 70)
HOOK(func_80068390, 71)
HOOK(func_80056318, 72)
HOOK(func_80060DE4, 73)
HOOK(func_80071A10, 74)
HOOK(func_80045BDC, 75)
/* These two are still running when the report is made inside a game update. The
 * main thread's body never returns. */
#define GAME_UPDATE 76
#define MAIN_THREAD 77
HOOK(func_800028D0, GAME_UPDATE)
HOOK(BootLoadInitialAssets, MAIN_THREAD)
/* The speed and gear text (37, 38) belong to the two-player layout, and the tire
 * sounds of 46 to the pause menu. */
static const u8 always_reached[] = {20, 24, 31, 28, 29, 30, 32, 33, 34, 45, 50, 52, 54, 57, 61, 63, 65, 71, 72, 73};
static void report_unfinished(unsigned index) {
    char message[] = "[guest-source-smoke] FAILED at hook 00";
    message[sizeof(message) - 3] += index / 10;
    message[sizeof(message) - 2] += index % 10;
    lambo_log_v1(message);
}
static void report_helpers(void) {
    unsigned faults = 0;
#define EXPECT(condition, index) if (!(condition)) { ++faults; report_unfinished(index); }
    for (unsigned i = 0; i < sizeof(always_reached); ++i) EXPECT(entries[always_reached[i]], always_reached[i])
    for (unsigned i = 20; i < GAME_UPDATE; ++i) EXPECT(entries[i] == returns[i], i)
    EXPECT(entries[GAME_UPDATE] >= 2 && entries[GAME_UPDATE] == returns[GAME_UPDATE] + 1, GAME_UPDATE)
    EXPECT(entries[MAIN_THREAD] == 1 && returns[MAIN_THREAD] == 0, MAIN_THREAD)
#undef EXPECT
    if (!faults) lambo_log_v1("[guest-source-smoke] race helpers entry/return passed");
}
__attribute__((retain, section(".recomp_hook_return.func_80050860")))
void return_hud_dispatch(void) {
    ++returns[6];
    if (returns[6] == 3) report_helpers();
    if (returns[6] == 2 && entries[6] == 2)
        lambo_log_v1("[guest-source-smoke] 2D dispatcher entry/return passed");
}
__attribute__((retain, section(".recomp_hook.func_800030F8")))
void enter_race_frame(void) { ++entries[7]; }
/* The frame owns the other race hooks, so each completed frame must also have
 * completed its 2D layer. */
__attribute__((retain, section(".recomp_hook_return.func_800030F8")))
void return_race_frame(void) {
    ++returns[7];
    if (returns[7] == 2 && entries[7] == 2 && returns[6] == 2)
        lambo_log_v1("[guest-source-smoke] race frame entry/return passed");
}
/* Physics takes the vehicle index in a0. The entry hook must see a real index
 * and each call must return before the next one starts. */
static unsigned physics_faults;
__attribute__((retain, section(".recomp_hook.func_8001EC1C")))
void enter_vehicle_physics(s16 car) {
    if (car < 0 || car >= 64 || entries[8] != returns[8]) ++physics_faults;
    ++entries[8];
}
__attribute__((retain, section(".recomp_hook_return.func_8001EC1C")))
void return_vehicle_physics(void) {
    ++returns[8];
    if (returns[8] == 12 && entries[8] == 12 && !physics_faults)
        lambo_log_v1("[guest-source-smoke] vehicle physics entry/return passed");
}
/* The race core: setup runs once before the first frame, then the frame reaches
 * the engine, wall, trigger and camera bodies. The engine body reads its car
 * from 0x80098398 and the wall body takes it in a0. The camera runs last in a
 * frame, so it reports. */
HOOK(boot_pad_apply_calibration, 10)
HOOK(func_8002AE94, 13)
static unsigned core_faults;
static void enter_core(int index, s16 car) {
    if (car < 0 || car >= 64 || entries[index] != returns[index] || returns[10] != 1) ++core_faults;
    ++entries[index];
}
__attribute__((retain, section(".recomp_hook.func_8002622C")))
void enter_engine_update(void) { enter_core(11, *(volatile s16*)0x80098398); }
__attribute__((retain, section(".recomp_hook_return.func_8002622C")))
void return_engine_update(void) { ++returns[11]; }
__attribute__((retain, section(".recomp_hook.func_8005AC84")))
void enter_wall_collision(s16 car) { enter_core(12, car); }
__attribute__((retain, section(".recomp_hook_return.func_8005AC84")))
void return_wall_collision(void) { ++returns[12]; }
__attribute__((retain, section(".recomp_hook.func_80032450")))
void enter_race_camera(void) { enter_core(14, 0); }
__attribute__((retain, section(".recomp_hook_return.func_80032450")))
void return_race_camera(void) {
    static int reported;
    int complete = returns[10] == 1 && !core_faults;
    ++returns[14];
    for (unsigned i = 11; i < 15; ++i) complete &= returns[i] > 0 && entries[i] == returns[i];
    if (!reported && complete) {
        reported = 1;
        lambo_log_v1("[guest-source-smoke] race core entry/return passed");
    }
}
/* Setup spawns objects. After it, the frame controls the pace, and vehicle
 * updates follow the waypoints and move each car. */
HOOK(func_80011F70, 15)
static unsigned motion_faults;
static void enter_motion(int index, s16 car) {
    if (car < 0 || car >= 64 || entries[index] != returns[index] || returns[10] != 1) ++motion_faults;
    ++entries[index];
}
__attribute__((retain, section(".recomp_hook.func_800170C4")))
void enter_vehicle_motion(s16 car) { enter_motion(16, car); }
__attribute__((retain, section(".recomp_hook_return.func_800170C4")))
void return_vehicle_motion(void) { ++returns[16]; }
__attribute__((retain, section(".recomp_hook.func_80028250")))
void enter_route_progress(void) { enter_motion(18, *(volatile s16*)0x80098398); }
__attribute__((retain, section(".recomp_hook_return.func_80028250")))
void return_route_progress(void) { ++returns[18]; }
__attribute__((retain, section(".recomp_hook.func_80009158")))
void enter_pace_control(void) { enter_motion(17, 0); }
__attribute__((retain, section(".recomp_hook_return.func_80009158")))
void return_pace_control(void) {
    static int reported;
    int complete = !motion_faults && entries[15] == returns[15];
    ++returns[17];
    for (unsigned i = 15; i < 19; ++i) complete &= returns[i] > 0 && entries[i] == returns[i];
    if (!reported && complete) {
        reported = 1;
        lambo_log_v1("[guest-source-smoke] race motion entry/return passed");
    }
}
/* Menu screens draw on a normal boot; the checker's race warp skips them. */
__attribute__((retain, section(".recomp_hook.func_80038D6C")))
void enter_menu_screens(void) { ++entries[19]; }
__attribute__((retain, section(".recomp_hook_return.func_80038D6C")))
void return_menu_screens(void) {
    ++returns[19];
    if (returns[19] == 2 && entries[19] == 2)
        lambo_log_v1("[guest-source-smoke] menu screens entry/return passed");
}
/* The race draws its first scene after its first update, so report once the
 * updater, race/AI and scene builder pairs have all completed in a race. */
static void report_race(void) {
    static int reported;
    if (!reported && returns[3] >= 2 && entries[3] == returns[3] &&
        entries[4] > 0 && entries[4] == returns[4] &&
        entries[5] > 0 && entries[5] == returns[5]) {
        reported = 1;
        lambo_log_v1("[guest-source-smoke] active race updater entry/return passed");
    }
}
__attribute__((retain, section(".recomp_hook.func_8000A6C0")))
void enter_scene_builder(void) { ++entries[5]; }
__attribute__((retain, section(".recomp_hook_return.func_8000A6C0")))
void return_scene_builder(void) { ++returns[5]; report_race(); }
__attribute__((retain, section(".recomp_hook_return.func_80019D20")))
void return_vehicle_update(void) { ++returns[3]; report_race(); }

static void copy(u8* dest, const u8* source, unsigned size) {
    while (size--) *dest++ = *source++;
}
#define H(a) (*(volatile s16*)(a))
__attribute__((retain, section(".recomp_callback.*:recomp_on_init")))
void verify_guest_patches(void) {
    const u32 addresses[] = {0x80098560,0x800a39d8,0x800ce6a6,0x800ce7e8,
                            0x800985c0,0x8013d490,0x8009873e,0x80098760,
                            0x80098398,0x800b9814,0x80098830,
                            0x801eb324,0x800a39cc};
    const unsigned sizes[] = {96,56,2,8,16,576,2,2,2,4,2,4,4};
    u8 saved[774];
    const unsigned regions=sizeof(addresses)/sizeof(addresses[0]);
    _Static_assert(sizeof(addresses)/sizeof(addresses[0]) == sizeof(sizes)/sizeof(sizes[0]),
                   "each saved region needs its byte count");
    unsigned offset=0;
    for (unsigned i=0;i<regions;++i) {
        copy(saved+offset,(const u8*)addresses[i],sizes[i]);
        offset+=sizes[i];
    }
    H(0x800ce6a6)=1;
    H(0x800ce7e8)=5;
    for (unsigned i=0;i<8;++i) H(0x800985c0+i*2)=1;
    for (unsigned i=0;i<24;++i) H(0x8013d490+i*24)=0;
    func_8003F56C();
    int right=H(0x800ce7e8)==6;
    func_8003F40C();
    int left=H(0x800ce7e8)==5;

    for (unsigned i=0;i<96;++i) ((volatile u8*)0x80098560)[i]=0;
    for (unsigned i=0;i<56;++i) ((volatile u8*)0x800a39d8)[i]=0;
    H(0x80098560)=2;
    H(0x80098562)=2;
    H(0x800985a0)=320;
    H(0x800985a2)=240;
    H(0x800985b0)=1;
    H(0x800985b2)=160;
    H(0x800985b4)=120;
    *(volatile u8*)0x800a39e2=17;
    func_800427D4();
    /* Runner publishes sensitivity 1.5: round(17*1.5)-7 == 19. */
    int menu=H(0x8009873e)==19 && H(0x800985b2)==162;
    // The empty-list path touches only the index and table pointer. Active
    // human/AI processing is exercised later by the runner's warped race.
    func_80019D20(-1);
    int vehicle=H(0x80098398)==-1 && *(volatile u32*)0x800b9814==0x8013d2d8;
    /* An empty item list still opens and closes the renderer's walk. Screen 1
     * reads its list from 0x801eb324; the walk emits two commands. */
    static const s16 no_items[16]={-1};
    u32 commands[4]={0};
    *(volatile u32*)0x801eb324=(u32)no_items;
    *(volatile u32*)0x800a39cc=(u32)commands;
    H(0x80098560)=1;
    H(0x8009858e)=0;
    H(0x80098590)=0x7f;
    func_80042270();
    int items=*(volatile u32*)0x800a39cc==(u32)commands+16 && H(0x8009858c)==0 &&
        ((volatile u32*)commands)[3]==0x1818187f && entries[9]==1 && returns[9]==1;
    offset=0;
    for (unsigned i=0;i<regions;++i) {
        copy((u8*)addresses[i],saved+offset,sizes[i]);
        offset+=sizes[i];
    }
    int hooks=1;
    for (unsigned i=0;i<4;++i) hooks &= entries[i]==1 && returns[i]==1;
    lambo_log_v1(right && left && menu && vehicle && items && hooks ?
        "[guest-source-smoke] original calls, entry/return hooks and setting helper passed" :
        "[guest-source-smoke] FAILED");
}
