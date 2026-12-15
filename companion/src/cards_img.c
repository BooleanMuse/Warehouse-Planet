/* SPDX-License-Identifier: MPL-2.0
 * MOD MAKER cards: photos (JPEG, PNG) and the cards' JPEG backs decoded with stb_image (public domain, kept here
 * static so it never meets raylib's own copy). */
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#include "third_party/stb_image.h"
#include <stdlib.h>

/* a picture's pixels: comp 1 grey, 4 RGBA; free with card_img_free */
unsigned char *card_img_load(const unsigned char *data, int n, int *w, int *h, int comp)
{
    int c;
    return stbi_load_from_memory(data, n, w, h, &c, comp);
}
void card_img_free(unsigned char *p) { stbi_image_free(p); }
