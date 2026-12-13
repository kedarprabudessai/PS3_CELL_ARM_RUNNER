s=open('scaling/first.c').read().replace('static U rounds,serial,verify;', 'static U rounds,serial,verify;')
s=s.replace('process(states+id,id,0);pthread_barrier_wait(barrier);','if(id<serial)for(U i=id;i<6;i+=serial)process(states+i,i,0);pthread_barrier_wait(barrier);').replace('if(serial)for','if(serial==1)for')
s=s[:s.index(' width=1280;height=720;capture=1;')]+''' width=640;height=360;capture=1;verify=1;rounds=32;
 for(U i=0;i<120;i++){
 serial=(U[]){1,2,3,6}[i%4];
 ppe(i);
 emit(pixels,width*height*4);
 memcpy(saved,mainmem,sizeof saved);
 interpret(i);
 MUST(!memcmp(saved,mainmem,sizeof saved));
 }
 verify=0;capture=0;width=1280;height=720;
 for(U rep=0;rep<34;rep++){
 for(U h=0;h<4;h++)for(U j=0;j<4;j++){
 U work=(h+rep)%4;
 rounds=(U[]){1,32,128,512}[work];
 serial=(U[]){1,2,3,6}[(j+rep+h)%4];
 frame(rep,rep,work);
 }}
''' +s[s.index(' rounds=0;pthread_barrier_wait'):]
open('test.c','w').write(s)
