// Retail linear FIFO and mapped subroutine calls. Store state writes, never
// treat a draw as a completed frame until its rendering path is implemented.
static U rsx_state[2048],pending_flip;
static B *io_word(U offset){
    if(offset%4||offset/BLOCK>=256||!mapped_io[offset/BLOCK])return 0;
    return ppe_data(&image,mapped_io[offset/BLOCK]+offset%BLOCK,4);
}
static int submit_state(U end){
    U at=get(mainmem+CTRL+4),back=0;
    if(!at)at=4096;
    if(end>cmd_len||end%4||end<at)return 0;
    for(U iteration=0;iteration<65536;iteration++){
        if(!back&&at==end){put(mainmem+CTRL+4,end);return 1;}
        if(!back&&at>end)return 0;
        B *p=io_word(at);if(!p)return 0;
        U h=get(p);at+=4;
        if(!h)continue;
        if(h==0x20000&&back){at=back;back=0;continue;}
        if((h&3)==2&&!back){back=at;at=h-2;continue;}
        U n=h>>18&2047,m=h&65535;
        if(!n||(h&0xb0030003)||(!back&&n>(end-at)/4))return 0;
        for(U i=0;i<n;i++,at+=4){
            p=io_word(at);if(!p||m>=8192)return 0;
            U v=get(p);
            if(m==0x1810||m==0x1814||m==0x1824||m==0x1818||m==0x1808||m==0x1d94){
                printf("RSX rendering required method=%x value=%x offset=%x\n",m,v,at);return 0;
            }
            rsx_state[m/4]=v;
            if(!(h&0x40000000))m+=4;
        }
    }
    return 0;
}
