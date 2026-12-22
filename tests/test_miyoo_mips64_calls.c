/* hh_mips64.c's functions as the game calls them: arguments in register pairs, home slots written, results in r2:r3 or
 * in N64 RAM. Lines of "<function> <a> <b>" in; "<result> <second result> <break address>" out. */
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include "../miyoo/hh/hh_mips64.c"

static jmp_buf broke;
static uint32_t break_at;
void do_break(uint32_t vram) { break_at = vram; longjmp(broke, 1); }

typedef void helper(uint8_t *, recomp_context *);
static uint64_t rd64(uint32_t a) { return (uint64_t)hh_rd32(a) << 32 | hh_rd32(a + 4); }

int main(void)
{
    static const struct { const char *name; helper *fn; } helpers[] = {
        { "ull_rshift", func_8007DD80 }, { "ull_rem", func_8007DDAC }, { "ull_div", func_8007DDE8 },
        { "ll_lshift", func_8007DE24 }, { "ll_rem", func_8007DE50 }, { "ll_div", func_8007DE8C }, { "ll_mul", func_8007DEE8 },
        { "ull_divremi", func_8007DF18 }, { "ll_mod", func_8007DF78 }, { "ll_rshift", func_8007E014 } };
    const uint32_t page = 0x80100000u, sp = page + 0x800, quot = page + 0x100, rem = page + 0x108;
    char name[32];
    unsigned long long a, b;
    if (mmap((void *)(uintptr_t)page, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0)
        != (void *)(uintptr_t)page)
        return 77; /* the address is taken: the test skips */
    while (scanf("%31s %llx %llx", name, &a, &b) == 3) {
        recomp_context ctx;
        helper *volatile fn = NULL;
        const int divremi = strcmp(name, "ull_divremi") == 0;
        for (size_t i = 0; i < sizeof(helpers) / sizeof(helpers[0]); i++) if (!strcmp(name, helpers[i].name)) fn = helpers[i].fn;
        if (!fn) return 2;
        memset(&ctx, 0, sizeof(ctx));
        memset((void *)(uintptr_t)page, 0, 4096);
        break_at = 0;
        ctx.r29 = sp;
        if (divremi) { /* (u64 *quot, u64 *rem, u64 n, u16 d) */
            ctx.r4 = quot; ctx.r5 = rem; ctx.r6 = (uint32_t)(a >> 32); ctx.r7 = (uint32_t)a;
            hh_wr32(sp + 0x10, (uint32_t)b & 0xFFFF);
        } else {
            ctx.r4 = (uint32_t)(a >> 32); ctx.r5 = (uint32_t)a; ctx.r6 = (uint32_t)(b >> 32); ctx.r7 = (uint32_t)b;
        }
        if (!setjmp(broke)) fn(NULL, &ctx);
        if (divremi ? rd64(sp + 8) != a : rd64(sp) != a || rd64(sp + 8) != b) return 3; /* the home slots */
        if (break_at) printf("0 0 %x\n", break_at);
        else if (divremi) printf("%llx %llx 0\n", (unsigned long long)rd64(quot), (unsigned long long)rd64(rem));
        else printf("%llx 0 0\n", (unsigned long long)((uint64_t)(uint32_t)ctx.r2 << 32 | (uint32_t)ctx.r3));
    }
    return 0;
}
