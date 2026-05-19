#include "png_chunks.h"
#include "util.h"
#include <stdlib.h>
#include <string.h>

/* Parse IHDR data from chunk */
/* Chunk must be an IHDR chunk with length 13 */
int png_parse_ihdr(const png_chunk_t *chunk, png_ihdr_t *out)
{
    if (chunk == NULL || out == NULL) {
        return -1;
    }

    /* IHDR must be exactly 13 bytes */
    if (chunk->length != 13) {
        return -1;
    }
    
    if (chunk->data == NULL) {
        return -1;
    }

    /* Parse fields from big-endian data */
    out->width       = read_u32_be(chunk->data + 0);
    out->height      = read_u32_be(chunk->data + 4);
    out->bit_depth   = chunk->data[8];
    out->color_type  = chunk->data[9];
    out->compression = chunk->data[10];
    out->filter      = chunk->data[11];
    out->interlace   = chunk->data[12];

    return 0;
}

/* Parse PLTE data from chunk into an allocated array of colors */
/* Chunk must be a PLTE chunk with length multiple of 3 */
int png_parse_plte(const png_chunk_t *chunk, png_color_t **out_colors, size_t *out_count)
{
    if (chunk == NULL || out_colors == NULL || out_count == NULL) {
        return -1;
    }

    /* Length must be divisible by 3 (RGB triplets) */
    if (chunk->length % 3 != 0) {
        return -1;
    }
    
    /* Cannot exceed 256 palette entries */
    size_t count = chunk->length / 3;
    if (count > 256) {
        return -1;
    }

    /* Allocate color array */
    png_color_t *colors = malloc(count * sizeof(png_color_t));
    if (colors == NULL) {
        return -1;
    }

    /* Parse RGB triplets */
    for (size_t i = 0; i < count; i++) {
        colors[i].r = chunk->data[i * 3 + 0];
        colors[i].g = chunk->data[i * 3 + 1];
        colors[i].b = chunk->data[i * 3 + 2];
    }

    *out_colors = colors;
    *out_count = count;

    return 0;
}