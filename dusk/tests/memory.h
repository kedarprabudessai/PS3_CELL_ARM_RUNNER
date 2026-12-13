void *memcpy(void *dst,const void *src,L n){
    for(L j=0;j<n;j++)((B*)dst)[j]=((const B*)src)[j];
    return dst;
}
void *memset(void *dst,int value,L n){
    for(L j=0;j<n;j++)((B*)dst)[j]=value;
    return dst;
}
int memcmp(const void *a,const void *b,L n){
    for(L j=0;j<n;j++)if(((const B*)a)[j]!=((const B*)b)[j])return 1;
    return 0;
}
