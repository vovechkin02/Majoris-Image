#include "tiff-metadata.h"

#include <stdint.h>
#include <string.h>
#include <zlib.h>

#define MAX_TEXT_BYTES 65536u

static const uint32_t descriptive_tags[] = {
    TIFFTAG_DOCUMENTNAME, TIFFTAG_IMAGEDESCRIPTION, TIFFTAG_MAKE, TIFFTAG_MODEL,
    TIFFTAG_SOFTWARE, TIFFTAG_DATETIME, TIFFTAG_ARTIST, TIFFTAG_HOSTCOMPUTER,
    TIFFTAG_COPYRIGHT, TIFFTAG_PAGENAME
};

/** Checks bounded printable ASCII, allowing line breaks in descriptive fields. */
static bool valid_text(const char *text)
{
    if (!text) {
        return false;
    }
    for (unsigned index = 0; index < MAX_TEXT_BYTES; index++) {
        unsigned char value = (unsigned char)text[index];
        if (!value) {
            return true;
        }
        if ((value < 32 && value != '\n' && value != '\r' && value != '\t') || value > 126) {
            return false;
        }
    }
    return false;
}

/** Copies a bounded allowlist and removes any inherited values absent from the source. */
bool image_tiff_copy_descriptive(TIFF *source, TIFF *target, bool retain)
{
    for (unsigned i = 0; i < sizeof(descriptive_tags) / sizeof(descriptive_tags[0]); i++) {
        uint32_t tag = descriptive_tags[i];
        char *text = NULL;
        if (retain && TIFFGetField(source, tag, &text)) {
            if (!valid_text(text) || !TIFFSetField(target, tag, text)) {
                return false;
            }
        } else {
            TIFFUnsetField(target, tag);
        }
    }
    return true;
}

/** Checks retained values and verifies the absence of unwanted descriptive fields. */
bool image_tiff_verify_descriptive(TIFF *source, TIFF *target, bool retain)
{
    for (unsigned i = 0; i < sizeof(descriptive_tags) / sizeof(descriptive_tags[0]); i++) {
        char *expected = NULL, *actual = NULL;
        bool have_expected = retain && TIFFGetField(source, descriptive_tags[i], &expected);
        bool have_actual = TIFFGetField(target, descriptive_tags[i], &actual);
        if (have_expected != have_actual || (have_expected &&
            (!valid_text(expected) || !valid_text(actual) || strcmp(expected, actual)))) {
            return false;
        }
    }
    return true;
}

/** Detects opaque metadata which cannot safely be moved between independent directories. */
static bool has_opaque_metadata(TIFF *image, bool allow_gps_removal)
{
    uint64_t offset = 0;
    uint32_t size = 0;
    void *data = NULL;
    if (TIFFGetField(image, TIFFTAG_EXIFIFD, &offset) ||
        (!allow_gps_removal && TIFFGetField(image, TIFFTAG_GPSIFD, &offset)) ||
        TIFFGetField(image, TIFFTAG_XMLPACKET, &size, &data) ||
        TIFFGetField(image, TIFFTAG_RICHTIFFIPTC, &size, &data) ||
        TIFFGetField(image, TIFFTAG_PHOTOSHOP, &size, &data)) {
        return true;
    }
    int count = TIFFGetTagListCount(image);
    if (count < 0 || count > 1024) {
        return true;
    }
    for (int index = 0; index < count; index++) {
        uint32_t tag = TIFFGetTagListEntry(image, index);
        bool known = tag == TIFFTAG_ICCPROFILE ||
            (allow_gps_removal && tag == TIFFTAG_GPSIFD);
        for (unsigned i = 0; i < sizeof(descriptive_tags) / sizeof(descriptive_tags[0]); i++) {
            known = known || tag == descriptive_tags[i];
        }
        if (!known) {
            return true;
        }
    }
    return false;
}

/** Transfers the selected page's descriptive fields, preserving generated output structure. */
bool image_tiff_transfer_page_metadata(const char *source, unsigned page, const char *target,
                                       const char *policy)
{
    bool compatible = !strcmp(policy, "compatible");
    bool retain = compatible || !strcmp(policy, "preserve") || !strcmp(policy, "remove-gps");
    if ((!retain && strcmp(policy, "remove-identifying")) || page > 100000 ||
        !strcmp(source, target)) {
        return false;
    }
    TIFF *input = TIFFOpen(source, "r");
    TIFF *output = TIFFOpen(target, "r+");
    bool ok = input && output && TIFFSetDirectory(input, (tdir_t)page) &&
        TIFFLastDirectory(output) && !has_opaque_metadata(output, false) &&
        (!retain || compatible || !has_opaque_metadata(input, !strcmp(policy, "remove-gps"))) &&
        image_tiff_copy_descriptive(input, output, retain) && TIFFRewriteDirectory(output);
    if (output) {
        TIFFClose(output);
    }
    if (ok) {
        output = TIFFOpen(target, "r");
        ok = output && TIFFLastDirectory(output) && !has_opaque_metadata(output, false) &&
             image_tiff_verify_descriptive(input, output, retain);
        if (output) {
            TIFFClose(output);
        }
    }
    if (input) {
        TIFFClose(input);
    }
    return ok;
}

/** Fingerprints page-local fields and exact ICC bytes for assembly read-back. */
bool image_tiff_metadata_crc(TIFF *image, uint32_t *result)
{
    uLong crc = crc32(0, NULL, 0);
    for (unsigned i = 0; i < sizeof(descriptive_tags) / sizeof(descriptive_tags[0]); i++) {
        char *text = NULL;
        unsigned char present = TIFFGetField(image, descriptive_tags[i], &text) != 0;
        crc = crc32(crc, &present, 1);
        if (present) {
            if (!valid_text(text)) {
                return false;
            }
            crc = crc32(crc, (const unsigned char *)text, (uInt)strlen(text) + 1);
        }
    }
    uint32_t size = 0;
    void *profile = NULL;
    if (!TIFFGetField(image, TIFFTAG_ICCPROFILE, &size, &profile) ||
        !size || size > 4 * 1024 * 1024 || !profile) {
        return false;
    }
    *result = (uint32_t)crc32(crc, profile, size);
    return true;
}

/** Visits valid descriptive tags on one TIFF directory. */
bool image_tiff_visit_metadata(const char *source, unsigned page,
                                ImageTiffMetadataVisitor visitor, void *context)
{
    if (page > 100000 || !visitor) {
        return false;
    }
    TIFF *image = TIFFOpen(source, "r");
    if (!image) {
        return false;
    }
    bool ok = TIFFSetDirectory(image, (tdir_t)page) != 0;
    if (ok) {
        for (unsigned i = 0; i < sizeof(descriptive_tags) / sizeof(descriptive_tags[0]); i++) {
            char *text = NULL;
            if (TIFFGetField(image, descriptive_tags[i], &text) && valid_text(text)) {
                visitor(descriptive_tags[i], text, context);
            }
        }
    }
    TIFFClose(image);
    return ok;
}
