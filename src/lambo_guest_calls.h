#ifndef LAMBO_GUEST_CALLS_H
#define LAMBO_GUEST_CALLS_H
#include "recomp.h"
#ifdef __cplusplus
extern "C" {
#endif
// Host ABI declarations for calls emitted by the guest patch recompiler.
void lambo_get_automatic_pit_stops(uint8_t*, recomp_context*);
void lambo_get_extra_vehicles(uint8_t*, recomp_context*);
void func_8003F40C(uint8_t*, recomp_context*);
void func_8003F56C(uint8_t*, recomp_context*);
void lambo_get_menu_stick_sensitivity(uint8_t*, recomp_context*);
void func_800427D4(uint8_t*, recomp_context*);
void func_8003CD84(uint8_t*, recomp_context*);
void func_80019D20(uint8_t*, recomp_context*);
void lambo_vehicle_input(uint8_t*, recomp_context*);
void lambo_vehicle_observe(uint8_t*, recomp_context*);
void lambo_ai_maneuver_cap_query(uint8_t*, recomp_context*);
void lambo_hud_anchor(uint8_t*, recomp_context*);
void lambo_hud_blue_bar_removed(uint8_t*, recomp_context*);
void func_80014D50(uint8_t*, recomp_context*);
void func_80025834(uint8_t*, recomp_context*);
void func_8002622C(uint8_t*, recomp_context*);
void func_80028250(uint8_t*, recomp_context*);
void func_80029DCC(uint8_t*, recomp_context*);
void func_8002A070(uint8_t*, recomp_context*);
void func_8002D37C(uint8_t*, recomp_context*);
void func_80037BC0(uint8_t*, recomp_context*);
void func_80037F5C(uint8_t*, recomp_context*);
void func_80075720(uint8_t*, recomp_context*);
void func_800758F0(uint8_t*, recomp_context*);
void func_8006B470(uint8_t*, recomp_context*);
void func_80066F84(uint8_t*, recomp_context*);
void func_800670BC(uint8_t*, recomp_context*);
void func_800673A0(uint8_t*, recomp_context*);
void func_80067428(uint8_t*, recomp_context*);
void func_8006B320(uint8_t*, recomp_context*);
void func_80075730(uint8_t*, recomp_context*);
void lambo_scene_begin(uint8_t*, recomp_context*);
void lambo_scene_end(uint8_t*, recomp_context*);
void lambo_scene_object_begin(uint8_t*, recomp_context*);
void lambo_scene_object_end(uint8_t*, recomp_context*);
void lambo_scene_object_distance(uint8_t*, recomp_context*);
void lambo_scene_visibility_begin(uint8_t*, recomp_context*);
void lambo_scene_road(uint8_t*, recomp_context*);
void lambo_scene_scenery(uint8_t*, recomp_context*);
void lambo_scene_row_entry(uint8_t*, recomp_context*);
void lambo_scene_row_more(uint8_t*, recomp_context*);
void lambo_scene_row_residual(uint8_t*, recomp_context*);
void lambo_scene_near_row(uint8_t*, recomp_context*);
void lambo_scene_drawn_slot(uint8_t*, recomp_context*);
void lambo_scene_spray(uint8_t*, recomp_context*);
void func_8000A6C0(uint8_t*, recomp_context*);
void func_80045BDC(uint8_t*, recomp_context*);
void func_80075278(uint8_t*, recomp_context*);
void func_80076024(uint8_t*, recomp_context*);
void func_80050860(uint8_t*, recomp_context*);
void func_8004C070(uint8_t*, recomp_context*);
void func_8004CCB4(uint8_t*, recomp_context*);
void func_8004D468(uint8_t*, recomp_context*);
void func_8004DB08(uint8_t*, recomp_context*);
void func_8005464C(uint8_t*, recomp_context*);
void func_80054FFC(uint8_t*, recomp_context*);
void func_80056318(uint8_t*, recomp_context*);
void func_800583B8(uint8_t*, recomp_context*);
void func_80058464(uint8_t*, recomp_context*);
void func_80058530(uint8_t*, recomp_context*);
void func_80058614(uint8_t*, recomp_context*);
void func_80058770(uint8_t*, recomp_context*);
void func_80058C48(uint8_t*, recomp_context*);
void func_80059564(uint8_t*, recomp_context*);
void func_80059C2C(uint8_t*, recomp_context*);
void func_800717E0(uint8_t*, recomp_context*);
void lambo_flow_seam(uint8_t*, recomp_context*);
void lambo_flow_fov(uint8_t*, recomp_context*);
void lambo_flow_sky_visible(uint8_t*, recomp_context*);
void func_800030F8(uint8_t*, recomp_context*);
void func_80008E90(uint8_t*, recomp_context*);
void func_80008ECC(uint8_t*, recomp_context*);
void func_80009158(uint8_t*, recomp_context*);
void func_8000F068(uint8_t*, recomp_context*);
void func_800102D8(uint8_t*, recomp_context*);
void func_800152BC(uint8_t*, recomp_context*);
void func_800165FC(uint8_t*, recomp_context*);
void func_800256C0(uint8_t*, recomp_context*);
void func_8002807C(uint8_t*, recomp_context*);
void func_80031960(uint8_t*, recomp_context*);
void func_80032450(uint8_t*, recomp_context*);
void func_80036854(uint8_t*, recomp_context*);
void func_800657CC(uint8_t*, recomp_context*);
void func_800671F8(uint8_t*, recomp_context*);
void func_80067328(uint8_t*, recomp_context*);
void func_800676B4(uint8_t*, recomp_context*);
void func_8006A8B4(uint8_t*, recomp_context*);
void func_80071148(uint8_t*, recomp_context*);
void func_80075500(uint8_t*, recomp_context*);
void func_8001EC1C(uint8_t*, recomp_context*);
void func_800139DC(uint8_t*, recomp_context*);
void func_80037780(uint8_t*, recomp_context*);
#ifdef __cplusplus
}
#endif
#endif
