#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "global.h"
#include "ops.h"

#include "png_reader.h"
#include "png_chunks.h"
#include "png_steg.h"
#include "png_overlay.h"

int ops_do_summary(const char *input_png)
{
    /* print the chunk summary for s */
    png_chunk_t *summary = NULL;

    if (png_summary(input_png, &summary) != 0) {
        PRINT_ERROR_READ_CHUNKS();
        return -1;
    }
    if (summary == NULL) {
        PRINT_ERROR_READ_CHUNKS();
        return -1;
    }

    PRINT_CHUNK_SUMMARY_HEADER(input_png);

    for (int idx = 0; ; idx++) {
        PRINT_CHUNK_INFO(idx, summary[idx]);
        /* find the end*/
        if (strcmp(summary[idx].type, "IEND") == 0) {
            break;
        }
    }

    free(summary);

    return 0;
}

int ops_do_ihdr(const char *input_png)
{
    /* print ihdr */
    /*validate the signature*/
    FILE *fp = png_open(input_png);
    if (fp == NULL) {
        PRINT_ERROR_OPEN_FILE(input_png);
        return -1;
    }

    png_ihdr_t ihdr;
    int rc = png_extract_ihdr(fp, &ihdr);

    fclose(fp);

    if (rc != 0) {
        PRINT_ERROR_READ_IHDR();
        return -1;
    }

    PRINT_IHDR(input_png, ihdr);

    return 0;
}

int ops_do_palette(const char *input_png)
{
    /* print palette */
    /*validate the signature*/
    FILE *fp = png_open(input_png);
    if (fp == NULL) {
        PRINT_ERROR_OPEN_FILE(input_png);
        return -1;
    }

    png_color_t *colors = NULL;
    size_t count = 0;

    int rc = png_extract_plte(fp, &colors, &count);

    fclose(fp);

    /*check for fails*/
    if (rc != 0) {
        PRINT_ERROR_PLTE_NOT_FOUND();
        return -1;
    }
    if (colors == NULL) {
        PRINT_ERROR_PLTE_NOT_FOUND();
        return -1;
    }

    /*print*/
    PRINT_PALETTE_HEADER(input_png);
    PRINT_PALETTE_COUNT(count);

    size_t idx = 0;
    while (idx < count) {
        PRINT_PALETTE_COLOR(idx,
                            colors[idx].r,
                            colors[idx].g,
                            colors[idx].b);
        idx++;
    }

    free(colors);

    return 0;
}

int ops_do_decode(const char *input_png)
{
    /* -d for hidden message */

    /* place holder for now; come back to this later */
    char msg[4096];

    int rc = png_extract_lsb(input_png, msg, sizeof(msg));

    if (rc < 0) {
        PRINT_ERROR_EXTRACT_FAILED();
        return -1;
    }

    /* print */
    PRINT_HIDDEN_MESSAGE(msg);

    return 0;
}

int ops_do_encode(const char *input_png, const char *message, const char *out_file)
{
    /* encode message -e */

    int rc = png_encode_lsb(input_png, out_file, message);
    if (rc != 0) {
        PRINT_ERROR_ENCODE_FAILED();
        return -1;
    }

    /*print */
    PRINT_ENCODE_SUCCESS(out_file);

    return 0;
}

int ops_do_overlay(const char *input_png, const char *file2, const char *out_file,
                   uint32_t x_offset, uint32_t y_offset)
{
    /* overlay -m*/

    int rc = png_overlay_paste(input_png, file2, out_file, x_offset, y_offset);
    if (rc != 0) {
        PRINT_ERROR_OVERLAY_FAILED();
        return -1;
    }

    /*  Print */
    PRINT_OVERLAY_SUCCESS(out_file);

    return 0;
}