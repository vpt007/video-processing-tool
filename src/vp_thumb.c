#ifndef VPT_VP_THUMB_C
#define VPT_VP_THUMB_C

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

/* Write a top-down RGB24 buffer as an uncompressed 24-bit BMP file.
 * Returns 0 on success, -1 on failure. */
static int vp_thumb_write_bmp(const char *path, const uint8_t *rgb, int w, int h, int stride)
{
    if (!path || !rgb || w <= 0 || h <= 0) return -1;
    int row_bytes = (w * 3 + 3) & ~3;
    uint32_t img_size = (uint32_t)(row_bytes * h);
    uint32_t file_size = 54u + img_size;

    FILE *f = fopen(path, "wb");
    if (!f) return -1;

    uint8_t hdr[54] = {0};
    hdr[0] = 'B'; hdr[1] = 'M';
    hdr[2]  = (uint8_t)(file_size & 0xFF);
    hdr[3]  = (uint8_t)((file_size >> 8) & 0xFF);
    hdr[4]  = (uint8_t)((file_size >> 16) & 0xFF);
    hdr[5]  = (uint8_t)((file_size >> 24) & 0xFF);
    hdr[10] = 54;
    hdr[14] = 40;
    hdr[18] = (uint8_t)(w & 0xFF);
    hdr[19] = (uint8_t)((w >> 8) & 0xFF);
    hdr[20] = (uint8_t)((w >> 16) & 0xFF);
    hdr[21] = (uint8_t)((w >> 24) & 0xFF);
    hdr[22] = (uint8_t)(h & 0xFF);
    hdr[23] = (uint8_t)((h >> 8) & 0xFF);
    hdr[24] = (uint8_t)((h >> 16) & 0xFF);
    hdr[25] = (uint8_t)((h >> 24) & 0xFF);
    hdr[26] = 1;
    hdr[28] = 24;
    hdr[34] = (uint8_t)(img_size & 0xFF);
    hdr[35] = (uint8_t)((img_size >> 8) & 0xFF);
    hdr[36] = (uint8_t)((img_size >> 16) & 0xFF);
    hdr[37] = (uint8_t)((img_size >> 24) & 0xFF);

    int ok = (fwrite(hdr, 1, 54, f) == 54);
    uint8_t *row = (uint8_t *)calloc((size_t)row_bytes, 1);
    if (!row) {
        fclose(f);
        return -1;
    }
    /* BMP stores rows bottom-up in BGR order */
    for (int y = h - 1; y >= 0 && ok; y--) {
        const uint8_t *src = rgb + (size_t)y * (size_t)stride;
        for (int x = 0; x < w; x++) {
            row[x * 3 + 0] = src[x * 3 + 2];
            row[x * 3 + 1] = src[x * 3 + 1];
            row[x * 3 + 2] = src[x * 3 + 0];
        }
        if (fwrite(row, 1, (size_t)row_bytes, f) != (size_t)row_bytes)
            ok = 0;
    }
    free(row);
    fclose(f);
    return ok ? 0 : -1;
}

/* Capture the currently displayed frame from VPEngine to a BMP thumbnail file. */
static bool vp_thumb_save_current_frame(VPEngine *eng, const char *out_path)
{
    if (!eng || !out_path || !out_path[0]) return false;
    VPFrameRGB fr = {0};
    if (!vp_engine_snapshot(eng, &fr))
        return false;
    int rc = vp_thumb_write_bmp(out_path, fr.pixels, fr.width, fr.height, fr.stride);
    vp_engine_frame_free(&fr);
    return rc == 0;
}

#endif /* VPT_VP_THUMB_C */
