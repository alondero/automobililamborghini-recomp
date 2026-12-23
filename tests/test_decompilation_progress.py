"""Decompilation registry, measurement, and generated-report checks."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from tools.build_decompilation_progress import (
    ROOT,
    ReportError,
    build_report,
    load_definition,
    replacement_symbol_list,
)

CONFIG = ROOT / "decompilation.toml"
REPORT = ROOT / "docs" / "decompilation-progress" / "index.html"
EXPECTED_REPLACEMENTS = [
    "func_8006B470",
    "func_8003F40C",
    "func_8003F56C",
    "func_800427D4",
    "func_80019D20",
    "func_8002D37C",
    "func_8000A6C0",
    "func_80050860",
    "func_800030F8",
    "func_8001EC1C",
    "func_80042270",
    "func_80032450",
    "boot_pad_apply_calibration",
    "func_8005AC84",
    "func_8002622C",
    "func_8002AE94",
    "func_80011F70",
    "func_800170C4",
    "func_80009158",
    "func_80028250",
    "func_80038D6C",
    "func_80011710",
    "func_80011ADC",
    "func_80012E7C",
    "func_800131A8",
    "func_80013328",
    "func_80029DCC",
    "func_8002A070",
    "func_8002807C",
    "func_80014D50",
    "func_80037780",
    "func_80037BC0",
    "func_8000637C",
    "func_80010ED4",
    "func_80014100",
    "func_80014390",
    "func_8005A7B0",
    "func_800583B8",
    "func_80058614",
    "func_80058770",
    "func_8006D6C0",
    "func_8006D8A4",
    "func_8006E26C",
    "func_8006E450",
    "func_80070E48",
    "func_800389A4",
    "func_80006018", "func_800256C0", "func_800400EC", "func_800401F0", "func_80041538",
    "func_80025834", "func_8002A228", "func_800657CC", "func_8003CD84",
    "func_800152BC", "func_800165FC", "func_8000F068", "func_800102D8", "func_80036854",
    "func_8004384C", "func_8004C070", "func_80054FFC", "func_80059C2C",
    "func_800028D0", "BootLoadInitialAssets", "func_80066F84", "func_800670BC", "func_800671F8",
    "func_800673A0", "func_80066EB4", "func_8003E998", "func_8003EA34", "func_80044E2C",
    "func_80068390", "func_80056318", "func_80060DE4", "func_80071A10", "func_80045BDC",
    "func_80076870",
    "func_800768B0",
    "func_80078FE8",
    "func_80079468",
    "func_800794B8",
    "func_80079890",
    "func_800798C0",
    "func_8007FCB0",
    "func_8007FD5C",
    "func_8007FDCC",
    "func_8007FEF0",
    "func_8007FF7C",
    "func_800798E4",
    "func_8007991C",
    "func_80079A98",
    "func_80079AF0",
    "func_80079B28",
    "func_80079B88",
    "func_80079BA0",
    "func_80079BD8",
    "func_80080690",
    "func_80080880",
    "func_80067770",
    "func_80067B98",
    "func_80067CF0",
    "func_80067F5C",
    "func_80067FB4",
    "func_80068230",
    "func_8006828C",
    "func_80080040",
    "func_80080128",
    "func_80080270",
    "func_80080300",
    "func_80080390",
    "func_80080430",
    "func_800804C0",
    "func_80080560",
    "func_800805E0",
    "func_80080730",
    "func_80080780",
    "func_80080870",
    "BootMain",
    "BootIdleThread",
    "func_80008E08",
    "func_8000A520",
    "func_8000A5FC",
    "func_80064EEC",
    "func_80064F64",
    "func_80064FA8",
    "func_800651BC",
    "func_800652D0",
    "func_80065344",
    "func_800653C0",
    "func_80065408",
    "func_8006550C",
    "func_800655FC",
    "func_80065678",
    "func_8005ED04",
    "func_8005FF48",
    "func_8005FF9C",
    "func_8006002C",
    "func_80062CFC",
    "func_80062E9C",
    "func_800632C8",
    "func_800636F4",
    "func_80063810",
    "func_80063950",
    "func_80063AE8",
    "func_80064294",
    "func_800644A0",
    "func_8005EBF4",
    "func_8005EEA0",
    "func_8005F12C",
    "func_8005F524",
    "func_80062854",
    "func_80062B04",
    "func_80062C34",
    "func_80063A60",
    "func_80063D58",
    "func_8005E660",
    "func_8005E86C",
    "func_8005F81C",
    "func_8005F874",
    "func_8005F8D0",
    "func_8005FABC",
    "func_8005FB34",
    "func_80060464",
    "func_80064980",
    "func_80065710",
    "func_80063DF8",
    "func_80063E68",
    "func_80063ED8",
    "func_80063F3C",
    "func_8006406C",
    "func_80064104",
    "func_80064128",
    "func_80064150",
    "func_80064184",
    "func_8006424C",
    "func_80064DE0",
    "func_800740E0",
    "func_80079950",
    "func_8007E490",
    "func_8007ED10",
    "func_8007EE98",
    "func_8007F200",
    "func_8007F240",
    "func_8007F280",
    "func_80086110",
    "func_80086510",
    "func_80008E90",
    "func_80008ECC",
    "func_80009008",
    "func_80011F68",
    "func_80013198",
    "func_800131A0",
    "func_80013320",
    "func_800140F8",
    "func_80014D48",
    "func_800152B4",
    "func_800165F4",
    "func_80038490",
    "func_8003E690",
    "func_8003E6C8",
    "func_8003EA2C",
    "func_8003EAC8",
    "func_8003EB14",
    "func_8003EB60",
    "func_8003EC14",
    "func_8003EC50",
    "func_8003ECCC",
    "func_8003ED48",
    "func_8003EDC8",
    "func_8003EE48",
    "func_8003EE88",
    "func_8003EEC8",
    "func_8003F2FC",
    "func_8003F3D4",
    "func_8003F564",
    "func_8003F6C4",
    "func_8003FD38",
    "func_8003FD6C",
    "func_8003FE90",
    "func_8003FFB8",
    "func_80040040",
    "func_80040858",
    "func_80040860",
    "func_800414B8",
    "func_8004EEC0",
    "func_8004EF04",
    "func_80064148",
    "func_80064FA0",
    "func_8006827C",
    "func_80068284",
    "func_8006A908",
    "func_8006ABC0",
    "func_8006ABC8",
    "func_8006ABD0",
    "func_800746E4",
    "func_800746EC",
    "func_800746F4",
    "func_800746FC",
    "func_8007698C",
    "func_80076994",
    "func_80077020",
    "func_80077028",
    "func_800777E8",
    "func_80078FE0",
    "func_80079A90",
    "func_80075720",
    "func_80075730",
    "func_800758F0",
    "func_80075C30",
    "func_8007FC20",
    "func_80073A34",
    "func_80075190",
    "func_800751E4",
    "func_80075230",
    "func_80075278",
    "func_800752D0",
    "func_80075500",
    "func_80075560",
    "func_800756B4",
    "func_80075E90",
    "func_80076024",
    "func_80076080",
    "func_80076338",
    "func_800763B0",
    "func_800767F0",
    "func_8007F830",
    "func_8007F930",
    "func_8007F9B8",
    "func_8007F9E8",
    "func_8003E680",
    "func_8003E698",
    "func_8003E6D0",
    "func_8003E704",
    "func_8003E738",
    "func_8003E778",
    "func_8003E7B8",
    "func_8003E7E0",
    "func_8003E874",
    "func_8003E8A8",
    "func_8003E8DC",
    "func_8003E910",
    "func_8003E940",
    "func_8003EAD0",
    "func_8003EB1C",
    "func_8003EB68",
    "func_8003EB98",
    "func_8003EBCC",
    "func_8003EC1C",
    "func_8003EC58",
    "func_8003ECD4",
    "func_8003ED50",
    "func_8003EDD0",
    "func_8003EE50",
    "func_8003EE90",
    "func_8003EED0",
    "func_8003F138",
    "func_8003F304",
    "func_8003F3DC",
    "func_8003F6CC",
    "func_8003F778",
    "func_8003F7A0",
    "func_8003F7C8",
    "func_8003F7F0",
    "func_8003F8A4",
    "func_8003F944",
    "func_8003F9DC",
    "func_8003FA78",
    "func_8003FB34",
    "func_8003FBE4",
    "func_8003FC50",
    "func_8003FCB0",
    "func_8003FD40",
    "func_8003FD74",
    "func_8003FE98",
    "func_8003FFC0",
    "func_80040048",
    "func_800414C0",
    "func_8004177C",
    "func_800419E0",
    "func_80041BB4",
    "func_80041BE4",
    "func_8004CCB4",
    "func_8004D468",
    "func_8004D734",
    "func_8004DB08",
    "func_800486D8",
    "func_80049024",
    "func_80049894",
    "func_8004A25C",
    "func_8004A9B8",
    "func_8004AC90",
    "func_8004AFD8",
    "func_80066C10",
    "func_80066D48",
    "func_80067328",
    "func_80067428",
    "func_800674C0",
    "func_80067630",
    "func_80067658",
    "func_800676B4",
    "func_80067720",
    "func_80074D30",
    "func_80074DF4",
    "func_80074E9C",
    "func_8007ADE4",
    "func_8007AF60",
    "func_80083EFC",
    "func_80083F70",
    "func_8008418C",
    "func_80084D60",
    "func_80084E10",
    "func_80084EE0",
    "func_800850E4",
    "func_80069710",
    "func_80069E7C",
    "func_80069ED8",
    "func_80069F44",
    "func_8006A05C",
    "func_8006A0D4",
    "func_8006A22C",
    "func_8006A4BC",
    "func_8006A684",
    "func_8004EC98",
    "func_8004ED64",
    "func_8004EE54",
    "func_8004EE90",
    "func_8004EEC8",
    "func_8004EF0C",
    "func_8004F5F0",
    "func_8004FBDC",
    "func_8004FE54",
    "func_80050274",
    "func_800506C8",
    "func_80050778",
    "func_8007B130",
    "func_8007B1F0",
    "func_8007B340",
    "func_8007B490",
    "func_8007BDE0",
    "func_8007BFA0",
    "func_8007C424",
    "func_8007C688",
    "func_8007C750",
    "func_8007C84C",
    "func_8007CC50",
    "func_8007CF30",
    "func_8007D168",
    "func_8004DCC0",
    "func_8004DDE8",
    "func_8007A8A0",
    "func_8007B780",
    "func_8007B9E0",
    "func_80083210",
    "func_8008326C",
    "func_800832D4",
    "func_800836EC",
    "func_80083884",
    "func_80083AE0",
    "func_80083BDC",
    "func_80084300",
    "func_800849C4",
    "func_80084B78",
    "func_8006AB20",
    "func_8006EC64",
    "func_8006FC68",
    "func_800717E0",
    "func_8006CA74",
    "func_8006CEC8",
    "func_8006DA84",
    "func_8006E630",
    "func_8006E968",
    "func_80070FF8",
    "func_80071148",
    "func_800716B8",
    "func_80072EF8",
    "func_8006ABD8",
    "func_8006AE7C",
    "func_8006B320",
    "func_80014AC0",
    "func_80037F5C",
    "func_800139DC",
    "func_80013F88",
    "func_80031960",
    "func_80031998",
    "func_80058464",
    "func_80058530",
    "func_80058C48",
    "func_80059564",
    "func_80040868",
    "func_80041C14",
    "func_80041E04",
    "func_8005464C",
    "func_8005482C",
    "func_80054BCC",
    "func_8007A170",
    "func_8007A368",
    "func_8007A438",
    "func_8007A530",
    "func_8007A6D0",
    "func_8007A7CC",
    "func_8007F6C0",
    "func_8007F710",
    "func_8007F754",
    "func_80083100",
    "func_80015044",
    "func_80015E90",
    "func_800161AC",
    "func_80077030",
    "func_80077228",
    "func_80078FA0",
    "func_80078FBC",
    "func_80078FD8",
    "func_80079034",
    "func_800791B8",
    "func_800792D8",
    "func_800793BC",
    "func_80079410",
    "func_800794E8",
    "func_80077660",
    "func_800776B4",
    "func_80077734",
    "func_800777F0",
    "func_80077814",
    "func_8007789C",
    "func_800779C8",
    "func_80077A70",
    "func_80077AE0",
    "func_80077BBC",
    "func_80077C34",
    "func_80077C7C",
    "func_80077CF0",
    "func_80077D60",
    "func_80077E5C",
    "func_8007867C",
    "func_80078CA0",
    "func_80078DA4",
    "func_80078E14",
    "func_800795C0",
    "func_80079600",
    "func_80079640",
    "func_80079680",
    "func_800796C0",
    "func_800796F0",
    "func_80076910",
    "func_8007699C",
    "func_80076EE4",
    "func_80077124",
    "func_80077270",
    "func_80077310",
    "func_80077360",
    "func_80077390",
    "func_800773B0",
    "func_800773D0",
    "func_80077430",
    "func_80077490",
    "func_800774F0",
    "func_80077550",
    "func_800775C0",
    "func_80077610",
    "func_80080C40",
    "func_80080CE0",
    "func_80086A30",
    "func_80086AD8",
    "func_80086B90",
    "func_80086D18",
    "func_80086EA4",
    "func_800870C8",
    "func_80087324",
    "func_8008733C",
    "func_80080B9C",
    "func_80082160",
    "func_80082188",
    "func_80082274",
    "func_80082354",
    "func_80082524",
    "func_800827BC",
    "func_8008286C",
    "func_80079E70",
    "func_80081120",
    "func_80080980",
    "func_800809C4",
    "func_80080A18",
    "func_80080A6C",
    "func_80080AF4",
    "func_800811C0",
    "func_800811F0",
    "func_80081310",
    "func_800814E4",
    "func_80081890",
    "func_800819BC",
    "func_80081E60",
    "func_80081F4C",
    "func_80082DC0",
    "func_80082DF0",
    "func_80082ED0",
    "func_80082F04",
    "func_80086990",
    "func_80086A10",
    "func_80074380",
    "func_800743D0",
    "func_80074470",
    "func_80074654",
    "func_80074704",
    "func_80074884",
    "func_80074AB0",
    "func_80074AB8",
    "func_80074B40",
    "func_80074B90",
    "func_80038110",
    "func_800383A8",
    "func_80038498",
    "func_80038520",
    "func_80038598",
    "func_80038794",
    "func_80038818",
    "func_80038BD8",
    "func_80038C88",
    "func_80038CD4",
    "func_80038D20",
    "func_800454DC",
    "func_80073DD0",
    "func_80075C60",
    "func_80082F90",
    "func_8007DD80",
    "func_8007DDAC",
    "func_8007DDE8",
    "func_8007DE24",
    "func_8007DE50",
    "func_8007DE8C",
    "func_8007DEE8",
    "func_8007DF18",
    "func_8007DF78",
    "func_8007E014",
]
EXPECTED_REFERENCES = [
    "osAiSetFrequency",
    "osAiSetNextBuffer",
    "osAiGetLength",
    "func_80080950",
    "func_80079720",
    "func_8007FFF0",
    "func_80075A60",
    "func_80075CD0",
    "func_8007DC40",
    "func_8007F2D0",
    "osPiStartDma",
    "func_8007DD20",
    "func_8007E2A0",
    "func_8007E390",
    "func_8007E4E0",
    "func_8007E524",
    "func_8007E570",
    "func_8007E650",
    "func_8007E880",
    "func_8007FAA0",
    "func_8007FBF0",
    "func_80085F70",
    "func_80085FD0",
    "func_80086020",
    "func_80086070",
    "func_800860C0",
    "func_80085290",
    "func_80085934",
    "func_80085A1C",
    "func_8007D330",
    "func_8007D95C",
    "func_8007DA5C",
    "func_8007DAA4",
    "func_8007DAB4",
    "osSpTaskYielded",
    "func_8007F300",
    "osSpTaskLoad",
    "osSpTaskStartGo",
    "func_8007F5F0",
    "osSpTaskYield",
    "func_80086530",
    "func_80086850",
    "func_80086860",
    "func_800868A0",
    "func_80086930",
    "func_80086960",
    "func_8007E0E0",
    "func_8007E100",
    "osSetIntMask",
    "func_8007E040",
    "func_80086540",
    "osCreateMesgQueue",
    "osSetEventMesg",
    "osRecvMesg",
    "osSendMesg",
    "__osSetSR",
    "func_8007D270",
    "func_8007D280",
    "func_80086520",
    "func_80087680",
    "func_8006A7A0",
    "func_8006A82C",
    "func_8006A8B4",
    "func_8006A910",
    "func_8007D290",
    "func_8007D2E0",
    "func_80085260",
    "func_8007AB10",
    "func_8007AC78",
    "func_8007F780",
    "BootClearDMATable",
    "__osInitialize_common",
    "osCreateThread",
    "osStartThread",
    "osSetThreadPri",
    "func_8007E260",
    "osGetThreadPri",
    "func_80085B10",
    "osSetTimer",
    "func_8008619C",
    "func_80086314",
    "func_80086388",
    "func_80074F90",
    "func_8007DCC0",
    "func_80080890",
    "__osViInit",
    "osViSetEvent",
    "func_80085C10",
]
EXPECTED_ABSORBED = {
    "func_800577B8": "func_80056318",
    "func_80057864": "func_80056318",
    "func_80057930": "func_80056318",
    "func_80057A14": "func_80056318",
    "func_80057B70": "func_80056318",
    "func_80058048": "func_80056318",
    "func_80047AD8": "func_80045BDC",
    "func_80048424": "func_80045BDC",
    "func_800670F0": "func_800670BC",
    "func_80044FDC": "func_80044E2C",
    "func_8002A294": "func_8002A228",
    "func_8003DD40": "func_8003CD84",
    "func_8005A084": "func_80059C2C",
    "func_80055718": "func_80054FFC",
    "func_8004C0B4": "func_8004C070",
    "func_8004C868": "func_8004C070",
    "func_8004CB34": "func_8004C070",
    "func_8004422C": "func_8004384C",
    "func_800448DC": "func_8004384C",
    "func_80036B80": "func_80036854",
    "func_80036FC0": "func_80036854",
    "func_8003735C": "func_80036854",
    "func_80037510": "func_80036854",
    "func_8003F5F0": "func_8003F56C",
    "func_80042C4C": "func_800427D4",
    "func_8001E01C": "func_80019D20",
    "func_80035C54": "func_80032450",
    "func_80008208": "boot_pad_apply_calibration",
    "func_80008290": "boot_pad_apply_calibration",
    "func_800082CC": "boot_pad_apply_calibration",
    "func_80008408": "boot_pad_apply_calibration",
    "func_80008558": "boot_pad_apply_calibration",
    "func_8005DA60": "func_8005AC84",
    "func_8005DC6C": "func_8005AC84",
    "func_8005DFF4": "func_8005AC84",
    "func_8005E104": "func_8005AC84",
    "func_8005E2A0": "func_8005AC84",
    "func_8005E52C": "func_8005AC84",
    "func_80027650": "func_8002622C",
    "func_8002C77C": "func_8002AE94",
    "func_80012728": "func_80011F70",
    "func_800291CC": "func_80028250",
    "func_80029470": "func_80028250",
    "func_80029628": "func_80028250",
    "func_8003C184": "func_80038D6C",
    "func_80013388": "func_80013328",
    "func_80013500": "func_80013328",
    "func_80013790": "func_80013328",
    "func_800377A8": "func_80037780",
    "func_80037898": "func_80037780",
    "func_80037DA4": "func_80037BC0",
    "func_80010EDC": "func_80010ED4",
    "func_80011370": "func_80010ED4",
    "func_80014150": "func_80014100",
    "func_80014444": "func_80014390",
    "func_80058964": "func_80058770",
    "func_8006D850": "func_8006D6C0",
    "func_8006DA30": "func_8006D8A4",
    "BootInitSegmentTable": "BootMain",
    "func_80013EC0": "func_800139DC",
    "func_80015290": "func_80015044",
    "func_800164C4": "func_800161AC",
    "func_8003FC68": "func_8003FC50",
    "func_80041BD4": "func_80041BB4",
    "func_80048C94": "func_800486D8",
    "func_8004965C": "func_80049024",
    "func_80049DB8": "func_80049894",
    "func_8004A090": "func_80049894",
    "func_8004A3D8": "func_8004A25C",
    "func_8004CF08": "func_8004CCB4",
    "func_8004D1E8": "func_8004CCB4",
    "func_8004FC60": "func_8004FBDC",
    "func_8005902C": "func_80058C48",
    "func_80059BB0": "func_80059564",
    "func_8005E924": "func_8005E86C",
    "func_8005EC1C": "func_8005EBF4",
    "func_8005EC74": "func_8005EBF4",
    "func_8005ECD0": "func_8005EBF4",
    "func_8005EEBC": "func_8005EEA0",
    "func_8005EF34": "func_8005EEA0",
    "func_8005F864": "func_8005F81C",
    "func_800601E4": "func_8006002C",
    "func_80062C10": "func_80062B04",
    "func_80062D50": "func_80062CFC",
    "func_80062E60": "func_80062CFC",
    "func_80062EE8": "func_80062E9C",
    "func_80063158": "func_80062E9C",
    "func_800631F8": "func_80062E9C",
    "func_8006333C": "func_800632C8",
    "func_8006346C": "func_800632C8",
    "func_80063504": "func_800632C8",
    "func_80063550": "func_800632C8",
    "func_80063584": "func_800632C8",
    "func_8006364C": "func_800632C8",
    "func_80063694": "func_800632C8",
    "func_800638A0": "func_80063810",
    "func_80063D80": "func_80063D58",
    "func_800642EC": "func_80064294",
    "func_80064364": "func_80064294",
    "func_800643A8": "func_80064294",
    "func_800645BC": "func_800644A0",
    "func_800646D0": "func_800644A0",
    "func_80064744": "func_800644A0",
    "func_80064808": "func_800644A0",
    "func_8006490C": "func_800644A0",
    "func_8006735C": "func_80067328",
    "func_8006768C": "func_80067658",
    "func_80067790": "func_80067770",
    "func_8006A720": "func_8006A684",
    "func_8006A870": "func_8006A82C",
    "func_8006CAC0": "func_8006CA74",
    "func_8006CCA4": "func_8006CA74",
    "func_8006CE84": "func_8006CA74",
    "func_8006F068": "func_8006EC64",
    "func_80070248": "func_8006FC68",
    "func_800703F8": "func_8006FC68",
    "func_80070AB8": "func_8006FC68",
    "func_80070BE0": "func_8006FC68",
    "func_80070E10": "func_8006FC68",
    "func_80073A54": "func_80073A34",
    "func_80073F40": "osCreateThread",
    "func_800740C0": "osStartThread",
    "func_8007429C": "osSetThreadPri",
    "func_80074450": "func_800743D0",
    "func_80074590": "func_80074470",
    "func_800745E4": "func_80074470",
    "func_80074678": "func_80074654",
    "func_800746D0": "func_80074654",
    "func_80074900": "func_80074884",
    "func_80074960": "func_80074884",
    "func_80074CF0": "osSetEventMesg",
    "func_80074E60": "func_80074DF4",
    "func_80074EE0": "func_80074E9C",
    "func_80075030": "func_80074F90",
    "func_80075060": "osRecvMesg",
    "func_800750D0": "osRecvMesg",
    "func_80075180": "osRecvMesg",
    "func_80075290": "func_80075278",
    "func_80075424": "func_800752D0",
    "func_80075480": "func_800752D0",
    "func_80075738": "func_80075730",
    "func_800757B0": "func_80075730",
    "func_80075BF0": "osSendMesg",
    "func_80075D10": "func_80075CD0",
    "func_800762E4": "func_80076080",
    "func_80076430": "func_800763B0",
    "func_80076524": "func_800763B0",
    "func_80076670": "func_800763B0",
    "func_80076710": "func_800763B0",
    "func_80076760": "func_800763B0",
    "func_80076790": "func_800763B0",
    "func_800767B0": "func_800763B0",
    "func_800767D0": "func_800763B0",
    "func_80076830": "func_800767F0",
    "func_80076890": "func_80076870",
    "func_800768F0": "func_800768B0",
    "func_80076EE0": "func_8007699C",
    "func_80077160": "func_80077124",
    "func_8007725C": "func_80077228",
    "func_80078214": "func_80077E5C",
    "func_800785B8": "func_80077E5C",
    "func_80078DD0": "func_80078DA4",
    "func_80079570": "func_800794E8",
    "func_80079930": "func_8007991C",
    "func_80079AD0": "func_80079A98",
    "func_80079BCC": "func_80079BA0",
    "func_80079CA0": "func_80079BD8",
    "func_80079F10": "func_80079E70",
    "func_8007A078": "func_80079E70",
    "func_8007A1E4": "func_8007A170",
    "func_8007A360": "func_8007A170",
    "func_8007A740": "func_8007A6D0",
    "func_8007A890": "func_8007A7CC",
    "func_8007AB80": "func_8007AB10",
    "func_8007ADE0": "func_8007AC78",
    "func_8007B1E0": "func_8007B130",
    "func_8007B3A0": "func_8007B340",
    "func_8007D2E8": "func_8007D2E0",
    "func_8007D440": "func_8007D330",
    "func_8007D4E0": "func_8007D330",
    "func_8007D500": "func_8007D330",
    "func_8007D520": "func_8007D330",
    "func_8007D660": "func_8007D330",
    "func_8007D874": "func_8007D330",
    "func_8007D890": "func_8007D330",
    "func_8007D950": "func_8007D330",
    "func_8007DA50": "func_8007D95C",
    "func_8007E110": "func_8007E100",
    "func_8007E470": "func_8007E390",
    "func_8007ED30": "func_8007ED10",
    "func_8007F0B0": "osViSetEvent",
    "func_8007F1CC": "osSpTaskYielded",
    "func_8007F2F0": "func_8007F2D0",
    "func_8007F37C": "func_8007F300",
    "func_8007F3F0": "func_8007F300",
    "func_8007F700": "func_8007F6C0",
    "func_8007F790": "func_8007F780",
    "func_8007F9E0": "func_8007F9B8",
    "func_8007FA90": "func_8007F9E8",
    "func_8007FC70": "func_8007FC20",
    "func_8007FC80": "func_8007FC20",
    "func_8007FC90": "func_8007FC20",
    "func_8007FD50": "func_8007FCB0",
    "func_8007FD80": "func_8007FD5C",
    "func_8007FDC4": "func_8007FD5C",
    "func_8007FEF4": "func_8007FEF0",
    "func_8007FF9C": "func_8007FF7C",
    "func_800805C0": "func_80080560",
    "func_80080710": "func_80080690",
    "func_80080C90": "func_80080C40",
    "func_80081260": "func_800811F0",
    "func_80081588": "func_800814E4",
    "func_80081674": "func_800814E4",
    "func_80081754": "func_800814E4",
    "func_80081924": "func_80081890",
    "func_800821C0": "func_80082188",
    "func_800822D0": "func_80082274",
    "func_80082390": "func_80082354",
    "func_80082420": "func_80082354",
    "func_80082500": "func_80082354",
    "func_80082610": "func_80082524",
    "func_8008266C": "func_80082524",
    "func_800826D4": "func_80082524",
    "func_80082EE0": "func_80082ED0",
    "func_80082FDC": "func_80082F90",
    "func_800832FC": "func_800832D4",
    "func_80083370": "func_800832D4",
    "func_8008358C": "func_800832D4",
    "func_80083700": "func_800836EC",
    "func_80084210": "func_8008418C",
    "func_800842E0": "func_8008418C",
    "func_80084D34": "func_80084B78",
    "func_80084E1C": "func_80084E10",
    "func_80084F10": "func_80084EE0",
    "func_80085010": "func_80084EE0",
    "func_80085940": "func_80085934",
    "func_80085C50": "func_80085C10",
    "func_80085C60": "func_80085C10",
    "func_80085CA0": "func_80085C10",
    "func_80085D30": "func_80085C10",
    "func_80085D60": "func_80085C10",
    "func_80085D90": "func_80085C10",
    "func_80085E10": "func_80085C10",
    "func_80085E30": "func_80085C10",
    "func_80085ED8": "func_80085C10",
    "func_80085F90": "func_80085F70",
    "func_80086118": "func_80086110",
    "func_800862A4": "func_8008619C",
    "func_80086A80": "func_80086A30",
    "osCreatePiManager": "func_800740E0",
}


class RegistryTests(unittest.TestCase):
    def test_registry_is_valid_and_lists_the_current_complete_replacements(self):
        definition = load_definition(CONFIG)
        self.assertEqual(definition["schema_version"], 1)
        self.assertEqual(replacement_symbol_list(CONFIG), EXPECTED_REPLACEMENTS)
        for entry in definition["replacement"]:
            with self.subTest(symbol=entry["symbol"]):
                self.assertTrue((ROOT / entry["source"]).is_file())
                self.assertTrue((ROOT / entry["documentation"]).is_file())
                self.assertIn(entry["status"], {"behavioral", "matching"})

    def test_generation_scripts_consume_the_same_primary_symbols(self):
        sys.path.insert(0, str(ROOT / "scripts"))
        self.addCleanup(lambda: sys.path.remove(str(ROOT / "scripts")))
        import gen_jp_syms_toml
        import gen_syms_toml

        self.assertEqual(gen_syms_toml.load_guest_source_replacements(), EXPECTED_REPLACEMENTS)
        self.assertEqual(set(gen_jp_syms_toml.USA_ONLY_SOURCE_REPLACEMENTS), set(EXPECTED_REPLACEMENTS))

    def test_usa_generation_ignores_the_replaced_original_bodies(self):
        import tomllib

        config = tomllib.loads((ROOT / "lamborghini.us.toml").read_text(encoding="utf-8"))
        self.assertEqual(len(config["patches"]["ignored"]), len(set(config["patches"]["ignored"])))
        self.assertEqual(len(config["patches"]["stubs"]), len(set(config["patches"]["stubs"])))
        ignored = set(config["patches"]["ignored"])
        stubs = set(config["patches"]["stubs"])
        for name in EXPECTED_REPLACEMENTS:
            with self.subTest(symbol=name):
                self.assertIn(name, ignored)
                self.assertNotIn(name, stubs)

    def test_reference_source_is_listed_and_not_linked(self):
        definition = load_definition(CONFIG)
        self.assertEqual([entry["symbol"] for entry in definition["reference"]], EXPECTED_REFERENCES)
        self.assertFalse(set(EXPECTED_REFERENCES) & set(EXPECTED_REPLACEMENTS))
        for entry in definition["reference"]:
            with self.subTest(symbol=entry["symbol"]):
                self.assertTrue(entry["source"].startswith("guest/os/"))

    def test_absorbed_split_fragments_are_explicit(self):
        definition = load_definition(CONFIG)
        actual = {
            absorbed: entry["symbol"]
            for table in ("replacement", "reference")
            for entry in definition[table]
            for absorbed in entry.get("absorbs", [])
        }
        self.assertEqual(actual, EXPECTED_ABSORBED)

    def test_absorbed_split_fragments_are_ignored_not_stale_stubs(self):
        import tomllib

        config = tomllib.loads((ROOT / "lamborghini.us.toml").read_text(encoding="utf-8"))
        stubs = set(config["patches"]["stubs"])
        ignored = set(config["patches"]["ignored"])
        force_names = {
            line.split("#", 1)[0].strip().split()[0]
            for line in (ROOT / "force_stub.txt").read_text(encoding="utf-8").splitlines()
            if line.split("#", 1)[0].strip()
        }
        for absorbed in EXPECTED_ABSORBED:
            with self.subTest(absorbed=absorbed):
                # The recompiler drops a fragment that carries a library name by itself.
                if not absorbed.startswith("os"):
                    self.assertIn(absorbed, ignored)
                self.assertNotIn(absorbed, stubs)
                self.assertNotIn(absorbed, force_names)

    def test_invalid_status_is_rejected(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "bad.toml"
            path.write_text(
                (CONFIG.read_text(encoding="utf-8")).replace('status = "behavioral"', 'status = "partial"', 1),
                encoding="utf-8",
            )
            with self.assertRaisesRegex(ReportError, "status must be one of"):
                load_definition(path)


class ReportTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.report, cls.output, cls.documentation, cls.root = build_report(CONFIG)

    def test_current_progress_totals_are_recomputed_from_inputs(self):
        totals = self.report["totals"]
        self.assertEqual(totals["declaredFunctions"], 914)
        self.assertEqual(totals["absorbedFunctions"], 250)
        self.assertEqual(totals["functions"], 664)
        self.assertEqual(totals["sourceFunctions"], 664)
        self.assertEqual(totals["linkedFunctions"], 576)
        self.assertEqual(totals["matchingFunctions"], 23)
        self.assertEqual(totals["matchingBytes"], 4528)
        self.assertEqual(totals["declaredBytes"], 653436)
        self.assertEqual(totals["duplicatedDeclaredBytes"], 103892)
        self.assertEqual(totals["uniqueCodeBytes"], 549544)
        self.assertEqual(totals["sectionBytes"], 550544)
        self.assertEqual(totals["sourceBytes"], 549544)
        self.assertEqual(totals["linkedBytes"], 530108)
        self.assertEqual(totals["unclassifiedBytes"], 1000)
        self.assertEqual(totals["mixedSourceBytes"], 0)
        self.assertAlmostEqual(totals["functionPercent"], 100)
        self.assertAlmostEqual(totals["sourcePercent"], 100)

    def test_absorbed_fragments_do_not_steal_area_or_count_as_remaining(self):
        functions = {function["name"]: function for function in self.report["functions"]}
        for absorbed, owner in EXPECTED_ABSORBED.items():
            with self.subTest(absorbed=absorbed):
                self.assertEqual(functions[absorbed]["status"], "absorbed")
                self.assertEqual(functions[absorbed]["absorbedBy"], owner)
                self.assertFalse(functions[absorbed]["tracked"])
                self.assertEqual(functions[absorbed]["weight"], 0)
        for name in EXPECTED_REPLACEMENTS:
            with self.subTest(source=name):
                self.assertEqual(functions[name]["weight"], functions[name]["size"])

    def test_memory_and_weight_cover_unique_code_without_double_counting(self):
        totals = self.report["totals"]
        memory_total = sum(segment["size"] for segment in self.report["memory"])
        self.assertEqual(memory_total, totals["sectionBytes"])
        self.assertAlmostEqual(
            sum(function["weight"] for function in self.report["functions"]),
            totals["uniqueCodeBytes"],
            places=2,
        )
        state_sizes = {}
        for segment in self.report["memory"]:
            state_sizes[segment["state"]] = state_sizes.get(segment["state"], 0) + segment["size"]
        recovered = sum(state_sizes[state] for state in ("source", "reference", "matching"))
        self.assertEqual(recovered, totals["sourceBytes"])
        self.assertEqual(state_sizes["source"], totals["linkedBytes"])
        self.assertEqual(set(state_sizes), {"source", "reference", "matching", "unclassified"})
        self.assertNotIn("mixed-source", state_sizes)

    def test_multiple_sections_are_supported_for_reuse(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "docs").mkdir()
            (root / "docs" / "decompilation.md").write_text("# fixture\n", encoding="utf-8")
            (root / "symbols.toml").write_text(
                """[[section]]
name = ".text"
rom = 0x1000
vram = 0x80000400
size = 0x100
functions = [
    { name = "one", vram = 0x80000400, size = 0x40 },
]

[[section]]
name = ".overlay"
rom = 0x2000
vram = 0x80000400
size = 0x100
functions = [
    { name = "two", vram = 0x80000400, size = 0x40 },
]
""",
                encoding="utf-8",
            )
            (root / "recompile.toml").write_text("[patches]\nstubs = []\nignored = []\n", encoding="utf-8")
            (root / "decompilation.toml").write_text(
                """schema_version = 1
[project]
name = "Fixture"
target = "Fixture target"
method = "Fixture method"
symbols = "symbols.toml"
recompile_config = "recompile.toml"
documentation = "docs/decompilation.md"
[report]
output = "docs/progress/index.html"
title = "Fixture progress"
[[replacement]]
symbol = "one"
label = "One"
unit = "fixture"
status = "behavioral"
source = "one.c"
documentation = "docs/decompilation.md"
verification = "fixture oracle"

[[replacement]]
symbol = "two"
label = "Two"
unit = "fixture"
status = "behavioral"
source = "two.c"
documentation = "docs/decompilation.md"
verification = "fixture oracle"
""",
                encoding="utf-8",
            )
            (root / "one.c").write_text("void one(void) {}\n", encoding="utf-8")
            (root / "two.c").write_text("void two(void) {}\n", encoding="utf-8")
            report, output, documentation, project_root = build_report(root / "decompilation.toml")
            self.assertEqual(len(report["sections"]), 2)
            self.assertEqual(report["totals"]["sourceBytes"], 0x80)
            self.assertEqual(report["totals"]["uniqueCodeBytes"], 0x80)
            self.assertEqual(output, (root / "docs" / "progress" / "index.html").resolve())
            self.assertEqual(project_root, root.resolve())

            bad = root / "bad.toml"
            bad.write_text(
                (root / "decompilation.toml").read_text(encoding="utf-8").replace(
                    'source = "one.c"', 'source = "missing.c"', 1
                ),
                encoding="utf-8",
            )
            with self.assertRaisesRegex(ReportError, "replacement source does not exist"):
                build_report(bad)

            outside = root / "outside.toml"
            outside.write_text(
                (root / "decompilation.toml").read_text(encoding="utf-8").replace(
                    'symbols = "symbols.toml"', 'symbols = "../symbols.toml"', 1
                ),
                encoding="utf-8",
            )
            with self.assertRaisesRegex(ReportError, "escapes the decompilation project"):
                build_report(outside)

            (root / "duplicate-symbols.toml").write_text(
                (root / "symbols.toml").read_text(encoding="utf-8").replace(
                    'name = ".overlay"', 'name = ".text"', 1
                ),
                encoding="utf-8",
            )
            duplicate = root / "duplicate.toml"
            duplicate.write_text(
                (root / "decompilation.toml").read_text(encoding="utf-8").replace(
                    'symbols = "symbols.toml"', 'symbols = "duplicate-symbols.toml"', 1
                ),
                encoding="utf-8",
            )
            with self.assertRaisesRegex(ReportError, "duplicate section name"):
                build_report(duplicate)

    def test_generated_report_is_current_and_self_contained(self):
        result = subprocess.run(
            [sys.executable, "tools/build_decompilation_progress.py", "--check"],
            cwd=ROOT,
            text=True,
            capture_output=True,
            check=False,
        )
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        html = REPORT.read_text(encoding="utf-8")
        self.assertIn("const REPORT = ", html)
        self.assertNotIn("<script src=", html)
        self.assertNotIn("<link rel=\"stylesheet\"", html)
        self.assertIn("Input digest ", html)


if __name__ == "__main__":
    unittest.main()
