#include "png_steg.h"
#include "png_reader.h"
#include "png_chunks.h"
#include "png_crc.h"
#include "util.h"
#include <stdlib.h>
#include <string.h>

static int write_u32_be(FILE *fp, uint32_t x)
{
    uint8_t b[4];
    b[0] = (uint8_t)(x >> 24);
    b[1] = (uint8_t)(x >> 16);
    b[2] = (uint8_t)(x >> 8);
    b[3] = (uint8_t)(x);
    return fwrite(b, 1, 4, fp) == 4 ? 0 : -1;
}

static int write_chunk(FILE *fp, const char *type, const uint8_t *data, uint32_t length)
{
    /* Write length (big-endian) */
   if (write_u32_be(fp, length) != 0) return -1;
    
    /* Write type */
    if (fwrite(type, 1, 4, fp) != 4) return -1;
    
    /* Write data */
    if (length > 0 && data != NULL) {
        if (fwrite(data, 1, length, fp) != length) return -1;
    }
    
    /* Compute and write CRC over type + data */
    uint8_t *crc_buffer = malloc(4 + length);
    if (!crc_buffer) return -1;
    
    memcpy(crc_buffer, type, 4);
    if (length > 0) {
        memcpy(crc_buffer + 4, data, length);
    }
    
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


/* Encode secret string into LSBs of image data */
int png_encode_lsb(const char *input_path, const char *output_path, const char *secret)
{
    if (!input_path || !output_path || !secret) return -1;

    FILE *in_fp = png_open(input_path);
    if (!in_fp) return -1;

    /* Extract IHDR for image properties */
    png_ihdr_t ihdr;
    if (png_extract_ihdr(in_fp, &ihdr) != 0) {
        fclose(in_fp);
        return -1;
    }

    /* Only support 8-bit images */
    if (ihdr.bit_depth != 8) {
        fclose(in_fp);
        return -1;
    }

    /* Check if message fits: need width * height pixels for (len+1) * 8 bits */
    size_t num_pixels = ihdr.width * ihdr.height;
    size_t message_len = strlen(secret) + 1;  /* Include null terminator */
    if (message_len * 8 > num_pixels) {
        fclose(in_fp);
        return -1;
    }

    /* Reset file position */
    rewind(in_fp);
    uint8_t sig[8];
    read_exact(in_fp, sig, 8);

    /* Handle palette for color type 3 */
    png_color_t *palette = NULL;
    size_t palette_count = 0;

    if (ihdr.color_type == 3) {
        if (png_extract_plte(in_fp, &palette, &palette_count) != 0) {
            fclose(in_fp);
            return -1;
        }
        
        /* Expand palette capacity to 256 for potential duplicates */
        png_color_t *new_palette = realloc(palette, 256 * sizeof(png_color_t));
        if (!new_palette) {
            free(palette);
            fclose(in_fp);
            return -1;
        }
        palette = new_palette;

        rewind(in_fp);
        read_exact(in_fp, sig, 8);

        /* Create duplicate color pairs for encoding */
        for (size_t i = 0; i < palette_count; i++) {
            int found_pair = -1;
            
            /* Check if this color already has a duplicate */
            for (size_t j = 0; j < palette_count; j++) {
                if (i == j) continue;
                if (palette[i].r == palette[j].r &&
                    palette[i].g == palette[j].g &&
                    palette[i].b == palette[j].b) {
                    found_pair = (int)j;
                    break;
                }
            }

            /* If no pair exists, create one */
            if (found_pair == -1) {
                if (palette_count >= 256) {
                    free(palette);
                    fclose(in_fp);
                    return -1;
                }
                palette[palette_count] = palette[i];
                palette_count++;
            }
        }
    }

    /* Collect and concatenate all IDAT chunk data */
    long saved_pos = ftell(in_fp);
    png_chunk_t chunk;
    size_t total_compressed_len = 0;
    
    /* First pass: calculate total compressed size */
    while (png_read_chunk(in_fp, &chunk) == 0) {
        if (strcmp(chunk.type, "IDAT") == 0) {
            total_compressed_len += chunk.length;
        }
        if (strcmp(chunk.type, "IEND") == 0) {
            png_free_chunk(&chunk);
            break;
        }
        png_free_chunk(&chunk);
    }
    
    uint8_t *compressed_buf = malloc(total_compressed_len);
    if (!compressed_buf) {
        if (palette) free(palette);
        fclose(in_fp);
        return -1;
    }

    /* Second pass: collect IDAT data */
    fseek(in_fp, saved_pos, SEEK_SET);
    size_t current_offset = 0;
    while (png_read_chunk(in_fp, &chunk) == 0) {
        if (strcmp(chunk.type, "IDAT") == 0) {
            memcpy(compressed_buf + current_offset, chunk.data, chunk.length);
            current_offset += chunk.length;
        }
        if (strcmp(chunk.type, "IEND") == 0) {
            png_free_chunk(&chunk);
            break;
        }
        png_free_chunk(&chunk);
    }

    /* Decompress IDAT data */
    uint8_t *raw_pixels = NULL;
    size_t raw_len = 0;
    if (util_inflate_data(compressed_buf, total_compressed_len, &raw_pixels, &raw_len) != 0) {
        free(compressed_buf);
        if (palette) free(palette);
        fclose(in_fp);
        return -1;
    }
    free(compressed_buf);

    /* Calculate bytes per pixel and scanline width */
    size_t bpp = get_bpp(ihdr.color_type);
    size_t scanline_width = 1 + (ihdr.width * bpp);  /* +1 for filter byte */

    /* Encode message bit by bit */
    size_t msg_idx = 0;
    size_t bit_idx = 0;
    
    for (size_t y = 0; y < ihdr.height; y++) {
        for (size_t x = 0; x < ihdr.width; x++) {
            if (msg_idx >= message_len) break;

            /* Calculate pixel offset (skip filter byte at start of each scanline) */
            size_t offset = (y * scanline_width) + 1 + (x * bpp);
            
            /* Get current bit to encode */
            char current_char = secret[msg_idx];
            int bit = (current_char >> bit_idx) & 1;

            if (ihdr.color_type == 3) {
                /* Palette mode: swap between color pair indices */
                uint8_t current_idx = raw_pixels[offset];
                int pair_idx = -1;
                
                /* Find the paired index with same color */
                for (size_t k = 0; k < palette_count; k++) {
                    if (k == current_idx) continue;
                    if (palette[k].r == palette[current_idx].r &&
                        palette[k].g == palette[current_idx].g &&
                        palette[k].b == palette[current_idx].b) {
                        pair_idx = (int)k;
                        break;
                    }
                }

                if (pair_idx != -1) {
                    /* Use lower index for 0, higher index for 1 */
                    uint8_t idx0 = (current_idx < pair_idx) ? current_idx : pair_idx;
                    uint8_t idx1 = (current_idx < pair_idx) ? pair_idx : current_idx;
                    raw_pixels[offset] = (bit == 1) ? idx1 : idx0;
                }
            } else {
                /* Non-palette mode: modify LSB of first channel */
                if (bit)
                    raw_pixels[offset] |= 1;
                else
                    raw_pixels[offset] &= ~1;
            }

            bit_idx++;
            if (bit_idx == 8) {
                bit_idx = 0;
                msg_idx++;
            }
        }
        if (msg_idx >= message_len) break;
    }

    /* Recompress modified pixel data */
    uint8_t *new_idat = NULL;
    size_t new_idat_len = 0;
    if (util_deflate_data_png(raw_pixels, raw_len, &new_idat, &new_idat_len) != 0) {
        free(raw_pixels);
        if (palette) free(palette);
        fclose(in_fp);
        return -1;
    }
    free(raw_pixels);

    /* Write output PNG file */
    FILE *out_fp = fopen(output_path, "wb");
    if (!out_fp) {
        free(new_idat);
        if (palette) free(palette);
        fclose(in_fp);
        return -1;
    }

    /* Write PNG signature */
    uint8_t png_sig[] = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
    fwrite(png_sig, 1, 8, out_fp);

    /* Copy chunks from input, replacing PLTE and IDAT as needed */
    rewind(in_fp);
    read_exact(in_fp, sig, 8);

    int idat_written = 0;

    while (png_read_chunk(in_fp, &chunk) == 0) {
        if (strcmp(chunk.type, "IHDR") == 0) {
            write_chunk(out_fp, "IHDR", chunk.data, chunk.length);
        } else if (strcmp(chunk.type, "PLTE") == 0) {
            if (ihdr.color_type == 3) {
                /* Write modified palette */
                write_chunk(out_fp, "PLTE", (uint8_t*)palette, palette_count * 3);
            } else {
                write_chunk(out_fp, "PLTE", chunk.data, chunk.length);
            }
        } else if (strcmp(chunk.type, "IDAT") == 0) {
            if (!idat_written) {
                /* Write single new IDAT with encoded data */
                write_chunk(out_fp, "IDAT", new_idat, new_idat_len);
                idat_written = 1;
            }
            /* Skip additional IDAT chunks from source */
        } else if (strcmp(chunk.type, "IEND") == 0) {
            write_chunk(out_fp, "IEND", NULL, 0);
        } else {
            /* Preserve ancillary chunks */
            write_chunk(out_fp, chunk.type, chunk.data, chunk.length);
        }
        png_free_chunk(&chunk);
    }

    free(new_idat);
    if (palette) free(palette);
    fclose(in_fp);
    fclose(out_fp);

    return 0;
}

/* Extract secret string from LSBs of image data */
int png_extract_lsb(const char *input_path, char *out, size_t max_len)
{
    if (!input_path || !out || max_len == 0) return -1;

    FILE *in_fp = png_open(input_path);
    if (!in_fp) return -1;

    png_ihdr_t ihdr;
    if (png_extract_ihdr(in_fp, &ihdr) != 0) {
        fclose(in_fp);
        return -1;
    }

    if (ihdr.bit_depth != 8) {
        fclose(in_fp);
        return -1;
    }

    /* Extract palette for color type 3 */
    png_color_t *palette = NULL;
    size_t palette_count = 0;
    
    if (ihdr.color_type == 3) {
        if (png_extract_plte(in_fp, &palette, &palette_count) != 0) {
            fclose(in_fp);
            return -1;
        }
    }

    /* Collect IDAT data */
    rewind(in_fp);
    uint8_t sig[8];
    read_exact(in_fp, sig, 8);
    
    png_chunk_t chunk;
    size_t total_compressed_len = 0;
    
    while (png_read_chunk(in_fp, &chunk) == 0) {
        if (strcmp(chunk.type, "IDAT") == 0) {
            total_compressed_len += chunk.length;
        }
        if (strcmp(chunk.type, "IEND") == 0) {
            png_free_chunk(&chunk);
            break;
        }
        png_free_chunk(&chunk);
    }

    uint8_t *compressed_buf = malloc(total_compressed_len);
    if (!compressed_buf) {
        if (palette) free(palette);
        fclose(in_fp);
        return -1;
    }

    rewind(in_fp);
    read_exact(in_fp, sig, 8);
    size_t current_offset = 0;
    
    while (png_read_chunk(in_fp, &chunk) == 0) {
        if (strcmp(chunk.type, "IDAT") == 0) {
            memcpy(compressed_buf + current_offset, chunk.data, chunk.length);
            current_offset += chunk.length;
        }
        if (strcmp(chunk.type, "IEND") == 0) {
            png_free_chunk(&chunk);
            break;
        }
        png_free_chunk(&chunk);
    }

    /* Decompress */
    uint8_t *raw_pixels = NULL;
    size_t raw_len = 0;
    if (util_inflate_data(compressed_buf, total_compressed_len, &raw_pixels, &raw_len) != 0) {
        free(compressed_buf);
        if (palette) free(palette);
        fclose(in_fp);
        return -1;
    }
    free(compressed_buf);

    size_t bpp = get_bpp(ihdr.color_type);
    size_t scanline_width = 1 + (ihdr.width * bpp);

    /* Extract message bit by bit */
    size_t char_idx = 0;
    uint8_t current_char = 0;
    int bit_idx = 0;
    int found_null = 0;

    for (size_t y = 0; y < ihdr.height && !found_null; y++) {
        for (size_t x = 0; x < ihdr.width && !found_null; x++) {
            size_t offset = (y * scanline_width) + 1 + (x * bpp);
            int bit = 0;

            if (ihdr.color_type == 3) {
                /* Palette mode: determine bit from index pair position */
                uint8_t current_idx = raw_pixels[offset];
                int pair_idx = -1;
                
                for (size_t k = 0; k < palette_count; k++) {
                    if (k == current_idx) continue;
                    if (palette[k].r == palette[current_idx].r &&
                        palette[k].g == palette[current_idx].g &&
                        palette[k].b == palette[current_idx].b) {
                        pair_idx = (int)k;
                        break;
                    }
                }

                if (pair_idx != -1) {
                    /* Higher index = 1, lower index = 0 */
                    bit = (current_idx > pair_idx) ? 1 : 0;
                } else {
                    continue;  /* Skip pixels without pairs */
                }
            } else {
                /* Non-palette: read LSB */
                bit = raw_pixels[offset] & 1;
            }

            if (bit) {
                current_char |= (1 << bit_idx);
            }

            bit_idx++;
            if (bit_idx == 8) {
                if (char_idx < max_len) {
                    out[char_idx] = (char)current_char;
                    if (current_char == '\0') {
                        /* Found null terminator - extraction complete */
                        found_null = 1;
                        break;
                    }
                    char_idx++;
                } else {
                    /* Buffer full but no null terminator yet */
                    break;
                }
                current_char = 0;
                bit_idx = 0;
            }
        }
    }

    free(raw_pixels);
    if (palette) free(palette);
    fclose(in_fp);

    /* If we scanned entire image without finding null terminator, return error */
    if (!found_null) {
        return -1;
    }

    return char_idx;
}