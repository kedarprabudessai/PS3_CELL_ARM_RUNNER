// Only guest offsets are persisted. Recompile from the current executable,
// never interpret a disk file as native code.
enum { WARM_MAX = 16384 };
static jint warm_pc[WARM_MAX];
static unsigned warm_count;
JNIEXPORT jintArray JNICALL Java_org_cellarmlab_player_Player_profile(JNIEnv *env,jclass cls,jintArray input){
    if(input){
        jsize n=(*env)->GetArrayLength(env,input);
        if(n>0&&n<=WARM_MAX){
            (*env)->GetIntArrayRegion(env,input,0,n,warm_pc);warm_count=n;
        }
        return 0;
    }
    unsigned count=0;
    for(unsigned i=0;i<JIT_SLOTS&&count<WARM_MAX;i++)if(jit_table[i].fn)warm_pc[count++]=jit_table[i].guest_pc;
    jintArray out=(*env)->NewIntArray(env,count);
    if(out&&count)(*env)->SetIntArrayRegion(env,out,0,count,warm_pc);
    return out;
}
static void warm_jit(void){
    for(unsigned i=0;i<warm_count;i++){
        uint32_t addr=warm_pc[i];
        if((addr&3)||!ppe_can_fetch(&image,addr))continue;
        JitSlot *slot=jit_slot(addr);
        if(slot->fn)continue;
        unsigned n=0;
        while(n<JIT_MAX&&ppe_can_fetch(&image,(L)addr+4*n))n++;
        slot->guest_pc=addr;
        jit_compile_at(slot,image.memory+addr,addr,n);
    }
    __android_log_print(4,"CellPerf","Warm blocks %u of %u, disabled %u",jit_blocks,warm_count,jit_failed);
}
static L last_frame,frame_total,frame_max,frame_min=~0UL,frame_count,post_time;
static void report_frame(L begin){
    L now=mono_ms();
    post_time+=now-begin;
    if(last_frame){
        L dt=now-last_frame;
        if(dt>frame_max)frame_max=dt;
        if(dt<frame_min)frame_min=dt;
        frame_total+=dt;
        if(++frame_count==30){
            uint32_t gd=0,gvh=0,gth=0,gsh=0;
            gpu_gles_stats(&gd,&gvh,&gth,&gsh);
            __android_log_print(4,"CellPerf","30 frames ms=%lu min=%lu max=%lu post=%lu CPU=%lu RSX=%lu ops=%lu JIT=%lu calls=%lu blocks=%u VMX=%u invalid=%u disabled=%u PCM=%u GL=%u vhit=%u thit=%u sh=%u",
                frame_total,frame_min,frame_max,post_time,ppu_ns/1000000,rsx_ns/1000000,
                (L)initial.retired,(L)jit_ops,(L)jit_runs,jit_blocks,jit_vectors,jit_invalid,jit_failed,audio_nonzero,gd,gvh,gth,gsh);
            if(jit_miss_c[0]+jit_miss_c[1]>1000){
                __android_log_print(4,"CellPerf","Miss0=%08x:%u Miss1=%08x:%u Miss2=%08x:%u Miss3=%08x:%u",
                    jit_miss_w[0],jit_miss_c[0],jit_miss_w[1],jit_miss_c[1],jit_miss_w[2],jit_miss_c[2],jit_miss_w[3],jit_miss_c[3]);
                for(int k=0;k<8;k++)jit_miss_w[k]=jit_miss_c[k]=0;
            }
            {
                U bi[4]={0,0,0,0},bc[4]={0,0,0,0};
                for(U i=0;i<2048;i++){
                    U c=sc_hist[i];sc_hist[i]=0;if(!c)continue;
                    for(int k=0;k<4;k++)if(c>bc[k]){for(int m=3;m>k;m--){bc[m]=bc[m-1];bi[m]=bi[m-1];}bc[k]=c;bi[k]=i;break;}
                }
                if(bc[0]>500){
                    const char *n0=bi[0]>=1024&&bi[0]-1024<functions?(const char*)imports[bi[0]-1024].name:"lv2";
                    const char *n1=bi[1]>=1024&&bi[1]-1024<functions?(const char*)imports[bi[1]-1024].name:"lv2";
                    const char *n2=bi[2]>=1024&&bi[2]-1024<functions?(const char*)imports[bi[2]-1024].name:"lv2";
                    const char *n3=bi[3]>=1024&&bi[3]-1024<functions?(const char*)imports[bi[3]-1024].name:"lv2";
                    __android_log_print(4,"CellPerf","SC0=%s:%x(%u) SC1=%s:%x(%u) SC2=%s:%x(%u) SC3=%s:%x(%u)",
                        n0,bi[0]>=1024&&bi[0]-1024<functions?imports[bi[0]-1024].nid:bi[0],bc[0],
                        n1,bi[1]>=1024&&bi[1]-1024<functions?imports[bi[1]-1024].nid:bi[1],bc[1],
                        n2,bi[2]>=1024&&bi[2]-1024<functions?imports[bi[2]-1024].nid:bi[2],bc[2],
                        n3,bi[3]>=1024&&bi[3]-1024<functions?imports[bi[3]-1024].nid:bi[3],bc[3]);
                }
            }
            frame_min=~0UL;frame_count=frame_max=frame_total=post_time=ppu_ns=rsx_ns=0;
        }
    }
    last_frame=now;
}
