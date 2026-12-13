#define SPU_STANDALONE
#include "../runtime.h"
#include "../tests/memory.h"
void run(void){
    State *s=states;
    MUST(load(s,guests[0].data,guests[0].size));
    for(U a=0;a<256;a++)for(U b=0;b<256;b+=16){
        reset(s,0);
        for(U i=0;i<16;i++){ls[4096+i]=a;ls[4112+i]=b+i;}
        memcpy(&gold,s,sizeof gold);
        MUST(execute(&gold)==8192&&guests[0].fn(s)==8192);
        MUST(!memcmp(s,&gold,sizeof gold));
        for(U i=0;i<16;i++){
            U x=b+i;
            MUST(ls[4128+i]==(a>x?a-x:x-a));
            MUST(ls[4144+i]==(a+x+1)/2);
        }
    }
    emit((B*)"PASS",4);quit(0);
}
