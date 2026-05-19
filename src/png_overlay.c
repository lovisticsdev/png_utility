#include "png_overlay.h"
#include "png_reader.h"
#include "png_chunks.h"
#include "png_crc.h"
#include "util.h"
#include "debug.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/**
 * Writes a 32-bit value in big-endian format.
 */
static int write_u32_be(FILE *fp, uint32_t x)
{
    uint8_t b[4];
    b[0] = (uint8_t)(x >> 24);
    b[1] = (uint8_t)(x >> 16);
    b[2] = (uint8_t)(x >> 8);
    b[3] = (uint8_t)(x);
    return fwrite(b, 1, 4, fp) == 4 ? 0 : -1;
}

/**
 * Write a PNG chunk to file with proper format.
 * Chunk format: Length (4B) + Type (4B) + Data + CRC (4B)
 */
static int write_chunk(FILE *fp, const char *type, const uint8_t *data, uint32_t length)
{
    if (write_u32_be(fp, length) != 0) return -1;
    if (fwrite(type, 1, 4, fp) != 4) return -1;

    if (length > 0 && data != NULL) {
        if (fwrite(data, 1, length, fp) != length) return -1;
    }

    /* Compute CRC over type + data */
    uint8_t *crc_buffer = malloc(4 + length);
    if (!crc_buffer) return -1;

    memcpy(crc_buffer, type, 4);
    if (length > 0) memcpy(crc_buffer + 4, data, length);

    uint32_t crc_val = png_crc(crc_buffer, 4 + length);
    free(crc_buffer);

    if (write_u32_be(fp, crc_val) != 0) return -1;

    return 0;
}

/**
 * Get bytes per pixel for a given color type.
 */
static int get_bpp(uint8_t color_type)
{
    switch (color_type) {
        case 0: return 1;  /* Grayscale */
        case 2: return 3;  /* RGB */
        case 3: return 1;  /* Palette (index) */
        case 4: return 2;  /* Grayscale + Alpha */
        case 6: return 4;  /* RGBA */
        default: return -1;
    }
}

/**
 * Load and decompress pixel data from a PNG file.
 * Collects all IDAT chunks and decompresses them.
 */
static int load_image_pixels(const char *filename, uint8_t **out_pixels, size_t *out_len)
{
    FILE *fp = png_open(filename);
    if (!fp) return -1;
    
    fseek(fp, 8, SEEK_SET);

    png_chunk_t chunk;
    size_t total_compressed = 0;
    long start_pos = ftell(fp);

    /* First pass: calculate total IDAT size */
    while (png_read_chunk(fp, &chunk) == 0) {
        if (strcmp(chunk.type, "IDAT") == 0) {
            total_compressed += chunk.length;
        }
        if (strcmp(chunk.type, "IEND") == 0) {
            png_free_chunk(&chunk);
            break;
        }
        png_free_chunk(&chunk);
    }

    uint8_t *compressed = malloc(total_compressed);
    if (!compressed) {
        fclose(fp);
        return -1;
    }

    /* Second pass: collect IDAT data */
    fseek(fp, start_pos, SEEK_SET);
    size_t offset = 0;
    
    while (png_read_chunk(fp, &chunk) == 0) {
        if (strcmp(chunk.type, "IDAT") == 0) {
            memcpy(compressed + offset, chunk.data, chunk.length);
            offset += chunk.length;
        }
        if (strcmp(chunk.type, "IEND") == 0) {
            png_free_chunk(&chunk);
            break;
        }
        png_free_chunk(&chunk);
    }
    fclose(fp);

    /* Decompress */
    int ret = util_inflate_data(compressed, total_compressed, out_pixels, out_len);
    free(compressed);
    
    return ret;
}

/**
 * Absolute value helper for Paeth predictor.
 */
static int abs_val(int x)
{
    return x < 0 ? -x : x;
}

/**
 * Paeth predictor for PNG filter type 4.
 */
static uint8_t paeth_predictor(uint8_t a, uint8_t b, uint8_t c)
{
    int p = (int)a + (int)b - (int)c;
    int pa = abs_val(p - (int)a);
    int pb = abs_val(p - (int)b);
    int pc = abs_val(p - (int)c);
    
    if (pa <= pb && pa <= pc) return a;
    if (pb <= pc) return b;
    return c;
}

/**
 * Unfilter PNG image data to recover original pixel values.
 */
static void unfilter_image(uint8_t *data, uint32_t width, uint32_t height, int bpp)
{
    size_t scanline_size = 1 + (width * bpp);  /* +1 for filter byte */
    
    /* Previous row buffer (initialized to zeros for first row) */
    uint8_t *prev_row = calloc(1, scanline_size);
    if (!prev_row) return;
    
    for (uint32_t y = 0; y < height; y++) {
        uint8_t *row = data + (y * scanline_size);
        uint8_t filter_type = row[0];
        
        /* Process each byte in the scanline (skip filter byte at index 0) */
        for (uint32_t i = 1; i < scanline_size; i++) {
            uint8_t x = row[i];  /* Current filtered value */
            
            /* Get neighbor values */
            uint8_t a = (i > (uint32_t)bpp) ? row[i - bpp] : 0;
            uint8_t b = prev_row[i];
            uint8_t c = (i > (uint32_t)bpp) ? prev_row[i - bpp] : 0;

            /* Apply inverse filter based on type */
            switch (filter_type) {
                case 0:  /* None */
                    break;
                case 1:  /* Sub: add left neighbor */
                    row[i] = (x + a) & 0xFF;
                    break;
                case 2:  /* Up: add above neighbor */
                    row[i] = (x + b) & 0xFF;
                    break;
                case 3:  /* Average: add floor((a+b)/2) */
                    row[i] = (x + ((a + b) / 2)) & 0xFF;
                    break;
                case 4:  /* Paeth: add Paeth predictor result */
                    row[i] = (x + paeth_predictor(a, b, c)) & 0xFF;
                    break;
            }
        }
        
        /* Save current row as previous for next iteration */
        memcpy(prev_row, row, scanline_size);
    }
    
    free(prev_row);
}

/* Overlay/paste a smaller PNG image onto a larger PNG image.*/
int png_overlay_paste(const char *large_path, const char *small_path,
                      const char *output_path, uint32_t x_offset, uint32_t y_offset)
{
    if (!large_path || !small_path || !output_path) return -1;

    /* Open both files and extract IHDR info */
    FILE *fp_l = png_open(large_path);
    FILE *fp_s = png_open(small_path);
    
    if (!fp_l || !fp_s) {
        if (fp_l) fclose(fp_l);
        if (fp_s) fclose(fp_s);
        return -1;
    }

    png_ihdr_t ihdr_l, ihdr_s;
    if (png_extract_ihdr(fp_l, &ihdr_l) != 0 || png_extract_ihdr(fp_s, &ihdr_s) != 0) {
        fclose(fp_l);
        fclose(fp_s);
        return -1;
    }
    fclose(fp_l);
    fclose(fp_s);

    /* Validate compatibility */
    if (ihdr_l.bit_depth != 8 || ihdr_s.bit_depth != 8) return -1;
    if (ihdr_l.color_type != ihdr_s.color_type) return -1;

    /* Load pixel data from both images */
    uint8_t *pix_l = NULL, *pix_s = NULL;
    size_t len_l = 0, len_s = 0;

    if (load_image_pixels(large_path, &pix_l, &len_l) != 0) return -1;
    if (load_image_pixels(small_path, &pix_s, &len_s) != 0) {
        free(pix_l);
        return -1;
    }

    int bpp = get_bpp(ihdr_l.color_type);
    if (bpp == -1) {
        free(pix_l);
        free(pix_s);
        return -1;
    }

    /* Unfilter both images to get actual pixel values */
    unfilter_image(pix_l, ihdr_l.width, ihdr_l.height, bpp);
    unfilter_image(pix_s, ihdr_s.width, ihdr_s.height, bpp);

    /* Initialize index mapping (identity for non-palette) */
    uint8_t map_s_to_l[256];
    for (int i = 0; i < 256; i++) {
        map_s_to_l[i] = (uint8_t)i;
    }

    png_color_t *plte_l = NULL, *plte_s = NULL;
    size_t cnt_l = 0, cnt_s = 0;
    int is_palette = (ihdr_l.color_type == 3);

    /* Handle palette merging for color type 3 */
    if (is_palette) {
        FILE *fp = png_open(large_path);
        if (png_extract_plte(fp, &plte_l, &cnt_l) != 0) {
            free(pix_l);
            free(pix_s);
            fclose(fp);
            return -1;
        }
        fclose(fp);

        fp = png_open(small_path);
        if (png_extract_plte(fp, &plte_s, &cnt_s) != 0) {
            free(pix_l);
            free(pix_s);
            free(plte_l);
            fclose(fp);
            return -1;
        }
        fclose(fp);

        /* Expand large palette to accommodate merging */
        png_color_t *new_plte = realloc(plte_l, 256 * sizeof(png_color_t));
        if (!new_plte) {
            free(pix_l);
            free(pix_s);
            free(plte_l);
            free(plte_s);
            return -1;
        }
        plte_l = new_plte;

        /* Merge palettes: map small image colors to large image palette */
        for (size_t i = 0; i < cnt_s; i++) {
            int found = -1;
            
            /* Check if color already exists in large palette */
            for (size_t j = 0; j < cnt_l; j++) {
                if (plte_s[i].r == plte_l[j].r &&
                    plte_s[i].g == plte_l[j].g &&
                    plte_s[i].b == plte_l[j].b) {
                    found = (int)j;
                    break;
                }
            }

            if (found != -1) {
                /* Color exists, use existing index */
                map_s_to_l[i] = (uint8_t)found;
            } else {
                /* Add new color to palette */
                if (cnt_l >= 256) {
                    free(pix_l);
                    free(pix_s);
                    free(plte_l);
                    free(plte_s);
                    return -1;
                }
                plte_l[cnt_l] = plte_s[i];
                map_s_to_l[i] = (uint8_t)cnt_l;
                cnt_l++;
            }
        }
        free(plte_s);
    }

    /* Calculate scanline widths */
    size_t scan_w_l = 1 + ihdr_l.width * bpp;
    size_t scan_w_s = 1 + ihdr_s.width * bpp;

    /* Copy pixels from small image to large image */
    for (uint32_t y = 0; y < ihdr_s.height; y++) {
        uint32_t dest_y = y_offset + y;
        if (dest_y >= ihdr_l.height) break;  /* Clip at bottom edge */

        for (uint32_t x = 0; x < ihdr_s.width; x++) {
            uint32_t dest_x = x_offset + x;
            if (dest_x >= ihdr_l.width) break;  /* Clip at right edge */

            /* Calculate byte offsets (skip filter byte) */
            size_t src_idx = (y * scan_w_s) + 1 + (x * bpp);
            size_t dst_idx = (dest_y * scan_w_l) + 1 + (dest_x * bpp);

            if (is_palette) {
                /* Remap palette index */
                uint8_t s_idx = pix_s[src_idx];
                pix_l[dst_idx] = map_s_to_l[s_idx];
            } else {
                /* Direct pixel copy */
                memcpy(&pix_l[dst_idx], &pix_s[src_idx], bpp);
            }
        }
    }

    /* Set all filter bytes to 0 (None) for output */
    for (uint32_t y = 0; y < ihdr_l.height; y++) {
        pix_l[y * scan_w_l] = 0;
    }

    /* Compress modified pixel data */
    uint8_t *new_idat = NULL;
    size_t new_idat_len = 0;
    
    //Single IDAT chunk with merged data
    if (util_deflate_data_png(pix_l, len_l, &new_idat, &new_idat_len) != 0) {
        free(pix_l);
        free(pix_s);
        if (is_palette) free(plte_l);
        return -1;
    }
    free(pix_l);
    free(pix_s);

    /* Write output PNG file */
    FILE *fp_out = fopen(output_path, "wb");
    if (!fp_out) {
        free(new_idat);
        if (is_palette) free(plte_l);
        return -1;
    }

    /* Write PNG signature */
    uint8_t sig[] = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
    fwrite(sig, 1, 8, fp_out);

    /* Copy chunks from large image, then add small image's ancillary chunks before IDAT.
     * Order: IHDR, ancillary from large, ancillary from small, IDAT, IEND */
    fp_l = png_open(large_path);
    fseek(fp_l, 8, SEEK_SET);
    
    png_chunk_t chunk;
    int idat_done = 0;

    while (png_read_chunk(fp_l, &chunk) == 0) {
        if (strcmp(chunk.type, "IHDR") == 0) {
            write_chunk(fp_out, "IHDR", chunk.data, chunk.length);
        } else if (strcmp(chunk.type, "PLTE") == 0) {
            if (is_palette) {
                /* Write merged palette */
                write_chunk(fp_out, "PLTE", (uint8_t*)plte_l, cnt_l * 3);
            } else {
                write_chunk(fp_out, "PLTE", chunk.data, chunk.length);
            }
        } else if (strcmp(chunk.type, "IDAT") == 0) {
            if (!idat_done) {
                /* Before writing IDAT, copy ancillary chunks from small image */
                FILE *fp_s_anc = png_open(small_path);
                if (fp_s_anc) {
                    fseek(fp_s_anc, 8, SEEK_SET);
                    png_chunk_t s_chunk;
                    while (png_read_chunk(fp_s_anc, &s_chunk) == 0) {
                        /* Copy ancillary chunks only (not IHDR, PLTE, IDAT, IEND) */
                        if (strcmp(s_chunk.type, "IHDR") != 0 &&
                            strcmp(s_chunk.type, "PLTE") != 0 &&
                            strcmp(s_chunk.type, "IDAT") != 0 &&
                            strcmp(s_chunk.type, "IEND") != 0) {
                            write_chunk(fp_out, s_chunk.type, s_chunk.data, s_chunk.length);
                        }
                        if (strcmp(s_chunk.type, "IDAT") == 0 || 
                            strcmp(s_chunk.type, "IEND") == 0) {
                            png_free_chunk(&s_chunk);
                            break;
                        }
                        png_free_chunk(&s_chunk);
                    }
                    fclose(fp_s_anc);
                }
                
                /* Now write single new IDAT with merged/overlaid data */
                write_chunk(fp_out, "IDAT", new_idat, new_idat_len);
                idat_done = 1;
            }
            /* Skip additional IDAT chunks from source */
        } else if (strcmp(chunk.type, "IEND") == 0) {
            write_chunk(fp_out, "IEND", NULL, 0);
        } else {
            /* Copy ancillary chunks from large image (sBIT, pHYs, tEXt, etc.) */
            write_chunk(fp_out, chunk.type, chunk.data, chunk.length);
        }
        
        png_free_chunk(&chunk);
    }

    fclose(fp_l);
    fclose(fp_out);
    free(new_idat);
    if (is_palette) free(plte_l);

    return 0;
}