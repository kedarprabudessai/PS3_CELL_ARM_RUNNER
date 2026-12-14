// Per-process HLE bookkeeping only. Service calls still need individual handlers.
// PS3 IDs and errors: https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/Cell/Modules/cellSysmodule.h
static int module_call(U nid,L *arg){
    static B loaded[65536];
    U id=(U)*arg;
    if(nid!=0x5a59e258&&nid!=0x32267a31&&nid!=0x112a5ee9)return -1;
    if(!(id<=0x2e||(id>=0x30&&id<=0x4a)||(id>=0x4e&&id<=0x50)||
        id==0x52||id==0x53||(id>=0x55&&id<=0x57)||id==0x59||id==0x5a||id==0x5c||
        id==0xf00a||id==0xf010||id==0xf019||id==0xf01b||id==0xf01d||id==0xf01e||
        id==0xf023||(id>=0xf028&&id<=0xf02c)||(id>=0xf02e&&id<=0xf030)||
        id==0xf034||id==0xf035||id==0xf054)){
        *arg=0x80012002u;
    }else if(nid==0x32267a31){
        *arg=loaded[id]?0x80012001u:0;
        loaded[id]=1;
    }else{
        *arg=loaded[id]?0:0x80012003u;
        if(nid==0x112a5ee9)loaded[id]=0;
    }
    return 0;
}
