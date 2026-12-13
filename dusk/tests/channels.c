#define SPU_STANDALONE
#define CHANNEL_TEST
#include "runtime.h"
#include "memory.h"

// Stop both engines at the same channel operation and compare all state.
static void resume_pair(State *s,int expected){
    MUST(execute(&gold)==expected);
    MUST(guests[0].fn(s)==expected);
    MUST(!memcmp(&gold,s,sizeof gold));
}

static void run_case(State *s,U seed){
    reset(s,0);
    for(U i=0;i<8;i++)put(ram+4*i,seed+i);
    memcpy(&gold,s,sizeof gold);
    resume_pair(s,IO_WAIT);                         // empty input
    MUST(post_input(s,0)&&post_input(&gold,0));    // zero is a real message
    resume_pair(s,IO_WAIT);                         // second output, first still full
    U x,y;
    MUST(reads==1&&s->io.depth==1&&get(ls+4096)==seed);
    MUST(take_output(s,&x)&&take_output(&gold,&y)&&x==0&&y==0);
    resume_pair(s,IO_WAIT);                         // second input
    MUST(take_output(s,&x)&&take_output(&gold,&y)&&x==2&&y==2);
    MUST(post_input(s,seed)&&post_input(&gold,seed));
    resume_pair(s,8192);
    MUST(take_output(s,&x)&&x==6&&reads==2&&writes==1&&!s->io.depth);
    for(U i=0;i<4;i++)
        MUST(get(ram+32+i*4)==seed*2+4+2*i+(i==0?seed:0));
}

static void capacity(State *s){
    reset(s,0);
    for(U i=0;i<4;i++)MUST(post_input(s,i));
    MUST(!post_input(s,99));
    V v;
    for(U i=0;i<4;i++)MUST(read_channel(s,29,&v)==IO_DONE&&v[0]==i);
    MUST(read_channel(s,29,&v)==IO_WAIT);
    ch[19]=16;ch[20]=31;ch[22]=1u<<31;
    for(U i=0;i<16;i++)MUST(write_channel(s,21,GET_CMD)==IO_DONE);
    MUST(write_channel(s,21,GET_CMD)==IO_WAIT);
    for(U i=0;i<15;i++)MUST(progress(s)&&completed(s)==0);
    MUST(progress(s)&&completed(s)==(1u<<31));
    MUST(!progress(s));
    ch[16]=sizeof ls;
    MUST(write_channel(s,21,GET_CMD)==IO_INVALID);
    ch[16]=0;ch[18]=sizeof ram;
    MUST(write_channel(s,21,PUT_CMD)==IO_INVALID);
    ch[18]=0;ch[19]=17;
    MUST(write_channel(s,21,GET_CMD)==IO_INVALID);
    MUST(!s->io.depth);
}
void run(void){
    State *s=states;
    MUST(load(s,guests[0].data,guests[0].size));
    capacity(s);
    for(U i=0;i<64;i++)run_case(s,i*0x9e3779b9u);
    const char msg[]="PASS: 64 DMA/mailbox workloads, 192 wait/resume transitions, queue and range checks\n";
    emit((B*)msg,sizeof msg-1);quit(0);
}
