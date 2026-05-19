#include "png_reader.h"
#include "png_crc.h"
#include "util.h"
#include "global.h"
#include <stdlib.h>
#include <string.h>

static const uint8_t PNG_SIGNATURE[8] = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};

/**
 * Opens a PNG file and validates its signature.
 * Returns file pointer positioned after signature, or NULL on error.
 */
FILE *png_open(const char *path)
{
    if (path == NULL) return NULL;

    FILE *fp = fopen(path, "rb");
    if (fp == NULL) return NULL;

    /* Read and validate 8-byte PNG signature */
    uint8_t sig[8];
    if (read_exact(fp, sig, 8) != 0) {
        fclose(fp);
        return NULL;
    }

    if (memcmp(sig, PNG_SIGNATURE, 8) != 0) {
        fclose(fp);
        return NULL;
    }

    return fp;
}

/**
 * Reads the next PNG chunk from the file.
 * - out->crc is stored as 1 (valid) or 0 (invalid) as a boolean status
 * - Returns 0 on success (even if CRC is invalid) to allow printing all chunks
 * - Returns -1 only on EOF or read errors
 */
int png_read_chunk(FILE *fp, png_chunk_t *out)
{
    if (fp == NULL || out == NULL) return -1;

    uint8_t buf[4];

    /* Read Length (4 bytes, big-endian) */
    if (read_exact(fp, buf, 4) != 0) return -1;
    out->length = read_u32_be(buf);

    /* Read Type (4 bytes ASCII) */
    if (read_exact(fp, (uint8_t*)out->type, 4) != 0) return -1;
    out->type[4] = '\0';

    /* Read Data (length bytes) */
    out->data = NULL;
    if (out->length > 0) {
        out->data = malloc(out->length);
        if (out->data == NULL) return -1;

        if (read_exact(fp, out->data, out->length) != 0) {
            free(out->data);
            out->data = NULL;
            return -1;
        }
    }

    /* Read CRC (4 bytes, big-endian) */
    if (read_exact(fp, buf, 4) != 0) {
        if (out->data) free(out->data);
        out->data = NULL;
        return -1;
    }
    uint32_t file_crc = read_u32_be(buf);

    /* Validate CRC: computed over Type + Data */
    uint32_t computed_crc;
    if (out->length > 0) {
        uint8_t *crc_buf = malloc(4 + out->length);
        if (!crc_buf) {
            if (out->data) free(out->data);
            out->data = NULL;
            return -1;
        }
        memcpy(crc_buf, out->type, 4);
        memcpy(crc_buf + 4, out->data, out->length);
        computed_crc = png_crc(crc_buf, 4 + out->length);
        free(crc_buf);
    } else {
        computed_crc = png_crc((uint8_t*)out->type, 4);
    }

    /* Store CRC as boolean: 1 = valid, 0 = invalid
     * - returning 0 or 1 for chunk.crc (as a status)
     * - return a 0 with the crc set to invalid" to continue reading */
    out->crc = (computed_crc == file_crc) ? 1 : 0;

    return 0;  /* Success - chunk was read (CRC validity stored in out->crc) */
}

/**
 * Frees memory allocated inside a chunk structure.
 * Safely handles NULL pointers.
 */
void png_free_chunk(png_chunk_t *chunk)
{
    if (chunk) {
        if (chunk->data) {
            free(chunk->data);
            chunk->data = NULL;
        }
    }
}

/**
 * Extracts and parses the IHDR chunk from a PNG file.
 * File pointer must be positioned after PNG signature.
 */
int png_extract_ihdr(FILE *fp, png_ihdr_t *out)
{
    if (!fp || !out) return -1;

    png_chunk_t chunk;
    if (png_read_chunk(fp, &chunk) != 0) {
        return -1;
    }

    /* First chunk must be IHDR */
    if (strcmp(chunk.type, "IHDR") != 0) {
        png_free_chunk(&chunk);
        return -1;
    }

    /* Check CRC validity for IHDR (critical chunk) */
    if (chunk.crc == 0) {
        png_free_chunk(&chunk);
        return -1;
    }

    int ret = png_parse_ihdr(&chunk, out);
    png_free_chunk(&chunk);
    
    return ret;
}

/**
 * Extracts and parses the first PLTE chunk from a PNG file.
 * Searches chunks until PLTE is found or IDAT/IEND is encountered.
 */
int png_extract_plte(FILE *fp, png_color_t **out_colors, size_t *out_count)
{
    if (!fp || !out_colors || !out_count) return -1;

    png_chunk_t chunk;

    while (png_read_chunk(fp, &chunk) == 0) {
        if (strcmp(chunk.type, "PLTE") == 0) {
            /* Check CRC validity */
            if (chunk.crc == 0) {
                png_free_chunk(&chunk);
                return -1;
            }
            int ret = png_parse_plte(&chunk, out_colors, out_count);
            png_free_chunk(&chunk);
            return ret;
        }
        
        /* PLTE must come before IDAT/IEND per PNG spec */
        if (strcmp(chunk.type, "IDAT") == 0 || strcmp(chunk.type, "IEND") == 0) {
            png_free_chunk(&chunk);
            return -1;
        }

        png_free_chunk(&chunk);
    }

    return -1;
}

/**
 * Reads all chunks from a PNG file and returns a summary array.
 * Stores only chunk type, length, and CRC validity (not actual data).
 * 
 * - "Print the chunks that it does have" even if no IEND
 * - "Keep printing" even with invalid CRC
 */
int png_summary(const char *filename, png_chunk_t **out_summary)
{
    if (!filename || !out_summary) return -1;

    FILE *fp = png_open(filename);
    if (!fp) return -1;

    /* Dynamic array for chunk summaries */
    size_t capacity = 10;
    size_t count = 0;
    png_chunk_t *list = malloc(capacity * sizeof(png_chunk_t));
    
    if (!list) {
        fclose(fp);
        return -1;
    }

    png_chunk_t chunk;

    /* Read chunks until EOF or IEND */
    while (png_read_chunk(fp, &chunk) == 0) {
        /* Expand array if needed */
        if (count >= capacity) {
            capacity *= 2;
            png_chunk_t *tmp = realloc(list, capacity * sizeof(png_chunk_t));
            if (!tmp) {
                png_free_chunk(&chunk);
                break;
            }
            list = tmp;
        }

        /* Store metadata only (not data) */
        list[count].length = chunk.length;
        strcpy(list[count].type, chunk.type);
        list[count].crc = chunk.crc;  /* Stores 0 or 1 (boolean) */
        list[count].data = NULL;
        
        /* Free the actual chunk data */
        if (chunk.data) free(chunk.data);

        count++;

        if (strcmp(chunk.type, "IEND") == 0) {
            break;
        }
    }

    fclose(fp);

    /* Return success if we read at least one chunk */
    if (count == 0) {
        free(list);
        return -1;
    }

    *out_summary = list;
    return 0;
}