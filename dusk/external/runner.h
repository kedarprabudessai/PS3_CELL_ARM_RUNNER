asm(".global _start\n_start: ldr x0,[sp]\n ldr x1,[sp,#16]\n b run");
extern int run_process(void),enable_cache(int);
extern int read_guest(int),probe(void),printf(const char*,...),fflush(void*);
extern void pool(U),_exit(int);
extern int clock_gettime(int,L*),usleep(U);
static L now(void){
    L t[2];CHECK(!clock_gettime(1,t));return t[0]*1000000000+t[1];
}
static U pixels[W*H];
static L hash(const void *data,U size){
    const U *p=data;L h=14695981039346656037UL;
    for(U i=0;i<size/4;i++)h=(h^p[i])*1099511628211UL;
    return h;
}
void run(L argc,char *arg){
    int descriptor=argc==2&&(arg[0]=='d'||arg[0]=='r');
    if(descriptor&&!__builtin_strcmp(arg,"disc3")){extern void select_disc3(void);select_disc3();}
    if(!read_guest(descriptor)){printf("invalid or unsupported ELF\n");fflush(0);_exit(2);}
    if(argc==2&&arg[0]=='i'){printf("Mapped, inspection only\n");fflush(0);_exit(0);}
    if(descriptor&&arg[0]=='r'){fflush(0);int ok=run_process();fflush(0);_exit(!ok);}
    if(argc==1||descriptor){int ok=probe();fflush(0);_exit(!ok);}
    int stress=arg[0]=='s',bench=arg[0]=='b';
    if(arg[0]=='k'){printf("cache=%d\n",enable_cache(1));fflush(0);_exit(0);}
    if(!bench)enable_cache(1);
    init(0);setup();
    for(U block=0;block<(stress?20:bench?8:4);block++){
        U n=((U[]){1,2,3,6})[(block+block/4)%4];
        if(bench){
            n=1;
            int want=(block%4==1||block%4==2);
            CHECK(enable_cache(want)==want);
        }
        pool(n);
        for(U j=0;j<240;j++){
            U mode=j/120,phase=j%120;
            L start=now();
            tick(phase,mode,0);
            L mid=now();
            draw(N,mode*2,.54f+phase*.02f,1);
            glFinish();
            L end=now();
            L imagehash=0;
            if(!(phase%30)){
                glReadPixels(0,0,W,H,GL_RGBA,GL_UNSIGNED_BYTE,pixels);CHECK(!glGetError());
                imagehash=hash(pixels,sizeof pixels);
            }
            printf("%u,%u,%u,%lu,%lu,%lx,%lx\n",block,n,j,mid-start,end-start,
                   stress&&j%30?0:hash(fifo,WORDS*4),imagehash);
            if(stress){
                L elapsed=now()-start;
                if(elapsed<16666667)usleep((16666667-elapsed)/1000);
            }
        }
        fflush(0);
    }
    pool(0);synth(pitch);_exit(0);
}
