/* SPDX-License-Identifier: MIT */
#ifndef NEXCHAT_IMAGE_DECODE_H
#define NEXCHAT_IMAGE_DECODE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* An image file as RGB, 3 bytes a pixel, scaled to fit max_w x max_h;
   transparency over a mid grey, so it reads on light and dark. NULL when it
   can't be read; free it. */
unsigned char *nx_image_decode (const void *data, size_t len, int max_w, int max_h, int *w, int *h);

#ifdef __cplusplus
}
#endif

#endif
