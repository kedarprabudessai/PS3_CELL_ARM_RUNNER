/* Independently compiled, freestanding guest. All operations wrap at 32 bits. */
extern unsigned sys_strlen(const char *);
unsigned worker(const char *text){
    unsigned count=sys_strlen(text);
    unsigned value=5381;
    for(unsigned i=0;i<count;i++)
        value=value*33u ^ (unsigned char)text[i];
    return value;
}
