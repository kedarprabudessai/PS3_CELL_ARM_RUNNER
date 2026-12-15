// Single guest execution thread. Only pure register operations enter generated
// blocks. Every other instruction returns to ppe_resume_slice at its original PC.
#ifndef CELL_PPE_JIT
#define CELL_PPE_JIT
extern void *mmap(void*,size_t,int,int,int,long);
extern int mprotect(void*,size_t,int);
enum { JIT_MAX=24, JIT_SLOTS=16384, JIT_PAGE=16384, JIT_PAGES=256 };
typedef void (*NativeBlock)(uint64_t*,uint8_t (*)[16]);
typedef struct {
    uint32_t guest_pc,uses,n;
    NativeBlock fn;
    uint32_t original[JIT_MAX];
} JitSlot;
static JitSlot jit_table[JIT_SLOTS];
static uint8_t *jit_memory;
static unsigned jit_used,jit_failed,jit_blocks,jit_invalid,jit_vectors;
static uint64_t jit_ops,jit_runs;
typedef struct {
    uint32_t code[320],size,dirty;
    unsigned char reg[32],next;
} Emitter;
static void emit(Emitter *e,uint32_t w){e->code[e->size++]=w;}
// x0 points to guest GPRs, x1 to VMX, x2..x15 hold live guest registers.
// No host stack, system calls, guest memory addresses or indirect branches.
static unsigned host_reg(Emitter *e,unsigned rhs,int write){
    if(!e->reg[rhs]){
        e->reg[rhs]=e->next++;
        if(!write)emit(e,0xf9400000u|(rhs<<10)|e->reg[rhs]);
    }
    if(write)e->dirty|=1u<<rhs;
    return e->reg[rhs];
}
static int translate_op(Emitter *e,uint32_t w){
    unsigned op=w>>26,t=(w>>21)&31,a=(w>>16)&31,b=(w>>11)&31,xo=w&2047;
    unsigned l,rhs,d,ins;
    if(op==21&&!(w&1)){
        unsigned mb=(w>>6)&31,me=(w>>1)&31;
        uint32_t x=0xffffffffu>>mb,y=0xffffffffu<<(31-me);
        uint32_t mask=mb<=me?x&y:x|y;
        l=host_reg(e,t,0);d=host_reg(e,a,1);
        emit(e,0x13800010|(l<<16)|(((-b)&31)<<10)|(l<<5));
        emit(e,0x52800011|((mask&65535)<<5));
        emit(e,0x72a00011|((mask>>16)<<5));
        emit(e,0x0a110200|d);
        return 1;
    }
    if(op==30&&!(w&0x11)&&(w&12)!=12){
        unsigned sh=b|((w&2)<<4),mb=((w>>6)&31)|(w&32);
        uint64_t mask=~(uint64_t)0>>mb;
        if(w&8){
            uint64_t right=~(uint64_t)0<<sh;
            mask=mb+sh>63?mask|right:mask&right;
        }else if(w&4)mask=~(uint64_t)0<<(63-mb);
        l=host_reg(e,t,0);d=host_reg(e,a,1);
        emit(e,0x93c00010|(l<<16)|(((-sh)&63)<<10)|(l<<5));
        for(unsigned i=0;i<4;i++)
            emit(e,(i?0xf2800011u:0xd2800011u)|(i<<21)|(((mask>>(i*16))&65535)<<5));
        emit(e,0x8a110200|d);
        return 1;
    }
    if(op==31&&(xo==0x7b4||xo==0x734)){
        l=host_reg(e,t,0);d=host_reg(e,a,1);
        emit(e,(xo==0x7b4?0x93407c00:0x93403c00)|(l<<5)|d);
        return 1;
    }
    if(op==4){
        if(xo==10||xo==74){
            // Reverse the four big-endian VMX lanes before and after NEON.
            emit(e,0x3dc00020|(a<<10));emit(e,0x3dc00021|(b<<10));
            emit(e,0x6e200800);emit(e,0x6e200821);
            emit(e,xo==10?0x4e21d400:0x4ea1d400);
            emit(e,0x6e200800);emit(e,0x3d800020|(t<<10));
            return 1;
        }
        switch(xo){
        case 0x404:ins=0x4e201c00;break; // AND
        case 0x444:ins=0x4ea01c00;break; // ORR
        case 0x484:ins=0x4e601c00;break; // BIC
        case 0x4c4:ins=0x6e201c00;break; // EOR
        case 0x504:ins=0x4ea01c00;break; // ORR then NOT
        default:return 0;
        }
        emit(e,0x3dc00020|(a<<10));emit(e,0x3dc00021|(b<<10));
        emit(e,ins|(1u<<16));
        if(xo==0x504)emit(e,0x6e205800);
        emit(e,0x3d800020|(t<<10));
        return 1;
    }
    if(op==14||op==15||op==7||(op>=24&&op<=27)){
        int logic=op>=24;
        l=logic?host_reg(e,t,0):(!a&&op!=7?31:host_reg(e,a,0));
        d=host_reg(e,logic?a:t,1);
        unsigned imm=w&65535,shift=op==15||op==25||op==27;
        if(!logic&&(imm&32768)){
            emit(e,0x92800010|(((~imm)&65535)<<5));
            if(shift)emit(e,0xd370be10); // lsl x16,x16,#16
        }else emit(e,0xd2800010|(imm<<5)|(shift<<21));
        ins=op==7?0x9b007c00:!logic?0x8b000000:op<26?0xaa000000:0xca000000;
        emit(e,ins|(16u<<16)|(l<<5)|d);
        return 1;
    }
    if(op!=31)return 0;
    switch(xo){
    case 0x214:ins=0x8b000000;break;
    case 0x050:ins=0xcb000000;break;
    case 0x038:ins=0x8a000000;break;
    case 0x378:ins=0xaa000000;break;
    case 0x278:ins=0xca000000;break;
    case 0x1d2:ins=0x9b007c00;break;
    case 0x0e9:ins=0x9b007c00;break; // mulld
    case 0x018:ins=0x1ac02000;break; // slw -> lsl wD, wA, wB
    case 0x218:ins=0x1ac02400;break; // srw -> lsr wD, wA, wB
    case 0x01b:ins=0x9ac02000;break; // sld -> lsl xD, xA, xB
    case 0x21b:ins=0x9ac02400;break; // srd -> lsr xD, xA, xB
    default:return 0;
    }
    int logic=xo==0x038||xo==0x378||xo==0x278||xo==0x018||xo==0x218||xo==0x01b||xo==0x21b;
    l=host_reg(e,logic?t:a,0);rhs=host_reg(e,b,0);d=host_reg(e,logic?a:t,1);
    if(xo==0x050){unsigned tmp=l;l=rhs;rhs=tmp;}
    emit(e,ins|(rhs<<16)|(l<<5)|d);
    return 1;
}
static JitSlot *jit_slot(uint32_t guest_pc){
    return &jit_table[((guest_pc>>2)*2654435761u)>>18];
}
static unsigned jit_compile(JitSlot *slot,const uint8_t *src,unsigned available){
    Emitter e={.next=2};
    unsigned n=0,vectors=0;
    for(;n<available&&n<JIT_MAX&&e.next<=13;n++){
        uint32_t word=be32(src+4*n);
        if(!translate_op(&e,word))break;
        vectors+=(word>>26)==4;
    }
    if(n<2||jit_failed)return 0;
    for(unsigned i=0;i<32;i++)if(e.dirty&(1u<<i))emit(&e,0xf9000000|(i<<10)|e.reg[i]);
    emit(&e,0xd65f03c0); // ret
    unsigned len=e.size*4;
    if(!jit_memory){
        void *mem=mmap(0,JIT_PAGE*JIT_PAGES,0,0x22,-1,0);
        if(mem==(void*)-1){jit_failed=1;return 0;}
        jit_memory=mem;
    }
    if(jit_used%JIT_PAGE+len>JIT_PAGE)jit_used=(jit_used+JIT_PAGE-1)&~(JIT_PAGE-1);
    if(jit_used+len>JIT_PAGE*JIT_PAGES)return 0;
    uint8_t *page=jit_memory+(jit_used&~(JIT_PAGE-1)),*dst=jit_memory+jit_used;
    if(mprotect(page,JIT_PAGE,3)){jit_failed=1;return 0;}
    __builtin_memcpy(dst,e.code,len);
    __builtin___clear_cache((char*)dst,(char*)dst+len);
    if(mprotect(page,JIT_PAGE,5)){jit_failed=1;return 0;}
    jit_used+=len;
    __builtin_memcpy(slot->original,src,n*4);
    slot->fn=(NativeBlock)(void*)dst;slot->n=n;
    jit_blocks++;jit_vectors+=vectors;
    return n;
}
static unsigned jit_try(const uint8_t *src,uint32_t guest_pc,uint64_t remaining,unsigned budget,
                        uint64_t *regs,uint8_t vr[][16]){
    JitSlot *s=jit_slot(guest_pc);
    if(jit_failed)return 0;
    if(s->guest_pc!=guest_pc){
        if(s->fn)return 0;
        s->guest_pc=guest_pc;s->uses=0;s->n=0;
    }
    if(!s->fn){
        if(s->uses>=8||++s->uses<8)return 0;
        if(!jit_compile(s,src,remaining>JIT_MAX?JIT_MAX:(unsigned)remaining))return 0;
    }
    if(s->n>budget||s->n>remaining)return 0;
    if(__builtin_memcmp(src,s->original,s->n*4)){
        s->fn=0;s->uses=0;jit_invalid++;return 0;
    }
    s->fn(regs,vr);
    jit_ops+=s->n;jit_runs++;
    return s->n;
}
#endif
