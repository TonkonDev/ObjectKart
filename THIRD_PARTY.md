# Third-party software

## SDL2 2.32.10

* Location: `third_party/SDL2` (Windows x86_64 development package)
* Use: window, input, timing, platform layer on PC
* License: zlib (see `third_party/SDL2/LICENSE.txt`)

## stb_image.h

* Location: `third_party/stb_image.h`
* Use: PNG decoding for character atlases and images
* License: public domain / MIT (dual, see header)

## stb_image_write.h

* Location: `third_party/stb_image_write.h`
* Use: `--screenshot` PNG output for automated visual checks
* License: public domain / MIT (dual, see header)

## stb_vorbis.c

* Location: `third_party/stb_vorbis.c` (v1.22)
* Use: Ogg Vorbis music decoding on PC and 3DS
* License: public domain (see header and licence notes at the end of the file)

## Standard library / toolchain

The project uses only the C++17 standard library otherwise. The reference build
uses MinGW-w64 GCC 8.1 and CMake 3.20+; neither is vendored.
