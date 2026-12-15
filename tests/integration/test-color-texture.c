#include "test-color-texture.h"

/** Verifies source state and downloads without applying display color conversion. */
GBytes *
test_color_texture_download(GdkTexture *texture, GdkMemoryFormat format,
    guint primaries, guint transfer, gsize *stride)
{
    GdkCicpParams *params = gdk_cicp_params_new();
    gdk_cicp_params_set_color_primaries(params, primaries);
    gdk_cicp_params_set_transfer_function(params, transfer);
    gdk_cicp_params_set_matrix_coefficients(params, 0);
    gdk_cicp_params_set_range(params, GDK_CICP_RANGE_FULL);
    GError *error = NULL;
    GdkColorState *expected = gdk_cicp_params_build_color_state(params, &error);
    g_assert_no_error(error);
    g_assert_nonnull(expected);
    g_assert_true(gdk_color_state_equal(expected, gdk_texture_get_color_state(texture)));
    g_assert_cmpint(gdk_texture_get_format(texture), ==, format);
    GdkTextureDownloader *downloader = gdk_texture_downloader_new(texture);
    gdk_texture_downloader_set_format(downloader, format);
    gdk_texture_downloader_set_color_state(downloader, expected);
    GBytes *bytes = gdk_texture_downloader_download_bytes(downloader, stride);
    gdk_texture_downloader_free(downloader);
    gdk_color_state_unref(expected);
    g_object_unref(params);
    return bytes;
}
