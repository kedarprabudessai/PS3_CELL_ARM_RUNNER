// Read-only ISO 9660. All offsets are relative to the selected document.
// No guest path is ever passed to the host filesystem.
extern long pread(int,void*,L,L);
static int disc_fd=-1;
typedef struct { L start,size,pos,ext_start[8],ext_size[8]; U active,nextents; } DiscFile;
static DiscFile handles[64];
static U little(B *p){return __builtin_bswap32(get(p));}
static int sector_read(B *out,L at,U size){
    return disc_fd>=0&&pread(disc_fd,out,size,at)==size;
}
static B upper_ascii(B c){return c>='a'&&c<='z'?c-32:c;}
static int disc_lookup_path(const B *path,U n,DiscFile *result_file){
    B buf[2048];
    if(disc_fd<0||n<=10||memcmp(path,"/dev_bdvd/",10))return 0;
    if(!sector_read(buf,32768,2048)||memcmp(buf,"\1CD001\1",7)||buf[128]||buf[129]!=8)return 0;
    L off=(L)little(buf+158)*2048;
    U len=little(buf+166),depth=0;
    for(U i=10;i<n;){
        U end=i;
        while(end<n&&path[end]!='/')end++;
        if(i==end||end-i>255||path[i]=='.'||++depth>16||len>4194304)return 0;
        int found=0;
        L total_size=0;U nextents=0;
        for(U at=0;at<len&&!found;at+=2048){
            U count=len-at<2048?len-at:2048;
            if(!sector_read(buf,off+at,count))return 0;
            for(U j=0;j<count&&buf[j];j+=buf[j]){
                B *record=buf+j;
                if(*record<34||*record>count-j||33+record[32]>*record)return 0;
                U k=0;
                while(k<record[32]&&k<end-i&&upper_ascii(record[33+k])==upper_ascii(path[i+k]))k++;
                if(k!=end-i||(k<record[32]&&record[33+k]!=';'))continue;
                if(!!(record[25]&2)!=(end<n)||record[1]||record[26]||record[27])return 0;
                if(end<n){
                    if(record[25]&128)return 0;
                    off=(L)little(record+2)*2048;len=little(record+10);found=1;break;
                }
                if(nextents>=8)return 0;
                L estart=(L)little(record+2)*2048,elen=little(record+10);
                result_file->ext_start[nextents]=estart;
                result_file->ext_size[nextents]=elen;
                nextents++;total_size+=elen;
                if(!(record[25]&128)){found=1;break;}
            }
        }
        if(!found)return 0;
        if(end==n){
            result_file->start=result_file->ext_start[0];
            result_file->size=total_size;
            result_file->pos=0;
            result_file->active=1;
            result_file->nextents=nextents;
            return 1;
        }
        i=end+1;
    }
    return 0;
}
static int disc_lookup(L addr,DiscFile *result_file){
    B path[1024];
    if(disc_fd<0||!addr)return 0;
    U n=0;
    for(;n<sizeof path;n++){
        B *p=ppe_data(&image,addr+n,1);
        if(!p)return 0;
        path[n]=*p;if(!*p)break;
    }
    if(n>=sizeof path)return 0;
    return disc_lookup_path(path,n,result_file);
}
static int disc_call(U op,L *g){
    DiscFile match,*f=&match;
    B *out;
    if(op==801||op==808){
        if(!disc_lookup(g[3],f)){g[3]=0x80010006u;return 0;}
        if(op==801){
            if(g[4]!=0){g[3]=0x80010026u;return 0;}
            if(!g[5]||!(out=ppe_data(&image,g[5],4)))return -1;
            for(U i=0;i<64;i++)if(!handles[i].active){
                handles[i]=match;put(out,i+3);g[3]=0;return 0;
            }
            return -1;
        }
    }else{
        if(g[3]<3||g[3]>=67||!handles[g[3]-3].active)return -1;
        f=&handles[g[3]-3];
    }
    if(op==802){
        if(!g[6]||!(out=ppe_data(&image,g[6],8)))return -1;
        L n=f->size-f->pos;if(n>g[5])n=g[5];
        if(n>16*1024*1024)n=16*1024*1024;
        if(n){
            B *dst=ppe_data(&image,g[4],n);
            if(!g[4]||!dst)return -1;
            L cur=f->pos,rem=n,done=0;
            for(U e=0;e<f->nextents&&rem;e++){
                if(cur>=f->ext_size[e]){cur-=f->ext_size[e];continue;}
                L chunk=f->ext_size[e]-cur;
                if(chunk>rem)chunk=rem;
                if(!sector_read(dst+done,f->ext_start[e]+cur,chunk))return -1;
                cur=0;done+=chunk;rem-=chunk;
            }
            if(rem)return -1;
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
