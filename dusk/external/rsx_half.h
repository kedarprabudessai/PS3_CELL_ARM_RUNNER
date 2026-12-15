// Convert a binary16 vertex or UV component to binary32 without host FP16 support.
static float rsx_f16(U h){
    U bits=(h&0x8000u)<<16, exp=(h>>10)&31, frac=h&1023;
    if(exp==31)bits|=0x7f800000u|(frac<<13);
    else if(exp)bits|=((exp+112)<<23)|(frac<<13);
    else if(frac){
        U shift=__builtin_clz(frac)-21;
        bits|=((113-shift)<<23)|(((frac<<shift)&1023)<<13);
    }
    float value;
    __builtin_memcpy(&value,&bits,4);
    return value;
}
