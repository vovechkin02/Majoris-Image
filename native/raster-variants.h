#pragma once
#include <MagickWand/MagickWand.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

/** Configures one flattened Adobe composite, generating a layer only for merged alpha. */
bool image_raster_configure_adobe(MagickWand *wand, bool alpha, bool zip);
/** Configures an explicit DDS compression mode without generating mipmaps. */
bool image_raster_configure_dds(MagickWand *wand, const char *compression);
/** Verifies the geometry, FourCC and exact single-level BC payload of an encoded DDS. */
bool image_raster_verify_dds(const char *path, uint32_t width, uint32_t height,
                             const char *compression);
/** Encodes explicit four-bit BC2 alpha using a verified BC3 color block. */
bool image_raster_write_dds_bc2(MagickWand *wand, const char *path);
/** Encodes a single 32-bit DIB-backed ICO with a legacy transparency mask. */
bool image_raster_write_ico_dib(MagickWand *wand, const char *path);
/** Writes opaque RGB565 bitfield BMP; rejects continuous alpha rather than dropping it. */
bool image_raster_write_bmp_rgb565(MagickWand *wand, const char *path);
/** Writes opaque RGB555 bitfield BMP. */
bool image_raster_write_bmp_rgb555(MagickWand *wand, const char *path);
/** Writes top-down straight-alpha BGRA8 BMP with explicit V4 masks. */
bool image_raster_write_bmp_bgra(MagickWand *wand, const char *path);
/** Writes exact grayscale or grayscale-alpha PAM samples at 8 or 16 bits. */
bool image_raster_write_pam_gray(MagickWand *wand, const char *path, unsigned depth,
                                 bool alpha);
/** Writes exact 1-, 4- or 8-bit palette samples with optional binary icon transparency. */
bool image_raster_write_indexed(MagickWand *wand, const char *path, unsigned depth, bool icon);
/** Writes an opaque exact-palette BMP using RLE4 or RLE8 compression. */
bool image_raster_write_bmp_rle(MagickWand *wand, const char *path, unsigned depth);
