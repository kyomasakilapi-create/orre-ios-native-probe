#ifndef ORRE_XFB_H
#define ORRE_XFB_H
#include "video.h"
/* XFBのY0/Cb/Y1/Crを、BT.601の限定範囲としてRGBA8へ変換する。 */
int orre_xfb_to_rgba(const OrreVideoFrame *frame,unsigned char *output,size_t stride,size_t capacity);
#endif
