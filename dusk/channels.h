// Cooperative, in-order model for the lab's aligned transfers.
// A blocked operation leaves its guest PC and instruction count unchanged.
enum { IO_DONE=0, IO_WAIT=-2, IO_INVALID=-3 };
enum { GET_CMD=64, PUT_CMD=32, POLL=0, WAIT_ANY=1, WAIT_ALL=2 };

static int post_input(State *s,U word){
    if(s->io.used==4)return 0;
    s->io.input[s->io.used++]=word;
    return 1;
}

static int take_output(State *s,U *word){
    if(!s->io.full)return 0;
    *word=s->io.output;
    s->io.full=0;
    return 1;
}

static void reset(State *s,U count){
    pc=entry; steps=reads=writes=0;
    s->io=(Channels){0};
    for(U i=0;i<128;i++)r[i]=(V){0};
    for(U i=0;i<32;i++)ch[i]=0;
    if(count)post_input(s,count);
}

// A tag is complete only when all queued commands with that tag retire.
static U completed(State *s){
    U done=ch[22];
    for(U i=0;i<s->io.depth;i++)done &= ~(1u<<s->io.queue[i].tag);
    return done;
}

static int progress(State *s){
    Channels *io=&s->io;
    if(!io->depth)return 0;
    Dma d=io->queue[0];
    for(U i=1;i<io->depth;i++)io->queue[i-1]=io->queue[i];
    --io->depth;
    B *local=ls+d.local, *external=ram+d.external;
    if(d.command==GET_CMD){
        for(U i=0;i<d.size;i++)local[i]=external[i];
        reads++;
    }else{
        for(U i=0;i<d.size;i++)external[i]=local[i];
        writes++;
    }
    return 1;
}

static int write_channel(State *s,U channel,U word){
    Channels *io=&s->io;
    if(channel==28){
        if(io->full)return IO_WAIT;
        io->output=word;io->full=1;
    }else if(channel==21){
        if((word!=GET_CMD && word!=PUT_CMD) || ch[17] || ch[20]>31 ||
           !ch[19] || ch[19]>16384 || ((ch[16]|ch[18]|ch[19])&15) ||
           ch[16]>sizeof ls-ch[19] || ch[18]>sizeof ram-ch[19])return IO_INVALID;
        if(io->depth==16)return IO_WAIT;
        io->queue[io->depth++]=(Dma){ch[16],ch[18],ch[19],ch[20],word};
    }else if(channel==23){
        if(word>WAIT_ALL)return IO_INVALID;
        if(io->has_status)return IO_WAIT;
        U done=completed(s);
        while((word==WAIT_ALL && done!=ch[22]) || (word==WAIT_ANY && !done)){
            if(!progress(s))return IO_WAIT;
            done=completed(s);
        }
        io->status=done;io->has_status=1;
    }else if((channel>=16 && channel<=20)||channel==22){
        ch[channel]=word;
    }else return IO_INVALID;
    return IO_DONE;
}

static int read_channel(State *s,U channel,V *dest){
    Channels *io=&s->io;
    U value;
    if(channel==29){
        if(!io->used)return IO_WAIT;
        value=io->input[0];
        for(U i=1;i<io->used;i++)io->input[i-1]=io->input[i];
        --io->used;
    }else if(channel==24){
        if(!io->has_status)return IO_WAIT;
        value=io->status;io->has_status=0;
    }else return IO_INVALID;
    *dest=(V){value,0,0,0};
    return IO_DONE;
}
