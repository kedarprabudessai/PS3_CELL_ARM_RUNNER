#include <immintrin.h>
#include <stdio.h>
#include <time.h>
#include <stdint.h>
typedef __m128i V;
static inline V basic(V a,V b,V c){
 return _mm_blendv_epi8(_mm_shuffle_epi8(a,c),_mm_shuffle_epi8(b,c),_mm_slli_epi16(c,3));
}
static inline V full(V a,V b,V c){
 V lut=_mm_setr_epi8(0,0,0,0,0,0,-1,-128,0,0,0,0,0,0,0,0);
 V key=_mm_and_si128(_mm_srli_epi16(c,5),_mm_set1_epi8(7));
 return _mm_or_si128(basic(a,b,c),_mm_shuffle_epi8(lut,key));
}
static V v[4096][6];
int main(void){
 if(fread(v,sizeof v,1,stdin)!=1)return 2;
 for(int i=0;i<4096;i++){
 V *p=v[i];
 if(_mm_movemask_epi8(_mm_cmpeq_epi8(full(p[0],p[1],p[2]),p[3]))!=65535 ||
 _mm_movemask_epi8(_mm_cmpeq_epi8(basic(p[0],p[1],p[4]),p[5]))!=65535)return 1;
 }
 puts("x86-64 PASS: 4096 vectors per path");
 for(int mode=0;mode<2;mode++){
 V a=v[0][0],b=v[0][1];
 clock_t t=clock();
 for(unsigned i=0;i<30000000;i++){
 V c=v[i&127][mode?2:4];
 a=mode?full(a,b,c):basic(a,b,c);
 }
 printf("%s %.2f CPU ns/vector (dependent chain including mask loads), checksum %x\n",mode?"full":"basic",1e9*(clock()-t)/CLOCKS_PER_SEC/30000000,(unsigned)_mm_cvtsi128_si32(a));
 }
}
