"""Machine-check the boundaries and wiring of the race-core and menu-screen replacements."""
from collections import Counter
import hashlib
from pathlib import Path
import re
import struct
import tomllib
import unittest

from tests.build_race_core_reference import BODIES as ALL_BODIES
from tests.guest_names import expand_services
from tools.boundary_analysis import BoundaryAnalysis

ROOT = Path(__file__).resolve().parents[1]
ROM = ROOT / "Automobili Lamborghini (USA).z64"
ROM_SHA256 = "cab2467684a58bc19c787423d704a961aa497629763367d9fe691172de58591c"

# symbol: guest unit, frame size, direct callers, direct calls
UNITS = {
    "func_80032450": ("race_camera", 0x40, [0x80004AF8, 0x80005250], {
        "func_80075720": 19, "func_80066F84": 1, "func_80076338": 4, "func_80075730": 5,
        "func_800758F0": 4, "func_8005A7B0": 4, "func_80037F5C": 6, "func_80014100": 1,
        "func_80014390": 2, "func_80037780": 3}),
    "boot_pad_apply_calibration": ("race_setup", 0x60, [0x80001E6C], {
        "func_80067630": 1, "func_8000637C": 4, "func_80008E08": 2, "func_80068390": 2,
        "func_800674C0": 1, "func_80067658": 1, "func_800676B4": 1, "func_80075C60": 2,
        "func_80011710": 1, "func_80015044": 1, "func_80065710": 1, "func_80075730": 2,
        "func_800758F0": 2, "func_80011F70": 8, "func_80075C30": 2, "func_80013328": 2,
        "func_800670BC": 1, "func_80014390": 1, "func_80066F84": 1}),
    "func_8005AC84": ("wall_collision", 0x38, [0x80016E2C], {
        "func_80037780": 1, "func_8005A7B0": 1, "func_80075720": 13, "func_80066F84": 2,
        "func_80075730": 2, "func_800758F0": 2}),
    "func_8002622C": ("engine_update", 0x30, [
        0x8001926C, 0x800194C4, 0x8001B918, 0x8001C014, 0x8001CA40, 0x8001CC18, 0x8001D3E8,
        0x8001DB94], {
        "func_80066F84": 1, "func_800671F8": 1, "func_80067328": 2, "func_80014100": 1,
        "func_8001EC1C": 1, "func_800170C4": 1, "func_80010ED4": 1, "func_80037BC0": 1,
        "func_80014D50": 1}),
    "func_8002AE94": ("track_triggers", 0x30, [0x80027B5C, 0x80027B88, 0x80028100, 0x8002812C], {
        "func_8002A228": 1, "func_80066F84": 4, "func_8005482C": 4, "func_80075720": 2,
        "func_8006AB20": 2, "func_80075730": 2, "func_800758F0": 2}),
    "func_80011F70": ("object_spawn", 0x38, [
        0x80006A30, 0x80007E78, 0x80007F98, 0x80008058, 0x800080B4, 0x80008110, 0x8000816C,
        0x800081C8, 0x800127A8, 0x8001280C, 0x80012868], {"func_80011ADC": 1}),
    "func_800170C4": ("vehicle_motion", 0x40, [0x80026B0C], {
        "func_80075720": 6, "func_8005AC84": 1, "func_80037780": 1, "func_80014390": 2}),
    "func_80009158": ("pace_control", 8, [0x80002B80], {}),
    "func_80028250": ("route_progress", 0x30, [
        0x80019248, 0x800194BC, 0x8001B910, 0x8001B928, 0x8001CBCC, 0x8001CC28], {
        "func_80066F84": 2, "func_8002AE94": 4, "func_80075720": 5}),
    "func_80038D6C": ("menu_screens", 0x90, [
        0x80001E5C, 0x80001F5C, 0x80002038, 0x80002064, 0x80002140], {
        "func_8004384C": 1, "func_80038110": 1, "func_800454DC": 6, "func_8004C070": 1,
        "func_8004D468": 78, "func_8004FBDC": 1, "func_8003CD84": 1, "func_8004DDE8": 1,
        "func_800486D8": 17, "func_80049024": 20, "func_80042270": 17, "func_80044E2C": 14,
        "func_80049894": 18, "func_8000A6C0": 4, "func_8004CCB4": 31, "func_8005464C": 22,
        "func_8004DB08": 2, "func_80041C14": 4, "func_80041E04": 1}),
}
# Smaller bodies that share a source file and one documentation page.
HELPERS = {
    "func_80011710": ("object_lists", 0x8, [0x800062D8, 0x80037E1C, 0x8003C1CC], {}),
    "func_80011ADC": ("object_lists", 0x0, [0x80011E34], {}),
    "func_80012E7C": ("object_lists", 0x0, [0x80029320], {}),
    "func_800131A8": ("object_lists", 0x0, [0x800295A8], {}),
    "func_80013328": ("object_lists", 0x78, [0x800072AC, 0x800076F0, 0x8003CB68, 0x8003DA1C],
        {"func_80011F70": 3, "func_80075730": 1, "func_800758F0": 1}),
    "func_80029DCC": ("car_effects", 0x50, [0x8001A6CC, 0x8001A7D4, 0x8001A8C8, 0x8001BF44, 0x8001D26C,
        0x8002FE24, 0x80030358, 0x800308F4], {"func_80012E7C": 1}),
    "func_8002A070": ("car_effects", 0x18, [0x8001A810, 0x8001A998, 0x8001C024, 0x8001D2A8, 0x8001D34C,
        0x8001D3F8, 0x8002FE60, 0x80030394, 0x80030890, 0x80030904, 0x80030B80], {"func_800131A8": 1}),
    "func_8002807C": ("car_effects", 0x18, [0x80002B90], {"func_80014D50": 1}),
    "func_80014D50": ("car_effects", 0x18, [0x8001C534, 0x80026E30, 0x800275EC], {"func_80037780": 1,
        "func_80014390": 1}),
    "func_80037780": ("car_pose", 0x18, [0x800141E8, 0x80016FD0, 0x8001EE00, 0x8001EFE0, 0x80020680,
        0x80020CAC, 0x80020DD8, 0x80023934, 0x80034C7C, 0x800353C4, 0x8003554C, 0x8005A1AC, 0x80064FE8],
        {"func_80075730": 3, "func_800758F0": 3}),
    "func_80037BC0": ("car_pose", 0x18, [0x8001C0BC, 0x8001D490, 0x80026D9C], {"func_80075720": 2}),
    "func_8000637C": ("field_roster", 0x28, [0x80005B40, 0x80005C94, 0x80005DD8, 0x80005E04],
        {"func_80075C30": 2}),
    "func_80010ED4": ("track_ground", 0x30, [0x80026B18], {"func_80075720": 2}),
    "func_80014100": ("track_ground", 0x20, [0x80026AD4, 0x80033C60], {"func_80014AC0": 3}),
    "func_80014390": ("track_ground", 0x20, [0x80007BC8, 0x80014388, 0x8001717C, 0x800171D0, 0x80034A1C,
        0x800355FC], {"func_80014AC0": 3}),
    "func_8005A7B0": ("track_ground", 0x20, [0x800328CC, 0x80032AB8, 0x80033F94, 0x800344D4,
        0x8005A290], {"func_80014AC0": 3, "func_80075720": 1}),
    "func_800583B8": ("race_readouts", 0x18, [0x8004FF88, 0x80050CE8, 0x80050F2C, 0x800512E8,
        0x800515D0], {"func_8004CCB4": 2}),
    "func_80058614": ("race_readouts", 0x18, [0x80050CC0, 0x80050F04], {"func_8004DB08": 2,
        "func_8004D468": 4}),
    "func_80058770": ("race_readouts", 0x60, [0x80050CD0, 0x80050F14], {"func_8004DB08": 1,
        "func_8004D468": 1}),
    "func_8006D6C0": ("pit_wheels", 0x30, [0x80070BA4], {"func_80075278": 1, "func_80076024": 1,
        "func_8006CEC8": 1}),
    "func_8006D8A4": ("pit_wheels", 0x30, [0x80070BB0], {"func_80075278": 1, "func_80076024": 1,
        "func_8006CEC8": 1}),
    "func_8006E26C": ("pit_wheels", 0x30, [0x80070B8C], {"func_80075278": 1, "func_80076024": 1,
        "func_8006DA84": 1}),
    "func_8006E450": ("pit_wheels", 0x30, [0x80070B98], {"func_80075278": 1, "func_80076024": 1,
        "func_8006DA84": 1}),
    "func_80070E48": ("pit_wheels", 0x8, [0x80069F44], {}),
    "func_800389A4": ("menu_scene", 0x28, [0x80037FE0, 0x80038090, 0x800380DC, 0x80038128],
        {"func_80038498": 1, "func_80008E08": 2, "func_80011710": 1}),
    "func_80006018": ("task_submit", 0x20, [0x800012F4, 0x800024D8], {"func_80075A60": 4, "osSendMesg": 1}),
    "func_800256C0": ("car_sounds", 0x28, [0x8000313C], {"func_80025834": 1}),
    "func_80025834": ("car_sounds", 0x20, [0x8001C66C, 0x80024AA0, 0x80024BE0], {"func_800671F8": 2,
        "func_80067328": 4, "func_800673A0": 3, "func_80066F84": 4}),
    "func_8002A228": ("lap_times", 0x30, [0x8002A2E8], {"func_80066F84": 1}),
    "func_800657CC": ("car_contact", 0x48, [0x80002B70], {"func_80064FA8": 2, "func_80037780": 1,
        "func_8005E660": 1, "func_8005FABC": 1, "func_80063DF8": 2, "func_8006424C": 3, "func_80066F84": 2,
        "func_80064F64": 2, "func_80065678": 1, "func_80075730": 1, "func_800758F0": 1}),
    "func_8003CD84": ("menu_setup", 0x60, [0x80038018, 0x800380A4, 0x800380F0, 0x8003813C, 0x80038764,
        0x800424A0, 0x8004D1C4], {"func_80011710": 1, "func_80013328": 2, "func_80054BCC": 1}),
    "func_800400EC": ("best_races", 0x18, [], {"func_800383A8": 3}),
    "func_800401F0": ("best_races", 0x0, [0x80040A04, 0x80040A80, 0x80040AA0, 0x80040E4C, 0x80040EC8,
        0x80040EE8], {}),
    "func_80041538": ("best_races", 0x18, [], {"func_800383A8": 4, "func_800401F0": 3, "func_80050274": 2}),
    "func_800152BC": ("skid_marks", 0x28, [0x80002B98], {"func_80075720": 3, "func_80015E90": 3,
        "func_800161AC": 3}),
    "func_800165FC": ("skid_marks", 0x58, [0x800050D8, 0x8000539C], {"func_80075720": 1,
        "func_80075278": 1}),
    "func_8000F068": ("smoke", 0xA8, [0x80005100, 0x8000510C, 0x800053B0, 0x800053BC],
        {"func_80076024": 1, "func_80075720": 1, "func_80075278": 1}),
    "func_800102D8": ("sky", 0xB0, [0x80004E9C, 0x80005300], {"func_80037F5C": 1,
        "func_80076024": 1, "func_80075278": 1}),
    "func_80036854": ("sun_flare", 0x80, [0x800053EC], {}),
    "func_8004384C": ("menu_flag", 0x158, [0x80038194], {"func_80075500": 1, "func_80076338": 1,
        "func_800767F0": 1, "func_80075278": 2, "func_80076024": 6, "func_80045BDC": 1}),
    "func_8004C070": ("large_font", 0x88, [0x800383CC, 0x80048358, 0x8004FDDC, 0x8005045C,
        0x80050748, 0x8005077C, 0x800508E8, 0x8005099C, 0x800509DC, 0x80050A2C, 0x80050AC4,
        0x80050AE8, 0x80050DFC, 0x80051040, 0x80051414, 0x800516FC, 0x80053A24, 0x80059214,
        0x80059248, 0x80059414, 0x80059540, 0x800595D8, 0x80059660, 0x800596F8, 0x8005979C,
        0x800598BC, 0x80059934, 0x800599A8], {}),
    "func_80054FFC": ("minimap", 0x128, [0x80050588, 0x80050DB4, 0x80050FF8, 0x800511C8, 0x80052BB4,
        0x80052BE8], {"func_80037F5C": 1, "func_80075278": 2, "func_80076024": 2,
        "func_800751E4": 2}),
    "func_80059C2C": ("finish_banner", 0x30, [0x80050E94, 0x800510D8, 0x800514B0, 0x80051798],
        {"func_8004C070": 11, "func_8005464C": 4, "func_8004D468": 8}),
    "func_800028D0": ("game_states", 0x38, [0x80001434, 0x80001474], {"func_80009008": 1,
        "func_800676B4": 8, "func_80038520": 1, "func_80038598": 1, "func_80038794": 1,
        "func_80038818": 1, "func_80038BD8": 1, "func_800674C0": 4, "func_80067658": 4,
        "func_80038D6C": 5, "boot_pad_apply_calibration": 1, "func_800030F8": 1, "func_80038C88": 1,
        "func_80038CD4": 1, "func_8004DCC0": 1, "func_80038D20": 1, "func_80067720": 1,
        "func_80006018": 1}),
    "BootLoadInitialAssets": ("boot_loader", 0x98, [], {"osCreateMesgQueue": 3, "func_80074B90": 2,
        "func_80074AB0": 1, "func_80074B40": 1, "func_80066C10": 1, "osCreateThread": 1,
        "osStartThread": 1, "func_80069710": 1, "osSetEventMesg": 2, "func_80074D30": 2,
        "func_80074F90": 1, "func_80008E08": 1, "func_80066D48": 1, "func_8003F304": 1,
        "osRecvMesg": 3, "func_80074DF4": 2, "func_8000A520": 2, "func_8006A0D4": 1,
        "func_800751E4": 1, "func_80075278": 1, "func_80075500": 1, "func_800756B4": 1,
        "func_80006018": 1, "func_8006A910": 3, "func_800028D0": 2, "func_80066F84": 1,
        "func_8006A8B4": 1, "func_80073DD0": 1}),
    "func_80066F84": ("sound_effects", 0x18, [0x80001584, 0x80002A10, 0x800031E0, 0x800081E0,
        0x8001FE0C, 0x80021914, 0x800230C0, 0x80025130, 0x80025178, 0x800254CC, 0x80025514,
        0x800266B4, 0x80027AD0, 0x80028074, 0x80029C40, 0x8002A474, 0x8002A520, 0x8002A850,
        0x8002AF04, 0x8002E718, 0x8002E824, 0x8002EA14, 0x80032240, 0x8003F030, 0x8003F090,
        0x80041DCC, 0x80041E70, 0x80041F54, 0x80042198, 0x800422E8, 0x80042438, 0x80042498,
        0x80042BAC, 0x80052EC8, 0x80052FE8, 0x8005351C, 0x8005354C, 0x800538BC, 0x8005AFEC,
        0x8005C104, 0x80065600, 0x8006597C, 0x8006A850, 0x8006A990, 0x8006AB40, 0x8006AB60,
        0x8006B0DC, 0x8006B10C, 0x8006B2BC, 0x8006B2E4, 0x8006B6B4, 0x8006B7B8, 0x8006B8BC,
        0x8006B9C0, 0x800715AC, 0x800715CC, 0x8007161C, 0x8007163C, 0x8007168C, 0x800716AC,
        0x800716FC, 0x8007171C, 0x80071770, 0x80071798], {"func_80077390": 1, "func_800773B0": 1,
        "func_800773D0": 1, "func_80077430": 2, "func_80077490": 1, "func_800774F0": 1,
        "func_80077550": 1}),
    "func_800670BC": ("sound_effects", 0x18, [0x8000764C, 0x8006B568], {"func_80077390": 1,
        "func_800773B0": 1, "func_800773D0": 1, "func_80077430": 2, "func_80077490": 1,
        "func_800774F0": 1, "func_800775C0": 1}),
    "func_800671F8": ("sound_effects", 0x18, [0x80002B00, 0x800030E0, 0x80024FF0, 0x8002538C,
        0x80026960, 0x8006A6FC], {"func_80077390": 1, "func_800773B0": 1, "func_800773D0": 1,
        "func_80077490": 1, "func_800774F0": 1}),
    "func_800673A0": ("sound_effects", 0x18, [0x80002B5C, 0x800082E4, 0x800082F4, 0x80008304,
        0x80008314, 0x80008354, 0x80008364, 0x8000836C, 0x80008438, 0x80008460, 0x80008488,
        0x800084B0, 0x80008500, 0x80008520, 0x80008538, 0x800250E4, 0x80025480, 0x800255E8,
        0x800662F0, 0x8006AC1C, 0x8006AC2C, 0x8006B2C4, 0x8006B2EC, 0x8006B354, 0x8006B374,
        0x80071778, 0x800717A0], {"func_80077390": 1, "func_800773B0": 1, "func_80077610": 1}),
    "func_80066EB4": ("sound_effects", 0x20, [0x8006616C], {"func_80067428": 1, "func_800673A0": 1,
        "func_80077310": 1, "func_80077360": 1}),
    "func_8003E998": ("circuit_menu", 0x0, [], {}),
    "func_8003EA34": ("circuit_menu", 0x0, [], {}),
    "func_80044E2C": ("circuit_menu", 0x80, [0x800388E0, 0x800389A8, 0x80038A70, 0x80038B30,
        0x80038B60, 0x80038B90, 0x80038BDC, 0x80038C0C, 0x80038C3C, 0x80038D38, 0x800396C0,
        0x80039894, 0x8003A534, 0x8003A71C], {"func_80075278": 1, "func_80076024": 2,
        "func_800751E4": 1}),
    "func_80068390": ("unpack", 0x68, [0x80006054, 0x8000607C, 0x80066180, 0x80066948, 0x8006696C],
        {"func_80008E08": 30}),
    "func_80056318": ("rev_counter", 0x240, [0x8004FF60, 0x800512D0, 0x800515B8], {"func_80075278": 1,
        "func_80076024": 1, "func_8004DB08": 1, "func_8004D468": 2}),
    "func_80060DE4": ("contact_solver", 0xb70, [0x8005DC4C], {"func_80064104": 10, "func_80064F64": 5,
        "func_80062B04": 2, "func_8005EEA0": 2, "func_80062854": 2, "func_8006424C": 3, "func_80064FA8": 2,
        "func_80062C34": 2, "func_8005EBF4": 2, "func_80063A60": 4, "func_80063DF8": 5, "func_8006406C": 7,
        "func_80063F3C": 2, "func_80064184": 2, "func_80063D58": 4, "func_8005FABC": 2, "func_80063AE8": 1,
        "func_80062CFC": 1, "func_80062E9C": 1, "func_80064294": 4, "func_800632C8": 1, "func_8005ED04": 2,
        "func_800636F4": 1, "func_80063810": 1, "func_80063950": 1}),
    "func_80071A10": ("pit_crew", 0x80, [0x8006BFE0, 0x8006C190, 0x8006C474, 0x8006C554, 0x8006C634,
        0x8006C71C, 0x8006C7F8, 0x8006C8D8, 0x8006C9B8, 0x8006CAA0, 0x8006D030, 0x8006D108, 0x8006D1E8,
        0x8006D2D0, 0x8006D3AC, 0x8006D484, 0x8006D564, 0x8006D64C, 0x8006DBA8, 0x8006DD1C, 0x8006DECC,
        0x8006E018, 0x800704FC], {"func_80073A34": 1, "func_80066F84": 10, "func_800673A0": 2,
        "func_80075278": 2, "func_80076024": 1, "func_80072EF8": 1}),
    "func_80045BDC": ("cloth", 0x108, [0x8000C4D0, 0x8000C52C, 0x8000C588, 0x8004420C], {"func_80075720": 6,
        "func_80075730": 3}),
}
UNITS |= HELPERS
SEAMS = {
    "lambo_race_seam": 0x8F000070, "lambo_race_camera_distance": 0x8F000074,
    "lambo_race_camera_view": 0x8F000154, "lambo_race_camera_orbit": 0x8F000158,
    "lambo_race_camera_height": 0x8F000078, "lambo_race_grid_slot": 0x8F00007C,
    "lambo_race_roster": 0x8F000080, "lambo_task_publish": 0x8F000084,
    "lambo_name_save": 0x8F000088, "lambo_name_restore": 0x8F00008C, "osSendMesg_recomp": 0x8F000090,
    "lambo_get_reverse_tracks": 0x8F000094, "lambo_name_seed": 0x8F000098,
    "lambo_arcade_checkpoint_bonus": 0x8F000170, "lambo_skip_copyright_screen": 0x8F000174,
    "lambo_is_pak_automatic": 0x8F000178,
    "lambo_emitter_begin": 0x8F00009C, "lambo_emitter_end": 0x8F0000A0,
    "lambo_get_map_percent": 0x8F0000A4, "lambo_get_digit_texture": 0x8F0000A8,
    "lambo_is_sun_hidden": 0x8F0000AC, "lambo_get_sun_line": 0x8F00015C,
    "lambo_launch_option": 0x8F000134, "lambo_frame_run": 0x8F000138,
    "lambo_music": 0x8F000188, "lambo_music_refresh": 0x8F00018C,
    "lambo_quick_restart": 0x8F000190, "lambo_showroom": 0x8F000194,
    "lambo_mirror_shown": 0x8F000198,
    "lambo_rival_option": 0x8F00019C, "lambo_race_grid_place": 0x8F0001A0,
    "lambo_is_mirrored": 0x8F0001A4, "lambo_lap_record": 0x8F0001A8, "lambo_lap_done": 0x8F0001AC,
    "lambo_car_paint": 0x8F0001B0, "lambo_ghost": 0x8F0001B4, "lambo_watch": 0x8F0001B8,
    "lambo_half_retrace": 0x8F0001BC,
    "lambo_frame_begin": 0x8F0000B0, "lambo_car_card": 0x8F0000B4, "lambo_frame_end": 0x8F0000B8,
    "lambo_mod_boot": 0x8F0000BC, "lambo_pads_read": 0x8F0000C0, "lambo_main_loop_wait": 0x8F0000C4,
    "lambo_is_countdown_frozen": 0x8F0000C8, "lambo_is_race_clock_frozen": 0x8F0000CC,
    "osCreateMesgQueue_recomp": 0x8F0000D0, "osCreateThread_recomp": 0x8F0000D4,
    "osStartThread_recomp": 0x8F0000D8, "osSetEventMesg_recomp": 0x8F0000DC,
    "osRecvMesg_recomp": 0x8F0000E0, "lambo_engine_sound": 0x8F0000E4,
    "lambo_engine_sound_reset": 0x8F0000E8, "lambo_course_step": 0x8F0000EC,
    "lambo_wdc_draw_name": 0x8F0000F0,
    "__osInitialize_common_recomp": 0x8F0000F4,
    "osSetThreadPri_recomp": 0x8F0000F8,
    "osPiStartDma_recomp": 0x8F0000FC,
    "osSetIntMask_recomp": 0x8F000100,
    "osGetThreadPri_recomp": 0x8F000104,
    "osViSetEvent_recomp": 0x8F000108,
    "__osViInit_recomp": 0x8F00010C,
    "osSpTaskLoad_recomp": 0x8F000110,
    "osSpTaskStartGo_recomp": 0x8F000114,
    "osSpTaskYield_recomp": 0x8F000118,
    "osSpTaskYielded_recomp": 0x8F00011C,
    "osAiSetFrequency_recomp": 0x8F000120,
    "osAiSetNextBuffer_recomp": 0x8F000124,
    "osAiGetLength_recomp": 0x8F000128,
    "osSetTimer_recomp": 0x8F00012C,
}
# ROM offsets of the menu item records that hold a button handler's address.
STORED_POINTERS = {"func_800400EC": [0x14A8A4], "func_80041538": [0x14A964],
                   "func_8003E998": [0x149CA4, 0x149E24, 0x149EE4],
                   "func_8003EA34": [0x149CC4, 0x149E44, 0x149F04]}
# Entries whose address the code builds, and where: the start of the main thread.
BUILT_POINTERS = {"BootLoadInitialAssets": [0x80000504]}
# Units documented on a page that is not named after them.
PAGES = {"game_states": "game-states-source", "boot_loader": "game-states-source",
         "sound_effects": "engine-audio"}
JUMP_TABLES = {"func_8003CD84": (0x8008E268, 31)}  # own table, entries
HOST_CALLERS = {"engine_update", "pace_control", "wall_collision", "race_camera", "race_setup", "track_triggers", "object_lists", "field_roster", "track_ground",
                "task_submit", "best_races", "lap_times", "menu_setup", "menu_screens", "skid_marks", "smoke", "sky", "sun_flare",
                "large_font", "minimap", "game_states", "boot_loader", "sound_effects", "circuit_menu"}
JR_RA = 0x03E00008

# test_recovered_evidence.py checks the bodies listed in recovered_bodies.json.
BODIES = {name: ALL_BODIES[name] for name in ALL_BODIES if name in UNITS}

def read(path):
    return (ROOT / path).read_text(encoding="utf-8")


def guest(symbol):
    return read(f"guest/{UNITS[symbol][0]}.c")


class ReplacementWiringTests(unittest.TestCase):
    def test_registry_and_generation_inputs_own_each_complete_body(self):
        registry = {item["symbol"]: item for item in tomllib.loads(read("decompilation.toml"))["replacement"]}
        patches = tomllib.loads(read("lamborghini.us.toml"))["patches"]
        for symbol, (unit, *_) in UNITS.items():
            with self.subTest(symbol=symbol):
                entry = registry[symbol]
                self.assertEqual(entry["status"], "behavioral")
                self.assertEqual(entry["source"], f"guest/{unit}.c")
                page = PAGES.get(unit, "race-helpers-source" if symbol in HELPERS else unit.replace("_", "-") + "-source")
                self.assertEqual(entry["documentation"], f"docs/{page}.md")
                self.assertEqual(patches["ignored"].count(symbol), 1)
                self.assertNotIn(symbol, patches["stubs"])
                self.assertFalse([h for h in patches.get("hook", []) if h.get("func") == symbol])
                self.assertFalse([i for i in patches.get("instruction", []) if i.get("func") == symbol])

    def test_sources_call_only_the_recorded_services(self):
        for symbol, (unit, _, _, calls) in UNITS.items():
            with self.subTest(symbol=symbol):
                owned = {name for name, row in UNITS.items() if row[0] == unit}
                allowed = {name for owner in owned for name in UNITS[owner][3] if name.startswith("func_")}
                called = set(re.findall(r"\b(func_[0-9A-F]{8})\(", expand_services(guest(symbol))))
                if unit == "game_states":
                    called -= {"func_80008ECC"}     # the race launch of the developer warp only
                if unit == "pace_control":          # a stranded driver with a pace of their own goes back to the road
                    called -= {"func_80014100", "func_80014390", "func_80075720"}
                self.assertEqual(called - owned, allowed - owned)
                self.assertEqual(set(BODIES[symbol]["callees"]), set(calls))

    def test_sources_reach_the_runtime_only_through_its_register_adapters(self):
        # A plain os... name links to a native function with other arguments.
        for path in sorted((ROOT / "guest").glob("*.c")):
            with self.subTest(path=path.name):
                calls = re.findall(r"\b(os[A-Z]\w*)\(", path.read_text(encoding="utf-8"))
                self.assertEqual([name for name in calls if not name.endswith("_recomp")], [])

    def test_only_the_listed_units_cross_to_the_host(self):
        symbols, calls = read("guest/symbols.ld"), read("src/lambo_guest_calls.h")
        for name, address in SEAMS.items():
            with self.subTest(name=name):
                self.assertRegex(symbols, rf"(?i)\b{name}\s*=\s*0x{address:08X}\b")
                self.assertIn(name, calls)
        for symbol, (unit, *_) in UNITS.items():
            with self.subTest(symbol=symbol):
                self.assertEqual("lambo_" in guest(symbol), unit in HOST_CALLERS)


@unittest.skipUnless(ROM.exists(), "USA ROM not present")
class BoundaryTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.analysis = BoundaryAnalysis(ROOT / "lamborghini.syms.toml", ROM)
        cls.evidence = {symbol: cls.analysis.evidence_for(symbol) for symbol in UNITS}
        cls.rom = ROM.read_bytes()

    def test_rom_hash_ranges_and_body_digests(self):
        self.assertEqual(hashlib.sha256(self.rom).hexdigest(), ROM_SHA256)
        for symbol, body in BODIES.items():
            with self.subTest(symbol=symbol):
                self.assertEqual(tuple(self.analysis.functions[symbol][:2]), (body["vram"], body["size"]))
                offset = body["vram"] - 0x80000000 + 0xC00
                data = self.rom[offset:offset + body["size"]]
                self.assertEqual(hashlib.sha256(data).hexdigest(), body["sha256"])

    def test_each_range_ends_with_its_return_and_delay_slot(self):
        # Two declared sizes used to drop the delay slot that pops the frame.
        for symbol, body in BODIES.items():
            with self.subTest(symbol=symbol):
                offset = body["vram"] - 0x80000000 + 0xC00
                words = struct.unpack_from(f">{body['size'] // 4}I", self.rom, offset)
                frame = UNITS[symbol][1]
                end = max(i for i, word in enumerate(words) if word == JR_RA)
                self.assertLess(end + 1, len(words))
                if frame:
                    self.assertIn(0x27BD0000 | frame, (words[end - 1], words[end + 1]))
                self.assertFalse(any(words[end + 2:]), "only zero padding may follow the delay slot")

    def test_single_frame_boundaries_have_no_static_escape(self):
        for symbol, (_, frame, _, _) in UNITS.items():
            evidence = self.evidence[symbol]
            if frame:
                self.assertEqual(evidence["prologue"]["frame_size"], frame, symbol)
                self.assertEqual(evidence["terminal_epilogue"]["kind"], "matching_frame", symbol)
                self.assertEqual([r["frame_size"] for r in evidence["return_shapes"]], [frame], symbol)
            else:
                self.assertEqual(evidence["terminal_epilogue"]["kind"], "leaf_return", symbol)
            self.assertEqual([ref["rom_offset"] for ref in evidence["stored_address_refs"]],
                             STORED_POINTERS.get(symbol, []), symbol)
            table, entries = JUMP_TABLES.get(symbol, (0, 0))
            entry, size = self.analysis.functions[symbol][:2]
            for target in struct.unpack_from(f">{entries}I", self.rom, max(table - 0x80000000 + 0xC00, 0)):
                self.assertTrue(entry <= target < entry + size, symbol)
            for key in ("outside_static_targets", "nested_prologues", "jump_table_refs",
                        "tail_call_like_edges"):
                with self.subTest(symbol=symbol, key=key):
                    self.assertEqual(evidence[key], [])
            self.assertEqual(evidence["materialized_pointer_refs"], BUILT_POINTERS.get(symbol, []), symbol)

    def test_static_callers_and_callees(self):
        for symbol, (_, _, callers, calls) in UNITS.items():
            with self.subTest(symbol=symbol):
                evidence = self.evidence[symbol]
                self.assertEqual(list(evidence["direct_jal_callers"]), callers)
                self.assertEqual(Counter(e["target_name"] for e in evidence["direct_jal_edges"]), calls)

    def test_documented_constants_match_the_rom(self):
        # Sources read constants from their original addresses. The comment is
        # documentation, rounded to the digits it shows.
        checked = 0
        for symbol in UNITS:
            for name, kind, address, value in re.findall(
                    r"#define (\w+) (F32|F64)_AT\((0x8008[0-9a-f]{4})u\)\s*/\* (-?[0-9.]+)", guest(symbol)):
                actual = struct.unpack_from(">f" if kind == "F32" else ">d", self.rom,
                                            int(address, 16) - 0x80000000 + 0xC00)[0]
                digits = len(value.partition(".")[2])
                with self.subTest(symbol=symbol, name=name):
                    self.assertAlmostEqual(actual, float(value), delta=0.5001 * 10 ** -digits)
                checked += 1
        self.assertGreater(checked, 40)


if __name__ == "__main__":
    unittest.main()
