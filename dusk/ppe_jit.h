// Full multi-block PowerPC64 -> ARM64 dynamic recompiler with guest memory
// loads/stores, compares, conditional/indirect branches, FP, and VMX.
#ifndef CELL_PPE_JIT
#define CELL_PPE_JIT
#include <stdint.h>
#include <stddef.h>

extern void *mmap(void*,size_t,int,int,int,long);
extern int mprotect(void*,size_t,int);

enum {
    JIT_MAX = 64,
    JIT_BUCKETS = 131072,
    JIT_SLOTS = JIT_BUCKETS * 2,
    JIT_PAGE = 65536,
    JIT_PAGES = 1536,
    JIT_CODE_MAX = 4096,
    JIT_COLD_MAX = 2048
};

typedef struct {
    uint64_t *regs;        // +0
    uint64_t *fp;          // +8
    uint8_t (*vr)[16];     // +16
    unsigned *cr;          // +24 (8x uint32)
    uint32_t ca;           // +32
    int32_t eq;            // +36
    uint64_t lr;           // +40
    uint64_t ctr;          // +48
    uint32_t reserve_valid;// +56
    uint32_t pad60;        // +60
    uint8_t *mainmem;      // +64
    uint64_t main_cap;     // +72
    uint8_t *vm_back;      // +80
    const uint8_t *vm_occ; // +88
    uint8_t *vram;         // +96
    uint8_t *(*extra)(uint64_t,unsigned); // +104
    uint64_t code_lo;      // +112
    uint64_t code_hi;      // +120
    uint64_t jit_pc;       // +128
    uint64_t remaining;    // +136
    uint64_t status;       // +144 (0=bail/dispatch-miss, 1=blr-returned)
    void *jit_table;       // +152
    uint64_t scratch0;     // +160
    uint64_t scratch1;     // +168
    uint64_t reserve_addr; // +176
} JitEnv;

_Static_assert(sizeof(unsigned) == 4 && sizeof(int) == 4, "32-bit unsigned/int expected");
_Static_assert(__builtin_offsetof(JitEnv, jit_table) == 152, "JitEnv ABI");
_Static_assert(__builtin_offsetof(JitEnv, scratch1) == 168, "JitEnv ABI");
_Static_assert(__builtin_offsetof(JitEnv, reserve_addr) == 176, "JitEnv ABI");

typedef struct {
    uint32_t guest_pc;
    uint16_t uses;
    uint16_t max_ops;
    void *fn;
} JitSlot;

_Static_assert(sizeof(JitSlot) == 16, "JitSlot must be 16 bytes");

typedef struct {
    uint32_t words;
    uint32_t vectors;
    uint32_t crc;
    uint32_t reserved;
} JitMeta;

typedef struct {
    uint8_t *vm_back;
    const uint8_t *vm_occ;
    uint8_t *vram;
} JitFastRegions;

static JitFastRegions jit_fast;
static JitSlot jit_table[JIT_SLOTS] __attribute__((aligned(64)));
static JitMeta jit_meta[JIT_SLOTS];
static uint8_t *jit_memory;
static unsigned jit_used, jit_failed, jit_blocks, jit_invalid, jit_vectors;
static uint64_t jit_ops, jit_runs;
static void (*jit_enter_fn)(JitEnv*, void*);
static void *jit_dispatch_ptr, *jit_exit_ptr, *jit_mem_slow_ptr;
static const uint8_t *jit_bound_mem;
static uint64_t jit_bound_start;

typedef struct {
    uint32_t code[JIT_CODE_MAX];
    uint32_t cold[JIT_COLD_MAX];
    uint32_t size, cold_size, dirty;
    unsigned char reg[32], next;
    uint32_t base_pc, cur_pc;
    uint32_t bb_offset;
    uint32_t exit_patches[JIT_MAX + 8];
    uint32_t exit_pc[JIT_MAX + 8];
    uint32_t exit_count;
    uint32_t bail_patches[JIT_MAX * 2];
    uint32_t bail_pc[JIT_MAX * 2];
    uint32_t bail_ops[JIT_MAX * 2];
    uint32_t bail_dirty[JIT_MAX * 2];
    uint8_t bail_reg[JIT_MAX * 2][32];
    uint32_t bail_count;
    uint32_t cold_patches[JIT_MAX * 2];
    uint32_t cold_targets[JIT_MAX * 2];
    uint32_t cold_patch_count;
    uint32_t cold_ret_patches[JIT_MAX * 2];
    uint32_t cold_ret_targets[JIT_MAX * 2];
    uint32_t cold_ret_count;
} Emitter;

static void emit(Emitter *e, uint32_t w) {
    if (e->size < JIT_CODE_MAX) e->code[e->size++] = w;
}
static void emit_cold(Emitter *e, uint32_t w) {
    if (e->cold_size < JIT_COLD_MAX) e->cold[e->cold_size++] = w;
}

static void emit_mov32(Emitter *e, unsigned rd, uint32_t v) {
    emit(e, 0x52800000u | ((v & 65535u) << 5) | rd);
    if (v >> 16) emit(e, 0x72a00000u | ((v >> 16) << 5) | rd);
}

static void emit_mov64_imm(Emitter *e, unsigned rd, uint64_t v) {
    int first = 1;
    for (unsigned i = 0; i < 4; i++) {
        uint32_t chunk = (v >> (i * 16)) & 65535u;
        if (chunk || (i == 0 && v == 0)) {
            emit(e, (first ? 0xd2800000u : 0xf2800000u) | (i << 21) | (chunk << 5) | rd);
            first = 0;
        }
    }
    if (first) emit(e, 0xd2800000u | rd);
}

static void emit_mov32_cold(Emitter *e, unsigned rd, uint32_t v) {
    emit_cold(e, 0x52800000u | ((v & 65535u) << 5) | rd);
    if (v >> 16) emit_cold(e, 0x72a00000u | ((v >> 16) << 5) | rd);
}

static void emit_branch_abs(Emitter *e, uint32_t from_abs, uint32_t to_abs, int link) {
    int32_t rel = (int32_t)((to_abs - from_abs) >> 2);
    emit(e, (link ? 0x94000000u : 0x14000000u) | ((uint32_t)rel & 0x03ffffffu));
}

// x19=JitEnv*, x20=mainmem, x21=main_cap, x22=regs, x23=fp, x24=remaining
// x25=vr, x26=cr, x27=jit_table, x28=mem_slow_stub
static unsigned host_reg(Emitter *e, unsigned gpr, int write) {
    if (!e->reg[gpr]) {
        e->reg[gpr] = e->next++;
        if (!write) emit(e, 0xf94002c0u | (gpr << 10) | e->reg[gpr]); // ldr xD, [x22, #gpr*8]
    }
    if (write) e->dirty |= 1u << gpr;
    return e->reg[gpr];
}

static unsigned host_rw(Emitter *e, unsigned gpr) {
    unsigned h = host_reg(e, gpr, 0);
    e->dirty |= 1u << gpr;
    return h;
}

static void flush_regs(Emitter *e) {
    for (unsigned i = 0; i < 32; i++) {
        if (e->dirty & (1u << i)) emit(e, 0xf90002c0u | (i << 10) | e->reg[i]);
    }
    e->dirty = 0;
    for (unsigned i = 0; i < 32; i++) e->reg[i] = 0;
    e->next = 2;
}

static void emit_flush_snapshot(Emitter *e, uint32_t dirty, const uint8_t reg[32]) {
    for (unsigned i = 0; i < 32; i++) {
        if (dirty & (1u << i)) emit_cold(e, 0xf90002c0u | (i << 10) | reg[i]);
    }
}

static void emit_set_eq_from_nzcv(Emitter *e) {
    emit(e, 0x1a9f17f0u); // cset w16, eq
    emit(e, 0xb9002670u); // str w16, [x19, #36]
}

static void emit_store_cr(Emitter *e, unsigned crf, unsigned wval) {
    emit(e, 0xb9000340u | (crf << 10) | wval); // str wVal, [x26, #crf*4]
}

static void emit_load_cr(Emitter *e, unsigned crf, unsigned wdst) {
    emit(e, 0xb9400340u | (crf << 10) | wdst); // ldr wDst, [x26, #crf*4]
}

static void emit_load_ea_imm(Emitter *e, unsigned a, int32_t disp) {
    if (a == 0) {
        emit_mov64_imm(e, 16, (uint64_t)(int64_t)disp);
        return;
    }
    unsigned ha = host_reg(e, a, 0);
    if (disp == 0) {
        emit(e, 0xaa0003f0u | (ha << 16)); // mov x16, xA
    } else if (disp > 0 && disp < 4096) {
        emit(e, 0x91000010u | ((uint32_t)disp << 10) | (ha << 5));
    } else if (disp < 0 && -disp < 4096) {
        emit(e, 0xd1000010u | ((uint32_t)(-disp) << 10) | (ha << 5));
    } else {
        emit_mov64_imm(e, 16, (uint64_t)(int64_t)disp);
        emit(e, 0x8b100010u | (ha << 5)); // add x16, xA, x16
    }
}

static void emit_load_ea_idx(Emitter *e, unsigned a, unsigned b) {
    unsigned hb = host_reg(e, b, 0);
    if (a == 0) {
        emit(e, 0xaa0003f0u | (hb << 16)); // mov x16, xB
    } else {
        unsigned ha = host_reg(e, a, 0);
        emit(e, 0x8b000010u | (hb << 16) | (ha << 5)); // add x16, xA, xB
    }
}

// Record cold bail out to interpreter at current PC (with step subtraction).
static uint32_t record_bail_here(Emitter *e, uint32_t cold_branch_at) {
    uint32_t idx = e->bail_count++;
    e->bail_patches[idx] = cold_branch_at;
    e->bail_pc[idx] = e->cur_pc;
    e->bail_ops[idx] = e->bb_offset ? e->bb_offset - 1 : 0;
    e->bail_dirty[idx] = e->dirty;
    for (int i = 0; i < 32; i++) e->bail_reg[idx][i] = e->reg[i];
    return idx;
}

typedef struct {
    unsigned reg;
    unsigned sz;
    int is_store;
    int sign_ext;
    int byte_rev;
    int is_fp;
    int is_vr;
    int update_reg; // -1 if no update
    uint8_t rsv;    // 1=lwarx/ldarx, 2=stwcx./stdcx.
} MemOp;

static void emit_mem_body(Emitter *e, void *arg);

// Compute host pointer into x17 (or bail cleanly at cur_pc if invalid).
// Input: x16 = guest EA. Preserves x16. Clobbers x15, x17.
static void emit_resolve_ptr(Emitter *e, unsigned sz, void (*on_ok)(Emitter*, void*), void *arg) {
    uint32_t pre_dirty = e->dirty;
    uint8_t pre_reg[32];
    for (int i = 0; i < 32; i++) pre_reg[i] = e->reg[i];
    uint32_t done_ops = e->bb_offset ? e->bb_offset - 1 : 0;

    uint32_t p_unalign = 0;
    if (on_ok == emit_mem_body && ((MemOp*)arg)->rsv) {
        emit(e, sz == 8 ? 0xf2400a1fu : 0xf240061fu); // tst x16, #7 / #3
        p_unalign = e->size;
        emit(e, 0x54000001u); // b.ne .bail_target
    }

    emit(e, 0xf10042afu); // subs x15, x21, #16
    uint32_t p_under = e->size;
    emit(e, 0x54000003u); // b.lo .cold
    emit(e, 0xeb0f021fu); // cmp x16, x15
    uint32_t p_hi = e->size;
    emit(e, 0x54000008u); // b.hi .cold
    emit(e, 0x8b100291u); // add x17, x20, x16

    uint32_t resume_idx = e->size;
    on_ok(e, arg);

    uint32_t cold_start = e->cold_size;
    e->cold_patches[e->cold_patch_count] = p_under;
    e->cold_targets[e->cold_patch_count++] = cold_start;
    e->cold_patches[e->cold_patch_count] = p_hi;
    e->cold_targets[e->cold_patch_count++] = cold_start;

    emit_cold(e, 0x52800011u | (sz << 5)); // mov w17, #sz
    emit_cold(e, 0xd63f0380u); // blr x28 -> mem_slow_stub returns x17=host_ptr or 0
    uint32_t p_bail = e->cold_size;
    emit_cold(e, 0xb4000000u | 17u); // cbz x17, .bail
    e->cold_ret_patches[e->cold_ret_count] = e->cold_size;
    e->cold_ret_targets[e->cold_ret_count++] = resume_idx;
    emit_cold(e, 0x14000000u);

    uint32_t bail_target = e->cold_size;
    if (p_unalign) {
        e->cold_patches[e->cold_patch_count] = p_unalign;
        e->cold_targets[e->cold_patch_count++] = bail_target;
    }
    e->cold[p_bail] |= ((bail_target - p_bail) & 0x7ffffu) << 5;
    emit_flush_snapshot(e, pre_dirty, pre_reg);
    if (done_ops) {
        if (done_ops < 4096) emit_cold(e, 0xd1000318u | (done_ops << 10));
        else { emit_mov32_cold(e, 15, done_ops); emit_cold(e, 0xcb0f0318u); }
    }
    emit_mov32_cold(e, 0, e->cur_pc);
    emit_cold(e, 0x52800001u); // mov w1, #0
    e->exit_patches[e->exit_count] = 0x80000000u | e->cold_size;
    e->exit_pc[e->exit_count++] = 0xffffffffu;
    emit_cold(e, 0x14000000u);
}

static void emit_mem_body(Emitter *e, void *arg) {
    MemOp *m = (MemOp*)arg;
    // x17 holds valid host pointer, x16 holds guest EA!
    if (m->is_vr) {
        if (m->sz == 16) {
            if (!m->is_store) {
                emit(e, 0x3dc00220u); // ldr q0, [x17]
                emit(e, 0x3d800320u | (m->reg << 10)); // str q0, [x25, #t*16]
            } else {
                emit(e, 0x3dc00320u | (m->reg << 10)); // ldr q0, [x25, #t*16]
                emit(e, 0x3d800220u); // str q0, [x17]
            }
        } else if (m->sz == 4) { // lvewx / stvewx
            emit(e, 0x53020e0fu); // ubfx w15, w16, #2, #2 (0..3)
            emit(e, 0x91000330u | ((m->reg * 16) << 10)); // add x16, x25, #(t*16)
            emit(e, 0x8b0f0a10u); // add x16, x16, x15, lsl #2
            if (!m->is_store) {
                emit(e, 0xb940022fu); // ldr w15, [x17]
                emit(e, 0xb900020fu); // str w15, [x16]
            } else {
                emit(e, 0xb940020fu); // ldr w15, [x16]
                emit(e, 0xb900022fu); // str w15, [x17]
            }
        } else { // stvebx (sz == 1)
            emit(e, 0x12000e0fu); // and w15, w16, #15
            emit(e, 0x91000330u | ((m->reg * 16) << 10)); // add x16, x25, #(t*16)
            emit(e, 0x386f6a0fu); // ldrb w15, [x16, x15]
            emit(e, 0x3900022fu); // strb w15, [x17]
        }
        return;
    }
    if (m->is_fp) {
        if (!m->is_store) {
            if (m->sz == 4) {
                emit(e, 0xb940022fu); // ldr w15, [x17]
                emit(e, 0x5ac009efu); // rev w15, w15
                emit(e, 0x1e2701e0u); // fmov s0, w15
                emit(e, 0x1e22c000u); // fcvt d0, s0
                emit(e, 0xfd0002e0u | (m->reg << 10)); // str d0, [x23, #t*8]
            } else {
                emit(e, 0xf940022fu); // ldr x15, [x17]
                emit(e, 0xdac00defu); // rev x15, x15
                emit(e, 0xf90002efu | (m->reg << 10)); // str x15, [x23, #t*8]
            }
        } else {
            if (m->sz == 4 && m->byte_rev) { // stfs / stfsu / stfsx
                emit(e, 0xfd4002e0u | (m->reg << 10)); // ldr d0, [x23, #t*8]
                emit(e, 0x1e624000u); // fcvt s0, d0
                emit(e, 0x1e26000fu); // fmov w15, s0
                emit(e, 0x5ac009efu); // rev w15, w15
                emit(e, 0xb900022fu); // str w15, [x17]
            } else if (m->sz == 4) { // stfiwx / xo=1966: raw lower 32 bits of fp[t]
                emit(e, 0xf94002efu | (m->reg << 10)); // ldr x15, [x23, #t*8]
                emit(e, 0x5ac009efu); // rev w15, w15
                emit(e, 0xb900022fu); // str w15, [x17]
            } else {
                emit(e, 0xf94002efu | (m->reg << 10)); // ldr x15, [x23, #t*8]
                emit(e, 0xdac00defu); // rev x15, x15
                emit(e, 0xf900022fu); // str x15, [x17]
            }
        }
        if (m->update_reg > 0) {
            unsigned hu = host_reg(e, m->update_reg, 1);
            emit(e, 0xaa1003e0u | hu); // mov xU, x16
        }
        return;
    }
    if (m->rsv == 2) {
        unsigned hs = host_reg(e, m->reg, 0);
        emit(e, 0xb9403a6fu); // ldr w15, [x19, #56]
        uint32_t p_cbz = e->size;
        emit(e, 0x3400000fu); // cbz w15, .fail
        emit(e, 0xf9405a6fu); // ldr x15, [x19, #176]
        emit(e, 0xeb1001ffu); // cmp x15, x16
        uint32_t p_bne = e->size;
        emit(e, 0x54000001u); // b.ne .fail
        if (m->sz == 4) {
            emit(e, 0x5ac0080fu | (hs << 5)); // rev w15, wS
            emit(e, 0xb900022fu); // str w15, [x17]
        } else {
            emit(e, 0xdac00c0fu | (hs << 5)); // rev x15, xS
            emit(e, 0xf900022fu); // str x15, [x17]
        }
        emit(e, 0x5280004fu); // mov w15, #2
        emit(e, 0x5280002eu); // mov w14, #1
        uint32_t p_done = e->size;
        emit(e, 0x14000000u); // b .done
        uint32_t fail_idx = e->size;
        e->code[p_cbz] |= ((fail_idx - p_cbz) & 0x7ffffu) << 5;
        e->code[p_bne] |= ((fail_idx - p_bne) & 0x7ffffu) << 5;
        emit(e, 0x5280000fu); // mov w15, #0
        emit(e, 0x5280000eu); // mov w14, #0
        uint32_t done_idx = e->size;
        e->code[p_done] |= (done_idx - p_done) & 0x03ffffffu;
        emit(e, 0xb9003a7fu); // str wzr, [x19, #56]
        emit_store_cr(e, 0, 15);
        emit(e, 0xb900266eu); // str w14, [x19, #36]
        return;
    }
    if (!m->is_store) {
        unsigned hd = host_reg(e, m->reg, 1);
        if (m->sz == 1) {
            emit(e, 0x39400220u | hd); // ldrb wD, [x17]
        } else if (m->sz == 2) {
            emit(e, 0x79400220u | hd); // ldrh wD, [x17]
            emit(e, 0x5ac00400u | (hd << 5) | hd); // rev16 wD, wD
        } else if (m->sz == 4) {
            emit(e, 0xb9400220u | hd); // ldr wD, [x17]
            if (m->byte_rev) emit(e, 0x5ac00800u | (hd << 5) | hd); // rev wD, wD
            if (m->sign_ext) emit(e, 0x93407c00u | (hd << 5) | hd); // sxtw xD, wD
        } else {
            emit(e, 0xf9400220u | hd); // ldr xD, [x17]
            emit(e, 0xdac00c00u | (hd << 5) | hd); // rev xD, xD
        }
        if (m->rsv == 1) {
            emit(e, 0xf9005a70u); // str x16, [x19, #176]
            emit(e, 0x5280002fu); // mov w15, #1
            emit(e, 0xb9003a6fu); // str w15, [x19, #56]
        }
    } else {
        unsigned hs = host_reg(e, m->reg, 0);
        if (m->sz == 1) {
            emit(e, 0x39000220u | hs); // strb wS, [x17]
        } else if (m->sz == 2) {
            emit(e, 0x5ac0040fu | (hs << 5)); // rev16 w15, wS
            emit(e, 0x7900022fu); // strh w15, [x17]
        } else if (m->sz == 4) {
            if (m->byte_rev) {
                emit(e, 0x5ac0080fu | (hs << 5)); // rev w15, wS
                emit(e, 0xb900022fu); // str w15, [x17]
            } else emit(e, 0xb9000220u | hs); // str wS, [x17]
        } else {
            emit(e, 0xdac00c0fu | (hs << 5)); // rev x15, xS
            emit(e, 0xf900022fu); // str x15, [x17]
        }
    }
    if (m->update_reg > 0) {
        unsigned hu = host_reg(e, m->update_reg, 1);
        emit(e, 0xaa1003e0u | hu); // mov xU, x16
    }
}

static int jit_can_translate(uint32_t w) {
    unsigned op = w >> 26, t = (w >> 21) & 31, a = (w >> 16) & 31, xo = w & 2047;
    switch (op) {
    case 4:
        if ((w & 63) == 43 || (w & 63) == 46 || (w & 63) == 47) return 1;
        if (xo == 0x00a || xo == 0x04a || xo == 0x40a || xo == 0x44a) return 1;
        if (xo == 0x404 || xo == 0x444 || xo == 0x484 || xo == 0x4c4 || xo == 0x504) return 1;
        if (xo == 0x38c || xo == 0x34c || xo == 0x30c || xo == 0x28c) return 1;
        if (xo == 0x040 || xo == 0x440 || xo == 0x080 || xo == 0x480) return 1;
        if (xo == 0x08c || xo == 0x18c) return 1;
        if ((xo & 0x3ff) == 0x0c6 || (xo & 0x3ff) == 0x1c6 || (xo & 0x3ff) == 0x2c6) return 1;
        return 0;
    case 7: case 8: case 12: case 13: case 14: case 15:
    case 24: case 25: case 26: case 27: case 28:
        return 1;
    case 10: case 11:
        return !(t & 2);
    case 16: {
        if (w & 3) return 0;
        unsigned bo = t & ~1u;
        if (bo == 6 || bo == 14) bo -= 2;
        if (bo == 24) bo = 16;
        if (bo == 26) bo = 18;
        if ((bo == 18 || bo == 16) && a == 0) return 1;
        if ((bo == 4 || bo == 12) && (a & 3) != 3) return 1;
        return 0;
    }
    case 18: return 1;
    case 19:
        if (w == 0x4c00012c) return 1;
        if (!(w & 0x1fffff & ~0x1c0000) && !(t & 3)) return 1;
        if (xo == 0x382 || xo == 0x342 || xo == 0x202 || xo == 0x102 ||
            xo == 0x182 || xo == 0x242 || xo == 0x1c2 || xo == 0x042) return 1;
        if ((w & 0xffe0fffeu) == 0x4e800420u) return 1;
        if (w == 0x4e800020u) return 1;
        if ((w & 0xffffu) == 32 && (t == 4 || t == 12) && (a & 3) != 3) return 1;
        return 0;
    case 20: return (((w >> 6) & 31) <= ((w >> 1) & 31)) && !(w & 1);
    case 21: case 23: return 1;
    case 30: return !(w & 0x10);
    case 32: case 34: case 36: case 38: case 40: case 44:
    case 48: case 50: case 52: case 54: return 1;
    case 33: case 41: case 35: return a != 0 && a != t;
    case 49: return a != 0;
    case 37: case 39: case 45: case 53: return a != 0;
    case 58:
        if ((w & 3) == 3) return 0;
        if ((w & 3) == 1 && (!a || a == t)) return 0;
        return 1;
    case 62:
        if ((w & 3) >= 2) return 0;
        if ((w & 3) == 1 && !a) return 0;
        return 1;
    case 59: {
        if (w & 1) return 0;
        unsigned k = (w >> 1) & 31;
        return k == 18 || k == 20 || k == 21 || k == 22 || k == 25 || k == 28 || k == 29 || k == 30 || k == 31;
    }
    case 63: {
        if (w & 1) return 0;
        unsigned s = (w >> 1) & 31, f = (s == 23 || s == 25 || s >= 28) ? s : ((w >> 1) & 1023);
        return f == 0 || f == 12 || f == 15 || f == 18 || f == 20 || f == 21 || f == 22 ||
               f == 23 || f == 25 || f == 26 || f == 28 || f == 29 || f == 30 || f == 31 ||
               f == 40 || f == 72 || f == 264 || f == 583 || f == 711 || f == 815 || f == 846;
    }
    case 31:
        if (w == 0x7c0004ac) return 1;
        if ((w & 0xfc0007ffu) == 0x7c000110u) return 1;
        switch (xo) {
        case 556: case 492: case 108: case 172: case 1964:
        case 16: case 17: case 20: case 21: case 276: case 277:
        case 116: case 48: case 1072: case 558: case 814:
        case 1068: case 1324: case 206: case 462: case 270:
        case 142: case 398: case 1198:
        case 430: case 46: case 302: case 174: case 1966:
        case 1070: case 1326: case 1584: case 52: case 1908:
        case 18: case 146: case 150: case 22: case 918: case 982:
            return 1;
        case 110: return a != 0 && a != t;
        }
        if ((w & 0xfc0007ffu) == 0x7c0001d6u || (w & 0xfc100fffu) == 0x7c100026u ||
            (w & 0xfc1fffffu) == 0x7c000026u || (w & 0xfc000fffu) == 0x7c000120u ||
            (w & 0xfc0007ffu) == 0x7c00002au || (w & 0xfc0007ffu) == 0x7c000670u ||
            (w & 0xfc0007ffu) == 0x7c000036u || (w & 0xfc0007ffu) == 0x7c000436u ||
            (w & 0xfc0007ffu) == 0x7c000392u || (w & 0xfc0007ffu) == 0x7c0003d2u ||
            (w & 0xfc0007ffu) == 0x7c0001d2u || (w & 0xfc0007ffu) == 0x7c000051u ||
            (w & 0xfc00ffffu) == 0x7c0000d0u ||
            (w & 0xfc0007fcu) == 0x7c000674u || (w & 0xfc00fffeu) == 0x7c000194u ||
            (w & 0xfc0007ffu) == 0x7c0007b4u || (w & 0xfc0007ffu) == 0x7c000734u ||
            ((w & 0xfc0007bfu) == 0x7c000000u && !(t & 2)) ||
            (w & 0xfc0007ffu) == 0x7c000379u || (w & 0xfc0007ffu) == 0x7c000214u ||
            (w & 0xfc0007ffu) == 0x7c000038u || (w & 0xfc0007ffu) == 0x7c000078u ||
            (w & 0xfc0007ffu) == 0x7c000378u || (w & 0xfc0007ffu) == 0x7c000278u ||
            (w & 0xfc0007ffu) == 0x7c0000f8u || (w & 0xfc0007ffu) == 0x7c000050u ||
            (w & 0xfc1fffffu) == 0x7c0802a6u || (w & 0xfc1fffffu) == 0x7c0902a6u ||
            (w & 0xfc1fffffu) == 0x7c0803a6u || (w & 0xfc1fffffu) == 0x7c0903a6u) return 1;
        if ((w & 0xfc0007bfu) == 0x7c00012au) return !((w & 64) && !a);
        if ((w & 0xfc0007ffu) == 0x7c000028u || (w & 0xfc0007ffu) == 0x7c0000a8u ||
            (w & 0xfc0007ffu) == 0x7c00012du || (w & 0xfc0007ffu) == 0x7c0001adu) return 1;
        return 0;
    default: return 0;
    }
}

static void emit_cmp_write_cr(Emitter *e, unsigned crf, unsigned t, int is_signed, int is_64) {
    // Expects ARM64 flags already set by cmp/cmp!
    emit(e, 0x52800051u); // mov w17, #2
    emit(e, 0x52800110u); // mov w16, #8
    emit(e, (is_signed ? 0x1a91b210u : 0x1a913210u)); // csel w16, w16, w17, lt/lo
    emit(e, 0x52800091u); // mov w17, #4
    emit(e, (is_signed ? 0x1a90c230u : 0x1a908230u)); // csel w16, w17, w16, gt/hi
    emit_store_cr(e, crf, 16);
    if (t < 4) emit_set_eq_from_nzcv(e);
    (void)is_64;
}

static void emit_vmx_op(Emitter *e, uint32_t w) {
    unsigned t = (w >> 21) & 31, a = (w >> 16) & 31, b = (w >> 11) & 31, xo = w & 2047;
    if ((w & 63) == 43) { // vperm
        unsigned c = (w >> 6) & 31;
        emit(e, 0x3dc00320u | (a << 10)); // ldr q0, [x25, #a*16]
        emit(e, 0x3dc00321u | (b << 10)); // ldr q1, [x25, #b*16]
        emit(e, 0x3dc00322u | (c << 10)); // ldr q2, [x25, #c*16]
        emit(e, 0x528003f0u); // mov w16, #31
        emit(e, 0x4e010e03u); // dup v3.16b, w16
        emit(e, 0x4e231c42u); // and v2.16b, v2.16b, v3.16b
        emit(e, 0x4e022000u); // tbl v0.16b, {v0.16b, v1.16b}, v2.16b
        emit(e, 0x3d800320u | (t << 10));
        return;
    }
    if ((w & 63) == 46 || (w & 63) == 47) { // vmaddfp / vnmsubfp
        unsigned c = (w >> 6) & 31;
        emit(e, 0x3dc00320u | (a << 10)); // q0 = a
        emit(e, 0x3dc00321u | (b << 10)); // q1 = b
        emit(e, 0x3dc00322u | (c << 10)); // q2 = c
        emit(e, 0x6e200800u); // rev32 v0.16b, v0.16b
        emit(e, 0x6e200821u);
        emit(e, 0x6e200842u);
        emit(e, 0x6e22dc00u); // fmul v0.4s, v0.4s, v2.4s
        if ((w & 63) == 46) {
            emit(e, 0x4e21d400u); // fadd v0.4s, v0.4s, v1.4s ((fa*fc) + fb)
            emit(e, 0x6e200800u);
            emit(e, 0x3d800320u | (t << 10));
        } else {
            emit(e, 0x4ea0d421u); // fsub v1.4s, v1.4s, v0.4s (fb - (fa*fc))
            emit(e, 0x6e200821u);
            emit(e, 0x3d800321u | (t << 10));
        }
        return;
    }
    if (xo == 0x00a || xo == 0x04a || xo == 0x40a || xo == 0x44a) {
        emit(e, 0x3dc00320u | (a << 10));
        emit(e, 0x3dc00321u | (b << 10));
        emit(e, 0x6e200800u);
        emit(e, 0x6e200821u);
        if (xo == 0x40a || xo == 0x44a) {
            emit(e, xo == 0x40a ? 0x6ea1e402u : 0x6ea0e422u); // fcmgt v2.4s, {v0,v1} / {v1,v0}
            emit(e, 0x6e611c02u); // bsl v2.16b, v0.16b, v1.16b
            emit(e, 0x6e200842u); // rev32 v2.16b
            emit(e, 0x3d800322u | (t << 10));
        } else {
            emit(e, xo == 0x00a ? 0x4e21d400u : 0x4ea1d400u);
            emit(e, 0x6e200800u);
            emit(e, 0x3d800320u | (t << 10));
        }
        return;
    }
    if (xo == 0x404 || xo == 0x444 || xo == 0x484 || xo == 0x4c4 || xo == 0x504) {
        emit(e, 0x3dc00320u | (a << 10));
        emit(e, 0x3dc00321u | (b << 10));
        uint32_t ins = xo == 0x404 ? 0x4e211c00u : xo == 0x444 ? 0x4ea11c00u :
                       xo == 0x484 ? 0x4e611c00u : xo == 0x4c4 ? 0x6e211c00u : 0x4ea11c00u;
        emit(e, ins);
        if (xo == 0x504) emit(e, 0x6e205800u);
        emit(e, 0x3d800320u | (t << 10));
        return;
    }
    if (xo == 0x38c || xo == 0x34c || xo == 0x30c) { // vspltisw/h/b
        int32_t v = (int32_t)(a << 27) >> 27;
        emit_mov32(e, 16, xo == 0x38c ? __builtin_bswap32((uint32_t)v) :
                          xo == 0x34c ? (uint32_t)(((v & 255) << 8) | ((v >> 8) & 255)) : (uint32_t)(v & 255));
        emit(e, (xo == 0x38c ? 0x4e040e00u : xo == 0x34c ? 0x4e020e00u : 0x4e010e00u));
        emit(e, 0x3d800320u | (t << 10));
        return;
    }
    if (xo == 0x28c) { // vspltw
        emit(e, 0x91000330u | ((b * 16 + 4 * (a & 3)) << 10));
        emit(e, 0xb9400210u);
        emit(e, 0x4e040e00u);
        emit(e, 0x3d800320u | (t << 10));
        return;
    }
    if (xo == 0x040 || xo == 0x440 || xo == 0x080 || xo == 0x480) { // vadduhm/subuhm/uwm/subuwm
        int half = (xo == 0x040 || xo == 0x440), sub = (xo == 0x440 || xo == 0x480);
        emit(e, 0x3dc00320u | (a << 10));
        emit(e, 0x3dc00321u | (b << 10));
        emit(e, half ? 0x4e201800u : 0x6e200800u); // rev16.16b or rev32.16b
        emit(e, half ? 0x4e201821u : 0x6e200821u);
        emit(e, half ? (sub ? 0x6e618400u : 0x4e618400u) : (sub ? 0x6ea18400u : 0x4ea18400u));
        emit(e, half ? 0x4e201800u : 0x6e200800u);
        emit(e, 0x3d800320u | (t << 10));
        return;
    }
    if (xo == 0x08c || xo == 0x18c) { // vmrghw / vmrglw
        emit(e, 0x3dc00320u | (a << 10)); // q0=a
        emit(e, 0x3dc00321u | (b << 10)); // q1=b
        emit(e, xo == 0x08c ? 0x4e813800u : 0x4e817800u); // zip1 / zip2 v0.4s, v0.4s, v1.4s
        emit(e, 0x3d800320u | (t << 10));
        return;
    }
    if ((xo & 0x3ff) == 0x0c6 || (xo & 0x3ff) == 0x1c6 || (xo & 0x3ff) == 0x2c6) { // vcmp*fp
        unsigned op2 = xo & 0x3ff;
        emit(e, 0x3dc00320u | (a << 10));
        emit(e, 0x3dc00321u | (b << 10));
        emit(e, 0x6e200800u);
        emit(e, 0x6e200821u);
        if (op2 == 0x0c6) emit(e, 0x4e21e400u);
        else if (op2 == 0x1c6) emit(e, 0x6e21e400u);
        else emit(e, 0x6ea1e400u);
        emit(e, 0x3d800320u | (t << 10));
        if (xo & 0x400) {
            emit(e, 0x6eb1a801u); // uminv s1, v0.4s
            emit(e, 0x6eb0a802u); // umaxv s2, v0.4s
            emit(e, 0x1e260030u); // fmov w16, s1
            emit(e, 0x1e260051u); // fmov w17, s2
            emit(e, 0x5280000fu); // mov w15, #0
            emit(e, 0x7100023fu); // cmp w17, #0
            emit(e, 0x52800051u); // mov w17, #2
            emit(e, 0x1a8f022fu); // csel w15, w17, w15, eq
            emit(e, 0x7100021fu); // cmp w16, #0
            emit(e, 0x52800110u); // mov w16, #8
            emit(e, 0x1a8f120fu); // csel w15, w16, w15, ne
            emit_store_cr(e, 6, 15);
        }
    }
}

static void emit_fp_op(Emitter *e, uint32_t w) {
    unsigned op = w >> 26, t = (w >> 21) & 31, a = (w >> 16) & 31, b = (w >> 11) & 31, c = (w >> 6) & 31;
    if (op == 59) {
        unsigned k = (w >> 1) & 31;
        emit(e, 0xfd4002e0u | (a << 10)); // d0 = fp[a]
        emit(e, 0xfd4002e1u | (b << 10)); // d1 = fp[b]
        if (k >= 25) emit(e, 0xfd4002e2u | (c << 10)); // d2 = fp[c]
        switch (k) {
        case 18: emit(e, 0x1e611800u); break; // fdiv d0, d0, d1
        case 20: emit(e, 0x1e613800u); break; // fsub d0, d0, d1
        case 21: emit(e, 0x1e612800u); break; // fadd d0, d0, d1
        case 25: emit(e, 0x1e620800u); break; // fmul d0, d0, d2
        case 28: // x*z - y
            emit(e, 0x1e620800u); // fmul d0, d0, d2
            emit(e, 0x1e613800u); // fsub d0, d0, d1
            break;
        case 30: // y - x*z
            emit(e, 0x1e620800u); // fmul d0, d0, d2
            emit(e, 0x1e603820u); // fsub d0, d1, d0
            break;
        case 31: // -(x*z + y)
            emit(e, 0x1e620800u); // fmul d0, d0, d2
            emit(e, 0x1e612800u); // fadd d0, d0, d1
            emit(e, 0x1e614000u); // fneg d0, d0
            break;
        case 29: // x*z + y
            emit(e, 0x1e620800u); // fmul d0, d0, d2
            emit(e, 0x1e612800u); // fadd d0, d0, d1
            break;
        case 22:
            emit(e, 0x1e624020u); // fcvt s0, d1
            emit(e, 0x1e21c000u); // fsqrt s0, s0
            emit(e, 0x1e22c000u); // fcvt d0, s0
            emit(e, 0xfd0002e0u | (t << 10));
            return;
        }
        emit(e, 0x1e624000u); // fcvt s0, d0
        emit(e, 0x1e22c000u); // fcvt d0, s0
        emit(e, 0xfd0002e0u | (t << 10));
        return;
    }
    unsigned s = (w >> 1) & 31;
    unsigned f = (s == 23 || s == 25 || s >= 28) ? s : ((w >> 1) & 1023);
    if (f == 583) { emit(e, 0xf90002ffu | (t << 10)); return; } // str xzr, [x23, #t*8]
    if (f == 711) return; // mtfsf
    emit(e, 0xfd4002e0u | (a << 10)); // d0 = fp[a]
    emit(e, 0xfd4002e1u | (b << 10)); // d1 = fp[b]
    if (f == 23 || f == 25 || (f >= 28 && f <= 31)) emit(e, 0xfd4002e2u | (c << 10));
    switch (f) {
    case 0: // fcmpu
        emit(e, 0x1e612000u); // fcmp d0, d1
        // lt->8, gt->4, eq->2, vs(unordered)->1
        emit(e, 0x52800030u); // mov w16, #1 (vs default)
        emit(e, 0x52800051u); // mov w17, #2
        emit(e, 0x1a900230u); // csel w16, w17, w16, eq
        emit(e, 0x52800091u); // mov w17, #4
        emit(e, 0x1a90c230u); // csel w16, w17, w16, gt
        emit(e, 0x52800111u); // mov w17, #8
        emit(e, 0x1a904230u); // csel w16, w17, w16, mi (MI = N==1 = strictly less than, false for NaN!)
        emit_store_cr(e, t >> 2, 16);
        if (!t) emit_set_eq_from_nzcv(e);
        return;
    case 23: // fsel: d0 >= 0.0 ? d2 : d1
        emit(e, 0x1e602008u); // fcmp d0, #0.0
        emit(e, 0x1e61ac40u); // fcsel d0, d2, d1, ge
        break;
    case 21: emit(e, 0x1e612800u); break;
    case 20: emit(e, 0x1e613800u); break;
    case 25: emit(e, 0x1e620800u); break;
    case 18: emit(e, 0x1e611800u); break;
    case 29: emit(e, 0x1e620800u); emit(e, 0x1e612800u); break; // x*z + y
    case 28: emit(e, 0x1e620800u); emit(e, 0x1e613800u); break; // x*z - y
    case 30: emit(e, 0x1e620800u); emit(e, 0x1e603820u); break; // y - x*z
    case 31: emit(e, 0x1e620800u); emit(e, 0x1e612800u); emit(e, 0x1e614000u); break; // -(x*z + y)
    case 22: emit(e, 0x1e61c020u); break; // fsqrt d0, d1
    case 26: // 1.0 / sqrt(d1)
        emit(e, 0x1e61c020u); // fsqrt d0, d1
        emit(e, 0x1e6e1001u); // fmov d1, #1.0
        emit(e, 0x1e601820u); // fdiv d0, d1, d0
        break;
    case 264: emit(e, 0x1e60c020u); break; // fabs d0, d1
    case 12: emit(e, 0x1e624020u); emit(e, 0x1e22c000u); break; // frsp
    case 15: // fctiwz
        emit(e, 0x1e780030u); // fcvtzs w16, d1
        emit(e, 0x1e612020u); // fcmp d1, d1 (V=1 if NaN)
        emit(e, 0x52b00011u); // movz w17, #0x8000, lsl #16
        emit(e, 0x1a906230u); // csel w16, w17, w16, vs
        emit(e, 0x2a1003f0u); // mov w16, w16 (zero-extend to 64-bit)
        emit(e, 0xf90002f0u | (t << 10));
        return;
    case 815: // fctidz
        emit(e, 0x9e780030u); // fcvtzs x16, d1
        emit(e, 0x1e612020u); // fcmp d1, d1
        emit(e, 0xd2f00011u); // movz x17, #0x8000, lsl #48
        emit(e, 0x9a906230u); // csel x16, x17, x16, vs
        emit(e, 0xf90002f0u | (t << 10));
        return;
    case 40: emit(e, 0x1e614020u); break; // fneg d0, d1
    case 72: emit(e, 0x1e604020u); break; // fmov d0, d1
    case 846: // fcfid
        emit(e, 0xf94002f0u | (b << 10)); // ldr x16, [x23, #b*8]
        emit(e, 0x9e620200u); // scvtf d0, x16
        break;
    }
    emit(e, 0xfd0002e0u | (t << 10));
}

static void emit_alu_op(Emitter *e, uint32_t w) {
    unsigned op = w >> 26, t = (w >> 21) & 31, a = (w >> 16) & 31, b = (w >> 11) & 31, xo = w & 2047;
    unsigned l, rhs, d, ins;
    if (op == 10 || op == 11) {
        l = host_reg(e, a, 0);
        uint32_t imm16 = w & 65535u;
        uint64_t val = op == 10 ? (uint64_t)imm16 : ((t & 1) ? (uint64_t)(int64_t)(int16_t)w : (uint64_t)(uint32_t)(int32_t)(int16_t)w);
        emit_mov64_imm(e, 16, val);
        emit(e, (t & 1) ? (0xeb10001fu | (l << 5)) : (0x6b10001fu | (l << 5)));
        emit_cmp_write_cr(e, t >> 2, t, op == 11, t & 1);
        return;
    }
    if (op == 12 || op == 13 || op == 8) {
        l = host_reg(e, a, 0);
        int32_t simm = (int16_t)w;
        emit_mov64_imm(e, 16, (uint64_t)(int64_t)simm);
        d = host_reg(e, t, 1);
        if (op == 8) emit(e, 0xeb000200u | (l << 16) | d); // subs xD, x16, xL
        else emit(e, 0xab100000u | (l << 5) | d); // adds xD, xL, x16
        emit(e, 0x9a9f37f0u); // cset x16, hs (C==1)
        emit(e, 0xb9002270u); // str w16, [x19, #32] (ca)
        if (op == 13) {
            emit(e, 0xf100001fu | (d << 5)); // cmp xD, #0
            emit_set_eq_from_nzcv(e);
        }
        return;
    }
    if (op == 28) { // andi.
        l = host_reg(e, t, 0);
        emit_mov32(e, 16, w & 65535u);
        d = host_reg(e, a, 1);
        emit(e, 0xea100000u | (l << 5) | d); // ands xD, xL, x16
        emit_set_eq_from_nzcv(e);
        return;
    }
    if (op == 20) { // rlwimi
        unsigned mb = (w >> 6) & 31, me = (w >> 1) & 31;
        uint32_t mask = (0xffffffffu >> mb) & (0xffffffffu << (31 - me));
        l = host_reg(e, t, 0);
        d = host_rw(e, a);
        emit(e, 0x13800010u | (l << 16) | (((-b) & 31) << 10) | (l << 5));
        emit_mov32(e, 17, mask);
        emit(e, 0x0a110210u); // and w16, w16, w17
        emit(e, 0x8a310000u | (d << 5) | d); // bic xD, xD, x17
        emit(e, 0xaa100000u | (d << 5) | d); // orr xD, xD, x16
        return;
    }
    if (op == 21 || op == 23) {
        unsigned mb = (w >> 6) & 31, me = (w >> 1) & 31;
        uint32_t lx = 0xffffffffu >> mb, ry = 0xffffffffu << (31 - me);
        uint32_t mask = mb <= me ? (lx & ry) : (lx | ry);
        l = host_reg(e, t, 0);
        if (op == 23) {
            rhs = host_reg(e, b, 0);
            emit(e, 0x52800411u); // mov w17, #32
            emit(e, 0x53001010u | (rhs << 5)); // ubfx w16, wB, #0, #5
            emit(e, 0x4b100230u); // sub w16, w17, w16
            emit(e, 0x1ad02c00u | (l << 5) | 16u); // ror w16, wL, w16
        } else {
            emit(e, 0x13800010u | (l << 16) | (((-b) & 31) << 10) | (l << 5));
        }
        emit_mov32(e, 17, mask);
        d = host_reg(e, a, 1);
        emit(e, ((w & 1) ? 0x6a110200u : 0x0a110200u) | d);
        if (w & 1) emit_set_eq_from_nzcv(e);
        return;
    }
    if (op == 30) {
        unsigned sh = b | ((w & 2) << 4), mb = ((w >> 6) & 31) | (w & 32);
        uint64_t mask = ~(uint64_t)0 >> mb;
        if (w & 8) {
            uint64_t right = ~(uint64_t)0 << sh;
            mask = mb + sh > 63 ? (mask | right) : (mask & right);
        } else if (w & 4) mask = ~(uint64_t)0 << (63 - mb);
        l = host_reg(e, t, 0);
        emit(e, 0x93c00010u | (l << 16) | (((-sh) & 63) << 10) | (l << 5));
        emit_mov64_imm(e, 17, mask);
        if ((w & 12) == 12) {
            d = host_rw(e, a);
            emit(e, 0x8a110210u); // and x16, x16, x17
            emit(e, 0x8a31000fu | (d << 5)); // bic x15, xD, x17
            emit(e, 0xaa1001e0u | d); // orr xD, x15, x16
            if (w & 1) emit(e, 0xf100001fu | (d << 5)); // cmp xD, #0
        } else {
            d = host_reg(e, a, 1);
            emit(e, ((w & 1) ? 0xea110200u : 0x8a110200u) | d);
        }
        if (w & 1) emit_set_eq_from_nzcv(e);
        return;
    }
    if (op == 14 || op == 15 || op == 7 || (op >= 24 && op <= 27)) {
        int logic = op >= 24;
        l = logic ? host_reg(e, t, 0) : (!a && op != 7 ? 31 : host_reg(e, a, 0));
        d = host_reg(e, logic ? a : t, 1);
        unsigned imm = w & 65535u, shift = op == 15 || op == 25 || op == 27;
        if (!logic && (imm & 32768u)) {
            emit(e, 0x92800010u | (((~imm) & 65535u) << 5));
            if (shift) emit(e, 0xd370be10u);
        } else emit(e, 0xd2800010u | (imm << 5) | (shift << 21));
        if (!logic && l == 31 && op != 7) {
            emit(e, 0xaa1003e0u | d); // mov xD, x16
            return;
        }
        ins = op == 7 ? 0x9b007c00u : !logic ? 0x8b000000u : op < 26 ? 0xaa000000u : 0xca000000u;
        emit(e, ins | (16u << 16) | (l << 5) | d);
        return;
    }
    if (op == 19) {
        if (w == 0x4c00012c) return;
        if (!(w & 0x1fffff & ~0x1c0000) && !(t & 3)) { // mcrf
            emit_load_cr(e, a >> 2, 16);
            emit_store_cr(e, t >> 2, 16);
            if (!t) {
                emit(e, 0x53010610u); // ubfx w16, w16, #1, #1
                emit(e, 0xb9002670u); // str w16, [x19, #36]
            }
            return;
        }
        // cror/crorc/crand/crandc/crxor/creqv/crnand/crnor
        emit_load_cr(e, a >> 2, 16);
        emit_load_cr(e, b >> 2, 17);
        unsigned sa = 3 - (a & 3), sb = 3 - (b & 3), st = 3 - (t & 3);
        emit(e, 0x53000210u | (sa << 16) | (sa << 10)); // ubfx w16, w16, #sa, #1
        emit(e, 0x53000231u | (sb << 16) | (sb << 10)); // ubfx w17, w17, #sb, #1
        if (xo == 0x382) emit(e, 0x2a110210u); // orr
        else if (xo == 0x342) {
            emit(e, 0x5280002fu); // mov w15, #1
            emit(e, 0x4a0f0231u); // eor w17, w17, w15
            emit(e, 0x2a110210u); // orr w16, w16, w17
        }
        else if (xo == 0x202) emit(e, 0x0a110210u); // and
        else if (xo == 0x102) emit(e, 0x0a310210u); // bic
        else if (xo == 0x182) emit(e, 0x4a110210u); // eor
        else {
            if (xo == 0x242) emit(e, 0x4a110210u); // xor
            else if (xo == 0x1c2) emit(e, 0x0a110210u); // and
            else emit(e, 0x2a110210u); // orr
            emit(e, 0x5280002fu); // mov w15, #1
            emit(e, 0x4a0f0210u); // eor w16, w16, w15
        }
        emit_load_cr(e, t >> 2, 17);
        emit(e, 0x5280000fu | ((1u << st) << 5)); // mov w15, #(1<<st)
        emit(e, 0x0a2f0231u); // bic w17, w17, w15
        emit(e, 0x2a100231u | (st << 10)); // orr w17, w17, w16, lsl #st
        emit_store_cr(e, t >> 2, 17);
        if (t == 2) emit(e, 0xb9002670u); // str w16, [x19, #36]
        return;
    }
    if (op != 31) return;
    if (w == 0x7c0004ac) { emit(e, 0xd5033bbfu); return; } // dmb ish
    if ((w & 0xfc0007ffu) == 0x7c000110u) { // subfe
        l = host_reg(e, a, 0); rhs = host_reg(e, b, 0);
        emit(e, 0xb9402270u); // ldr w16, [x19, #32]
        emit(e, 0x7100061fu); // cmp w16, #1 -> C=1 if ca>=1
        d = host_reg(e, t, 1);
        emit(e, 0xfa000000u | (l << 16) | (rhs << 5) | d); // sbcs xD, xRhs, xL
        emit(e, 0x9a9f37f0u); // cset x16, cs
        emit(e, 0xb9002270u);
        return;
    }
    switch (xo) {
    case 556: case 492: case 108: case 172: case 1964: return;
    case 16: case 17: case 20: case 21: case 276: case 277: {
        unsigned code = w & 2046;
        l = host_reg(e, a, 0); rhs = host_reg(e, b, 0);
        if (code == 276) {
            emit(e, 0xb9402270u);
            emit(e, 0x7100061fu);
        }
        d = host_reg(e, t, 1);
        if (code == 16) emit(e, 0xeb000000u | (l << 16) | (rhs << 5) | d);
        else if (code == 20) emit(e, 0xab000000u | (rhs << 16) | (l << 5) | d);
        else emit(e, 0xba000000u | (rhs << 16) | (l << 5) | d); // adcs
        emit(e, 0x9a9f37f0u); // cset x16, cs
        emit(e, 0xb9002270u);
        if (w & 1) {
            emit(e, 0xf100001fu | (d << 5)); // cmp xD, #0
            emit(e, 0x52800051u); // mov w17, #2
            emit(e, 0x52800090u); // mov w16, #4
            emit(e, 0x5280010fu); // mov w15, #8
            emit(e, 0x1a9041f0u); // csel w16, w15, w16, mi (< 0 if MSB==1)
            emit(e, 0x1a900230u); // csel w16, w17, w16, eq
            emit_store_cr(e, 0, 16);
            emit_set_eq_from_nzcv(e);
        }
        return;
    }
    case 116: l = host_reg(e, t, 0); d = host_reg(e, a, 1); emit(e, 0xdac01000u | (l << 5) | d); return;
    case 52: l = host_reg(e, t, 0); d = host_reg(e, a, 1); emit(e, 0x5ac01000u | (l << 5) | d); return;
    case 1908: l = host_reg(e, t, 0); d = host_reg(e, a, 1); emit(e, 0x93401c00u | (l << 5) | d); return;
    case 0x7b4: case 0x734:
        l = host_reg(e, t, 0); d = host_reg(e, a, 1);
        emit(e, (xo == 0x7b4 ? 0x93407c00u : 0x93403c00u) | (l << 5) | d);
        return;
    case 48: case 1072: { // slw / srw (check bit 5 -> 0 if sh >= 32!)
        l = host_reg(e, t, 0); rhs = host_reg(e, b, 0); d = host_reg(e, a, 1);
        emit(e, (xo == 48 ? 0x1ac02010u : 0x1ac02410u) | (rhs << 16) | (l << 5)); // w16 = lsl/lsr wL, wB
        emit(e, 0x53051411u | (rhs << 5)); // ubfx w17, wB, #5, #1
        emit(e, 0x7100023fu); // cmp w17, #0
        emit(e, 0x1a9f0200u | d); // csel wD, w16, wzr, eq
        return;
    }
    case 0x036: case 0x436: { // sld / srd (check bit 6 -> 0 if sh >= 64!)
        l = host_reg(e, t, 0); rhs = host_reg(e, b, 0); d = host_reg(e, a, 1);
        emit(e, (xo == 0x036 ? 0x9ac02010u : 0x9ac02410u) | (rhs << 16) | (l << 5)); // x16 = lsl/lsr xL, xB
        emit(e, 0xd3461811u | (rhs << 5)); // ubfx x17, xB, #6, #1
        emit(e, 0xf100023fu); // cmp x17, #0
        emit(e, 0x9a9f0200u | d); // csel xD, x16, xzr, eq
        return;
    }
    case 1584: { // sraw
        l = host_reg(e, t, 0); rhs = host_reg(e, b, 0);
        emit(e, 0x93407c10u | (l << 5)); // sxtw x16, wL
        emit(e, 0xd3401411u | (rhs << 5)); // ubfx x17, xB, #0, #6
        emit(e, 0x9ad12a0fu); // asr x15, x16, x17
        emit(e, 0xd2800030u); // mov x16, #1
        emit(e, 0x9ad12210u); // lsl x16, x16, x17
        emit(e, 0xd1000610u); // sub x16, x16, #1
        emit(e, 0x2a0003f1u | (l << 16)); // mov w17, wL
        emit(e, 0xea10023fu); // tst x17, x16
        emit(e, 0x1a9f07f0u); // cset w16, ne
        emit(e, 0x7100001fu | (l << 5)); // cmp wL, #0
        emit(e, 0x1a9fb210u); // csel w16, w16, wzr, lt
        emit(e, 0xb9002270u); // str w16, [x19, #32]
        d = host_reg(e, a, 1);
        emit(e, 0xaa0f03e0u | d); // mov xD, x15
        return;
    }
    case 18: l = host_reg(e, a, 0); rhs = host_reg(e, b, 0); d = host_reg(e, t, 1); emit(e, 0x9bc07c00u | (rhs << 16) | (l << 5) | d); return;
    case 146: l = host_reg(e, a, 0); rhs = host_reg(e, b, 0); d = host_reg(e, t, 1); emit(e, 0x9b407c00u | (rhs << 16) | (l << 5) | d); return;
    case 150: l = host_reg(e, a, 0); rhs = host_reg(e, b, 0); d = host_reg(e, t, 1); emit(e, 0x9b207c10u | (rhs << 16) | (l << 5)); emit(e, 0x9360fe00u | d); return; // asr xD, x16, #32
    case 22: l = host_reg(e, a, 0); rhs = host_reg(e, b, 0); d = host_reg(e, t, 1); emit(e, 0x9ba07c10u | (rhs << 16) | (l << 5)); emit(e, 0xd360fe00u | d); return; // lsr xD, x16, #32
    case 918: case 982: { // divwu / divw
        l = host_reg(e, a, 0); rhs = host_reg(e, b, 0);
        uint32_t p_zero = e->size;
        emit(e, 0x34000000u | rhs); // cbz wB, .bail
        // Bail in cold:
        uint32_t idx = record_bail_here(e, p_zero);
        (void)idx;
        d = host_reg(e, t, 1);
        emit(e, (xo == 918 ? 0x1ac00800u : 0x1ac00c00u) | (rhs << 16) | (l << 5) | d);
        if (xo == 982) emit(e, 0x93407c00u | (d << 5) | d); // sxtw xD, wD
        return;
    }
    }
    if ((w & 0xfc0007ffu) == 0x7c000392u || (w & 0xfc0007ffu) == 0x7c0003d2u) { // divdu / divd
        int sgn = (w & 0xfc0007ffu) == 0x7c0003d2u;
        l = host_reg(e, a, 0); rhs = host_reg(e, b, 0);
        uint32_t p_zero = e->size;
        emit(e, 0xb4000000u | rhs); // cbz xB, .bail
        record_bail_here(e, p_zero);
        if (sgn) {
            // Also check g[a] == INT64_MIN && g[b] == -1
            emit(e, 0xb100041fu | (rhs << 5)); // cmn xB, #1 -> eq if xB == -1
            uint32_t p_ok = e->size;
            emit(e, 0x54000001u); // b.ne ok
            emit(e, 0xd2f00010u); // mov x16, #0x8000000000000000
            emit(e, 0xeb10001fu | (l << 5)); // cmp xA, x16
            uint32_t p_ov = e->size;
            emit(e, 0x54000000u); // b.eq .bail
            record_bail_here(e, p_ov);
            e->code[p_ok] |= ((e->size - p_ok) & 0x7ffffu) << 5;
        }
        d = host_reg(e, t, 1);
        emit(e, (sgn ? 0x9ac00c00u : 0x9ac00800u) | (rhs << 16) | (l << 5) | d);
        return;
    }
    if ((w & 0xfc0007ffu) == 0x7c0001d6u) { // mullw -> (int64_t)(int32_t)(g[a]*g[b])
        l = host_reg(e, a, 0); rhs = host_reg(e, b, 0); d = host_reg(e, t, 1);
        emit(e, 0x1b007c00u | (rhs << 16) | (l << 5) | d);
        emit(e, 0x93407c00u | (d << 5) | d);
        return;
    }
    if ((w & 0xfc0007ffu) == 0x7c000670u) { // srawi
        l = host_reg(e, t, 0); d = host_reg(e, a, 1);
        if (b == 0) {
            emit(e, 0xb900227fu); // str wzr, [x19, #32]
            emit(e, 0x93407c00u | (l << 5) | d);
        } else {
            uint32_t mask = (1u << b) - 1u;
            emit_mov32(e, 17, mask);
            emit(e, 0x6a11001fu | (l << 5)); // tst wL, w17
            emit(e, 0x1a9f07f0u); // cset w16, ne
            emit(e, 0x7100001fu | (l << 5)); // cmp wL, #0
            emit(e, 0x1a9fb210u); // csel w16, w16, wzr, lt
            emit(e, 0xb9002270u); // str w16, [x19, #32]
            emit(e, 0x13007c00u | (b << 16) | (l << 5) | d); // asr wD, wL, #b
            emit(e, 0x93407c00u | (d << 5) | d); // sxtw xD, wD
        }
        return;
    }
    if ((w & 0xfc0007fcu) == 0x7c000674u) { // sradi
        unsigned sh = b | ((w & 2) << 4);
        l = host_reg(e, t, 0); d = host_reg(e, a, 1);
        if (sh == 0) {
            emit(e, 0xb900227fu);
            emit(e, 0xaa0003e0u | (l << 16) | d);
        } else {
            uint64_t mask = ((uint64_t)1 << sh) - 1u;
            emit_mov64_imm(e, 17, mask);
            emit(e, 0xea11001fu | (l << 5)); // tst xL, x17
            emit(e, 0x1a9f07f0u); // cset w16, ne
            emit(e, 0xf100001fu | (l << 5)); // cmp xL, #0
            emit(e, 0x1a9fb210u); // csel w16, w16, wzr, lt
            emit(e, 0xb9002270u); // str w16, [x19, #32]
            emit(e, 0x9340fc00u | (sh << 16) | (l << 5) | d); // asr xD, xL, #sh
        }
        if (w & 1) {
            emit(e, 0xf100001fu | (d << 5));
            emit_set_eq_from_nzcv(e);
        }
        return;
    }
    if ((w & 0xfc00fffeu) == 0x7c000194u) { // addze
        l = host_reg(e, a, 0);
        emit(e, 0xb9402270u); // ldr w16, [x19, #32]
        d = host_reg(e, t, 1);
        emit(e, 0xab100000u | (l << 5) | d); // adds xD, xL, x16
        emit(e, 0x9a9f37f0u); // cset x16, cs
        emit(e, 0xb9002270u);
        if (w & 1) {
            emit(e, 0xf100001fu | (d << 5));
            emit_set_eq_from_nzcv(e);
        }
        return;
    }
    if ((w & 0xfc0007ffu) == 0x7c000051u) { // subf.
        l = host_reg(e, a, 0); rhs = host_reg(e, b, 0); d = host_reg(e, t, 1);
        emit(e, 0xeb000000u | (l << 16) | (rhs << 5) | d); // subs xD, xRhs, xL
        emit(e, 0xf100001fu | (d << 5)); // cmp xD, #0
        emit(e, 0x52800051u); // mov w17, #2
        emit(e, 0x52800090u); // mov w16, #4
        emit(e, 0x5280010fu); // mov w15, #8
        emit(e, 0x1a9041f0u);
        emit(e, 0x1a900230u);
        emit_store_cr(e, 0, 16);
        emit_set_eq_from_nzcv(e);
        return;
    }
    if ((w & 0xfc00ffffu) == 0x7c0000d0u) { // neg
        l = host_reg(e, a, 0); d = host_reg(e, t, 1);
        emit(e, 0xcb0003e0u | (l << 16) | d); // sub xD, xzr, xL
        return;
    }
    if ((w & 0xfc0007bfu) == 0x7c000000u) { // cmp / cmpl
        l = host_reg(e, a, 0); rhs = host_reg(e, b, 0);
        emit(e, (t & 1) ? (0xeb00001fu | (rhs << 16) | (l << 5)) : (0x6b00001fu | (rhs << 16) | (l << 5)));
        emit_cmp_write_cr(e, t >> 2, t, !(w & 64), t & 1);
        return;
    }
    if ((w & 0xfc100fffu) == 0x7c100026u || (w & 0xfc1fffffu) == 0x7c000026u) { // mfocrf / mfcr
        int single = (w & 0xfc100fffu) == 0x7c100026u;
        d = host_reg(e, t, 1);
        emit(e, 0xd2800000u | d); // mov xD, #0
        for (unsigned j = 0; j < 8; j++) {
            if (!single || (w & (0x80000u >> j))) {
                emit_load_cr(e, j, 16);
                if (single) {
                    unsigned sh = 28 - j * 4;
                    if (sh) emit(e, 0xd3400210u | (((64 - sh) & 63) << 16) | ((63 - sh) << 10));
                    emit(e, 0xaa100000u | (d << 5) | d);
                } else {
                    emit(e, 0x8b0013efu | (d << 16)); // add x15, xzr, xD, lsl #4
                    emit(e, 0xaa1001e0u | d); // orr xD, x15, x16
                }
            }
        }
        return;
    }
    if ((w & 0xfc000fffu) == 0x7c000120u) { // mtcrf
        l = host_reg(e, t, 0);
        for (unsigned j = 0; j < 8; j++) {
            if (w & (0x80000u >> j)) {
                unsigned sh = 28 - 4 * j;
                emit(e, 0xd3400010u | (sh << 16) | ((sh + 3) << 10) | (l << 5));
                emit_store_cr(e, j, 16);
                if (j == 0) {
                    emit(e, 0x53010610u); // ubfx w16, w16, #1, #1
                    emit(e, 0xb9002670u);
                }
            }
        }
        return;
    }
    if ((w & 0xfc1fffffu) == 0x7c0802a6u) { d = host_reg(e, t, 1); emit(e, 0xf9401660u | d); return; } // mflr
    if ((w & 0xfc1fffffu) == 0x7c0902a6u) { d = host_reg(e, t, 1); emit(e, 0xf9401a60u | d); return; } // mfctr
    if ((w & 0xfc1fffffu) == 0x7c0803a6u) { l = host_reg(e, t, 0); emit(e, 0xf9001660u | l); return; } // mtlr
    if ((w & 0xfc1fffffu) == 0x7c0903a6u) { l = host_reg(e, t, 0); emit(e, 0xf9001a60u | l); return; } // mtctr

    if ((w & 0xfc0007ffu) == 0x7c000379u) { // or.
        l = host_reg(e, t, 0); rhs = host_reg(e, b, 0); d = host_reg(e, a, 1);
        emit(e, 0xaa000000u | (rhs << 16) | (l << 5) | d);
        emit(e, 0xf100001fu | (d << 5));
        emit_set_eq_from_nzcv(e);
        return;
    }
    int logic = xo == 0x038 || xo == 0x078 || xo == 0x378 || xo == 0x278 || xo == 0x0f8;
    switch (xo) {
    case 0x214: ins = 0x8b000000u; break;
    case 0x050: ins = 0xcb000000u; break;
    case 0x038: ins = 0x8a000000u; break;
    case 0x078: ins = 0x8a200000u; break; // andc -> bic
    case 0x378: ins = 0xaa000000u; break;
    case 0x278: ins = 0xca000000u; break;
    case 0x0f8: ins = 0xaa000000u; break; // nor -> orr + mvn
    case 0x1d2: ins = 0x9b007c00u; break;
    default: return;
    }
    l = host_reg(e, logic ? t : a, 0);
    rhs = host_reg(e, b, 0);
    d = host_reg(e, logic ? a : t, 1);
    if (xo == 0x050) { unsigned tmp = l; l = rhs; rhs = tmp; }
    emit(e, ins | (rhs << 16) | (l << 5) | d);
    if (xo == 0x0f8) emit(e, 0xaa2003e0u | (d << 16) | d); // orn xD, xzr, xD
}

static int translate_insn(Emitter *e, uint32_t w) {
    unsigned op = w >> 26, t = (w >> 21) & 31, a = (w >> 16) & 31, b = (w >> 11) & 31, xo = w & 2047;
    if (!jit_can_translate(w)) return 0;
    if (op == 4) { emit_vmx_op(e, w); return 1; }
    if (op == 59 || op == 63) { emit_fp_op(e, w); return 1; }
    // Memory ops
    MemOp m = {0};
    int is_mem = 0, indexed = 0, disp = (int16_t)w;
    m.reg = t; m.byte_rev = 1; m.update_reg = -1;
    if (op == 32 || op == 33 || op == 34 || op == 35 || op == 36 || op == 37 ||
        op == 38 || op == 39 || op == 40 || op == 41 || op == 44 || op == 45 ||
        op == 48 || op == 49 || op == 50 || op == 52 || op == 53 || op == 54 ||
        op == 58 || op == 62) {
        is_mem = 1;
        m.is_store = (op == 36 || op == 37 || op == 38 || op == 39 || op == 44 || op == 45 ||
                      op == 52 || op == 53 || op == 54 || op == 62);
        m.is_fp = (op >= 48 && op <= 54);
        m.sz = (op == 34 || op == 35 || op == 38 || op == 39) ? 1 :
               (op == 40 || op == 41 || op == 44 || op == 45) ? 2 :
               (op == 50 || op == 54 || op == 62 || (op == 58 && (w & 3) != 2)) ? 8 : 4;
        if (op == 58 && (w & 3) == 2) m.sign_ext = 1;
        if (op == 58 || op == 62) disp = (int16_t)(w & 0xfffc);
        if (op == 33 || op == 35 || op == 37 || op == 39 || op == 41 || op == 45 ||
            op == 49 || op == 53 || ((op == 58 || op == 62) && (w & 3) == 1)) m.update_reg = a;
    } else if (op == 31 && (xo == 46 || xo == 110 || xo == 174 || xo == 302 || xo == 430 ||
               xo == 558 || xo == 814 || xo == 1068 || xo == 1324 || xo == 42 ||
               xo == 298 || xo == 362 || xo == 1070 || xo == 1326 || xo == 1198 ||
               xo == 1966 || xo == 206 || xo == 462 || xo == 142 || xo == 398 || xo == 270)) {
        is_mem = 1; indexed = 1;
        m.is_store = (xo == 302 || xo == 430 || xo == 814 || xo == 1324 || xo == 298 ||
                      xo == 362 || xo == 1326 || xo == 1966 || xo == 462 || xo == 398 || xo == 270);
        m.is_fp = (xo == 1070 || xo == 1326 || xo == 1198 || xo == 1966);
        m.is_vr = (xo == 206 || xo == 462 || xo == 142 || xo == 398 || xo == 270);
        if (xo == 1068 || xo == 1324 || xo == 1966) m.byte_rev = 0;
        m.sz = (xo == 174 || xo == 430 || xo == 270) ? 1 :
               (xo == 558 || xo == 814) ? 2 :
               (xo == 42 || xo == 298 || xo == 362 || xo == 1198) ? 8 :
               (xo == 206 || xo == 462) ? 16 : 4;
        if (xo == 110 || xo == 362) m.update_reg = a;
    } else if (op == 31 && (xo == 40 || xo == 168 || xo == 301 || xo == 429)) {
        is_mem = 1; indexed = 1;
        m.is_store = (xo == 301 || xo == 429);
        m.sz = (xo == 168 || xo == 429) ? 8 : 4;
        m.rsv = m.is_store ? 2 : 1;
    }
    if (is_mem) {
        if (m.is_store && !m.is_fp && !m.is_vr) host_reg(e, m.reg, 0); // load store value BEFORE bounds check? Actually cold fault doesn't dirty anything!
        if (indexed) emit_load_ea_idx(e, a, b);
        else emit_load_ea_imm(e, a, disp);
        if (m.is_vr && m.sz == 16) emit(e, 0x927cee10u); // and x16, x16, #~15
        else if (m.is_vr && m.sz == 4) emit(e, 0x927eee10u); // and x16, x16, #~3
        emit_resolve_ptr(e, m.sz, emit_mem_body, &m);
        return 1;
    }
    emit_alu_op(e, w);
    return 1;
}

static void jit_init_stubs(void) {
    if (jit_failed || jit_enter_fn) return;
    if (!jit_memory) {
        void *mem = mmap(0, (size_t)JIT_PAGE * JIT_PAGES, 0, 0x22, -1, 0);
        if (mem == (void*)-1) { jit_failed = 1; return; }
        jit_memory = mem;
    }
    if (mprotect(jit_memory, JIT_PAGE, 3)) { jit_failed = 1; return; }
    uint32_t *c = (uint32_t*)jit_memory;
    uint32_t sz = 0;
    // Stub 1: jit_enter_fn(JitEnv *env, void *fn) -> offset 0
    uint32_t enter_off = sz;
    // stp x19, x20, [sp, #-96]!; stp x21..x30
    c[sz++] = 0xa9ba53f3u; // stp x19, x20, [sp, #-96]!
    c[sz++] = 0xa9015bf5u; // stp x21, x22, [sp, #16]
    c[sz++] = 0xa90263f7u; // stp x23, x24, [sp, #32]
    c[sz++] = 0xa9036bf9u; // stp x25, x26, [sp, #48]
    c[sz++] = 0xa90473fbu; // stp x27, x28, [sp, #64]
    c[sz++] = 0xa9057bfdu; // stp x29, x30, [sp, #80]
    c[sz++] = 0xaa0003f3u; // mov x19, x0 (env)
    c[sz++] = 0xf9402274u; // ldr x20, [x19, #64] (mainmem)
    c[sz++] = 0xf9402675u; // ldr x21, [x19, #72] (main_cap)
    c[sz++] = 0xf9400276u; // ldr x22, [x19, #0]  (regs)
    c[sz++] = 0xf9400677u; // ldr x23, [x19, #8]  (fp)
    c[sz++] = 0xf9404678u; // ldr x24, [x19, #136](remaining)
    c[sz++] = 0xf9400a79u; // ldr x25, [x19, #16] (vr)
    c[sz++] = 0xf9400e7au; // ldr x26, [x19, #24] (cr)
    c[sz++] = 0xf9404e7bu; // ldr x27, [x19, #152](jit_table)
    uint32_t adr_slow = sz;
    c[sz++] = 0x1000001cu; // adr x28, mem_slow_stub (patched below!)
    c[sz++] = 0xd61f0020u; // br x1

    // Stub 2: jit_exit_ptr: w0=pc, w1=status
    uint32_t exit_off = sz;
    c[sz++] = 0xf9004260u; // str x0, [x19, #128] (env->pc)
    c[sz++] = 0xf9004678u; // str x24, [x19, #136] (env->remaining)
    c[sz++] = 0xf9004a61u; // str x1, [x19, #144] (env->status)
    c[sz++] = 0xa9415bf5u; // ldp x21, x22, [sp, #16]
    c[sz++] = 0xa94263f7u; // ldp x23, x24, [sp, #32]
    c[sz++] = 0xa9436bf9u; // ldp x25, x26, [sp, #48]
    c[sz++] = 0xa94473fbu; // ldp x27, x28, [sp, #64]
    c[sz++] = 0xa9457bfdu; // ldp x29, x30, [sp, #80]
    c[sz++] = 0xa8c653f3u; // ldp x19, x20, [sp], #96
    c[sz++] = 0xd65f03c0u; // ret

    // Stub 3: jit_dispatch_ptr: w0 = target guest_pc.
    uint32_t disp_off = sz;
    c[sz++] = 0x53027c10u; // lsr w16, w0, #2
    c[sz++] = 0x4a404610u; // eor w16, w16, w0, lsr #17
    c[sz++] = 0x12004210u; // and w16, w16, #0x1ffff
    c[sz++] = 0x8b101770u; // add x16, x27, x16, lsl #5
    // Way 0:
    c[sz++] = 0xa940460fu; // ldp x15, x17, [x16]
    c[sz++] = 0x6b0001ffu; // cmp w15, w0
    uint32_t p_w0_ne = sz++;
    c[sz++] = 0xb4000040u | 17u; // cbz x17, +8
    c[sz++] = 0xd61f0220u; // br x17
    // Way 1:
    uint32_t way1_off = sz;
    c[p_w0_ne] = 0x54000001u | (((way1_off - p_w0_ne) & 0x7ffffu) << 5);
    c[sz++] = 0xa941460fu; // ldp x15, x17, [x16, #16]
    c[sz++] = 0x6b0001ffu; // cmp w15, w0
    uint32_t p_w1_ne = sz++;
    c[sz++] = 0xb4000040u | 17u; // cbz x17, +8
    c[sz++] = 0xd61f0220u; // br x17
    uint32_t miss_off = sz;
    c[p_w1_ne] = 0x54000001u | (((miss_off - p_w1_ne) & 0x7ffffu) << 5);
    c[sz++] = 0x52800001u; // mov w1, #0
    uint32_t b_exit = sz++;
    c[b_exit] = 0x14000000u | ((uint32_t)(exit_off - b_exit) & 0x03ffffffu);

    // Stub 4: mem_slow_stub: x16=EA, w17=sz -> returns x17=host_ptr or 0.
    // Preserves x0..x12, x16, x18..x29. Clobbers x13, x14, x15, x17.
    uint32_t slow_off = sz;
    int32_t diff_bytes = (int32_t)((slow_off - adr_slow) * 4);
    c[adr_slow] = 0x1000001cu | (((uint32_t)diff_bytes & 3u) << 29) | ((((uint32_t)diff_bytes >> 2) & 0x7ffffu) << 5);
    c[sz++] = 0x2a1103edu; // mov w13, w17 (save sz, zero-extended)
    // Exact tail of mainmem check:
    c[sz++] = 0xeb0d02bfu; // cmp x21, x13
    uint32_t p_m0 = sz++;
    c[sz++] = 0xcb0d02afu; // sub x15, x21, x13
    c[sz++] = 0xeb0f021fu; // cmp x16, x15
    uint32_t p_m1 = sz++;
    c[sz++] = 0x8b100291u; // add x17, x20, x16
    c[sz++] = 0xd65f03c0u; // ret
    // VM_BASE (0x20000000 .. 0x2fffffff):
    uint32_t l_vm = sz;
    c[p_m0] = 0x54000003u | (((l_vm - p_m0) & 0x7ffffu) << 5);
    c[p_m1] = 0x54000008u | (((l_vm - p_m1) & 0x7ffffu) << 5);
    c[sz++] = 0xf9402a6eu; // ldr x14, [x19, #80] (vm_back)
    uint32_t p_v0 = sz++;
    c[sz++] = 0xd2a4000fu; // movz x15, #0x2000, lsl #16
    c[sz++] = 0xcb0f020fu; // sub x15, x16, x15
    c[sz++] = 0xd2a20011u; // movz x17, #0x1000, lsl #16
    c[sz++] = 0xcb0d0231u; // sub x17, x17, x13
    c[sz++] = 0xeb1101ffu; // cmp x15, x17
    uint32_t p_v1 = sz++;
    c[sz++] = 0xf9402e71u; // ldr x17, [x19, #88] (vm_occ)
    c[sz++] = 0xd354fdeeu; // lsr x14, x15, #20
    c[sz++] = 0x386e6a2eu; // ldrb w14, [x17, x14]
    uint32_t p_v2 = sz++;
    c[sz++] = 0x8b0d01eeu; // add x14, x15, x13
    c[sz++] = 0xd10005ceu; // sub x14, x14, #1
    c[sz++] = 0xd354fdceu; // lsr x14, x14, #20
    c[sz++] = 0x386e6a2eu; // ldrb w14, [x17, x14]
    uint32_t p_v3 = sz++;
    c[sz++] = 0xf9402a71u; // ldr x17, [x19, #80] (vm_back)
    c[sz++] = 0x8b0f0231u; // add x17, x17, x15
    c[sz++] = 0xd65f03c0u; // ret
    // VRAM (0xc0000000 .. 0xcfffffff):
    uint32_t l_vr = sz;
    c[p_v0] = 0xb400000eu | (((l_vr - p_v0) & 0x7ffffu) << 5);
    c[p_v1] = 0x54000008u | (((l_vr - p_v1) & 0x7ffffu) << 5);
    c[p_v2] = 0x3400000eu | (((l_vr - p_v2) & 0x7ffffu) << 5);
    c[p_v3] = 0x3400000eu | (((l_vr - p_v3) & 0x7ffffu) << 5);
    c[sz++] = 0xf940326eu; // ldr x14, [x19, #96] (vram)
    uint32_t p_r0 = sz++;
    c[sz++] = 0xd2b8000fu; // movz x15, #0xc000, lsl #16
    c[sz++] = 0xcb0f020fu; // sub x15, x16, x15
    c[sz++] = 0xd2a20011u; // movz x17, #0x1000, lsl #16
    c[sz++] = 0xcb0d0231u; // sub x17, x17, x13
    c[sz++] = 0xeb1101ffu; // cmp x15, x17
    uint32_t p_r1 = sz++;
    c[sz++] = 0x8b0f01d1u; // add x17, x14, x15 (Rd=17, Rn=14, Rm=15)
    c[sz++] = 0xd65f03c0u; // ret
    uint32_t l_ex = sz;
    c[p_r0] = 0xb400000eu | (((l_ex - p_r0) & 0x7ffffu) << 5);
    c[p_r1] = 0x54000008u | (((l_ex - p_r1) & 0x7ffffu) << 5);
    // Fallback to env->extra(ea, sz) if extra!=0
    c[sz++] = 0xf940366fu; // ldr x15, [x19, #104] (extra)
    uint32_t p_null = sz++;
    // Save x0..x15, x16, x30 on stack cleanly (18 regs = 144 bytes):
    c[sz++] = 0xd10243ffu; // sub sp, sp, #144
    for (unsigned rg = 0; rg < 16; rg += 2) c[sz++] = 0xa90003e0u | (rg << 15) | ((rg + 1) << 10) | rg;
    c[sz++] = 0xa9087bf0u; // stp x16, x30, [sp, #128]
    c[sz++] = 0xaa1003e0u; // mov x0, x16 (ea)
    c[sz++] = 0x2a0d03e1u; // mov w1, w13 (sz)
    c[sz++] = 0xd63f01e0u; // blr x15
    c[sz++] = 0xaa0003f1u; // mov x17, x0
    c[sz++] = 0xa9487bf0u; // ldp x16, x30, [sp, #128]
    for (unsigned rg = 0; rg < 16; rg += 2) c[sz++] = 0xa94003e0u | (rg << 15) | ((rg + 1) << 10) | rg;
    c[sz++] = 0x910243ffu; // add sp, sp, #144
    c[sz++] = 0xd65f03c0u; // ret
    uint32_t l_zero = sz;
    c[p_null] = 0xb400000fu | (((l_zero - p_null) & 0x7ffffu) << 5);
    c[sz++] = 0xd2800011u; // mov x17, #0
    c[sz++] = 0xd65f03c0u; // ret

    __builtin___clear_cache((char*)jit_memory, (char*)(jit_memory + sz * 4));
    if (mprotect(jit_memory, JIT_PAGE, 5)) { jit_failed = 1; return; }
    jit_used = JIT_PAGE;
    jit_enter_fn = (void (*)(JitEnv*, void*))(void*)(c + enter_off);
    jit_exit_ptr = (void*)(c + exit_off);
    jit_dispatch_ptr = (void*)(c + disp_off);
    jit_mem_slow_ptr = (void*)(c + slow_off);
}

static uint32_t jit_hash32(const uint8_t *src, unsigned n) {
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < n; i++) {
        uint32_t w = (src[4*i] << 24) | (src[4*i+1] << 16) | (src[4*i+2] << 8) | src[4*i+3];
        h = (h ^ w) * 16777619u;
    }
    return h;
}

static void jit_reset_all(void) {
    __builtin_memset(jit_table, 0, sizeof(jit_table));
    __builtin_memset(jit_meta, 0, sizeof(jit_meta));
    if (jit_enter_fn) jit_used = JIT_PAGE;
    jit_blocks = jit_vectors = jit_invalid = jit_ops = jit_runs = 0;
}

static JitSlot *jit_lookup_bucket(uint32_t guest_pc) {
    unsigned b = ((guest_pc >> 2) ^ (guest_pc >> 17)) & (JIT_BUCKETS - 1);
    return &jit_table[b * 2];
}

static JitSlot *jit_slot(uint32_t guest_pc) {
    JitSlot *p = jit_lookup_bucket(guest_pc);
    if (p[0].guest_pc == guest_pc || (!p[0].fn && p[0].uses == 0)) return &p[0];
    if (p[1].guest_pc == guest_pc || !p[1].fn) return &p[1];
    return p[0].uses <= p[1].uses ? &p[0] : &p[1];
}

static unsigned jit_compile_at(JitSlot *slot, const uint8_t *src, uint32_t guest_pc, unsigned available) {
    if (jit_failed) return 0;
    jit_init_stubs();
    if (jit_failed) return 0;
    if (available > JIT_MAX) available = JIT_MAX;
    uint8_t bb_start[JIT_MAX + 1] = {0};
    uint32_t words[JIT_MAX];
    unsigned max_fwd = 0, n = 0;
    for (unsigned k = 0; k < available; k++) {
        uint32_t w = (src[4*k] << 24) | (src[4*k+1] << 16) | (src[4*k+2] << 8) | src[4*k+3];
        if (!jit_can_translate(w)) break;
        words[k] = w;
        n = k + 1;
        unsigned op = w >> 26;
        if (op == 16) {
            int32_t rel = (int16_t)(w & 0xfffcu);
            int32_t ti = (int32_t)k + (rel / 4);
            if (ti >= 0 && (unsigned)ti <= k) bb_start[ti] = 1;
            else if (ti > (int32_t)k && (unsigned)ti < available) {
                bb_start[ti] = 1;
                if ((unsigned)ti > max_fwd) max_fwd = (unsigned)ti;
            }
            bb_start[k + 1] = 1;
        } else if (op == 18) {
            if (w & 1) break; // stop after bl (target via jit_dispatch!)
            int32_t off = (int32_t)(w & 0x03fffffcu);
            if (off & 0x02000000) off -= 0x04000000;
            int32_t ti = (w & 2) ? (off - (int32_t)guest_pc) / 4 : (int32_t)k + off / 4;
            if (ti >= 0 && (unsigned)ti <= k) bb_start[ti] = 1;
            else if (ti > (int32_t)k && (unsigned)ti < available) {
                bb_start[ti] = 1;
                if ((unsigned)ti > max_fwd) max_fwd = (unsigned)ti;
            }
            bb_start[k + 1] = 1;
            if (k >= max_fwd) break;
        } else if (op == 19) {
            if (w == 0x4e800020u || (w & 0xffe0fffeu) == 0x4e800420u) {
                bb_start[k + 1] = 1;
                if (k >= max_fwd) break;
            } else if ((w & 0xffffu) == 32) { // conditional bclr
                bb_start[k + 1] = 1;
            }
        }
    }
    if (n == 0) return 0;
    bb_start[0] = 1; bb_start[n] = 1;
    // Ensure no forward branch jumped over non-translatable instructions
    for (unsigned k = 0; k < n; k++) {
        uint32_t w = words[k];
        unsigned op = w >> 26;
        if ((op == 16 || op == 18) && !(w & 1)) {
            int32_t off = op == 16 ? (int16_t)(w & 0xfffcu) : ((int32_t)(w & 0x03fffffcu) | ((w & 0x02000000) ? 0xfc000000 : 0));
            int32_t ti = (op == 18 && (w & 2)) ? (off - (int32_t)guest_pc) / 4 : (int32_t)k + off / 4;
            if (ti >= (int32_t)n) bb_start[ti < JIT_MAX ? ti : JIT_MAX] = 0;
        }
    }

    static Emitter e;
    e.size = e.cold_size = e.dirty = 0;
    e.next = 2; e.base_pc = guest_pc; e.cur_pc = guest_pc; e.bb_offset = 0;
    e.exit_count = e.bail_count = e.cold_patch_count = e.cold_ret_count = 0;
    for (int i = 0; i < 32; i++) e.reg[i] = 0;
    uint32_t ins_code_off[JIT_MAX + 1];
    uint8_t bb_emitted[JIT_MAX + 1] = {0};
    uint32_t br_patches[JIT_MAX];
    int32_t br_targets[JIT_MAX]; // >=0 internal idx, <0 nothing
    uint32_t br_cond[JIT_MAX]; // 0xffffffff = b, else cond (0..15)
    uint32_t br_cnt = 0;
    unsigned bb_len[JIT_MAX] = {0};
    for (unsigned s = 0; s < n; ) {
        unsigned eidx = s + 1;
        while (eidx < n && !bb_start[eidx]) eidx++;
        bb_len[s] = eidx - s;
        s = eidx;
    }

    unsigned cur_bb_len = bb_len[0], vecs = 0;
    for (unsigned k = 0; k < n; k++) {
        if (e.size > JIT_CODE_MAX - 80 || e.cold_size > JIT_COLD_MAX - 80) { n = k; break; }
        e.cur_pc = guest_pc + 4 * k;
        if (bb_start[k]) {
            if (k > 0) {
                flush_regs(&e);
                // Fallthrough from previous BB already ended at branch or non-branch:
                // wait if k-1 wasn't unconditional branch/ret, decrement bb_offset:
                uint32_t prev_w = words[k - 1];
                unsigned pop = prev_w >> 26;
                int prev_uncond = (pop == 18 && !(prev_w & 1)) ||
                                  (pop == 19 && (prev_w == 0x4e800020u || (prev_w & 0xffe0fffeu) == 0x4e800420u));
                if (!prev_uncond && e.bb_offset > 0) {
                    if (e.bb_offset < 4096) emit(&e, 0xd1000318u | (e.bb_offset << 10));
                    else { emit_mov32(&e, 15, e.bb_offset); emit(&e, 0xcb0f0318u); }
                }
            }
            ins_code_off[k] = e.size;
            bb_emitted[k] = 1;
            e.bb_offset = 0;
            cur_bb_len = bb_len[k];
            // Check remaining budget >= cur_bb_len
            if (cur_bb_len < 4096) emit(&e, 0xf100031fu | (cur_bb_len << 10));
            else { emit_mov32(&e, 15, cur_bb_len); emit(&e, 0xeb0f031fu); }
            uint32_t p_lo = e.size;
            emit(&e, 0x54000003u); // b.lo exit
            e.exit_patches[e.exit_count] = p_lo;
            e.exit_pc[e.exit_count++] = e.cur_pc;
        }
        uint32_t w = words[k];
        unsigned op = w >> 26, t = (w >> 21) & 31, a = (w >> 16) & 31;
        e.bb_offset++;
        if (op == 4) vecs++;

        if (op == 16) {
            flush_regs(&e);
            unsigned bo = t & ~1u;
            if (bo == 6 || bo == 14) bo -= 2;
            if (bo == 24) bo = 16;
            if (bo == 26) bo = 18;
            int32_t d = (int16_t)(w & 0xfffcu);
            uint32_t target_pc = e.cur_pc + d;
            int32_t ti = (int32_t)k + d / 4;
            int internal = (ti >= 0 && (unsigned)ti < n && bb_start[ti]);
            if (bo == 16 || bo == 18) { // bdnz / bdz
                emit(&e, 0xf9401a71u); // ldr x17, [x19, #48] (ctr)
                emit(&e, 0xf1000631u); // subs x17, x17, #1
                emit(&e, 0xf9001a71u); // str x17, [x19, #48]
            } else if (a == 2) {
                emit(&e, 0xb9402670u); // ldr w16, [x19, #36] (eq)
                emit(&e, 0x7100021fu); // cmp w16, #0
            } else {
                emit_load_cr(&e, a >> 2, 16);
                unsigned bit = 3 - (a & 3);
                emit(&e, 0x53000210u | (bit << 16) | (bit << 10)); // ubfx w16, w16, #bit, #1
                emit(&e, 0x7100021fu); // cmp w16, #0
            }
            unsigned cond = (bo == 16 || bo == 12) ? 1u : 0u; // ne(1) or eq(0)
            // Always decrement bb_offset before branching!
            emit(&e, 0xd1000318u | (e.bb_offset << 10));
            e.bb_offset = 0;
            if (internal) {
                br_patches[br_cnt] = e.size;
                br_targets[br_cnt] = ti;
                br_cond[br_cnt++] = cond;
                emit(&e, 0x54000000u | cond);
            } else {
                // If NOT taken -> jump past dispatch! If taken -> set w0=target_pc, b dispatch!
                uint32_t p_nt = e.size;
                emit(&e, 0x54000000u | (cond ^ 1u));
                emit_mov32(&e, 0, target_pc);
                e.exit_patches[e.exit_count] = e.size;
                e.exit_pc[e.exit_count++] = 0xfffffffe; // marker: jump to jit_dispatch_ptr!
                emit(&e, 0x14000000u);
                e.code[p_nt] |= ((e.size - p_nt) & 0x7ffffu) << 5;
            }
            continue;
        }
        if (op == 18) {
            flush_regs(&e);
            int32_t off = (int32_t)(w & 0x03fffffcu);
            if (off & 0x02000000) off -= 0x04000000;
            uint32_t target_pc = (w & 2) ? (uint32_t)off : (e.cur_pc + off);
            if (w & 1) {
                emit_mov32(&e, 17, e.cur_pc + 4);
                emit(&e, 0xf9001671u); // str x17, [x19, #40] (lr)
            }
            emit(&e, 0xd1000318u | (e.bb_offset << 10));
            e.bb_offset = 0;
            int32_t ti = (int32_t)(target_pc - guest_pc) / 4;
            if (!(w & 1) && target_pc >= guest_pc && (target_pc - guest_pc) % 4 == 0 && ti >= 0 && (unsigned)ti < n && bb_start[ti]) {
                br_patches[br_cnt] = e.size;
                br_targets[br_cnt] = ti;
                br_cond[br_cnt++] = 0xffffffffu;
                emit(&e, 0x14000000u);
            } else {
                emit_mov32(&e, 0, target_pc);
                e.exit_patches[e.exit_count] = e.size;
                e.exit_pc[e.exit_count++] = 0xfffffffe;
                emit(&e, 0x14000000u);
            }
            continue;
        }
        if (op == 19 && (w == 0x4e800020u || (w & 0xffe0fffeu) == 0x4e800420u || (w & 0xffffu) == 32)) {
            flush_regs(&e);
            if ((w & 0xffe0fffeu) == 0x4e800420u) { // bcctr / bcctrl
                emit(&e, 0xf9401a60u); // ldr x0, [x19, #48] (ctr)
                emit(&e, 0x927ef400u); // and x0, x0, #~3
                uint32_t p_z = e.size;
                emit(&e, 0xb4000000u); // cbz x0, bail_at_cur_pc (with step-1!)
                // Bail out before executing invalid bcctr:
                e.bb_offset--; // don't count failed bcctr!
                record_bail_here(&e, p_z);
                e.bb_offset++;
                if (w & 1) {
                    emit_mov32(&e, 17, e.cur_pc + 4);
                    emit(&e, 0xf9001671u); // str x17, [x19, #40] (lr)
                }
                emit(&e, 0xd1000318u | (e.bb_offset << 10));
                e.bb_offset = 0;
                e.exit_patches[e.exit_count] = e.size;
                e.exit_pc[e.exit_count++] = 0xfffffffe;
                emit(&e, 0x14000000u);
                continue;
            }
            uint32_t p_skip = 0;
            int has_skip = 0;
            if (w != 0x4e800020u) { // conditional bclr
                has_skip = 1;
                if (a == 2) {
                    emit(&e, 0xb9402670u); // ldr w16, [x19, #36] (eq)
                    emit(&e, 0x7100021fu);
                } else {
                    emit_load_cr(&e, a >> 2, 16);
                    unsigned bit = 3 - (a & 3);
                    emit(&e, 0x53000210u | (bit << 16) | (bit << 10));
                    emit(&e, 0x7100021fu);
                }
                p_skip = e.size;
                emit(&e, 0x54000000u | (t == 12 ? 0u : 1u)); // skip if condition NOT met!
            }
            // Taken blr:
            emit(&e, 0xf9401660u); // ldr x0, [x19, #40] (lr)
            emit(&e, 0xb100041fu); // cmn x0, #1
            uint32_t p_ret = e.size;
            emit(&e, 0x54000000u); // b.eq ret_to_c
            emit(&e, 0xd1000318u | (e.bb_offset << 10)); // sub x24, x24, bb_offset
            emit(&e, 0x927ef400u); // and x0, x0, #~3
            e.exit_patches[e.exit_count] = e.size;
            e.exit_pc[e.exit_count++] = 0xfffffffe;
            emit(&e, 0x14000000u);
            // lr == ~0ULL return:
            e.code[p_ret] |= ((e.size - p_ret) & 0x7ffffu) << 5;
            if (e.bb_offset > 1) emit(&e, 0xd1000318u | ((e.bb_offset - 1) << 10));
            emit_mov32(&e, 0, e.cur_pc + 4);
            emit(&e, 0x52800021u); // mov w1, #1
            e.exit_patches[e.exit_count] = e.size;
            e.exit_pc[e.exit_count++] = 0xffffffffu;
            emit(&e, 0x14000000u);
            if (has_skip) {
                e.code[p_skip] |= ((e.size - p_skip) & 0x7ffffu) << 5;
                emit(&e, 0xd1000318u | (e.bb_offset << 10));
                e.bb_offset = 0;
            } else e.bb_offset = 0;
            continue;
        }
        // Check if we ran out of cached GPR slots (keep x13/x14 free as slow-stub scratch)
        if (e.next >= 11) flush_regs(&e);
        translate_insn(&e, w);
    }
    if (n == 0) return 0;

    // If last BB can fall through, flush and dispatch to guest_pc + 4 * n
    uint32_t last_w = words[n - 1];
    unsigned lop = last_w >> 26;
    int last_uncond = (lop == 18 && !(last_w & 1)) ||
                      (lop == 19 && (last_w == 0x4e800020u || (last_w & 0xffe0fffeu) == 0x4e800420u));
    if (!last_uncond) {
        flush_regs(&e);
        if (e.bb_offset > 0) {
            if (e.bb_offset < 4096) emit(&e, 0xd1000318u | (e.bb_offset << 10));
            else { emit_mov32(&e, 15, e.bb_offset); emit(&e, 0xcb0f0318u); }
        }
        emit_mov32(&e, 0, guest_pc + 4 * n);
        e.exit_patches[e.exit_count] = e.size;
        e.exit_pc[e.exit_count++] = 0xfffffffe;
        emit(&e, 0x14000000u);
    }

    // Reserve JIT page space for main code + cold + bail stubs
    uint32_t main_words = e.size;
    // Append bail stubs to cold
    for (uint32_t i = 0; i < e.bail_count; i++) {
        uint32_t boff = e.cold_size;
        uint32_t p = e.bail_patches[i];
        // Branch in code[] to cold[boff]: record as cold_patch!
        e.cold_patches[e.cold_patch_count] = p;
        e.cold_targets[e.cold_patch_count++] = boff;
        emit_flush_snapshot(&e, e.bail_dirty[i], e.bail_reg[i]);
        if (e.bail_ops[i]) {
            if (e.bail_ops[i] < 4096) emit_cold(&e, 0xd1000318u | (e.bail_ops[i] << 10));
            else { emit_mov32_cold(&e, 15, e.bail_ops[i]); emit_cold(&e, 0xcb0f0318u); }
        }
        emit_mov32_cold(&e, 0, e.bail_pc[i]);
        emit_cold(&e, 0x52800001u); // mov w1, #0
        e.exit_patches[e.exit_count] = 0x80000000u | e.cold_size;
        e.exit_pc[e.exit_count++] = 0xffffffffu;
        emit_cold(&e, 0x14000000u);
    }

    // Emit exit stubs at end of code for budget bails (`pc` != ~0 and != ~1)
    uint32_t extra_exit_words = 0;
    for (uint32_t i = 0; i < e.exit_count; i++) {
        if (e.exit_pc[i] < 0xfffffffeu) extra_exit_words += 4;
    }

    unsigned total_words = main_words + e.cold_size + extra_exit_words;
    unsigned len = total_words * 4;
    if (jit_used % JIT_PAGE + len > JIT_PAGE) jit_used = (jit_used + JIT_PAGE - 1) & ~(JIT_PAGE - 1);
    if (jit_used + len > (unsigned)JIT_PAGE * JIT_PAGES) return 0;

    uint8_t *dst = jit_memory + jit_used;
    uint32_t *out = (uint32_t*)dst;
    uint8_t *page = jit_memory + (jit_used & ~(JIT_PAGE - 1));
    if (mprotect(page, JIT_PAGE, 3)) { jit_failed = 1; return 0; }

    __builtin_memcpy(out, e.code, main_words * 4);
    __builtin_memcpy(out + main_words, e.cold, e.cold_size * 4);

    // Patch internal branches
    for (uint32_t i = 0; i < br_cnt; i++) {
        uint32_t p = br_patches[i], tgt = ins_code_off[br_targets[i]];
        int32_t rel = (int32_t)(tgt - p);
        if (br_cond[i] == 0xffffffffu) out[p] = 0x14000000u | ((uint32_t)rel & 0x03ffffffu);
        else out[p] = 0x54000000u | (((uint32_t)rel & 0x7ffffu) << 5) | br_cond[i];
    }
    // Patch cold forward jumps (from main code to cold[])
    for (uint32_t i = 0; i < e.cold_patch_count; i++) {
        uint32_t p = e.cold_patches[i], tgt = main_words + e.cold_targets[i];
        int32_t rel = (int32_t)(tgt - p);
        if ((out[p] >> 26) == 5) out[p] = 0x14000000u | ((uint32_t)rel & 0x03ffffffu);
        else out[p] = (out[p] & 0xff00001fu) | (((uint32_t)rel & 0x7ffffu) << 5);
    }
    // Patch cold return jumps (from cold[] back to main[])
    for (uint32_t i = 0; i < e.cold_ret_count; i++) {
        uint32_t p = main_words + e.cold_ret_patches[i], tgt = e.cold_ret_targets[i];
        int32_t rel = (int32_t)(tgt - p);
        out[p] = 0x14000000u | ((uint32_t)rel & 0x03ffffffu);
    }
    // Patch exit/dispatch branches
    uint32_t estub = main_words + e.cold_size;
    for (uint32_t i = 0; i < e.exit_count; i++) {
        uint32_t idx = e.exit_patches[i];
        int in_cold = (idx & 0x80000000u) != 0;
        uint32_t p = (idx & 0x7fffffffu) + (in_cold ? main_words : 0);
        if (e.exit_pc[i] == 0xfffffffeu) {
            int64_t rel = ((uint32_t*)jit_dispatch_ptr - (out + p));
            out[p] = 0x14000000u | ((uint32_t)rel & 0x03ffffffu);
        } else if (e.exit_pc[i] == 0xffffffffu) {
            int64_t rel = ((uint32_t*)jit_exit_ptr - (out + p));
            out[p] = 0x14000000u | ((uint32_t)rel & 0x03ffffffu);
        } else {
            int32_t rel = (int32_t)(estub - p);
            out[p] = (out[p] & 0xff00001fu) | (((uint32_t)rel & 0x7ffffu) << 5);
            uint32_t tpc = e.exit_pc[i];
            out[estub++] = 0x52800000u | ((tpc & 65535u) << 5);
            out[estub++] = 0x72a00000u | ((tpc >> 16) << 5);
            out[estub++] = 0x52800001u; // mov w1, #0
            uint32_t ep = estub++;
            int64_t erel = ((uint32_t*)jit_exit_ptr - (out + ep));
            out[ep] = 0x14000000u | ((uint32_t)erel & 0x03ffffffu);
        }
    }

    __builtin___clear_cache((char*)dst, (char*)(dst + len));
    if (mprotect(page, JIT_PAGE, 5)) { jit_failed = 1; return 0; }
    jit_used += len;

    unsigned slot_idx = (unsigned)(slot - jit_table);
    slot->guest_pc = guest_pc;
    slot->max_ops = (uint16_t)bb_len[0];
    slot->fn = (void*)dst;
    jit_meta[slot_idx].words = n;
    jit_meta[slot_idx].vectors = vecs;
    jit_meta[slot_idx].crc = jit_hash32(src, n);
    jit_blocks++;
    jit_vectors += vecs;
    return n;
}

static unsigned jit_compile(JitSlot *slot, const uint8_t *src, unsigned available) {
    return jit_compile_at(slot, src, slot->guest_pc, available);
}

static int jit_exec(const uint8_t *src, uint32_t guest_pc, uint64_t available, JitEnv *env) {
    if (jit_failed || !env->remaining) return 0;
    if (jit_bound_mem != env->mainmem || jit_bound_start != env->code_lo) {
        if (jit_bound_mem != env->mainmem) jit_reset_all();
        jit_bound_mem = env->mainmem;
        jit_bound_start = env->code_lo;
    }
    JitSlot *p = jit_lookup_bucket(guest_pc), *s = 0;
    if (p[0].guest_pc == guest_pc) s = &p[0];
    else if (p[1].guest_pc == guest_pc) s = &p[1];
    else {
        s = (!p[0].fn && p[0].uses == 0) ? &p[0] : !p[1].fn ? &p[1] : (p[0].uses <= p[1].uses ? &p[0] : &p[1]);
        s->guest_pc = guest_pc; s->uses = 0; s->max_ops = 0; s->fn = 0;
    }
    if (!s->fn) {
        if (s->max_ops == 0xffffu) return 0;
        if (++s->uses < 4) return 0;
        if (jit_used + 16384u > (unsigned)JIT_PAGE * JIT_PAGES) jit_reset_all();
        if (!jit_compile_at(s, src, guest_pc, available > JIT_MAX ? JIT_MAX : (unsigned)available)) {
            s->max_ops = 0xffffu;
            return 0;
        }
    }
    unsigned idx = (unsigned)(s - jit_table);
    if (jit_hash32(src, jit_meta[idx].words) != jit_meta[idx].crc) {
        s->fn = 0; s->uses = 0; jit_invalid++; return 0;
    }
    if (env->remaining < s->max_ops) return 0;
    uint64_t before = env->remaining;
    env->jit_table = jit_table;
    env->jit_pc = guest_pc;
    env->status = 0;
    jit_enter_fn(env, s->fn);
    uint64_t done = before - env->remaining;
    jit_ops += done;
    jit_runs++;
    return env->status ? 2 : 1;
}
#endif
