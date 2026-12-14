// Opaque nearest-neighbor row. Match guest operations, never guest addresses.
// Branches within a row execute 15 operations/pixel, except the short exit.
static unsigned blit_row(const PpeImage *im,uint64_t ip,uint64_t *g,
                         unsigned *cr,unsigned remaining){
    static const uint32_t loop[]={
        0x796b0020,0x41960038,0x7d2b1bd6,0x7d2907b4,0x79291764,
        0x7d3f4a14,0x7d29f02e,0x409aff04,0x5529023e,0x7fa60040,
        0x38c60004,0x9126fffc,0x7d7d5a14,0x7ea69040,0x409effc8
    };
    if(!(cr[6]&2)||!im->extra||g[6]<0xc0000000u||g[6]>=0xc4000000u||
       g[0]<g[6]||g[18]<=g[6]||((g[0]|g[6]|g[18])&3))return 0;
    for(unsigned j=0;j<15;j++)if(be32(im->memory+ip-8+4*j)!=loop[j])return 0;
    uint64_t n=(g[0]-g[6])/4+1,other=(g[18]-g[6])/4;
    if(n>other)n=other;
    if(n>4096||n*15>remaining||g[3]==0||g[3]>0x7fffffff||
       g[11]>0x7fffffff||g[29]>0x7fffffff||
       g[11]+(n-1)*g[29]>0x7fffffff)return 0;
    uint64_t src=g[31]+g[30];
    if(src>=im->capacity||im->capacity-src<4||
       (g[11]+(n-1)*g[29])/g[3]>(im->capacity-src-4)/4)return 0;
    uint8_t *dst=im->extra(g[6],n*4);
    if(!dst)return 0;
    uint32_t x=g[11],scale=g[3],inc=g[29],pixel=0;
    for(unsigned j=0;j<n;j++,x+=inc){
        pixel=be32(im->memory+src+4*(x/scale))&0xffffff;
        uint32_t out=__builtin_bswap32(pixel);
        __builtin_memcpy(dst+4*j,&out,4);
    }
    g[9]=pixel;g[6]+=4*n;g[11]+=n*g[29];
    cr[5]=g[6]==g[18]?2:8;
    cr[7]=g[6]-4==g[0]?2:8;
    if(cr[7]!=2)g[11]=(uint32_t)g[11];
    return n*15-(cr[7]==2?2:0);
}
