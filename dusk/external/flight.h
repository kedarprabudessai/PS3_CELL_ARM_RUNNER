// Basicwater subset: indexed triangles, float vertices, row-major MVP and overlay.
typedef struct {float x,y,z,u,v;} Point;
static float depth[720*1280],matrix[16];
static U start_fifo=4096;
static float scalar(B *p){union{U u;float f;}x={get(p)};return x.f;}
static U channel(float x){return x>1?255:x>0?(U)(x*255+.5f):0;}
static void triangle(B *dst,B **v,U stride,U pass){
    Point p[3];int l=1280,right=0,t=720,b=0;
    int hud=stride==48;
    for(int i=0;i<3;i++){
        float x=scalar(v[i]),y=scalar(v[i]+4),z=scalar(v[i]+8);
        float w=1;
        if(!hud){
            float a[4];
            for(int j=0;j<4;j++){
                float *m=matrix+4*j;
                a[j]=m[0]*x+m[1]*y+m[2]*z+m[3];
            }
            if(!(a[3]>.05f))return;
            w=1/a[3];x=a[0]*w;y=a[1]*w;
        }
        x=(x+1)*640;y=(1-y)*360;
        if(!(x>-100000&&x<100000&&y>-100000&&y<100000))return;
        p[i]=(Point){x,y,w,hud?scalar(v[i]+32):0,hud?scalar(v[i]+36):0};
        if(x<l)l=x;if(x>right)right=x+1;if(y<t)t=y;if(y>b)b=y+1;
    }
    if(l<0)l=0;if(t<0)t=0;if(right>1280)right=1280;if(b>720)b=720;
    if(l>=right||t>=b)return;
    float ax=p[1].x-p[0].x,ay=p[1].y-p[0].y,bx=p[2].x-p[0].x,by=p[2].y-p[0].y;
    float det=ax*by-ay*bx;if(det<.001f&&det>-.001f)return;
    float inv=1/det,alpha=hud?scalar(v[0]+24):1;
    int aircraft=stride==40&&pass>3;
    B *col=v[0]+(aircraft?24:12);
    float shade=aircraft?.65f+.32f*scalar(v[0]+16):1;
    U rgb[3];for(int c=0;c<3;c++)rgb[c]=channel(scalar(col+4*c)*shade);
    if(stride==32){rgb[0]=29;rgb[1]=98;rgb[2]=145;}
    for(int y=t;y<b;y++)for(int x=l;x<right;x++){
        float dx=x+.5f-p[0].x,dy=y+.5f-p[0].y;
        float a=(dx*by-dy*bx)*inv,h=(dy*ax-dx*ay)*inv,k=1-a-h;
        if(a<0||h<0||k<0)continue;
        int i=y*1280+x;
        float z=p[0].z*k+p[1].z*a+p[2].z*h;
        if(!hud){if(z<=depth[i])continue;depth[i]=z;}
        else if(scalar(v[0]+28)>.5f){
            float u=p[0].u*k+p[1].u*a+p[2].u*h-.5f,vv=p[0].v*k+p[1].v*a+p[2].v*h-.5f;
            float d=4*(u*u+vv*vv),inner=scalar(v[0]+40);
            if(d>1||d<inner*inner)continue;
        }
        B *q=dst+4*i+1;
        for(int c=0;c<3;c++)q[c]=channel((rgb[c]*alpha+q[c]*(1-alpha))/255);
    }
}
static int flight_draw(U id){
    U end=get(mainmem+CTX+8)-io,base=0,index=0,stride=0,pass=0,num=0;
    if(end>cmd_len||end<=start_fifo||end%4)return 0;
    B *dst=vram+display[id],*v[3];
    __builtin_memset(depth,0,sizeof depth);
    for(U off=start_fifo;off<end;){
        B *p=ppe_data(&image,io+off,4);if(!p)return 0;
        U h=get(p),n=h>>18&2047,m=h&65535;off+=4;
        if(!n||n>(end-off)/4)return 0;
        p=ppe_data(&image,io+off,4*n);if(!p)return 0;
        U val=get(p);off+=4*n;
        if(m==0x1740)stride=(val>>8)&255;
        if(m==0x1680)base=val;
        if(m==0x181c)index=val;
        if(m==0x1efc&&n==17&&!val)for(int j=0;j<16;j++)matrix[j]=scalar(p+4+4*j);
        if(m==0x1808&&val==5){pass++;num=0;}
        if(m!=0x1824)continue;
        if(pass==1&&stride==32){
            for(U y=0;y<720;y++){
                U color=0x508ecb+(y<360?y:360)/4*0x010100;
                for(U x=0;x<1280;x++)put(dst+4*(1280*y+x),color);
            }
            continue;
        }
        if((stride!=32&&stride!=40&&stride!=48)||base>=VRAM_SIZE||index>=VRAM_SIZE)return 0;
        for(U j=0;j<n;j++){
            U batch=get(p+4*j),first=batch&0xffffff,count=(batch>>24)+1;
            if(index+2*(first+count)>VRAM_SIZE)return 0;
            for(U k=0;k<count;k++){
                U addr=base+stride*half(vram+index+2*(first+k));
                if(addr>VRAM_SIZE-stride)return 0;
                v[num++]=vram+addr;
                if(num==3){triangle(dst,v,stride,pass);num=0;}
            }
        }
    }
    start_fifo=end;
    printf("draw passes=%u end=%x\n",pass,end);
    return pass>0;
}
