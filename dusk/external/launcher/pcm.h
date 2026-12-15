// Single producer and consumer on the emulation worker. Keep at most 85 ms
// queued and drop stale audio after a host pause rather than blocking graphics.
static short pcm_fifo[8192];
static U pcm_used,audio_nonzero;
static void queue_audio(U index){
    if(audio_ch<2||audio_ch>8||!audio_blk||audio_blk>(PAGE-4096)/(audio_ch*1024)||index>=audio_blk)return;
    const B *src=mainmem+audio_buf+4096+index*audio_ch*1024;
    short block[512];U active=0;
    for(U i=0;i<256;i++)for(U side=0;side<2;side++){
        U bits=get((B*)src+4*(i*audio_ch+side));
        float v;
        __builtin_memcpy(&v,&bits,4);
        if(!(v>=-1.f&&v<=1.f))v=0;
        short sample=(short)(v*32767.f);
        block[2*i+side]=sample;
        active|=sample!=0;
    }
    if(!active&&!audio_nonzero)return;
    audio_nonzero+=active;
    if(pcm_used+512<=8192){
        __builtin_memcpy(pcm_fifo+pcm_used,block,sizeof(block));
        pcm_used+=512;
    }
}
