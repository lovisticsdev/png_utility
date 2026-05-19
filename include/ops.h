#ifndef OPS_H
#define OPS_H

#include <stdint.h>

/* Each returns 0 on success, -1 if there's error  */
int ops_do_summary(const char *input_png);
int ops_do_ihdr(const char *input_png);
int ops_do_palette(const char *input_png);

int ops_do_decode(const char *input_png);
int ops_do_encode(const char *input_png, const char *message, const char *out_file);

int ops_do_overlay(const char *input_png, const char *file2, const char *out_file,
                   uint32_t x_offset, uint32_t y_offset);

#endif
