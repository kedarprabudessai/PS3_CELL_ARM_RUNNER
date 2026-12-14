// Read-only ISO 9660. All offsets are relative to the selected document.
// No guest path is ever passed to the host filesystem.
extern long pread(int,void*,L,L);
static int disc_fd=-1;
typedef struct { L start,size,pos; U active; } DiscFile;
static DiscFile handles[16];
static U little(B *p){return __builtin_bswap32(get(p));}
static int sector_read(B *out,L at,U size){
    return disc_fd>=0&&pread(disc_fd,out,size,at)==size;
}
static B upper_ascii(B c){return c>='a'&&c<='z'?c-32:c;}
static int disc_path(const B *path,U n,DiscFile *result_file);
static int disc_lookup(L addr,DiscFile *result_file){
    B path[1024];
    if(disc_fd<0||!addr)return 0;
    U n=0;
    for(;n<sizeof path;n++){
        B *p=ppe_data(&image,addr+n,1);
        if(!p)return 0;
        path[n]=*p;if(!*p)break;
    }
    printf("disc lookup %.120s\n",path);
    return disc_path(path,n,result_file);
}
static int disc_path(const B *path,U n,DiscFile *result_file){
    B buf[2048];
    if(n>=1024||n<=10||memcmp(path,"/dev_bdvd/",10))return 0;
    if(!sector_read(buf,32768,2048)||memcmp(buf,"\1CD001\1",7)||buf[128]||buf[129]!=8)return 0;
    L off=(L)little(buf+158)*2048;
    U len=little(buf+166),depth=0;
    for(U i=10;i<n;){
        U end=i;
        while(end<n&&path[end]!='/')end++;
        if(i==end||end-i>255||path[i]=='.'||++depth>16||len>4194304)return 0;
        int found=0;
        for(U at=0;at<len&&!found;at+=2048){
            U count=len-at<2048?len-at:2048;
            if(!sector_read(buf,off+at,count))return 0;
            for(U j=0;j<count&&buf[j];j+=buf[j]){
                B *record=buf+j;
                if(*record<34||*record>count-j||33+record[32]>*record)return 0;
                U k=0;
                while(k<record[32]&&k<end-i&&upper_ascii(record[33+k])==upper_ascii(path[i+k]))k++;
                if(k!=end-i||(k<record[32]&&record[33+k]!=';'))continue;
                if((record[25]&128)||!!(record[25]&2)!=(end<n)||record[1]||record[26]||record[27])return 0;
                off=(L)little(record+2)*2048;len=little(record+10);found=1;break;
            }
        }
        if(!found)return 0;
        if(end==n){*result_file=(DiscFile){off,len,0,1};return 1;}
        i=end+1;
    }
    return 0;
}
static int disc_call(U op,L *g){
    DiscFile match,*f=&match;
    B *out;
    if(op==801||op==808){
        if(!disc_lookup(g[3],f)){g[3]=0x80010006u;return 0;}
        if(op==801){
            if(g[4]!=0){g[3]=0x80010026u;return 0;}
            if(!g[5]||!(out=ppe_data(&image,g[5],4)))return -1;
            for(U i=0;i<16;i++)if(!handles[i].active){
                handles[i]=match;put(out,i+3);g[3]=0;return 0;
            }
            return -1;
        }
    }else{
        if(g[3]<3||g[3]>=19||!handles[g[3]-3].active)return -1;
        f=&handles[g[3]-3];
    }
    if(op==802){
        if(!g[6]||!(out=ppe_data(&image,g[6],8)))return -1;
        L n=f->size-f->pos;if(n>g[5])n=g[5];
        if(n>16*1024*1024)n=16*1024*1024;
        if(n){
            B *dst=ppe_data(&image,g[4],n);
            if(!g[4]||!dst||!sector_read(dst,f->start+f->pos,n))return -1;
        }
        f->pos+=n;put64(out,n);
    }else if(op==804)f->active=0;
    else if(op==818){
        if(g[5]>2||!g[6]||!(out=ppe_data(&image,g[6],8)))return -1;
        L base=g[5]==2?f->size:g[5]==1?f->pos:0;
        L next=base+g[4];if(next>f->size)return -1;
        f->pos=next;put64(out,next);
    }else if(op==808||op==809){
        if(!g[4]||!(out=ppe_data(&image,g[4],52)))return -1;
        __builtin_memset(out,0,52);put(out,0100444);put64(out+36,f->size);put64(out+44,2048);
    }else return -1;
    g[3]=0;return 0;
}
static int game_param(L *g,int integer){
    static const char *keys[]={"TITLE_ID","VERSION","PARENTAL_LEVEL","RESOLUTION","SOUND_FORMAT","PS3_SYSTEM_VER","APP_VER"};
    static const B path[]="/dev_bdvd/PS3_GAME/PARAM.SFO";
    static B data[65536];
    DiscFile f;
    if(!g[4]||!disc_path(path,sizeof path-1,&f)||f.size<20||f.size>sizeof data||
       !sector_read(data,f.start,f.size)||memcmp(data,"\0PSF",4))return -1;
    L names=little(data+8),vals=little(data+12),num=little(data+16);
    if(20+16*num>names||names>vals||vals>f.size)return -1;
    const char *key=g[3]<=1?"TITLE":g[3]>=100&&g[3]<=106?keys[g[3]-100]:0;
    char translated[]="TITLE_00";
    if(g[3]>=2&&g[3]<=21){translated[6]+=(g[3]-2)/10;translated[7]+=(g[3]-2)%10;key=translated;}
    printf("param request %lu\n",g[3]);
retry_title:
    if(!key)return -1;
    for(U i=0;i<num;i++){
        B *rec=data+20+i*16;
        L off=names+rec[0]+256*rec[1],size=little(rec+4),pos=vals+little(rec+12);
        L j=0;
        for(;off+j<vals&&key[j]&&key[j]==data[off+j];j++);
        if(off+j>=vals||key[j]||data[off+j])continue;
        if(!size||pos+size>f.size)return -1;
        if(integer){
            B *dst=ppe_data(&image,g[4],4);
            if(!dst||size!=4||rec[3]!=4)return -1;
            put(dst,little(data+pos));
        }else{
            if(!g[5]||rec[3]!=2)return -1;
            if(size>g[5])size=g[5];
            B *dst=ppe_data(&image,g[4],size);if(!dst)return -1;
            memcpy(dst,data+pos,size);dst[size-1]=0;
        }
        printf("disc parameter %s read\n",key);g[3]=0;return 0;
    }
    if(key==translated){key="TITLE";goto retry_title;}
    return -1;
}
