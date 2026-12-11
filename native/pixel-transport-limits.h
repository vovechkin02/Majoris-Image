#ifndef IMAGE_PIXEL_TRANSPORT_LIMITS_H
#define IMAGE_PIXEL_TRANSPORT_LIMITS_H

// Private MIF1/MIF2 limits shared by the worker and the fallback producer.
#define IMAGE_PREVIEW_EDGE_LIMIT 16384u
#define IMAGE_PREVIEW_PIXEL_LIMIT 16777216u
#define IMAGE_STAGED_EDGE_LIMIT 32768u
#define IMAGE_STAGED_PIXEL_LIMIT 67108863u
#define IMAGE_STAGED_BYTE_LIMIT 1073741824u
/* Maximum canonical payload per native import strip, excluding the MIF1 header. */
#define IMAGE_IMPORT_STRIP_BYTES (32u * 1024u * 1024u)

#endif
