// SPDX-License-Identifier: GPL-2.0-only
// Lossless JPEG rotation helper for y900-ipe (libjpeg-turbo tjTransform).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <turbojpeg.h>

int main(int argc, char **argv)
{
    int rot = 180;
    int argi = 1;
    while (argi + 1 < argc && strcmp(argv[argi], "--rotate") == 0) {
        rot = atoi(argv[argi + 1]);
        argi += 2;
    }
    if (argi + 2 != argc) {
        fprintf(stderr, "usage: %s [--rotate 90|180|270] <in.jpg> <out.jpg>\n", argv[0]);
        return 2;
    }
    int op;
    if (rot == 90)
        op = TJXOP_ROT90;
    else if (rot == 180)
        op = TJXOP_ROT180;
    else if (rot == 270)
        op = TJXOP_ROT270;
    else {
        fprintf(stderr, "ipe-rotate-jpeg: unsupported rotation %d\n", rot);
        return 2;
    }
    FILE *f = fopen(argv[argi], "rb");
    if (!f) {
        perror("ipe-rotate-jpeg: open input");
        return 1;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        perror("ipe-rotate-jpeg: fseek");
        fclose(f);
        return 1;
    }
    long sz = ftell(f);
    if (sz <= 0 || fseek(f, 0, SEEK_SET) != 0) {
        fprintf(stderr, "ipe-rotate-jpeg: invalid input size\n");
        fclose(f);
        return 1;
    }
    unsigned char *src = malloc((size_t)sz);
    if (!src || fread(src, 1, (size_t)sz, f) != (size_t)sz) {
        fprintf(stderr, "ipe-rotate-jpeg: read failed\n");
        free(src);
        fclose(f);
        return 1;
    }
    fclose(f);

    tjhandle h = tjInitTransform();
    if (!h) {
        fprintf(stderr, "ipe-rotate-jpeg: tjInitTransform failed: %s\n",
                tjGetErrorStr());
        free(src);
        return 1;
    }
    unsigned char *dst = NULL;
    unsigned long dlen = 0;
    tjtransform t;
    memset(&t, 0, sizeof(t));
    t.op = op;
    int rc = tjTransform(h, src, (unsigned long)sz, 1, &dst, &dlen, &t, 0);
    if (rc != 0) {
        fprintf(stderr, "ipe-rotate-jpeg: tjTransform failed: %s\n",
                tjGetErrorStr());
        tjDestroy(h);
        free(src);
        return 1;
    }
    FILE *o = fopen(argv[argi + 1], "wb");
    if (!o || fwrite(dst, 1, (size_t)dlen, o) != (size_t)dlen) {
        perror("ipe-rotate-jpeg: write output");
        if (o)
            fclose(o);
        tjFree(dst);
        tjDestroy(h);
        free(src);
        return 1;
    }
    if (fclose(o) != 0) {
        perror("ipe-rotate-jpeg: close output");
        tjFree(dst);
        tjDestroy(h);
        free(src);
        return 1;
    }
    tjFree(dst);
    tjDestroy(h);
    free(src);
    return 0;
}
