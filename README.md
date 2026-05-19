# PNG Utility

PNG Utility is a C command-line project for inspecting and manipulating PNG files. It can summarize PNG chunks, read key image metadata, extract palettes, hide or decode messages with least-significant-bit steganography, and overlay one PNG image onto another.

## Features

- Validate PNG signatures and read PNG chunks.
- Print chunk summaries and IHDR metadata.
- Extract palette data from indexed-color PNGs.
- Encode and decode hidden text in image data.
- Overlay a smaller PNG onto a larger PNG with optional offsets.
- Run automated tests with Criterion.

## Requirements

- GCC with GNU11 support
- Make
- zlib development headers and library
- Criterion test framework for `make all` test binary builds

## Build

```bash
make
```

This creates:

```text
bin/png
bin/png_tests
```

Build with debug flags and diagnostic output:

```bash
make debug
```

Clean generated files:

```bash
make clean
```

## Usage

All operations require an input PNG through `-f`.

```bash
bin/png -f tests/data/Large_batman_6.png -s
bin/png -f tests/data/Large_batman_6.png -i
bin/png -f tests/data/Large_batman_3.png -p
bin/png -f tests/data/Large_batman_6.png -e "secret message" -o encoded.png
bin/png -f encoded.png -d
bin/png -f tests/data/Large_batman_6.png -m tests/data/Small_batman_6.png -o overlay.png -w 10 -g 20
```

## Tests

After building, run:

```bash
bin/png_tests
```

The test suite uses PNG fixtures in `tests/data/` and covers chunk parsing, metadata extraction, CRC handling, steganography, overlays, and edge cases.

## Project Structure

```text
include/      Public headers
src/          Implementation files
tests/        Criterion tests and PNG fixtures
bin/          Generated executables, ignored by Git
build/        Generated object and dependency files, ignored by Git
Makefile      Build, debug, and clean targets
```

## Git Notes

Generated binaries, object files, dependency files, logs, local editor state, and ad-hoc output PNGs are intentionally ignored. Source files, headers, tests, fixtures, and the Makefile should remain tracked.