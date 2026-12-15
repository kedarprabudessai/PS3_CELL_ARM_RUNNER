// Standalone device experiment. Reuse the player's coherent-buffer Vulkan path.
#include "../scanout.c"
#include "triangles.inc"
static int test_batch(void){
    if(!setup(triangles,sizeof(triangles)))return 1;
    // Near triangle first. Far triangle has reversed winding.
    const float data[24]={
        300,200,.25,1, 700,200,.25,0, 300,600,.25,0,
        100,100,.75,2, 100,700,.75,0, 700,100,.75,0
    };
    __builtin_memcpy(mapped,data,sizeof(data));
    if(!dispatch())return 2;
    unsigned errors=0;
    for(unsigned y=0;y<719;y++)for(unsigned x=0;x<1280;x++){
        unsigned expected=x>=300&&y>=200&&x+y<900?1:
                          x>=100&&y>=100&&x+y<800?2:0;
        errors+=mapped[24+y*1280+x]!=expected;
    }
    LOG("Triangle coverage and depth: %u mismatches / 920320",errors);
    return errors?3:0;
}
void _start(void){
    register long status __asm__("x0")=test_batch();
    register long call __asm__("x8")=94;
    __asm__ volatile("svc 0"::"r"(status),"r"(call):"memory");
}
