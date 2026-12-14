#ifndef PPE_LOADER_H
#define PPE_LOADER_H

#include <stdint.h>
#include <stddef.h>

enum { PPE_MAX_LOADS = 16 };
typedef struct {
    uint64_t address, offset, file_size, memory_size;
    uint32_t flags;
} PpeSegment;

typedef struct {
    uint8_t *memory;
    uint8_t *(*extra)(uint64_t,unsigned);
    size_t capacity;
    uint64_t start, toc, prx, prx_size;
    uint64_t tls, tls_file, tls_mem, descriptor;
    unsigned count;
    PpeSegment segments[PPE_MAX_LOADS];
} PpeImage;

static uint16_t be16(const uint8_t *p) { return (p[0] << 8) | p[1]; }
static uint32_t be32(const uint8_t *p) { return ((uint32_t)be16(p) << 16) | be16(p+2); }
static uint64_t be64(const uint8_t *p) { return ((uint64_t)be32(p) << 32) | be32(p+4); }

static int ppe_can_fetch(const PpeImage *im, uint64_t at) {
    if (at % 4) return 0;
    for (unsigned i=0; i<im->count; ++i) {
        const PpeSegment *seg = &im->segments[i];
        if ((seg->flags & 1) && seg->file_size >= 4 && at >= seg->address &&
            at - seg->address <= seg->file_size - 4) return 1;
    }
    return 0;
}

// Direct-entry, big-endian ELF64 PowerPC executables. The caller owns a
// separate guest RAM buffer. Validate every segment before changing RAM.
static int ppe_load_entry(PpeImage *out, uint8_t *memory, size_t capacity,
                    const uint8_t *elf, size_t length, int descriptor) {
    if (length < 64 || be32(elf)!=0x7f454c46 || elf[4]!=2 || elf[5]!=2 ||
        elf[6]!=1 || be16(elf+16)!=2 || be16(elf+18)!=21 || be32(elf+20)!=1 ||
        be16(elf+52)!=64 || be16(elf+54)!=56) return 0;
    uint64_t table = be64(elf+32);
    unsigned n = be16(elf+56);
    if (table < 64 || table > length || n > (length-table)/56) return 0;
    PpeImage im = {.memory=memory, .capacity=capacity, .start=be64(elf+24)};
    for (unsigned i=0; i<n; ++i) {
        const uint8_t *h = elf + table + 56*i;
        uint32_t type = be32(h);
        if (type==2 || type==3) return 0; // No dynamic linker.
        if(type==7){
            if(im.tls_mem)return 0;
            im.tls=be64(h+16);im.tls_file=be64(h+32);im.tls_mem=be64(h+40);
            if(im.tls_file>im.tls_mem||im.tls>capacity||im.tls_mem>capacity-im.tls)return 0;
        }
        if (type==0x60000002 && be64(h+32)) {
            if(im.prx_size)return 0;
            im.prx=be64(h+16);
            im.prx_size=be64(h+32);
        }
        if (type!=1) continue;
        PpeSegment seg = {be64(h+16),be64(h+8),be64(h+32),be64(h+40),be32(h+4)};
        uint64_t align = be64(h+48);
        if (seg.file_size > seg.memory_size || seg.offset > length ||
            seg.file_size > length-seg.offset || seg.address > capacity ||
            seg.memory_size > capacity-seg.address) return 0;
        if (!seg.memory_size) continue;
        if (align>1 && ((align & (align-1)) || seg.address%align!=seg.offset%align)) return 0;
        if (im.count==PPE_MAX_LOADS) return 0;
        for (unsigned j=0; j<im.count; ++j) {
            PpeSegment prev = im.segments[j];
            if (seg.address < prev.address+prev.memory_size &&
                prev.address < seg.address+seg.memory_size) return 0;
        }
        im.segments[im.count++]=seg;
    }
    if (descriptor) {
        // Big-endian 32-bit code and TOC pointers in a file-backed segment.
        int found=0;
        if (im.start%4) return 0;
        for (unsigned i=0;i<im.count;i++) {
            const PpeSegment *seg=&im.segments[i];
            if (seg->file_size<8 || im.start<seg->address ||
                im.start-seg->address>seg->file_size-8) continue;
            const uint8_t *opd=elf+seg->offset+(im.start-seg->address);
            im.descriptor=im.start;
            im.start=be32(opd);
            im.toc=be32(opd+4);
            if (im.toc>=capacity) return 0;
            found=1;
            break;
        }
        if (!found) return 0;
    }
    if (!ppe_can_fetch(&im, im.start)) return 0;
    for (unsigned i=0; i<im.count; ++i) {
        PpeSegment seg=im.segments[i];
        uint8_t *dst=memory+seg.address;
        for (size_t j=0;j<seg.file_size;j++) dst[j]=elf[seg.offset+j];
        for (size_t j=seg.file_size;j<seg.memory_size;j++) dst[j]=0;
    }
    *out=im;
    return 1;
}
static int ppe_load(PpeImage *out, uint8_t *memory, size_t capacity,
                    const uint8_t *elf, size_t length) {
    return ppe_load_entry(out,memory,capacity,elf,length,0);
}
#endif
