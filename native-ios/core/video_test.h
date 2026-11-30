#ifndef ORRE_VIDEO_TEST_H
#define ORRE_VIDEO_TEST_H
#include <stddef.h>
#include <stdint.h>
typedef struct { uint32_t width,height; unsigned char rgba[64*32*4]; } OrrePreviewImage;
int orre_video_self_test(char *message,size_t capacity);
int orre_video_test_image(OrrePreviewImage *image);
#endif
