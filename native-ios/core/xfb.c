#include "xfb.h"
static unsigned char clip(int value) {
    if(value<=0) return 0;
    value=(value+128)/256; return (unsigned char)(value>255 ? 255 : value);
}
int orre_xfb_to_rgba(const OrreVideoFrame *f,unsigned char *out,size_t stride,size_t capacity) {
    if(!f || !out || f->width<2 || (f->width&1) || f->width>1024 || !f->height || f->height>1024 ||
       stride<(size_t)f->width*4 || stride>SIZE_MAX/f->height || capacity<(f->height-1)*stride+(size_t)f->width*4) return 0;
    if(!f->black && (!f->yuyv || f->stride<f->width*2 || f->stride>SIZE_MAX/f->height ||
       f->size<(size_t)(f->height-1)*f->stride+f->width*2)) return 0;
    for(uint32_t y=0;y<f->height;++y) {
        unsigned char *dest=out+y*stride;
        for(uint32_t x=0;x<f->width;++x) {
            unsigned char *pixel=dest+x*4;
            if(f->black) { pixel[0]=pixel[1]=pixel[2]=0; pixel[3]=255; continue; }
            const unsigned char *pair=f->yuyv+(size_t)y*f->stride+(x&~1u)*2;
            int luma=(int)pair[(x&1)*2]-16,u=(int)pair[1]-128,v=(int)pair[3]-128;
            pixel[0]=clip(298*luma+409*v); pixel[1]=clip(298*luma-100*u-208*v); pixel[2]=clip(298*luma+516*u); pixel[3]=255;
        }
    }
    return 1;
}
