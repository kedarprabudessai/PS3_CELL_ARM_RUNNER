// A packet can contain several contiguous spans of up to 256 vertices each.
// Assemble the whole range before applying triangle grouping or strip parity.
static void rsx_ranges(B *data,U n,int indexed){
    U first=0,count=0;
    for(U k=0;k<n;k++){
        U word=get(data+4*k),start=word&0xffffff;
        if(count && start!=first+count){
            rsx_draw(first,count,indexed);
            count=0;
        }
        if(!count)first=start;
        count+=(word>>24)+1;
    }
    if(count)rsx_draw(first,count,indexed);
}
