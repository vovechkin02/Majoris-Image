#ifndef TEST_COLOR_TEXTURE_H
#define TEST_COLOR_TEXTURE_H
#include <gdk/gdk.h>
/** Downloads a texture in its own color state and asserts the expected CICP identity. */
GBytes *test_color_texture_download(GdkTexture *texture, GdkMemoryFormat format,
    guint primaries, guint transfer, gsize *stride);
#endif
