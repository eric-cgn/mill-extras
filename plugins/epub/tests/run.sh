#!/bin/sh
# Build and run the EPUB Plug-In's host tests (gcc with warnings as errors and
# sanitizers), in the same pinned Retro68 image that builds Mill, as Mill's
# tests/run.sh does. tests/make_fixture.py writes a small EPUB (zip) to
# tests/fixture.epub; the test reads its members out and parses them.
set -e
cd "$(dirname "$0")/../../.."
python3 tools/deps.py      # Mill 3.0.0's core code, in build/mill
python3 plugins/epub/tests/make_fixture.py plugins/epub/tests/fixture.epub
exec docker run --rm --platform linux/amd64 --network none -v "$PWD":/src -w /src \
  ghcr.io/autc04/retro68@sha256:dd923969100f408943f73c9618b3c7628686aae819583eecb0ddd1837da6943c sh -c '
  T=plugins/epub
  gcc -std=c99 -Wall -Wextra -Werror -Wno-pointer-sign -fsanitize=address,undefined -g -Ibuild/mill/src/core -o /tmp/te \
    $T/tests/test_epub.c $T/epub.c && /tmp/te $T/tests'
