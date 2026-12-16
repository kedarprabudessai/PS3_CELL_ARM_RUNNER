// NV40 color and depth state. Each word can be part of a sequential method burst.
static U alpha_en,alpha_func=0x207,alpha_ref,depth_func=0x201,depth_write=1;
static U blend_sa=1,blend_da=0,blend_eq=0x8006,color_mask=0x01010101u,fp_addr,fp_ctrl;
static void rsx_state(U method,U value){
    switch(method){
    case 0x304:alpha_en=value&1;break;
    case 0x308:alpha_func=value&0xffff;break;
    case 0x30c:alpha_ref=value&255;break;
    case 0x310:blend_en=value&1;break;
    case 0x314:blend_s=value&0xffff;blend_sa=value>>16;break;
    case 0x318:blend_d=value&0xffff;blend_da=value>>16;break;
    case 0x320:blend_eq=value;break;
    case 0x324:color_mask=value;break;
    case 0x8e4:fp_addr=value;break;
    case 0xa6c:depth_func=value&0xffff;break;
    case 0xa70:depth_write=value&1;break;
    case 0xa74:depth_en=value&1;break;
    case 0x1d60:fp_ctrl=value;break;
    }
}
static int rsx_compare(U func,float x,float y){
    switch(func){
    case 0x200:return 0;
    case 0x201:return x<y;
    case 0x202:return x==y;
    case 0x203:return x<=y;
    case 0x204:return x>y;
    case 0x205:return x!=y;
    case 0x206:return x>=y;
    case 0x207:return 1;
    default:return 0;
    }
}
