static B data_layer[]={127,69,76,70,1,2,1,0,0,0,0,0,0,0,0,0,0,2,0,23,0,0,0,1,0,0,2,0,0,0,0,52,0,0,2,64,0,0,0,0,0,52,0,32,0,1,0,40,0,6,0,5,0,0,0,1,0,0,0,128,0,0,2,0,0,0,2,0,0,0,0,208,0,0,0,208,0,0,0,5,0,0,0,128,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,160,14,130,64,136,0,3,64,128,0,4,64,160,0,5,64,128,1,134,64,128,4,7,64,128,1,8,64,128,32,9,33,160,8,3,33,160,8,132,33,160,9,4,33,160,9,133,33,160,10,6,33,160,10,137,33,160,11,7,33,160,11,136,1,160,12,10,120,1,197,11,32,0,15,11,64,128,252,12,52,0,1,148,28,4,1,131,64,128,45,142,52,0,1,149,88,133,10,150,36,0,1,150,8,32,129,15,24,3,139,22,15,1,203,22,72,37,75,22,28,255,199,143,33,127,254,15,28,8,1,131,28,255,198,12,33,127,250,140,36,0,1,150,64,136,0,3,64,128,16,9,33,160,8,3,33,160,8,132,33,160,9,5,33,160,9,133,33,160,10,6,33,160,10,137,33,160,11,136,1,160,12,10,33,160,14,10,0,0,32,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,8,0,0,0,10,0,0,0,1,83,80,85,78,65,77,69,0,108,97,121,101,114,46,101,108,102,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,0,0,0,0,3,0,0,1,0,0,0,0,0,0,2,208,0,0,0,0,3,0,0,2,0,0,0,1,0,0,0,0,0,0,0,0,4,0,255,241,0,0,0,9,0,0,2,192,0,0,0,0,0,0,0,1,0,0,0,13,0,0,2,92,0,0,0,0,0,0,0,1,0,0,0,19,0,0,2,108,0,0,0,0,0,0,0,1,0,0,0,25,0,0,2,0,0,0,0,0,16,0,0,1,0,108,97,121,101,114,46,111,0,98,97,100,0,111,117,116,101,114,0,105,110,110,101,114,0,95,115,116,97,114,116,0,0,46,115,121,109,116,97,98,0,46,115,116,114,116,97,98,0,46,115,104,115,116,114,116,97,98,0,46,116,101,120,116,0,46,110,111,116,101,46,115,112,117,95,110,97,109,101,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,27,0,0,0,1,0,0,0,6,0,0,2,0,0,0,0,128,0,0,0,196,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0,33,0,0,0,7,0,0,0,0,0,0,2,208,0,0,1,80,0,0,0,32,0,0,0,0,0,0,0,0,0,0,0,16,0,0,0,0,0,0,0,1,0,0,0,2,0,0,0,0,0,0,0,0,0,0,1,112,0,0,0,128,0,0,0,4,0,0,0,7,0,0,0,4,0,0,0,16,0,0,0,9,0,0,0,3,0,0,0,0,0,0,0,0,0,0,1,240,0,0,0,32,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0,17,0,0,0,3,0,0,0,0,0,0,0,0,0,0,2,16,0,0,0,48,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0};
static __attribute__((noinline)) int compiled_layer(State *s){
V v10=r[10];
V v11=r[11];
V v12=r[12];
V v14=r[14];
V v15=r[15];
V v2=r[2];
V v20=r[20];
V v21=r[21];
V v22=r[22];
V v3=r[3];
V v4=r[4];
V v5=r[5];
V v6=r[6];
V v7=r[7];
V v8=r[8];
V v9=r[9];
int io; switch(pc){
case 512:goto p512;
case 544:goto p544;
case 548:goto p548;
case 552:goto p552;
case 556:goto p556;
case 560:goto p560;
case 564:goto p564;
case 568:goto p568;
case 572:goto p572;
case 576:goto p576;
case 664:goto p664;
case 668:goto p668;
case 672:goto p672;
case 676:goto p676;
case 680:goto p680;
case 684:goto p684;
case 688:goto p688;
case 692:goto p692;
case 696:goto p696;
default:return -4;}
p512:;
steps+=1; if(steps>2000000)return -1;
io=read_channel(s,29,&v2);if(io!=IO_DONE){pc=512;steps--;goto suspended;}
p516:;
steps+=7; if(steps>2000000)return -1;
v3=splat(4096);
v4=splat(0);
v5=splat(16384);
v6=splat(3);
v7=splat(8);
v8=splat(2);
v9=splat(64);
p544:;
steps+=1; if(steps>2000000)return -1;
io=write_channel(s,16,v3[0]);if(io!=IO_DONE){pc=544;steps--;goto suspended;}
p548:;
steps+=1; if(steps>2000000)return -1;
io=write_channel(s,17,v4[0]);if(io!=IO_DONE){pc=548;steps--;goto suspended;}
p552:;
steps+=1; if(steps>2000000)return -1;
io=write_channel(s,18,v4[0]);if(io!=IO_DONE){pc=552;steps--;goto suspended;}
p556:;
steps+=1; if(steps>2000000)return -1;
io=write_channel(s,19,v5[0]);if(io!=IO_DONE){pc=556;steps--;goto suspended;}
p560:;
steps+=1; if(steps>2000000)return -1;
io=write_channel(s,20,v6[0]);if(io!=IO_DONE){pc=560;steps--;goto suspended;}
p564:;
steps+=1; if(steps>2000000)return -1;
io=write_channel(s,21,v9[0]);if(io!=IO_DONE){pc=564;steps--;goto suspended;}
p568:;
steps+=1; if(steps>2000000)return -1;
io=write_channel(s,22,v7[0]);if(io!=IO_DONE){pc=568;steps--;goto suspended;}
p572:;
steps+=1; if(steps>2000000)return -1;
io=write_channel(s,23,v8[0]);if(io!=IO_DONE){pc=572;steps--;goto suspended;}
p576:;
steps+=1; if(steps>2000000)return -1;
io=read_channel(s,24,&v10);if(io!=IO_DONE){pc=576;steps--;goto suspended;}
p580:;
steps+=2; if(steps>2000000)return -1;
v11=(V)(v10==v7);
if(!v11[0])goto p704;
p588:;
steps+=4; if(steps>2000000)return -1;
v12=splat(504);
transfer(s,&v20,v3[0]+(0),0);
v3=v3+splat(16);
v14=splat(91);
p604:;
steps+=4; if(steps>2000000)return -1;
transfer(s,&v21,v3[0]+(0),0);
v22=(V)((F)v21+(F)v20);
transfer(s,&v22,v3[0]+(0),1);
v15=v2|v2;
p620:;
steps+=5; if(steps>2000000)return -1;
v22=v22+v14;
v22=(v22<<7)|(v22>>25);
v22=v22^v21;
v15=v15+splat(-1);
if(v15[0])goto p620;
p640:;
steps+=3; if(steps>2000000)return -1;
v3=v3+splat(32);
v12=v12+splat(-1);
if(v12[0])goto p604;
p652:;
steps+=3; if(steps>2000000)return -1;
transfer(s,&v22,v3[0]+(0),1);
v3=splat(4096);
v9=splat(32);
p664:;
steps+=1; if(steps>2000000)return -1;
io=write_channel(s,16,v3[0]);if(io!=IO_DONE){pc=664;steps--;goto suspended;}
p668:;
steps+=1; if(steps>2000000)return -1;
io=write_channel(s,17,v4[0]);if(io!=IO_DONE){pc=668;steps--;goto suspended;}
p672:;
steps+=1; if(steps>2000000)return -1;
io=write_channel(s,18,v5[0]);if(io!=IO_DONE){pc=672;steps--;goto suspended;}
p676:;
steps+=1; if(steps>2000000)return -1;
io=write_channel(s,19,v5[0]);if(io!=IO_DONE){pc=676;steps--;goto suspended;}
p680:;
steps+=1; if(steps>2000000)return -1;
io=write_channel(s,20,v6[0]);if(io!=IO_DONE){pc=680;steps--;goto suspended;}
p684:;
steps+=1; if(steps>2000000)return -1;
io=write_channel(s,21,v9[0]);if(io!=IO_DONE){pc=684;steps--;goto suspended;}
p688:;
steps+=1; if(steps>2000000)return -1;
io=write_channel(s,23,v8[0]);if(io!=IO_DONE){pc=688;steps--;goto suspended;}
p692:;
steps+=1; if(steps>2000000)return -1;
io=read_channel(s,24,&v10);if(io!=IO_DONE){pc=692;steps--;goto suspended;}
p696:;
steps+=1; if(steps>2000000)return -1;
io=write_channel(s,28,v10[0]);if(io!=IO_DONE){pc=696;steps--;goto suspended;}
p700:;
steps+=1; if(steps>2000000)return -1;
r[10]=v10;
r[11]=v11;
r[12]=v12;
r[14]=v14;
r[15]=v15;
r[2]=v2;
r[20]=v20;
r[21]=v21;
r[22]=v22;
r[3]=v3;
r[4]=v4;
r[5]=v5;
r[6]=v6;
r[7]=v7;
r[8]=v8;
r[9]=v9;
pc=704;return 8192;
p704:;
steps+=1; if(steps>2000000)return -1;
r[10]=v10;
r[11]=v11;
r[12]=v12;
r[14]=v14;
r[15]=v15;
r[2]=v2;
r[20]=v20;
r[21]=v21;
r[22]=v22;
r[3]=v3;
r[4]=v4;
r[5]=v5;
r[6]=v6;
r[7]=v7;
r[8]=v8;
r[9]=v9;
pc=708;return 1;
suspended:;
r[10]=v10;
r[11]=v11;
r[12]=v12;
r[14]=v14;
r[15]=v15;
r[2]=v2;
r[20]=v20;
r[21]=v21;
r[22]=v22;
r[3]=v3;
r[4]=v4;
r[5]=v5;
r[6]=v6;
r[7]=v7;
r[8]=v8;
r[9]=v9;
return io;
}
static struct {B *data;L size;int (*fn)(State*);} guests[]={
{data_layer,sizeof data_layer,compiled_layer},
};
