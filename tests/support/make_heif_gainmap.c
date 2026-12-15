#include <stdint.h>
#include <stdio.h>
#include <ultrahdr_api.h>

/** Builds one synthetic HEIF HDR gain map; test-only, not an installed image encoder. */
int
main(void)
{
    const unsigned int width = 32;
    const unsigned int height = 32;
    uint16_t hdr_pixels[32 * 32 * 4];
    uint8_t sdr_pixels[32 * 32 * 4];
    for (unsigned int index = 0; index < width * height; index++) {
        for (unsigned int channel = 0; channel < 3; channel++) {
            hdr_pixels[index * 4 + channel] = 0x4000; // Linear 2.0.
            sdr_pixels[index * 4 + channel] = 188; // Linear sRGB approximately 0.5.
        }
        hdr_pixels[index * 4 + 3] = 0x3c00;
        sdr_pixels[index * 4 + 3] = 255;
    }
    uhdr_raw_image_t hdr = {0};
    hdr.fmt = UHDR_IMG_FMT_64bppRGBAHalfFloat;
    hdr.cg = UHDR_CG_BT_709;
    hdr.ct = UHDR_CT_LINEAR;
    hdr.range = UHDR_CR_FULL_RANGE;
    hdr.w = width;
    hdr.h = height;
    hdr.planes[0] = hdr_pixels;
    hdr.stride[0] = width;
    uhdr_raw_image_t sdr = {0};
    sdr.fmt = UHDR_IMG_FMT_32bppRGBA8888;
    sdr.cg = UHDR_CG_BT_709;
    sdr.ct = UHDR_CT_SRGB;
    sdr.range = UHDR_CR_FULL_RANGE;
    sdr.w = width;
    sdr.h = height;
    sdr.planes[0] = sdr_pixels;
    sdr.stride[0] = width;
    uhdr_codec_private_t *encoder = uhdr_create_encoder();
    if (!encoder) {
        return 1;
    }
    int status = 1;
    if (uhdr_enc_set_output_format(encoder, UHDR_CODEC_HEIF).error_code != UHDR_CODEC_OK ||
        uhdr_enc_set_raw_image(encoder, &hdr, UHDR_HDR_IMG).error_code != UHDR_CODEC_OK ||
        uhdr_enc_set_raw_image(encoder, &sdr, UHDR_SDR_IMG).error_code != UHDR_CODEC_OK ||
        uhdr_enc_set_target_display_peak_brightness(encoder, 812.0f).error_code != UHDR_CODEC_OK ||
        uhdr_encode(encoder).error_code != UHDR_CODEC_OK) {
        fprintf(stderr, "HEIF gain-map fixture generation failed; require HEIF-enabled libultrahdr\n");
        goto done;
    }
    const uhdr_compressed_image_t *encoded = uhdr_get_encoded_stream(encoder);
    if (encoded && encoded->data && encoded->data_sz &&
        fwrite(encoded->data, 1, encoded->data_sz, stdout) == encoded->data_sz) {
        status = 0;
    }
done:
    uhdr_release_encoder(encoder);
    return status;
}
