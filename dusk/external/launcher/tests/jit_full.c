// Freestanding differential test for the full ARM64 JIT vs pure C interpreter.
#include <stdint.h>
#include <stddef.h>

#ifndef INTERP_UNIT
static long sys_call(long id, long a, long b, long c, long d, long e, long f) {
    register long x0 asm("x0") = a, x1 asm("x1") = b, x2 asm("x2") = c;
    register long x3 asm("x3") = d, x4 asm("x4") = e, x5 asm("x5") = f, x8 asm("x8") = id;
    asm volatile("svc 0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5), "r"(x8) : "memory", "cc");
    return x0;
}
void *mmap(void *p, size_t n, int prot, int flags, int fd, long off) {
    return (void*)sys_call(222, (long)p, (long)n, prot, flags, fd, off);
}
int mprotect(void *p, size_t n, int prot) { return (int)sys_call(226, (long)p, (long)n, prot, 0, 0, 0); }
static void sys_exit(int c) { sys_call(94, c, 0, 0, 0, 0, 0); __builtin_unreachable(); }
static void out_s(const char *s) {
    size_t n = 0; while (s[n]) n++;
    sys_call(64, 1, (long)s, (long)n, 0, 0, 0);
}
static void out_hex(uint64_t v) {
    char b[19] = "0x";
    for (int i = 0; i < 16; i++) {
        unsigned d = (v >> ((15 - i) * 4)) & 15;
        b[2 + i] = d < 10 ? '0' + d : 'a' + d - 10;
    }
    b[18] = 0; out_s(b);
}
static void out_u(uint64_t v) {
    char b[24]; int i = 23; b[i] = 0;
    do { b[--i] = '0' + (v % 10); v /= 10; } while (v);
    out_s(b + i);
}
void *memcpy(void *d, const void *s, size_t n) {
    uint8_t *dp = d; const uint8_t *sp = s;
    for (size_t i = 0; i < n; i++) dp[i] = sp[i];
    return d;
}
void *memset(void *d, int v, size_t n) {
    uint8_t *dp = d;
    for (size_t i = 0; i < n; i++) dp[i] = (uint8_t)v;
    return d;
}
int memcmp(const void *a, const void *b, size_t n) {
    const uint8_t *ap = a, *bp = b;
    for (size_t i = 0; i < n; i++) if (ap[i] != bp[i]) return (int)ap[i] - (int)bp[i];
    return 0;
}
#endif

#include "../../../ppe_cpu.h"

#ifdef INTERP_UNIT
int interp_resume_slice(const PpeImage *im, uint64_t arg, void (*svc)(uint64_t),
                        int (*syscall_fn)(uint64_t *), uint64_t *fault, PpeContext *ctx, unsigned limit) {
    return ppe_resume_slice(im, arg, svc, syscall_fn, fault, ctx, limit);
}
#else
extern int interp_resume_slice(const PpeImage *im, uint64_t arg, void (*svc)(uint64_t),
                               int (*syscall_fn)(uint64_t *), uint64_t *fault, PpeContext *ctx, unsigned limit);

static uint32_t seed = 0x13572468u;
static uint32_t rnd32(void) { return seed = seed * 1664525u + 1013904223u; }
static uint64_t rnd64(void) { return ((uint64_t)rnd32() << 32) | rnd32(); }
static void put_be32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }

static uint8_t test_mem_orig[128 * 1024];
static uint8_t test_mem_a[128 * 1024];
static uint8_t test_mem_b[128 * 1024];
static uint8_t test_vm_orig[2 * 1024 * 1024];
static uint8_t test_vm[2 * 1024 * 1024];
static uint8_t test_vm_b[2 * 1024 * 1024];
static uint8_t test_occ[256];
static uint8_t test_vram_orig[4096 * 1024];
static uint8_t test_vram_a[4096 * 1024];
static uint8_t test_vram_b[4096 * 1024];

static uint8_t *active_vm, *active_vram;
static uint8_t *test_extra(uint64_t at, unsigned n) {
    if (at >= 0x20000000ULL && n <= 0x10000000ULL && at - 0x20000000ULL <= 0x10000000ULL - n) {
        uint64_t off = at - 0x20000000ULL;
        if (off + n <= sizeof(test_vm)) {
            for (unsigned j = off >> 20; j <= (off + n - 1) >> 20; j++)
                if (!test_occ[j]) return 0;
            return active_vm + off;
        }
    }
    if (at >= 0xc0000000ULL && n <= 0x10000000ULL && at - 0xc0000000ULL <= 0x10000000ULL - n) {
        uint64_t off = at - 0xc0000000ULL;
        if (off + n <= sizeof(test_vram_a)) return active_vram + off;
    }
    if (at >= 0x50000000ULL && n <= 4096 && at - 0x50000000ULL <= 4096 - n) {
        return active_vram + 0x300000 + (at - 0x50000000ULL);
    }
    return 0;
}

static int compare_runs(const char *name, const uint32_t *prog, unsigned nwords,
                        const PpeContext *init_ctx, unsigned limit, int allow_fault) {
    PpeContext ref = *init_ctx, dut = *init_ctx;
    memcpy(test_mem_orig, test_mem_b, sizeof(test_mem_orig));
    memset(test_mem_orig, 0, nwords * 4);
    for (unsigned i = 0; i < nwords; i++) put_be32(test_mem_orig + i * 4, prog[i]);
    memcpy(test_mem_a, test_mem_orig, sizeof(test_mem_a));
    memcpy(test_vm_orig, test_vm, sizeof(test_vm_orig));
    memcpy(test_vram_orig, test_vram_a, sizeof(test_vram_orig));

    PpeImage im_ref = {.memory = test_mem_a, .capacity = sizeof(test_mem_a), .extra = test_extra, .count = 1, .start = init_ctx->ip};
    im_ref.segments[0] = (PpeSegment){0, 0, sizeof(test_mem_a), sizeof(test_mem_a), 7};
    PpeImage im_dut = im_ref;
    im_dut.memory = test_mem_b;

    uint64_t fault_ref = 0, fault_dut = 0;
    active_vm = test_vm; active_vram = test_vram_a;
    int rc_ref = interp_resume_slice(&im_ref, 0, 0, 0, &fault_ref, &ref, limit);

    active_vm = test_vm_b; active_vram = test_vram_b;
    jit_reset_all();
    jit_fast.vm_back = test_vm_b; jit_fast.vm_occ = test_occ; jit_fast.vram = test_vram_b;
    int rc_dut = 0;
    for (int rep = 0; rep < 6; rep++) {
        dut = *init_ctx;
        memcpy(test_mem_b, test_mem_orig, sizeof(test_mem_b));
        memcpy(test_vm_b, test_vm_orig, sizeof(test_vm_b));
        memcpy(test_vram_b, test_vram_orig, sizeof(test_vram_b));
        fault_dut = 0;
        rc_dut = ppe_resume_slice(&im_dut, 0, 0, 0, &fault_dut, &dut, limit);
    }
    int eq_mem = !memcmp(test_mem_a, test_mem_b, sizeof(test_mem_a)) &&
                 !memcmp(test_vm, test_vm_b, sizeof(test_vm)) &&
                 !memcmp(test_vram_a, test_vram_b, sizeof(test_vram_a));
    int eq_ctx = !memcmp(ref.regs, dut.regs, sizeof(ref.regs)) &&
                 !memcmp(ref.fpr, dut.fpr, sizeof(ref.fpr)) &&
                 !memcmp(ref.vr, dut.vr, sizeof(ref.vr)) &&
                 !memcmp(ref.cr, dut.cr, sizeof(ref.cr)) &&
                 ref.carry == dut.carry && ref.eq == dut.eq &&
                 ref.lr == dut.lr && ref.ctr == dut.ctr &&
                 ref.ip == dut.ip && ref.retired == dut.retired;
    if (rc_ref != rc_dut || (!allow_fault && rc_ref != 1) || !eq_mem || !eq_ctx || (rc_ref == 0 && fault_ref != fault_dut)) {
        out_s("FAIL "); out_s(name);
        out_s(" rc="); out_u(rc_ref); out_s("/"); out_u(rc_dut);
        out_s(" fault="); out_hex(fault_ref); out_s("/"); out_hex(fault_dut);
        out_s(" ip="); out_hex(ref.ip); out_s("/"); out_hex(dut.ip);
        out_s(" ret="); out_u(ref.retired); out_s("/"); out_u(dut.retired);
        out_s(" eqm="); out_u(eq_mem); out_s(" eqc="); out_u(eq_ctx); out_s("\n");
        for (int i = 0; i < 32; i++) if (ref.regs[i] != dut.regs[i]) {
            out_s("  r"); out_u(i); out_s(" "); out_hex(ref.regs[i]); out_s(" vs "); out_hex(dut.regs[i]); out_s("\n");
        }
        for (int i = 0; i < 8; i++) if (ref.cr[i] != dut.cr[i]) {
            out_s("  cr"); out_u(i); out_s(" "); out_hex(ref.cr[i]); out_s(" vs "); out_hex(dut.cr[i]); out_s("\n");
        }
        if (ref.carry != dut.carry) { out_s("  ca "); out_u(ref.carry); out_s(" vs "); out_u(dut.carry); out_s("\n"); }
        if (ref.eq != dut.eq) { out_s("  eq "); out_u(ref.eq); out_s(" vs "); out_u(dut.eq); out_s("\n"); }
        if (ref.lr != dut.lr) { out_s("  lr "); out_hex(ref.lr); out_s(" vs "); out_hex(dut.lr); out_s("\n"); }
        if (ref.ctr != dut.ctr) { out_s("  ctr "); out_hex(ref.ctr); out_s(" vs "); out_hex(dut.ctr); out_s("\n"); }
        for (int i = 0; i < 32; i++) if (ref.fpr[i] != dut.fpr[i]) {
            out_s("  f"); out_u(i); out_s(" "); out_hex(ref.fpr[i]); out_s(" vs "); out_hex(dut.fpr[i]); out_s("\n");
        }
        for (int i = 0; i < 32; i++) if (memcmp(ref.vr[i], dut.vr[i], 16)) {
            out_s("  v"); out_u(i); out_s(" mismatch\n");
        }
        return 1;
    }
    return 0;
}

static int run_all(void) {
    jit_reset_all();
    memset(test_occ, 0, sizeof(test_occ));
    test_occ[0] = 1;

    PpeContext ctx = {.lr = ~0ULL};
    for (int i = 0; i < 32; i++) { ctx.regs[i] = rnd64(); ctx.fpr[i] = rnd64(); }

    uint32_t prog1[] = {
        0x7d0802a6, 0x38600000, 0x38800010, 0x7c8903a6, 0x3ca00001, 0x38c00000,
        0x80e50000, 0x2c070005, 0x4182000c, 0x38e70002, 0x48000008,
        0x38e70064, 0x90e50000, 0x7cc63a14, 0x38a50004, 0x4200ffdc,
        0x48000015, 0x7c660214, 0x7d0803a6, 0x4e800020, 0x38600007, 0x4e800020,
    };
    for (int i = 0; i < 16; i++) put_be32(test_mem_b + 0x10000 + i * 4, i);
    if (compare_runs("loop_branch_call", prog1, sizeof(prog1)/4, &ctx, 10000, 0)) return 1;
    out_s("PASS test1 loop_branch_call\n");

    uint32_t prog_oob[] = { 0x38600001, 0x3ca00002, 0x80c5ffff, 0x4e800020 };
    if (compare_runs("oob_mainmem", prog_oob, 4, &ctx, 1000, 1)) return 1;
    uint32_t prog_vm_hole[] = { 0x38600042, 0x3ca02010, 0x9065ffff, 0x4e800020 };
    if (compare_runs("oob_vm_hole", prog_vm_hole, 4, &ctx, 1000, 1)) return 1;
    out_s("PASS test2 oob_checks\n");

    static const uint32_t pool[] = {
        14u<<26, 15u<<26, 7u<<26, 8u<<26, 12u<<26, 13u<<26,
        24u<<26, 25u<<26, 26u<<26, 27u<<26, 28u<<26, 10u<<26, 11u<<26,
        20u<<26, 21u<<26, 23u<<26, 30u<<26,
        0x7c000214, 0x7c000050, 0x7c000051, 0x7c0000d0, 0x7c000038, 0x7c000078,
        0x7c000378, 0x7c000379, 0x7c000278, 0x7c0000f8, 0x7c0001d2, 0x7c0001d6,
        0x7c000012, 0x7c000092, 0x7c000096, 0x7c000016,
        0x7c000010, 0x7c000014, 0x7c000114, 0x7c000110, 0x7c000194,
        0x7c000018, 0x7c000218, 0x7c000036, 0x7c000436, 0x7c000630, 0x7c000670, 0x7c000674,
        0x7c0007b4, 0x7c000734, 0x7c000774, 0x7c000034, 0x7c000074, 0x7c000000, 0x7c000040,
        (59u<<26)|(21u<<1), (59u<<26)|(20u<<1), (59u<<26)|(25u<<1), (59u<<26)|(18u<<1),
        (59u<<26)|(29u<<1), (59u<<26)|(28u<<1), (59u<<26)|(30u<<1), (59u<<26)|(31u<<1),
        (63u<<26)|(21u<<1), (63u<<26)|(20u<<1), (63u<<26)|(25u<<1), (63u<<26)|(18u<<1),
        (63u<<26)|(29u<<1), (63u<<26)|(28u<<1), (63u<<26)|(30u<<1), (63u<<26)|(31u<<1),
        (63u<<26)|(23u<<1), (63u<<26)|(40u<<1), (63u<<26)|(72u<<1), (63u<<26)|(264u<<1),
        (63u<<26)|(12u<<1), (63u<<26)|(15u<<1), (63u<<26)|(815u<<1), (63u<<26)|(846u<<1),
        (63u<<26)|(0u<<1),
        0x1000000a, 0x1000004a, 0x1000040a, 0x1000044a, 0x10000404, 0x10000444,
        0x10000484, 0x100004c4, 0x10000504, 0x1000002e, 0x1000002f, 0x1000002b,
        0x1000038c, 0x1000034c, 0x1000030c, 0x1000028c, 0x1000008c, 0x1000018c,
        0x10000040, 0x10000440, 0x10000080, 0x10000480, 0x100004c6
    };
    unsigned npool = sizeof(pool) / sizeof(pool[0]);
    for (unsigned trial = 0; trial < 2048; trial++) {
        PpeContext c = {.lr = ~0ULL};
        for (int i = 0; i < 32; i++) {
            c.regs[i] = rnd64();
            double df = (double)((int32_t)rnd32()) / 1234.5;
            memcpy(&c.fpr[i], &df, 8);
            for (int k = 0; k < 4; k++) {
                float fv = (float)((int32_t)rnd32()) / 1234.5f;
                uint32_t bv; memcpy(&bv, &fv, 4);
                put_be32(c.vr[i] + 4 * k, bv);
            }
        }
        c.carry = rnd32() & 1;
        c.ctr = rnd64();
        for (int i = 0; i < 8; i++) c.cr[i] = (rnd32() & 15) & ~1u;
        c.eq = !!(c.cr[0] & 2);
        uint32_t buf[33];
        uint32_t int_fp = 0;
        for (int j = 0; j < 32; j++) {
            uint32_t base = pool[rnd32() % npool];
            uint32_t op = base >> 26;
            uint32_t mask = (op <= 28 && op != 10 && op != 11 && op != 20 && op != 21 && op != 23 && op != 4) ? 0x03ffffffu :
                            (op == 10 || op == 11) ? 0x01ffffffu :
                            (op == 20) ? 0x03fffffeu : (op == 21 || op == 23) ? 0x03ffffffu :
                            (op == 30) ? 0x03ffffefu : 0x03fff800u;
            uint32_t w = base | (rnd32() & mask);
            if (op == 10 || op == 11) w &= ~(2u << 21);
            if (op == 20) {
                unsigned mb = (w >> 6) & 31, me = (w >> 1) & 31;
                if (mb > me) w = (w & ~0x7feu) | (me << 6) | (mb << 1);
            }
            if ((w & 0xfc0007bfu) == 0x7c000000u) w &= ~(2u << 21);
            if (op == 30 && (w & 0x10)) w &= ~0x10u;
            if (!jit_can_translate(w)) { j--; continue; }
            if (op == 59 || op == 63) {
                unsigned f = (w >> 1) & 1023, s = (w >> 1) & 31, t = (w >> 21) & 31;
                unsigned ra = (w >> 16) & 31, rb = (w >> 11) & 31, rc = (w >> 6) & 31;
                if (int_fp & ((1u << ra) | (1u << rb) | (1u << rc))) { j--; continue; }
                if (op == 63 && s != 23 && s != 25 && s < 28 && (f == 15 || f == 815)) int_fp |= 1u << t;
                else int_fp &= ~(1u << t);
            }
            buf[j] = w;
        }
        buf[32] = 0x4e800020;
        if (compare_runs("rand_alu_fp_vmx", buf, 33, &c, 200, 1)) {
            out_s("trial="); out_u(trial); out_s("\n");
            for (int k = 0; k < 33; k++) { out_hex(buf[k]); out_s(" "); }
            out_s("\n");
            return 1;
        }
    }
    out_s("PASS test3 2048 rand_alu_fp_vmx\n");

    for (unsigned trial = 0; trial < 2048; trial++) {
        PpeContext c = {.lr = ~0ULL};
        c.regs[1] = 0x14000;
        c.regs[2] = 0x20001000;
        c.regs[3] = 0xc0001000;
        for (int i = 4; i < 32; i++) c.regs[i] = rnd64();
        for (int i = 0; i < 32; i++) {
            double df = (double)((int32_t)rnd32()) / 512.0;
            memcpy(&c.fpr[i], &df, 8);
            for (int k = 0; k < 4; k++) {
                float fv = (float)((int32_t)rnd32()) / 1234.5f;
                uint32_t bv; memcpy(&bv, &fv, 4);
                put_be32(c.vr[i] + 4 * k, bv);
            }
        }
        for (int i = 0x12000; i < 0x16000; i += 4) put_be32(test_mem_b + i, rnd32());
        for (int i = 0x0800; i < 0x2000; i += 4) { put_be32(test_vm + i, rnd32()); put_be32(test_vram_a + i, rnd32()); }

        uint32_t prog[20];
        for (int j = 0; j < 19; j++) {
            unsigned rA = 1 + (rnd32() % 3);
            unsigned rT = 4 + (rnd32() % 28);
            unsigned off = ((rnd32() % 256) * 16) & 0xfff0u;
            unsigned kind = rnd32() % 18;
            if (kind == 0) prog[j] = (32u << 26) | (rT << 21) | (rA << 16) | off;
            else if (kind == 1) prog[j] = (36u << 26) | (rT << 21) | (rA << 16) | off;
            else if (kind == 2) prog[j] = (34u << 26) | (rT << 21) | (rA << 16) | off;
            else if (kind == 3) prog[j] = (38u << 26) | (rT << 21) | (rA << 16) | off;
            else if (kind == 4) prog[j] = (40u << 26) | (rT << 21) | (rA << 16) | off;
            else if (kind == 5) prog[j] = (44u << 26) | (rT << 21) | (rA << 16) | off;
            else if (kind == 6) prog[j] = (58u << 26) | (rT << 21) | (rA << 16) | off;
            else if (kind == 7) prog[j] = (62u << 26) | (rT << 21) | (rA << 16) | off;
            else if (kind == 8) prog[j] = (58u << 26) | (rT << 21) | (rA << 16) | off | 2;
            else if (kind == 9) prog[j] = (48u << 26) | (rT << 21) | (rA << 16) | off;
            else if (kind == 10) prog[j] = (52u << 26) | (rT << 21) | (rA << 16) | off;
            else if (kind == 11) prog[j] = (50u << 26) | (rT << 21) | (rA << 16) | off;
            else if (kind == 12) prog[j] = (54u << 26) | (rT << 21) | (rA << 16) | off;
            else if (kind == 13) prog[j] = (11u << 26) | (0 << 21) | (rT << 16) | (rnd32() & 0xffff);
            else if (kind == 14) prog[j] = (16u << 26) | (12 << 21) | (2 << 16) | 8;
            else if (kind == 15) prog[j] = (16u << 26) | (4 << 21) | (0 << 16) | 8;
            else if (kind == 16) prog[j] = (31u << 26) | (rT << 21) | (rA << 16) | (0 << 11) | 206u;
            else prog[j] = (31u << 26) | (rT << 21) | (rA << 16) | (0 << 11) | 462u;
        }
        prog[19] = 0x4e800020;
        if (compare_runs("rand_mem_branch", prog, 20, &c, 7 + (trial % 25), 1)) {
            out_s("mem trial="); out_u(trial); out_s("\n");
            return 1;
        }
    }
    out_s("PASS test4 2048 rand_mem_branch: blocks="); out_u(jit_blocks);
    out_s(" ops="); out_u(jit_ops); out_s(" runs="); out_u(jit_runs); out_s("\n");

    // test5: im->extra slow path (0x50000000), bcctr/bctrl (op19 xo=528), lwarx/stwcx. bail+resume
    PpeContext c5 = {.lr = ~0ULL};
    c5.regs[4] = 0x50000000ULL;
    c5.regs[5] = 0x18000ULL;
    c5.regs[6] = 0x12345678ULL;
    c5.ctr = 44; // word index 11 (pc=0x2c)
    put_be32(test_mem_b + 0x18000, 0x00000005u);
    put_be32(test_vram_a + 0x300000, 0xdeadbeefu);
    uint32_t prog5[] = {
        0x7d0802a6u, // 0x00: mflr r8
        0x80e40000u, // 0x04: lwz r7, 0(r4) -> extra fallback at 0x50000000
        0x90c40004u, // 0x08: stw r6, 4(r4) -> extra fallback store at 0x50000004
        0x7cc32b78u, // 0x0c: mr r3, r6
        0x4e800421u, // 0x10: bctrl (call CTR=0x2c, LR=0x14)
        0x7c002828u, // 0x14: lwarx r0, 0, r5 (JIT bails to interp!)
        0x38000001u, // 0x18: addi r0, r0, 1
        0x7c00292du, // 0x1c: stwcx. r0, 0, r5
        0x7d0803a6u, // 0x20: mtlr r8
        0x4e800020u, // 0x24: blr (returns from guest slice lr=~0ULL)
        0x60000000u, // 0x28: nop
        0x38630001u, // 0x2c: addi r3, r3, 1 (subroutine via bctrl)
        0x4e800020u, // 0x30: blr (returns to 0x14)
    };
    if (compare_runs("extra_bcctr_lwarx", prog5, sizeof(prog5)/4, &c5, 500, 0)) return 1;
    out_s("PASS test5 extra_bcctr_lwarx\n");
    return 0;
}

void _start(void) {
    sys_exit(run_all());
}
#endif
