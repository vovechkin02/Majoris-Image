#include "glycin-discovery.h"

/* The private Vala implementation uses a counted array. The ABI 3 adapter
 * preserves the original NULL-terminated string vector contract. */
/** Returns a counted owned list from the Vala discovery implementation. */
gchar **image_glycin_discovery_list_impl(gint *length);

/** Compares two nullable MIME identities using the Vala compatibility policy. */
gboolean image_glycin_discovery_matches_impl(const gchar *first, const gchar *second);

/** Returns supported MIME types discovered from installed Glycin configurations. */
char **image_discover_glycin_loaders(void)
{
    gint length = 0;
    gchar **mimes = image_glycin_discovery_list_impl(&length);
    mimes = g_renew(gchar *, mimes, (gsize)length + 1);
    mimes[length] = NULL;
    return mimes;
}

/** Compares MIME types using the compatibility rules used for Glycin selection. */
gboolean image_mime_matches(const char *first, const char *second)
{
    return image_glycin_discovery_matches_impl(first, second);
}
