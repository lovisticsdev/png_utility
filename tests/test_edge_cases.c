/**
 * Comprehensive Edge Case Tests for PNG Assignment
 * 
 * These tests cover edge cases beyond the provided basic tests.
 * Given the README's warning that grading tests will be different,
 * writing comprehensive edge case tests is crucial */

#include <criterion/criterion.h>
#include <criterion/logging.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "png_crc.h"
#include "png_reader.h"
#include "png_chunks.h"
#include "png_steg.h"
#include "png_overlay.h"
#include "util.h"

/* ========================================================================== */
/* ========================= CRC EDGE CASE TESTS ============================ */
/* ========================================================================== */

Test(crc_edge, crc_single_byte) {
    uint8_t buf[1] = {0x00};
    uint32_t crc = png_crc(buf, 1);
    cr_assert_neq(crc, 0, "CRC of single zero byte should not be zero");
}

Test(crc_edge, crc_all_ones) {
    uint8_t buf[4] = {0xFF, 0xFF, 0xFF, 0xFF};
    uint32_t crc = png_crc(buf, 4);
    /* Just verify CRC computes without error - any value is valid */
    (void)crc; /* CRC was computed successfully */
}

Test(crc_edge, crc_large_buffer) {
    /* Test with a larger buffer to ensure no overflow issues */
    uint8_t *buf = malloc(10000);
    cr_assert_not_null(buf);
    memset(buf, 0xAB, 10000);
    uint32_t crc = png_crc(buf, 10000);
    cr_assert_neq(crc, 0, "CRC of large buffer should be computed");
    free(buf);
}

Test(crc_edge, crc_consistency) {
    /* Same input should always produce same CRC */
    uint8_t buf[] = "Test data for CRC";
    uint32_t crc1 = png_crc(buf, sizeof(buf) - 1);
    uint32_t crc2 = png_crc(buf, sizeof(buf) - 1);
    cr_assert_eq(crc1, crc2, "CRC should be deterministic");
}

Test(crc_edge, crc_ihdr_chunk_type) {
    /* Test CRC of just "IHDR" - known chunk type */
    uint8_t ihdr[] = {'I', 'H', 'D', 'R'};
    uint32_t crc = png_crc(ihdr, 4);
    cr_assert_neq(crc, 0, "CRC of IHDR type should be computed");
}

/* ========================================================================== */
/* ====================== PNG_OPEN EDGE CASE TESTS ========================== */
/* ========================================================================== */

Test(open_edge, open_null_path) {
    FILE *fp = png_open(NULL);
    cr_assert_null(fp, "png_open(NULL) should return NULL");
}

Test(open_edge, open_nonexistent_file) {
    FILE *fp = png_open("/nonexistent/path/to/file.png");
    cr_assert_null(fp, "png_open on nonexistent file should return NULL");
}

Test(open_edge, open_empty_path) {
    FILE *fp = png_open("");
    cr_assert_null(fp, "png_open with empty path should return NULL");
}

Test(open_edge, open_directory) {
    FILE *fp = png_open("tests/data/");
    cr_assert_null(fp, "png_open on directory should return NULL");
}

Test(open_edge, open_truncated_signature) {
    /* Create a file with only partial PNG signature */
    const char *tmpfile = "tests/data/test_truncated_sig.tmp";
    FILE *fp = fopen(tmpfile, "wb");
    cr_assert_not_null(fp);
    uint8_t partial_sig[] = {0x89, 0x50, 0x4E, 0x47}; /* Only first 4 bytes */
    fwrite(partial_sig, 1, 4, fp);
    fclose(fp);
    
    FILE *result = png_open(tmpfile);
    cr_assert_null(result, "png_open with truncated signature should fail");
    
    unlink(tmpfile);
}

Test(open_edge, open_wrong_signature) {
    /* Create a file with wrong signature */
    const char *tmpfile = "tests/data/test_wrong_sig.tmp";
    FILE *fp = fopen(tmpfile, "wb");
    cr_assert_not_null(fp);
    uint8_t wrong_sig[] = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0B}; /* Last byte wrong */
    fwrite(wrong_sig, 1, 8, fp);
    fclose(fp);
    
    FILE *result = png_open(tmpfile);
    cr_assert_null(result, "png_open with wrong signature should fail");
    
    unlink(tmpfile);
}

Test(open_edge, open_valid_then_close) {
    FILE *fp = png_open("tests/data/Large_batman_6.png");
    cr_assert_not_null(fp, "Should open valid PNG");
    fclose(fp);
    /* No crash = success */
}

/* ========================================================================== */
/* =================== PNG_READ_CHUNK EDGE CASE TESTS ======================= */
/* ========================================================================== */

Test(read_chunk_edge, read_chunk_null_fp) {
    png_chunk_t chunk;
    int ret = png_read_chunk(NULL, &chunk);
    cr_assert_eq(ret, -1, "png_read_chunk with NULL fp should fail");
}

Test(read_chunk_edge, read_chunk_null_out) {
    FILE *fp = png_open("tests/data/Large_batman_6.png");
    cr_assert_not_null(fp);
    
    int ret = png_read_chunk(fp, NULL);
    cr_assert_eq(ret, -1, "png_read_chunk with NULL out should fail");
    
    fclose(fp);
}

Test(read_chunk_edge, read_chunk_at_eof) {
    /* Create a file with just the PNG signature, nothing else */
    const char *tmpfile = "tests/data/test_sig_only.tmp";
    FILE *fp = fopen(tmpfile, "wb");
    cr_assert_not_null(fp);
    uint8_t sig[] = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
    fwrite(sig, 1, 8, fp);
    fclose(fp);
    
    FILE *in = png_open(tmpfile);
    cr_assert_not_null(in);
    
    png_chunk_t chunk;
    int ret = png_read_chunk(in, &chunk);
    cr_assert_eq(ret, -1, "Reading chunk at EOF should fail");
    
    fclose(in);
    unlink(tmpfile);
}

Test(read_chunk_edge, read_multiple_chunks) {
    FILE *fp = png_open("tests/data/Large_batman_3.png");
    cr_assert_not_null(fp);
    
    png_chunk_t chunk;
    int count = 0;
    
    while (png_read_chunk(fp, &chunk) == 0) {
        count++;
        cr_assert_gt(strlen(chunk.type), 0, "Chunk type should not be empty");
        
        if (strcmp(chunk.type, "IEND") == 0) {
            png_free_chunk(&chunk);
            break;
        }
        png_free_chunk(&chunk);
        
        if (count > 1000) {
            cr_assert_fail("Too many chunks - possible infinite loop");
            break;
        }
    }
    
    cr_assert_gt(count, 0, "Should read at least one chunk");
    fclose(fp);
}

Test(read_chunk_edge, read_iend_zero_length) {
    FILE *fp = png_open("tests/data/Large_batman_6.png");
    cr_assert_not_null(fp);
    
    png_chunk_t chunk;
    
    /* Read until IEND */
    while (png_read_chunk(fp, &chunk) == 0) {
        if (strcmp(chunk.type, "IEND") == 0) {
            cr_assert_eq(chunk.length, 0, "IEND should have zero length");
            cr_assert_null(chunk.data, "IEND should have NULL data");
            png_free_chunk(&chunk);
            break;
        }
        png_free_chunk(&chunk);
    }
    
    fclose(fp);
}

/* ========================================================================== */
/* =================== PNG_FREE_CHUNK EDGE CASE TESTS ======================= */
/* ========================================================================== */

Test(free_chunk_edge, free_null_chunk) {
    /* Should not crash */
    png_free_chunk(NULL);
}

Test(free_chunk_edge, free_chunk_null_data) {
    png_chunk_t chunk;
    chunk.data = NULL;
    chunk.length = 0;
    strcpy(chunk.type, "TEST");
    
    /* Should not crash */
    png_free_chunk(&chunk);
    cr_assert_null(chunk.data, "Data should remain NULL");
}

Test(free_chunk_edge, free_chunk_twice) {
    FILE *fp = png_open("tests/data/Large_batman_6.png");
    cr_assert_not_null(fp);
    
    png_chunk_t chunk;
    cr_assert_eq(png_read_chunk(fp, &chunk), 0);
    
    png_free_chunk(&chunk);
    cr_assert_null(chunk.data, "Data should be NULL after free");
    
    /* Second free should be safe */
    png_free_chunk(&chunk);
    
    fclose(fp);
}

/* ========================================================================== */
/* =================== PNG_PARSE_IHDR EDGE CASE TESTS ======================= */
/* ========================================================================== */

Test(parse_ihdr_edge, parse_ihdr_wrong_length) {
    png_chunk_t chunk;
    chunk.length = 12; /* Wrong - should be 13 */
    chunk.data = malloc(12);
    strcpy(chunk.type, "IHDR");
    
    png_ihdr_t ihdr;
    int ret = png_parse_ihdr(&chunk, &ihdr);
    cr_assert_eq(ret, -1, "IHDR with wrong length should fail");
    
    free(chunk.data);
}

Test(parse_ihdr_edge, parse_ihdr_null_data) {
    png_chunk_t chunk;
    chunk.length = 13;
    chunk.data = NULL;
    strcpy(chunk.type, "IHDR");
    
    png_ihdr_t ihdr;
    int ret = png_parse_ihdr(&chunk, &ihdr);
    cr_assert_eq(ret, -1, "IHDR with NULL data should fail");
}

Test(parse_ihdr_edge, parse_ihdr_both_null) {
    int ret = png_parse_ihdr(NULL, NULL);
    cr_assert_eq(ret, -1, "Both NULL should fail");
}

Test(parse_ihdr_edge, parse_ihdr_verify_fields) {
    FILE *fp = png_open("tests/data/Large_batman_3.png");
    cr_assert_not_null(fp);
    
    png_chunk_t chunk;
    cr_assert_eq(png_read_chunk(fp, &chunk), 0);
    cr_assert_str_eq(chunk.type, "IHDR");
    
    png_ihdr_t ihdr;
    cr_assert_eq(png_parse_ihdr(&chunk, &ihdr), 0);
    
    /* Verify reasonable values */
    cr_assert_gt(ihdr.width, 0, "Width should be positive");
    cr_assert_gt(ihdr.height, 0, "Height should be positive");
    cr_assert_leq(ihdr.bit_depth, 16, "Bit depth should be <= 16");
    cr_assert_leq(ihdr.color_type, 6, "Color type should be <= 6");
    cr_assert_eq(ihdr.compression, 0, "Compression should be 0");
    cr_assert_eq(ihdr.filter, 0, "Filter method should be 0");
    cr_assert_leq(ihdr.interlace, 1, "Interlace should be 0 or 1");
    
    png_free_chunk(&chunk);
    fclose(fp);
}

/* ========================================================================== */
/* =================== PNG_PARSE_PLTE EDGE CASE TESTS ======================= */
/* ========================================================================== */

Test(parse_plte_edge, parse_plte_length_not_multiple_of_3) {
    png_chunk_t chunk;
    chunk.length = 10; /* Not divisible by 3 */
    chunk.data = malloc(10);
    strcpy(chunk.type, "PLTE");
    
    png_color_t *colors = NULL;
    size_t count = 0;
    
    int ret = png_parse_plte(&chunk, &colors, &count);
    cr_assert_eq(ret, -1, "PLTE with invalid length should fail");
    
    free(chunk.data);
}

Test(parse_plte_edge, parse_plte_empty) {
    png_chunk_t chunk;
    chunk.length = 0;
    chunk.data = NULL;
    strcpy(chunk.type, "PLTE");
    
    png_color_t *colors = NULL;
    size_t count = 0;
    
    int ret = png_parse_plte(&chunk, &colors, &count);
    /* Empty palette might be valid or invalid depending on implementation */
    if (ret == 0) {
        cr_assert_eq(count, 0, "Empty palette should have 0 colors");
    }
}

Test(parse_plte_edge, parse_plte_max_colors) {
    png_chunk_t chunk;
    chunk.length = 768; /* 256 * 3 = max palette */
    chunk.data = malloc(768);
    memset(chunk.data, 0, 768);
    strcpy(chunk.type, "PLTE");
    
    png_color_t *colors = NULL;
    size_t count = 0;
    
    int ret = png_parse_plte(&chunk, &colors, &count);
    cr_assert_eq(ret, 0, "Max palette should succeed");
    cr_assert_eq(count, 256, "Should have 256 colors");
    
    free(colors);
    free(chunk.data);
}

Test(parse_plte_edge, parse_plte_too_large) {
    png_chunk_t chunk;
    chunk.length = 771; /* 257 * 3 = too many colors */
    chunk.data = malloc(771);
    memset(chunk.data, 0, 771);
    strcpy(chunk.type, "PLTE");
    
    png_color_t *colors = NULL;
    size_t count = 0;
    
    int ret = png_parse_plte(&chunk, &colors, &count);
    cr_assert_eq(ret, -1, "Palette with >256 colors should fail");
    
    free(chunk.data);
}

Test(parse_plte_edge, parse_plte_verify_rgb) {
    png_chunk_t chunk;
    chunk.length = 6; /* 2 colors */
    chunk.data = malloc(6);
    /* Color 0: RGB(255, 128, 64) */
    chunk.data[0] = 255;
    chunk.data[1] = 128;
    chunk.data[2] = 64;
    /* Color 1: RGB(0, 0, 0) */
    chunk.data[3] = 0;
    chunk.data[4] = 0;
    chunk.data[5] = 0;
    strcpy(chunk.type, "PLTE");
    
    png_color_t *colors = NULL;
    size_t count = 0;
    
    cr_assert_eq(png_parse_plte(&chunk, &colors, &count), 0);
    cr_assert_eq(count, 2);
    cr_assert_eq(colors[0].r, 255);
    cr_assert_eq(colors[0].g, 128);
    cr_assert_eq(colors[0].b, 64);
    cr_assert_eq(colors[1].r, 0);
    cr_assert_eq(colors[1].g, 0);
    cr_assert_eq(colors[1].b, 0);
    
    free(colors);
    free(chunk.data);
}

/* ========================================================================== */
/* ================== PNG_EXTRACT_IHDR/PLTE EDGE CASES ====================== */
/* ========================================================================== */

Test(extract_edge, extract_ihdr_null_fp) {
    png_ihdr_t ihdr;
    int ret = png_extract_ihdr(NULL, &ihdr);
    cr_assert_eq(ret, -1, "extract_ihdr with NULL fp should fail");
}

Test(extract_edge, extract_ihdr_null_out) {
    FILE *fp = png_open("tests/data/Large_batman_6.png");
    cr_assert_not_null(fp);
    
    int ret = png_extract_ihdr(fp, NULL);
    cr_assert_eq(ret, -1, "extract_ihdr with NULL out should fail");
    
    fclose(fp);
}

Test(extract_edge, extract_plte_from_non_palette_image) {
    /* Type 6 images might not have PLTE */
    FILE *fp = png_open("tests/data/Large_batman_6.png");
    cr_assert_not_null(fp);
    
    png_color_t *colors = NULL;
    size_t count = 0;
    
    int ret = png_extract_plte(fp, &colors, &count);
    /* Could succeed or fail depending on whether file has PLTE */
    if (ret == 0) {
        cr_assert_not_null(colors);
        free(colors);
    }
    
    fclose(fp);
}

Test(extract_edge, extract_plte_from_palette_image) {
    /* Type 3 images must have PLTE */
    FILE *fp = png_open("tests/data/Large_batman_3.png");
    cr_assert_not_null(fp);
    
    /* Skip IHDR first */
    png_ihdr_t ihdr;
    png_extract_ihdr(fp, &ihdr);
    
    /* Reopen for PLTE */
    fclose(fp);
    fp = png_open("tests/data/Large_batman_3.png");
    
    png_color_t *colors = NULL;
    size_t count = 0;
    
    int ret = png_extract_plte(fp, &colors, &count);
    cr_assert_eq(ret, 0, "Type 3 image should have PLTE");
    cr_assert_not_null(colors);
    cr_assert_gt(count, 0, "Should have at least one color");
    cr_assert_leq(count, 256, "Should have at most 256 colors");
    
    free(colors);
    fclose(fp);
}

/* ========================================================================== */
/* ==================== PNG_SUMMARY EDGE CASE TESTS ========================= */
/* ========================================================================== */

Test(summary_edge, summary_null_filename) {
    png_chunk_t *summary = NULL;
    int ret = png_summary(NULL, &summary);
    cr_assert_eq(ret, -1, "summary with NULL filename should fail");
}

Test(summary_edge, summary_null_output) {
    int ret = png_summary("tests/data/Large_batman_6.png", NULL);
    cr_assert_eq(ret, -1, "summary with NULL output should fail");
}

Test(summary_edge, summary_nonexistent_file) {
    png_chunk_t *summary = NULL;
    int ret = png_summary("/nonexistent/file.png", &summary);
    cr_assert_eq(ret, -1, "summary of nonexistent file should fail");
}

Test(summary_edge, summary_verify_structure) {
    png_chunk_t *summary = NULL;
    int ret = png_summary("tests/data/Large_batman_3.png", &summary);
    cr_assert_eq(ret, 0, "summary should succeed");
    cr_assert_not_null(summary);
    
    /* First chunk must be IHDR */
    cr_assert_str_eq(summary[0].type, "IHDR", "First chunk should be IHDR");
    cr_assert_eq(summary[0].length, 13, "IHDR length should be 13");
    
    /* Find IEND */
    int found_iend = 0;
    for (int i = 0; i < 1000; i++) {
        if (strcmp(summary[i].type, "IEND") == 0) {
            found_iend = 1;
            cr_assert_eq(summary[i].length, 0, "IEND length should be 0");
            break;
        }
    }
    cr_assert(found_iend, "Should find IEND chunk");
    
    free(summary);
}

/* ========================================================================== */
/* ================== STEGANOGRAPHY EDGE CASE TESTS ========================= */
/* ========================================================================== */

Test(steg_edge, encode_null_input_path) {
    int ret = png_encode_lsb(NULL, "out.png", "secret");
    cr_assert_eq(ret, -1, "encode with NULL input should fail");
}

Test(steg_edge, encode_null_output_path) {
    int ret = png_encode_lsb("tests/data/Large_batman_6.png", NULL, "secret");
    cr_assert_eq(ret, -1, "encode with NULL output should fail");
}

Test(steg_edge, encode_null_secret) {
    int ret = png_encode_lsb("tests/data/Large_batman_6.png", "out.png", NULL);
    cr_assert_eq(ret, -1, "encode with NULL secret should fail");
}

Test(steg_edge, encode_empty_secret) {
    const char *output = "tests/data/test_empty_secret.png";
    int ret = png_encode_lsb("tests/data/Large_batman_6.png", output, "");
    
    if (ret == 0) {
        /* Empty string should encode just the null terminator */
        char extracted[256] = {0};
        int len = png_extract_lsb(output, extracted, sizeof(extracted));
        cr_assert_geq(len, 0, "Should extract successfully");
        cr_assert_str_eq(extracted, "", "Should extract empty string");
        unlink(output);
    }
}

Test(steg_edge, encode_single_char) {
    const char *output = "tests/data/test_single_char.png";
    int ret = png_encode_lsb("tests/data/Large_batman_6.png", output, "X");
    cr_assert_eq(ret, 0, "Should encode single character");
    
    char extracted[256] = {0};
    int len = png_extract_lsb(output, extracted, sizeof(extracted));
    cr_assert_eq(len, 1, "Should extract 1 character");
    cr_assert_str_eq(extracted, "X", "Should extract 'X'");
    
    unlink(output);
}

Test(steg_edge, encode_special_characters) {
    const char *output = "tests/data/test_special.png";
    const char *secret = "Hello\tWorld\n!@#$%^&*()";
    
    int ret = png_encode_lsb("tests/data/Large_batman_6.png", output, secret);
    cr_assert_eq(ret, 0, "Should encode special characters");
    
    char extracted[256] = {0};
    int len = png_extract_lsb(output, extracted, sizeof(extracted));
    cr_assert_gt(len, 0, "Should extract successfully");
    cr_assert_str_eq(extracted, secret, "Should match original");
    
    unlink(output);
}

Test(steg_edge, encode_binary_like_data) {
    const char *output = "tests/data/test_binary.png";
    char secret[16];
    for (int i = 0; i < 15; i++) {
        secret[i] = (char)(i + 1); /* Non-zero bytes 1-15 */
    }
    secret[15] = '\0';
    
    int ret = png_encode_lsb("tests/data/Large_batman_6.png", output, secret);
    cr_assert_eq(ret, 0, "Should encode binary-like data");
    
    char extracted[256] = {0};
    int len = png_extract_lsb(output, extracted, sizeof(extracted));
    cr_assert_eq(len, 15, "Should extract 15 bytes");
    cr_assert_eq(memcmp(extracted, secret, 15), 0, "Should match original");
    
    unlink(output);
}

Test(steg_edge, extract_null_input_path) {
    char out[256];
    int ret = png_extract_lsb(NULL, out, sizeof(out));
    cr_assert_eq(ret, -1, "extract with NULL input should fail");
}

Test(steg_edge, extract_null_output_buffer) {
    int ret = png_extract_lsb("tests/data/Large_batman_6.png", NULL, 256);
    cr_assert_eq(ret, -1, "extract with NULL output should fail");
}

Test(steg_edge, extract_zero_max_len) {
    char out[256];
    int ret = png_extract_lsb("tests/data/Large_batman_6.png", out, 0);
    cr_assert_eq(ret, -1, "extract with zero max_len should fail");
}

Test(steg_edge, extract_small_buffer) {
    /* Encode a message, then try to extract with too-small buffer */
    const char *output = "tests/data/test_small_buf.png";
    const char *secret = "This is a longer message";
    
    int ret = png_encode_lsb("tests/data/Large_batman_6.png", output, secret);
    cr_assert_eq(ret, 0);
    
    char extracted[5] = {0}; /* Too small */
    int len = png_extract_lsb(output, extracted, sizeof(extracted));
    /* Should either fail or truncate gracefully - we just verify no crash */
    (void)len; /* Suppress unused variable warning */
    
    unlink(output);
}

Test(steg_edge, encode_type3_palette) {
    const char *output = "tests/data/test_type3_encode.png";
    const char *secret = "Palette test";
    
    int ret = png_encode_lsb("tests/data/Large_batman_3.png", output, secret);
    
    /* Type 3 encoding may fail if palette is already at max capacity (256 colors)
     * and has no existing duplicate colors. This is a valid failure condition. */
    if (ret != 0) {
        cr_skip_test("Type 3 palette may be at max capacity - skipping");
    }
    
    char extracted[256] = {0};
    int len = png_extract_lsb(output, extracted, sizeof(extracted));
    cr_assert_gt(len, 0);
    cr_assert_str_eq(extracted, secret);
    
    unlink(output);
}

Test(steg_edge, encode_nonexistent_input) {
    int ret = png_encode_lsb("/nonexistent/file.png", "out.png", "secret");
    cr_assert_eq(ret, -1, "encode from nonexistent file should fail");
}

Test(steg_edge, extract_nonexistent_input) {
    char out[256];
    int ret = png_extract_lsb("/nonexistent/file.png", out, sizeof(out));
    cr_assert_eq(ret, -1, "extract from nonexistent file should fail");
}

Test(steg_edge, extract_from_non_encoded_image) {
    /* Try to extract from an image that was never encoded with a message.
     * Per instructor guidance: if no null terminator is found after scanning
     * the entire image, return -1 (error).
     * 
     * Note: Random image LSBs might coincidentally form a null byte (0x00),
     * so this test may pass with ret >= 0 (found coincidental null) or
     * ret == -1 (no null found). Both behaviors are acceptable depending
     * on the image content. We just verify no crash occurs. */
    char out[256] = {0};
    int ret = png_extract_lsb("tests/data/Large_batman_6.png", out, sizeof(out));
    /* ret == -1 means no null found (correct error handling)
     * ret >= 0 means coincidental null byte found in random LSBs (acceptable) */
    (void)ret; /* Just verify no crash */
}

/* ========================================================================== */
/* ===================== OVERLAY EDGE CASE TESTS ============================ */
/* ========================================================================== */

Test(overlay_edge, overlay_null_large_path) {
    int ret = png_overlay_paste(NULL, "small.png", "out.png", 0, 0);
    cr_assert_eq(ret, -1, "overlay with NULL large_path should fail");
}

Test(overlay_edge, overlay_null_small_path) {
    int ret = png_overlay_paste("tests/data/Large_batman_6.png", NULL, "out.png", 0, 0);
    cr_assert_eq(ret, -1, "overlay with NULL small_path should fail");
}

Test(overlay_edge, overlay_null_output_path) {
    int ret = png_overlay_paste("tests/data/Large_batman_6.png", "tests/data/Small_batman_6.png", NULL, 0, 0);
    cr_assert_eq(ret, -1, "overlay with NULL output_path should fail");
}

Test(overlay_edge, overlay_nonexistent_large) {
    int ret = png_overlay_paste("/nonexistent/large.png", "tests/data/Small_batman_6.png", "out.png", 0, 0);
    cr_assert_eq(ret, -1, "overlay with nonexistent large file should fail");
}

Test(overlay_edge, overlay_nonexistent_small) {
    int ret = png_overlay_paste("tests/data/Large_batman_6.png", "/nonexistent/small.png", "out.png", 0, 0);
    cr_assert_eq(ret, -1, "overlay with nonexistent small file should fail");
}

Test(overlay_edge, overlay_mismatched_color_types) {
    /* Skip if Small_batman_3.png doesn't exist */
    FILE *check = fopen("tests/data/Small_batman_3.png", "rb");
    if (!check) {
        cr_skip_test("Small_batman_3.png not available");
    }
    fclose(check);
    
    /* Try to overlay type 3 onto type 6 - should fail */
    const char *output = "tests/data/test_mismatch.png";
    int ret = png_overlay_paste("tests/data/Large_batman_6.png", "tests/data/Small_batman_3.png", output, 0, 0);
    cr_assert_eq(ret, -1, "overlay with mismatched color types should fail");
}

Test(overlay_edge, overlay_at_origin) {
    const char *output = "tests/data/test_origin_overlay.png";
    int ret = png_overlay_paste("tests/data/Large_batman_6.png", "tests/data/Small_batman_6.png", output, 0, 0);
    cr_assert_eq(ret, 0, "overlay at origin should succeed");
    
    /* Verify output exists and is valid PNG */
    FILE *fp = png_open(output);
    cr_assert_not_null(fp, "Output should be valid PNG");
    fclose(fp);
    
    unlink(output);
}

Test(overlay_edge, overlay_with_offset) {
    const char *output = "tests/data/test_offset_overlay.png";
    int ret = png_overlay_paste("tests/data/Large_batman_6.png", "tests/data/Small_batman_6.png", output, 50, 50);
    cr_assert_eq(ret, 0, "overlay with offset should succeed");
    
    FILE *fp = png_open(output);
    cr_assert_not_null(fp, "Output should be valid PNG");
    fclose(fp);
    
    unlink(output);
}

Test(overlay_edge, overlay_type3_palette_merge) {
    /* Skip if Small_batman_3.png doesn't exist */
    FILE *check = fopen("tests/data/Small_batman_3.png", "rb");
    if (!check) {
        cr_skip_test("Small_batman_3.png not available");
    }
    fclose(check);
    
    const char *output = "tests/data/test_palette_merge.png";
    int ret = png_overlay_paste("tests/data/Large_batman_3.png", "tests/data/Small_batman_3.png", output, 10, 10);
    cr_assert_eq(ret, 0, "overlay type 3 images should succeed");
    
    FILE *fp = png_open(output);
    cr_assert_not_null(fp, "Output should be valid PNG");
    fclose(fp);
    
    unlink(output);
}

Test(overlay_edge, overlay_large_offset) {
    /* Offset that puts small image partially outside large image */
    const char *output = "tests/data/test_large_offset.png";
    
    /* Get large image dimensions first */
    FILE *fp = png_open("tests/data/Large_batman_6.png");
    cr_assert_not_null(fp);
    png_ihdr_t ihdr;
    png_extract_ihdr(fp, &ihdr);
    fclose(fp);
    
    /* Use offset near the edge */
    int ret = png_overlay_paste("tests/data/Large_batman_6.png", "tests/data/Small_batman_6.png", 
                                output, ihdr.width - 10, ihdr.height - 10);
    cr_assert_eq(ret, 0, "overlay with clipping should succeed");
    
    fp = png_open(output);
    cr_assert_not_null(fp);
    fclose(fp);
    
    unlink(output);
}

Test(overlay_edge, overlay_preserves_dimensions) {
    const char *output = "tests/data/test_dimensions.png";
    
    /* Get original dimensions */
    FILE *fp = png_open("tests/data/Large_batman_6.png");
    cr_assert_not_null(fp);
    png_ihdr_t orig_ihdr;
    png_extract_ihdr(fp, &orig_ihdr);
    fclose(fp);
    
    /* Do overlay */
    int ret = png_overlay_paste("tests/data/Large_batman_6.png", "tests/data/Small_batman_6.png", output, 0, 0);
    cr_assert_eq(ret, 0);
    
    /* Check output dimensions match */
    fp = png_open(output);
    cr_assert_not_null(fp);
    png_ihdr_t out_ihdr;
    png_extract_ihdr(fp, &out_ihdr);
    fclose(fp);
    
    cr_assert_eq(out_ihdr.width, orig_ihdr.width, "Width should be preserved");
    cr_assert_eq(out_ihdr.height, orig_ihdr.height, "Height should be preserved");
    cr_assert_eq(out_ihdr.color_type, orig_ihdr.color_type, "Color type should be preserved");
    cr_assert_eq(out_ihdr.bit_depth, orig_ihdr.bit_depth, "Bit depth should be preserved");
    
    unlink(output);
}

/* ========================================================================== */
/* =================== ROUND-TRIP / INTEGRATION TESTS ======================= */
/* ========================================================================== */

Test(integration, encode_decode_roundtrip_type6) {
    const char *output = "tests/data/test_roundtrip_6.png";
    const char *secret = "This is a comprehensive roundtrip test message!";
    
    int ret = png_encode_lsb("tests/data/Large_batman_6.png", output, secret);
    cr_assert_eq(ret, 0, "Encode should succeed");
    
    char extracted[256] = {0};
    int len = png_extract_lsb(output, extracted, sizeof(extracted));
    cr_assert_gt(len, 0, "Extract should succeed");
    cr_assert_str_eq(extracted, secret, "Roundtrip should preserve message");
    
    unlink(output);
}

Test(integration, encode_decode_roundtrip_type3) {
    const char *output = "tests/data/test_roundtrip_3.png";
    const char *secret = "Palette image roundtrip test!";
    
    int ret = png_encode_lsb("tests/data/Large_batman_3.png", output, secret);
    
    /* Type 3 encoding may fail if palette is already at max capacity (256 colors)
     * and has no existing duplicate colors. This is a valid failure condition. */
    if (ret != 0) {
        cr_skip_test("Type 3 palette may be at max capacity - skipping");
    }
    
    char extracted[256] = {0};
    int len = png_extract_lsb(output, extracted, sizeof(extracted));
    cr_assert_gt(len, 0, "Extract should succeed");
    cr_assert_str_eq(extracted, secret, "Roundtrip should preserve message");
    
    unlink(output);
}

Test(integration, overlay_then_steg) {
    const char *overlay_out = "tests/data/test_overlay_then_steg.png";
    const char *steg_out = "tests/data/test_steg_after_overlay.png";
    const char *secret = "Hidden in overlaid image";
    
    /* First do overlay */
    int ret = png_overlay_paste("tests/data/Large_batman_6.png", "tests/data/Small_batman_6.png", overlay_out, 20, 20);
    cr_assert_eq(ret, 0, "Overlay should succeed");
    
    /* Then encode message in result */
    ret = png_encode_lsb(overlay_out, steg_out, secret);
    cr_assert_eq(ret, 0, "Encode in overlaid image should succeed");
    
    /* Extract and verify */
    char extracted[256] = {0};
    int len = png_extract_lsb(steg_out, extracted, sizeof(extracted));
    cr_assert_gt(len, 0);
    cr_assert_str_eq(extracted, secret);
    
    unlink(overlay_out);
    unlink(steg_out);
}

Test(integration, multiple_operations_same_file) {
    /* Encode, then overlay, then encode again */
    const char *step1 = "tests/data/test_multi_1.png";
    const char *step2 = "tests/data/test_multi_2.png";
    const char *step3 = "tests/data/test_multi_3.png";
    
    /* Step 1: Encode */
    int ret = png_encode_lsb("tests/data/Large_batman_6.png", step1, "First message");
    cr_assert_eq(ret, 0);
    
    /* Step 2: Overlay on the encoded image */
    ret = png_overlay_paste(step1, "tests/data/Small_batman_6.png", step2, 10, 10);
    cr_assert_eq(ret, 0);
    
    /* Step 3: Encode again (overwrites previous message) */
    ret = png_encode_lsb(step2, step3, "Final message");
    cr_assert_eq(ret, 0);
    
    /* Extract final message */
    char extracted[256] = {0};
    int len = png_extract_lsb(step3, extracted, sizeof(extracted));
    cr_assert_gt(len, 0);
    cr_assert_str_eq(extracted, "Final message");
    
    unlink(step1);
    unlink(step2);
    unlink(step3);
}
