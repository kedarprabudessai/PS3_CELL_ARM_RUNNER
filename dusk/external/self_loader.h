// Accept unencrypted developer SELF segments only. Never execute a header.
extern int uncompress(B*,L*,const B*,L);
static B unpacked[32*1024*1024];
static int within(L offset,L length,L extent){
    return offset<=extent && length<=extent-offset;
}
static int load_self(L n,int descriptor){
    if(n<112||be32(file+4)!=2||be16(file+10)!=1)return 0;
    L header=be64(file+16),eh=be64(file+48),ph=be64(file+56),meta=be64(file+72);
    if(header>n||!within(eh,64,header))return 0;
    B *elf=file+eh;
    if(be32(elf)!=0x7f454c46||be16(elf+4)!=0x0202||
       be16(elf+18)!=21||be16(elf+54)!=56)return 0;
    U count=be16(elf+56);
    L table=be64(elf+32);
    if(!count||count>128||!within(ph,count*56,header)||
       !within(meta,count*32,header)||table!=64)return 0;
    printf("SELF PPC64 entry=%lx headers=%u\n",be64(elf+24),count);
    int protected=0;
    for(U i=0;i<count;i++){
        B *p=file+ph+i*56,*s=file+meta+i*32;
        if(be32(p)!=1||!be64(p+40))continue;
        L offset=be64(s),stored=be64(s+8),enc=be64(s+24);
        L addr=be64(p+16),size=be64(p+32),mem=be64(p+40);
        printf("LOAD %u addr=%lx file=%lu mem=%lu stored=%lu compression=%u encryption=%lu\n",
               i,addr,size,mem,stored,be32(s+16),enc);
        if(!within(offset,stored,n)||!within(addr,mem,sizeof mainmem)||
           !within(be64(p+8),size,sizeof unpacked)||size>mem)return 0;
        if(size&&enc&&!(enc==2&&be16(file+8)==0x8000&&offset>=header&&offset-header==be64(p+8)&&stored==size&&be32(s+16)==1))protected=1;
    }
    if(protected){
        printf("STOP protected SELF segments before mapping. PPE instructions=0\n");
        return 0;
    }
    for(U i=0;i<count;i++){
        B *p=file+ph+i*56,*s=file+meta+i*32;
        if(be32(p)!=1||!be64(p+32))continue;
        L offset=be64(s),stored=be64(s+8),size=be64(p+32);
        B *dst=unpacked+be64(p+8);
        if(be32(s+16)==1&&stored==size)memcpy(dst,file+offset,size);
        else if(be32(s+16)==2){
            L actual=size;
            if(uncompress(dst,&actual,file+offset,stored)||actual!=size)return 0;
        }else return 0;
    }
    memcpy(unpacked,elf,64);
    memcpy(unpacked+table,file+ph,count*56);
    return ppe_load_entry(&image,mainmem,sizeof mainmem,unpacked,sizeof unpacked,descriptor);
}
