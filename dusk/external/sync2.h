// PPU-only Sync2 mutexes. Store metadata out of line. Do not silently grant
// contended locks or execute code intended for another thread.
static int sync2_call(L *g,U nid){
    static struct {L addr;U owner,depth,recursive;} locks[1024];
    L addr=g[3];
    if(!addr)return -1;
    if(nid==0x55836e73||nid==0xd51bfae7||nid==0x2d77fe17||nid==0x74c2780f){
        B *attr=ppe_data(&image,addr,128);if(!attr)return -1;
        if(nid==0x55836e73||nid==0x2d77fe17){
            __builtin_memset(attr,0,128);put(attr,g[4]);put(attr+4,0x010f000f);
            if(nid==0x2d77fe17)memcpy(attr+8,"CellSync2Semaphore",19);
            else memcpy(attr+10,"CellSync2Mutex",15);
        }else{
            B *dst=ppe_data(&image,g[4],4);
            if(!dst||!g[4]||half(attr+6)>32768)return -1;
            put(dst,0); // no guest wait queue with this cooperative implementation
        }
    }else if(nid==0xc5dee254||nid==0x164843a7||nid==0xd1b0d146||nid==0x5e4b0f87||
             nid==0x0c2983ac||nid==0x4e2ee031){
        B *sem=ppe_data(&image,addr,8);if(!sem)return -1;
        U count=get(sem+4);
        if(nid==0xc5dee254){
            if(!g[6]||!ppe_data(&image,g[6],128))return -1;
            put(sem,0x53454d41);put(sem+4,g[5]);
        }else if(get(sem)!=0x53454d41)return -1;
        else if(nid==0x164843a7)put(sem,0);
        else if(nid==0x4e2ee031){
            B *dst=ppe_data(&image,g[4],4);if(!g[4]||!dst)return -1;
            put(dst,count);
        }else if(!g[4]||g[4]>0x7fffffff)return -1;
        else if(nid==0x0c2983ac){
            if((int32_t)count+(long)g[4]>0x7fffffff)return -1;
            put(sem+4,count+g[4]);unblock(addr);
        }else if((int32_t)count<(long)g[4]){
            if(nid==0xd1b0d146){blocked_on[active]=addr;return 4;}
            g[3]=0x80410c0au;return 0;
        }else put(sem+4,count-g[4]);
    }else{
        U idx=1024,empty=1024;
        for(U i=0;i<1024;i++){
            if(locks[i].addr==addr){idx=i;break;}
            if(!locks[i].addr)empty=i;
        }
        if(nid==0xeb81a467){
            B *attr=ppe_data(&image,g[5],128);
            if(idx<1024||empty==1024||!g[5]||!attr||!ppe_data(&image,addr,4))return -1;
            locks[empty]=(typeof(*locks)){addr,0,0,attr[8]};
        }else if(idx==1024)return -1;
        else if(nid==0x27f2d61c&&!locks[idx].owner)locks[idx].addr=0;
        else if(nid==0x0080fe88&&locks[idx].owner==thread_id()){
            if(!--locks[idx].depth){locks[idx].owner=0;unblock(addr);}
        }else if(nid==0xa400d82e||nid==0xa69c749c){
            if(locks[idx].owner&&(!locks[idx].recursive||locks[idx].owner!=thread_id())){
                if(nid==0xa400d82e){blocked_on[active]=addr;return 4;}
                g[3]=0x80410c0au;return 0;
            }
            locks[idx].owner=thread_id();locks[idx].depth++;
        }else return -1;
    }
    g[3]=0;return 0;
}
