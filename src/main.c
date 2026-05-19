#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stdint.h>
#include "global.h"
#include "png_reader.h"
#include "png_chunks.h"
#include "png_steg.h"
#include "png_overlay.h"
#include "ops.h"


int main(int argc, char **argv)
{
    /* PASS ONE */
    /* If -h appears anywhere, print usage and exit */
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0) {
            PRINT_USAGE(argv[0]);
            return EXIT_SUCCESS;
        }
    }

    /* Find the first -f in case there are multiple */
    int f_index = -1;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-f") == 0) {
            f_index = i;
            break; /* Use the first -f only */
        }
    }

    /* -f doesn't exist */
    if (f_index == -1) {
        PRINT_ERROR_MISSING_F_FLAG();
        return EXIT_FAILURE;
    }

    /* Check if -f has filename after it */
    if (f_index == argc - 1) {
        PRINT_ERROR_F_REQUIRES_FILENAME();
        return EXIT_FAILURE;
    }

    /* If there is another flag right after, then there's a missing filename */
    if (argv[f_index + 1][0] == '-') {
        PRINT_ERROR_F_REQUIRES_FILENAME();
        return EXIT_FAILURE;
    }

    /* Store the filename */
    const char *input_png = argv[f_index + 1];

    /* Track which flags have been processed (ignore non-first instances) */
    int done_s = 0;  /* -s summary */
    int done_i = 0;  /* -i ihdr */
    int done_p = 0;  /* -p palette */
    int done_d = 0;  /* -d decode */
    int done_e = 0;  /* -e encode */
    int done_m = 0;  /* -m overlay */

    /* PASS TWO */
    int i = 1;
    while (i < argc) {

        /* Skip -f and -h */
        if (strcmp(argv[i], "-f") == 0 || strcmp(argv[i], "-h") == 0) {
            if (strcmp(argv[i], "-f") == 0) {
                i += 2;
            } else {
                i += 1;
            }
            continue;
        }

        /* -s: Print the chunk summary */
        if (strcmp(argv[i], "-s") == 0) {
            if (!done_s) {
                if (ops_do_summary(input_png) != 0) {
                    return EXIT_FAILURE;
                }
                done_s = 1;
            }
            i += 1;
            continue;
        }

        /* -i: Print IHDR */
        if (strcmp(argv[i], "-i") == 0) {
            if (!done_i) {
                if (ops_do_ihdr(input_png) != 0) {
                    return EXIT_FAILURE;
                }
                done_i = 1;
            }
            i += 1;
            continue;
        }

        /* -p: Print palette */
        if (strcmp(argv[i], "-p") == 0) {
            if (!done_p) {
                if (ops_do_palette(input_png) != 0) {
                    return EXIT_FAILURE;
                }
                done_p = 1;
            }
            i += 1;
            continue;
        }

        /* -d: Decode hidden message */
        if (strcmp(argv[i], "-d") == 0) {
            if (!done_d) {
                if (ops_do_decode(input_png) != 0) {
                    return EXIT_FAILURE;
                }
                done_d = 1;
            }
            i += 1;
            continue;
        }

        /* -e: Encode message */
        if (strcmp(argv[i], "-e") == 0) {
            if (!done_e) {
                /* Validate arguments */
                if (i + 3 >= argc) {
                    PRINT_ERROR_ENCODE_REQUIRES();
                    return EXIT_FAILURE;
                }
                if (strcmp(argv[i + 2], "-o") != 0) {
                    PRINT_ERROR_ENCODE_REQUIRES();
                    return EXIT_FAILURE;
                }

                const char *message  = argv[i + 1];
                const char *out_file = argv[i + 3];

                if (ops_do_encode(input_png, message, out_file) != 0) {
                    return EXIT_FAILURE;
                }
                done_e = 1;
            }
            i += 4;
            continue;
        }

        /* -m: Overlay */
        if (strcmp(argv[i], "-m") == 0) {
            if (!done_m) {
                /* Validate arguments */
                if (i + 3 >= argc) {
                    PRINT_ERROR_OVERLAY_REQUIRES();
                    return EXIT_FAILURE;
                }
                if (strcmp(argv[i + 2], "-o") != 0) {
                    PRINT_ERROR_OVERLAY_REQUIRES();
                    return EXIT_FAILURE;
                }

                const char *file2    = argv[i + 1];
                const char *out_file = argv[i + 3];

                /* Default offsets */
                uint32_t x_offset = 0;
                uint32_t y_offset = 0;

                /* Parse optional -w and -g flags after the first 4 args */
                int pos = i + 4;

                while (pos < argc) {
                    if (strcmp(argv[pos], "-w") == 0) {
                        if (pos + 1 >= argc) {
                            PRINT_ERROR_WIDTH_REQUIRES();
                            return EXIT_FAILURE;
                        }
                        x_offset = (uint32_t)strtol(argv[pos + 1], NULL, 10);
                        pos += 2;
                        continue;
                    }

                    if (strcmp(argv[pos], "-g") == 0) {
                        if (pos + 1 >= argc) {
                            PRINT_ERROR_HEIGHT_REQUIRES();
                            return EXIT_FAILURE;
                        }
                        y_offset = (uint32_t)strtol(argv[pos + 1], NULL, 10);
                        pos += 2;
                        continue;
                    }

                    break;
                }

                if (ops_do_overlay(input_png, file2, out_file, x_offset, y_offset) != 0) {
                    return EXIT_FAILURE;
                }
                done_m = 1;
                i = pos;
            } else {
                /* Skip -m and its arguments if already processed */
                i += 4;
                /* Also skip any -w and -g that follow */
                while (i < argc && (strcmp(argv[i], "-w") == 0 || strcmp(argv[i], "-g") == 0)) {
                    i += 2;
                }
            }
            continue;
        }

        PRINT_ERROR_UNKNOWN_OPTION(argv[i]);
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}