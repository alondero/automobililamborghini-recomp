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
static unsigned entries[575], returns[575];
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
HOOK(func_80064EEC, 76)
HOOK(func_80064F64, 77)
HOOK(func_80064FA8, 78)
HOOK(func_800651BC, 79)
HOOK(func_800652D0, 80)
HOOK(func_80065344, 81)
HOOK(func_800653C0, 82)
HOOK(func_80065408, 83)
HOOK(func_8006550C, 84)
HOOK(func_800655FC, 85)
HOOK(func_80065678, 86)
HOOK(func_8005ED04, 87)
HOOK(func_8005FF48, 88)
HOOK(func_8005FF9C, 89)
HOOK(func_8006002C, 90)
HOOK(func_80062CFC, 91)
HOOK(func_80062E9C, 92)
HOOK(func_800632C8, 93)
HOOK(func_800636F4, 94)
HOOK(func_80063810, 95)
HOOK(func_80063950, 96)
HOOK(func_80063AE8, 97)
HOOK(func_80064294, 98)
HOOK(func_800644A0, 99)
HOOK(func_8005EBF4, 100)
HOOK(func_8005EEA0, 101)
HOOK(func_8005F12C, 102)
HOOK(func_8005F524, 103)
HOOK(func_80062854, 104)
HOOK(func_80062B04, 105)
HOOK(func_80062C34, 106)
HOOK(func_80063A60, 107)
HOOK(func_80063D58, 108)
HOOK(func_8005E660, 109)
HOOK(func_8005E86C, 110)
HOOK(func_8005F81C, 111)
HOOK(func_8005F874, 112)
HOOK(func_8005F8D0, 113)
HOOK(func_8005FABC, 114)
HOOK(func_8005FB34, 115)
HOOK(func_80060464, 116)
HOOK(func_80064980, 117)
HOOK(func_80065710, 118)
HOOK(func_80063DF8, 119)
HOOK(func_80063E68, 120)
HOOK(func_80063ED8, 121)
HOOK(func_80063F3C, 122)
HOOK(func_8006406C, 123)
HOOK(func_80064104, 124)
HOOK(func_80064128, 125)
HOOK(func_80064150, 126)
HOOK(func_80064184, 127)
HOOK(func_8006424C, 128)
HOOK(func_80064DE0, 129)
HOOK(func_800740E0, 130)
HOOK(func_80079950, 131)
HOOK(func_8007E490, 132)
HOOK(func_8007ED10, 133)
HOOK(func_8007EE98, 134)
HOOK(func_8007F200, 135)
HOOK(func_8007F240, 136)
HOOK(func_8007F280, 137)
HOOK(func_80086110, 138)
HOOK(func_80086510, 139)
HOOK(func_80008E90, 140)
HOOK(func_80008ECC, 141)
HOOK(func_80009008, 142)
HOOK(func_80011F68, 143)
HOOK(func_80013198, 144)
HOOK(func_800131A0, 145)
HOOK(func_80013320, 146)
HOOK(func_800140F8, 147)
HOOK(func_80014D48, 148)
HOOK(func_800152B4, 149)
HOOK(func_800165F4, 150)
HOOK(func_80038490, 151)
HOOK(func_8003E690, 152)
HOOK(func_8003E6C8, 153)
HOOK(func_8003EA2C, 154)
HOOK(func_8003EAC8, 155)
HOOK(func_8003EB14, 156)
HOOK(func_8003EB60, 157)
HOOK(func_8003EC14, 158)
HOOK(func_8003EC50, 159)
HOOK(func_8003ECCC, 160)
HOOK(func_8003ED48, 161)
HOOK(func_8003EDC8, 162)
HOOK(func_8003EE48, 163)
HOOK(func_8003EE88, 164)
HOOK(func_8003EEC8, 165)
HOOK(func_8003F2FC, 166)
HOOK(func_8003F3D4, 167)
HOOK(func_8003F564, 168)
HOOK(func_8003F6C4, 169)
HOOK(func_8003FD38, 170)
HOOK(func_8003FD6C, 171)
HOOK(func_8003FE90, 172)
HOOK(func_8003FFB8, 173)
HOOK(func_80040040, 174)
HOOK(func_80040858, 175)
HOOK(func_80040860, 176)
HOOK(func_800414B8, 177)
HOOK(func_8004EEC0, 178)
HOOK(func_8004EF04, 179)
HOOK(func_80064148, 180)
HOOK(func_80064FA0, 181)
HOOK(func_8006827C, 182)
HOOK(func_80068284, 183)
HOOK(func_8006A908, 184)
HOOK(func_8006ABC0, 185)
HOOK(func_8006ABC8, 186)
HOOK(func_8006ABD0, 187)
HOOK(func_800746E4, 188)
HOOK(func_800746EC, 189)
HOOK(func_800746F4, 190)
HOOK(func_800746FC, 191)
HOOK(func_8007698C, 192)
HOOK(func_80076994, 193)
HOOK(func_80077020, 194)
HOOK(func_80077028, 195)
HOOK(func_800777E8, 196)
HOOK(func_80078FE0, 197)
HOOK(func_80079A90, 198)
HOOK(func_80075720, 199)
HOOK(func_80075730, 200)
HOOK(func_800758F0, 201)
HOOK(func_80075C30, 202)
HOOK(func_8007FC20, 203)
HOOK(func_80073A34, 204)
HOOK(func_80075190, 205)
HOOK(func_800751E4, 206)
HOOK(func_80075230, 207)
HOOK(func_80075278, 208)
HOOK(func_800752D0, 209)
HOOK(func_80075500, 210)
HOOK(func_80075560, 211)
HOOK(func_800756B4, 212)
HOOK(func_80075E90, 213)
HOOK(func_80076024, 214)
HOOK(func_80076080, 215)
HOOK(func_80076338, 216)
HOOK(func_800763B0, 217)
HOOK(func_800767F0, 218)
HOOK(func_8007F830, 219)
HOOK(func_8007F930, 220)
HOOK(func_8007F9B8, 221)
HOOK(func_8007F9E8, 222)
HOOK(func_8003E680, 223)
HOOK(func_8003E698, 224)
HOOK(func_8003E6D0, 225)
HOOK(func_8003E704, 226)
HOOK(func_8003E738, 227)
HOOK(func_8003E778, 228)
HOOK(func_8003E7B8, 229)
HOOK(func_8003E7E0, 230)
HOOK(func_8003E874, 231)
HOOK(func_8003E8A8, 232)
HOOK(func_8003E8DC, 233)
HOOK(func_8003E910, 234)
HOOK(func_8003E940, 235)
HOOK(func_8003EAD0, 236)
HOOK(func_8003EB1C, 237)
HOOK(func_8003EB68, 238)
HOOK(func_8003EB98, 239)
HOOK(func_8003EBCC, 240)
HOOK(func_8003EC1C, 241)
HOOK(func_8003EC58, 242)
HOOK(func_8003ECD4, 243)
HOOK(func_8003ED50, 244)
HOOK(func_8003EDD0, 245)
HOOK(func_8003EE50, 246)
HOOK(func_8003EE90, 247)
HOOK(func_8003EED0, 248)
HOOK(func_8003F138, 249)
HOOK(func_8003F304, 250)
HOOK(func_8003F3DC, 251)
HOOK(func_8003F6CC, 252)
HOOK(func_8003F778, 253)
HOOK(func_8003F7A0, 254)
HOOK(func_8003F7C8, 255)
HOOK(func_8003F7F0, 256)
HOOK(func_8003F8A4, 257)
HOOK(func_8003F944, 258)
HOOK(func_8003F9DC, 259)
HOOK(func_8003FA78, 260)
HOOK(func_8003FB34, 261)
HOOK(func_8003FBE4, 262)
HOOK(func_8003FC50, 263)
HOOK(func_8003FCB0, 264)
HOOK(func_8003FD40, 265)
HOOK(func_8003FD74, 266)
HOOK(func_8003FE98, 267)
HOOK(func_8003FFC0, 268)
HOOK(func_80040048, 269)
HOOK(func_800414C0, 270)
HOOK(func_8004177C, 271)
HOOK(func_800419E0, 272)
HOOK(func_80041BB4, 273)
HOOK(func_80041BE4, 274)
HOOK(func_8004CCB4, 275)
HOOK(func_8004D468, 276)
HOOK(func_8004D734, 277)
HOOK(func_8004DB08, 278)
HOOK(func_800486D8, 279)
HOOK(func_80049024, 280)
HOOK(func_80049894, 281)
HOOK(func_8004A25C, 282)
HOOK(func_8004A9B8, 283)
HOOK(func_8004AC90, 284)
HOOK(func_8004AFD8, 285)
HOOK(func_80066C10, 286)
HOOK(func_80066D48, 287)
HOOK(func_80067328, 288)
HOOK(func_80067428, 289)
HOOK(func_800674C0, 290)
HOOK(func_80067630, 291)
HOOK(func_80067658, 292)
HOOK(func_800676B4, 293)
HOOK(func_80067720, 294)
HOOK(func_80074D30, 295)
HOOK(func_80074DF4, 296)
HOOK(func_80074E9C, 297)
HOOK(func_8007ADE4, 298)
HOOK(func_8007AF60, 299)
HOOK(func_80083EFC, 300)
HOOK(func_80083F70, 301)
HOOK(func_8008418C, 302)
HOOK(func_80084D60, 303)
HOOK(func_80084E10, 304)
HOOK(func_80084EE0, 305)
HOOK(func_800850E4, 306)
HOOK(func_80069710, 307)
HOOK(func_80069E7C, 308)
HOOK(func_80069ED8, 309)
HOOK(func_80069F44, 310)
HOOK(func_8006A05C, 311)
HOOK(func_8006A0D4, 312)
HOOK(func_8006A22C, 313)
HOOK(func_8006A4BC, 314)
HOOK(func_8006A684, 315)
HOOK(func_8004EC98, 316)
HOOK(func_8004ED64, 317)
HOOK(func_8004EE54, 318)
HOOK(func_8004EE90, 319)
HOOK(func_8004EEC8, 320)
HOOK(func_8004EF0C, 321)
HOOK(func_8004F5F0, 322)
HOOK(func_8004FBDC, 323)
HOOK(func_8004FE54, 324)
HOOK(func_80050274, 325)
HOOK(func_800506C8, 326)
HOOK(func_80050778, 327)
HOOK(func_8007B130, 328)
HOOK(func_8007B1F0, 329)
HOOK(func_8007B340, 330)
HOOK(func_8007B490, 331)
HOOK(func_8007BDE0, 332)
HOOK(func_8007BFA0, 333)
HOOK(func_8007C424, 334)
HOOK(func_8007C688, 335)
HOOK(func_8007C750, 336)
HOOK(func_8007C84C, 337)
HOOK(func_8007CC50, 338)
HOOK(func_8007CF30, 339)
HOOK(func_8007D168, 340)
HOOK(func_8004DCC0, 341)
HOOK(func_8004DDE8, 342)
HOOK(func_8007A8A0, 343)
HOOK(func_8007B780, 344)
HOOK(func_8007B9E0, 345)
HOOK(func_80083210, 346)
HOOK(func_8008326C, 347)
HOOK(func_800832D4, 348)
HOOK(func_800836EC, 349)
HOOK(func_80083884, 350)
HOOK(func_80083AE0, 351)
HOOK(func_80083BDC, 352)
HOOK(func_80084300, 353)
HOOK(func_800849C4, 354)
HOOK(func_80084B78, 355)
HOOK(func_8006AB20, 356)
HOOK(func_8006EC64, 357)
HOOK(func_8006FC68, 358)
HOOK(func_800717E0, 359)
HOOK(func_8006CA74, 360)
HOOK(func_8006CEC8, 361)
HOOK(func_8006DA84, 362)
HOOK(func_8006E630, 363)
HOOK(func_8006E968, 364)
HOOK(func_80070FF8, 365)
HOOK(func_80071148, 366)
HOOK(func_800716B8, 367)
HOOK(func_80072EF8, 368)
HOOK(func_8006ABD8, 369)
HOOK(func_8006AE7C, 370)
HOOK(func_8006B320, 371)
HOOK(func_80014AC0, 372)
HOOK(func_80037F5C, 373)
HOOK(func_800139DC, 374)
HOOK(func_80013F88, 375)
HOOK(func_80031960, 376)
HOOK(func_80031998, 377)
HOOK(func_80058464, 378)
HOOK(func_80058530, 379)
HOOK(func_80058C48, 380)
HOOK(func_80059564, 381)
HOOK(func_80040868, 382)
HOOK(func_80041C14, 383)
HOOK(func_80041E04, 384)
HOOK(func_8005464C, 385)
HOOK(func_8005482C, 386)
HOOK(func_80054BCC, 387)
HOOK(func_8007A170, 388)
HOOK(func_8007A368, 389)
HOOK(func_8007A438, 390)
HOOK(func_8007A530, 391)
HOOK(func_8007A6D0, 392)
HOOK(func_8007A7CC, 393)
HOOK(func_8007F6C0, 394)
HOOK(func_8007F710, 395)
HOOK(func_8007F754, 396)
HOOK(func_80083100, 397)
HOOK(func_80015044, 398)
HOOK(func_80015E90, 399)
HOOK(func_800161AC, 400)
HOOK(func_80077030, 401)
HOOK(func_80077228, 402)
HOOK(func_80078FA0, 403)
HOOK(func_80078FBC, 404)
HOOK(func_80078FD8, 405)
HOOK(func_80079034, 406)
HOOK(func_800791B8, 407)
HOOK(func_800792D8, 408)
HOOK(func_800793BC, 409)
HOOK(func_80079410, 410)
HOOK(func_800794E8, 411)
HOOK(func_80077660, 412)
HOOK(func_800776B4, 413)
HOOK(func_80077734, 414)
HOOK(func_800777F0, 415)
HOOK(func_80077814, 416)
HOOK(func_8007789C, 417)
HOOK(func_800779C8, 418)
HOOK(func_80077A70, 419)
HOOK(func_80077AE0, 420)
HOOK(func_80077BBC, 421)
HOOK(func_80077C34, 422)
HOOK(func_80077C7C, 423)
HOOK(func_80077CF0, 424)
HOOK(func_80077D60, 425)
HOOK(func_80077E5C, 426)
HOOK(func_8007867C, 427)
HOOK(func_80078CA0, 428)
HOOK(func_80078DA4, 429)
HOOK(func_80078E14, 430)
HOOK(func_800795C0, 431)
HOOK(func_80079600, 432)
HOOK(func_80079640, 433)
HOOK(func_80079680, 434)
HOOK(func_800796C0, 435)
HOOK(func_800796F0, 436)
HOOK(func_80076910, 437)
HOOK(func_8007699C, 438)
HOOK(func_80076EE4, 439)
HOOK(func_80077124, 440)
HOOK(func_80077270, 441)
HOOK(func_80077310, 442)
HOOK(func_80077360, 443)
HOOK(func_80077390, 444)
HOOK(func_800773B0, 445)
HOOK(func_800773D0, 446)
HOOK(func_80077430, 447)
HOOK(func_80077490, 448)
HOOK(func_800774F0, 449)
HOOK(func_80077550, 450)
HOOK(func_800775C0, 451)
HOOK(func_80077610, 452)
HOOK(func_80074380, 453)
HOOK(func_800743D0, 454)
HOOK(func_80074470, 455)
HOOK(func_80074654, 456)
HOOK(func_80074704, 457)
HOOK(func_80074884, 458)
HOOK(func_80074AB0, 459)
HOOK(func_80074AB8, 460)
HOOK(func_80074B40, 461)
HOOK(func_80074B90, 462)
HOOK(func_80038110, 463)
HOOK(func_800383A8, 464)
HOOK(func_80038498, 465)
HOOK(func_80038520, 466)
HOOK(func_80038598, 467)
HOOK(func_80038794, 468)
HOOK(func_80038818, 469)
HOOK(func_80038BD8, 470)
HOOK(func_80038C88, 471)
HOOK(func_80038CD4, 472)
HOOK(func_80038D20, 473)
HOOK(func_800454DC, 474)
HOOK(func_80073DD0, 475)
HOOK(func_80075C60, 476)
HOOK(func_80082F90, 477)
HOOK(func_8007DD80, 478)
HOOK(func_8007DDAC, 479)
HOOK(func_8007DDE8, 480)
HOOK(func_8007DE24, 481)
HOOK(func_8007DE50, 482)
HOOK(func_8007DE8C, 483)
HOOK(func_8007DEE8, 484)
HOOK(func_8007DF18, 485)
HOOK(func_8007DF78, 486)
HOOK(func_8007E014, 487)
/* These two are still running when the report is made inside a game update. The
 * main thread's body never returns. */
#define GAME_UPDATE 488
#define MAIN_THREAD 489
HOOK(func_800028D0, GAME_UPDATE)
HOOK(BootLoadInitialAssets, MAIN_THREAD)
/* Other threads run these, so a call may be open when the report is made. They
 * are hooked to prove that the runtime can regenerate them, and are not counted. */
HOOK(func_80076870, 490)
HOOK(func_800768B0, 491)
HOOK(func_80078FE8, 492)
HOOK(func_80079468, 493)
HOOK(func_800794B8, 494)
HOOK(func_80079890, 495)
HOOK(func_800798C0, 496)
HOOK(func_8007FCB0, 497)
HOOK(func_8007FD5C, 498)
HOOK(func_8007FDCC, 499)
HOOK(func_8007FEF0, 500)
HOOK(func_8007FF7C, 501)
HOOK(func_800798E4, 502)
HOOK(func_8007991C, 503)
HOOK(func_80079A98, 504)
HOOK(func_80079AF0, 505)
HOOK(func_80079B28, 506)
HOOK(func_80079B88, 507)
HOOK(func_80079BA0, 508)
HOOK(func_80079BD8, 509)
HOOK(func_80080690, 510)
HOOK(func_80080880, 511)
HOOK(func_80067770, 512)
HOOK(func_80067B98, 513)
HOOK(func_80067CF0, 514)
HOOK(func_80067F5C, 515)
HOOK(func_80067FB4, 516)
HOOK(func_80068230, 517)
HOOK(func_8006828C, 518)
HOOK(func_80080040, 519)
HOOK(func_80080128, 520)
HOOK(func_80080270, 521)
HOOK(func_80080300, 522)
HOOK(func_80080390, 523)
HOOK(func_80080430, 524)
HOOK(func_800804C0, 525)
HOOK(func_80080560, 526)
HOOK(func_800805E0, 527)
HOOK(func_80080730, 528)
HOOK(func_80080780, 529)
HOOK(func_80080870, 530)
HOOK(BootMain, 531)
HOOK(BootIdleThread, 532)
HOOK(func_80008E08, 533)
HOOK(func_8000A520, 534)
HOOK(func_8000A5FC, 535)
HOOK(func_80080C40, 536)
HOOK(func_80080CE0, 537)
HOOK(func_80086A30, 538)
HOOK(func_80086AD8, 539)
HOOK(func_80086B90, 540)
HOOK(func_80086D18, 541)
HOOK(func_80086EA4, 542)
HOOK(func_800870C8, 543)
HOOK(func_80087324, 544)
HOOK(func_8008733C, 545)
HOOK(func_80080B9C, 546)
HOOK(func_80082160, 547)
HOOK(func_80082188, 548)
HOOK(func_80082274, 549)
HOOK(func_80082354, 550)
HOOK(func_80082524, 551)
HOOK(func_800827BC, 552)
HOOK(func_8008286C, 553)
HOOK(func_80079E70, 554)
HOOK(func_80081120, 555)
HOOK(func_80080980, 556)
HOOK(func_800809C4, 557)
HOOK(func_80080A18, 558)
HOOK(func_80080A6C, 559)
HOOK(func_80080AF4, 560)
HOOK(func_800811C0, 561)
HOOK(func_800811F0, 562)
HOOK(func_80081310, 563)
HOOK(func_800814E4, 564)
HOOK(func_80081890, 565)
HOOK(func_800819BC, 566)
HOOK(func_80081E60, 567)
HOOK(func_80081F4C, 568)
HOOK(func_80082DC0, 569)
HOOK(func_80082DF0, 570)
HOOK(func_80082ED0, 571)
HOOK(func_80082F04, 572)
HOOK(func_80086990, 573)
HOOK(func_80086A10, 574)
/* The speed and gear text (37, 38) belong to the two-player layout, and the tire
 * sounds of 46 to the pause menu. */
static const u8 always_reached[] = {20, 24, 31, 28, 29, 30, 32, 33, 34, 45, 50, 52, 54, 57, 61, 63, 65, 71, 72, 73};
/* Threads that never return: idle, pads, scheduler, video and audio. */
static const u16 endless[] = {532, 535, 458, 134, 513};
static int is_endless(unsigned index) {
    for (unsigned i = 0; i < sizeof(endless) / sizeof(endless[0]); ++i) if (endless[i] == index) return 1;
    return index == GAME_UPDATE || index == MAIN_THREAD;
}
static void report_unfinished(unsigned index) {
    char message[] = "[guest-source-smoke] FAILED at hook 000";
    message[sizeof(message) - 4] += index / 100;
    message[sizeof(message) - 3] += index / 10 % 10;
    message[sizeof(message) - 2] += index % 10;
    lambo_log_v1(message);
}
static void report_helpers(void) {
    unsigned faults = 0;
#define EXPECT(condition, index) if (!(condition)) { ++faults; report_unfinished(index); }
    for (unsigned i = 0; i < sizeof(always_reached); ++i) EXPECT(entries[always_reached[i]], always_reached[i])
    for (unsigned i = 20; i < sizeof(entries) / sizeof(entries[0]); ++i)
        EXPECT(is_endless(i) || entries[i] == returns[i], i)
    for (unsigned i = 0; i < sizeof(endless) / sizeof(endless[0]); ++i)
        EXPECT(entries[endless[i]] == 1 && returns[endless[i]] == 0, endless[i])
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
