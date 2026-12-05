#define _FILE_OFFSET_BITS 64
#define _POSIX_C_SOURCE 200809L
#include "motion-photo.h"
#include "live-photo.h"

#include <libheif/heif.h>
#include <openssl/evp.h>

#include <libxml/parser.h>
#include <libxml/tree.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_MEDIA_BYTES INT64_C(1073741824)
#define MAX_BOXES 65536
#define MAX_ITEMS 64
#define MAX_XMP_BYTES (4u * 1024 * 1024)
#define NOTE_NS "http://ns.adobe.com/xmp/note/"
#define MAX_JPEG_MARKERS 65536
#define CAMERA_NS "http://ns.google.com/photos/1.0/camera/"
#define CONTAINER_NS "http://ns.google.com/photos/1.0/container/"
#define ITEM_NS "http://ns.google.com/photos/1.0/container/item/"
#define RDF_NS "http://www.w3.org/1999/02/22-rdf-syntax-ns#"

/** A validated top-level ISO BMFF box; no media-track parsing is performed. */
typedef struct {
    int64_t size;
    int header;
    unsigned char type[4];
} Box;

/** Parsed JPEG metadata, independent of the vendor's chosen namespace prefixes. */
typedef struct {
    int modern;
    int legacy;
    int directory;
    int64_t legacy_length;
    int64_t video_length;
    int64_t preceding_length;
    int64_t padding;
    int64_t timestamp_us;
    int64_t legacy_timestamp_us;
    int primary_mime;
    unsigned seen;
    int64_t version;
    char extended_guid[33];
} MotionTags;

/** Owns a single bounded Extended XMP packet and its byte coverage. */
typedef struct {
    unsigned char *data, *coverage;
    uint32_t size, received;
    size_t standard_bytes;
    char guid[33];
} ExtendedXmp;

/** Reads a big-endian 32-bit field without alignment assumptions. */
static uint32_t be32(const unsigned char *data)
{
    return ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
           ((uint32_t)data[2] << 8) | data[3];
}

/** Reads a little-endian 32-bit SEF field. */
static uint32_t le32(const unsigned char *data)
{
    return ((uint32_t)data[3] << 24) | ((uint32_t)data[2] << 16) |
           ((uint32_t)data[1] << 8) | data[0];
}

/** Reads exactly the requested bytes from a checked absolute file position. */
static int read_at(FILE *file, int64_t offset, void *data, size_t length)
{
    return offset >= 0 && fseeko(file, (off_t)offset, SEEK_SET) == 0 &&
           fread(data, 1, length, file) == length;
}

/** Obtains the length of an opened regular file, not a pathname estimate. */
static int64_t file_length(FILE *file)
{
    struct stat info;
    if (fstat(fileno(file), &info) != 0 || !S_ISREG(info.st_mode) || info.st_size <= 0) {
        return -1;
    }
    return info.st_size;
}

/** Parses a box header within the enclosing byte range, including extended sizes. */
static int read_box(FILE *file, int64_t start, int64_t end, Box *box)
{
    unsigned char data[16];
    if (end - start < 8 || !read_at(file, start, data, 8)) {
        return 0;
    }
    uint64_t size = be32(data);
    box->header = 8;
    memcpy(box->type, data + 4, 4);
    if (size == 1) {
        if (end - start < 16 || !read_at(file, start + 8, data + 8, 8)) {
            return 0;
        }
        size = ((uint64_t)be32(data + 8) << 32) | be32(data + 12);
        box->header = 16;
    } else if (size == 0) {
        // An implicit end is ambiguous in an embedded range; reject it.
        return 0;
    }
    if (size < (uint64_t)box->header || size > (uint64_t)(end - start)) {
        return 0;
    }
    box->size = (int64_t)size;
    return 1;
}

/** Checks a finite ISO BMFF range with explicit file, movie and media-data boxes. */
static int valid_video(FILE *file, int64_t start, int64_t length, int64_t total)
{
    if (length < 24 || length > MAX_MEDIA_BYTES || start < 0 || start > total ||
        length > total - start) {
        return 0;
    }
    int64_t end = start + length;
    int movie = 0, media = 0, count = 0;
    while (start < end && count < MAX_BOXES) {
        Box box;
        if (!read_box(file, start, end, &box)) {
            return 0;
        }
        if (count == 0 && (memcmp(box.type, "ftyp", 4) || box.size < box.header + 8)) {
            return 0;
        }
        movie |= !memcmp(box.type, "moov", 4) && box.size > box.header;
        media |= !memcmp(box.type, "mdat", 4) && box.size > box.header;
        start += box.size;
        count++;
    }
    return start == end && movie && media;
}

/** Matches a namespaced element by URI rather than the file's arbitrary prefix. */
static int named(xmlNode *node, const char *name, const char *uri)
{
    return node && node->type == XML_ELEMENT_NODE && node->ns &&
           xmlStrEqual(node->name, BAD_CAST name) &&
           xmlStrEqual(node->ns->href, BAD_CAST uri);
}

/** Parses a bounded decimal integer, accepting -1 only for an unknown timestamp. */
static int number(const xmlChar *text, int allow_unknown, int64_t *value)
{
    if (!text || !*text) {
        return 0;
    }
    if (allow_unknown && xmlStrEqual(text, BAD_CAST "-1")) {
        *value = -1;
        return 1;
    }
    int64_t result = 0;
    for (const xmlChar *digit = text; *digit; digit++) {
        if (*digit < '0' || *digit > '9' || result > (INT64_MAX - (*digit - '0')) / 10) {
            return 0;
        }
        result = result * 10 + (*digit - '0');
    }
    *value = result;
    return 1;
}

/** Reads a simple RDF scalar in attribute or child-element form, rejecting ambiguity. */
static int scalar(xmlNode *node, const char *name, const char *uri, xmlChar **value)
{
    *value = xmlGetNsProp(node, BAD_CAST name, BAD_CAST uri);
    for (xmlNode *child = node->children; child; child = child->next) {
        if (!named(child, name, uri)) {
            continue;
        }
        if (*value) {
            xmlFree(*value);
            *value = NULL;
            return 0;
        }
        for (xmlNode *part = child->children; part; part = part->next) {
            if (part->type != XML_TEXT_NODE && part->type != XML_CDATA_SECTION_NODE) {
                return 0;
            }
        }
        *value = xmlNodeGetContent(child);
        if (!*value) {
            return 0;
        }
    }
    return 1;
}

/** Reads a numeric property with the declared default for an absent value. */
static int numeric_property(xmlNode *node, const char *name, const char *uri,
                             int64_t fallback, int unknown, int64_t *value)
{
    xmlChar *text = NULL;
    *value = fallback;
    int ok = scalar(node, name, uri, &text) && (!text || number(text, unknown, value));
    xmlFree(text);
    return ok;
}

/** Tests an exact namespaced string property. */
static int property_is(xmlNode *node, const char *name, const char *uri, const char *value)
{
    xmlChar *text = NULL;
    int equal = scalar(node, name, uri, &text) && text && xmlStrEqual(text, BAD_CAST value);
    xmlFree(text);
    return equal;
}

/** Returns the supported primary MIME classification. */
static int primary_mime(xmlNode *item)
{
    if (property_is(item, "Mime", ITEM_NS, "image/jpeg")) {
        return 1;
    }
    if (property_is(item, "Mime", ITEM_NS, "image/heic")) {
        return 2;
    }
    return property_is(item, "Mime", ITEM_NS, "image/avif") ? 3 : 0;
}

/** Reads the ordered directory; the final resource must be the motion video. */
static int read_directory(xmlNode *directory, MotionTags *tags)
{
    xmlNode *sequence = NULL;
    for (xmlNode *node = directory->children; node; node = node->next) {
        if (node->type == XML_ELEMENT_NODE) {
            if (sequence || !named(node, "Seq", RDF_NS)) {
                return 0;
            }
            sequence = node;
        }
    }
    if (!sequence) {
        return 0;
    }
    int count = 0, found = 0;
    for (xmlNode *entry = sequence->children; entry; entry = entry->next) {
        if (entry->type != XML_ELEMENT_NODE) {
            continue;
        }
        if (!named(entry, "li", RDF_NS) || found || ++count > MAX_ITEMS) {
            return 0;
        }
        xmlNode *item = entry;
        for (xmlNode *node = entry->children; node; node = node->next) {
            if (node->type == XML_ELEMENT_NODE) {
                if (named(node, "Item", CONTAINER_NS)) {
                    if (item != entry) {
                        return 0;
                    }
                    item = node;
                } else if (!node->ns || !xmlStrEqual(node->ns->href, BAD_CAST ITEM_NS)) {
                    return 0;
                }
            }
        }
        if (item != entry) {
            for (xmlAttr *attr = entry->properties; attr; attr = attr->next) {
                if (attr->ns && xmlStrEqual(attr->ns->href, BAD_CAST ITEM_NS)) {
                    return 0;
                }
            }
            for (xmlNode *child = entry->children; child; child = child->next) {
                if (child->type == XML_ELEMENT_NODE && child != item) {
                    return 0;
                }
            }
        }
        xmlChar *semantic = NULL;
        int semantic_ok = scalar(item, "Semantic", ITEM_NS, &semantic) && semantic && *semantic;
        xmlFree(semantic);
        int64_t length, padding;
        if (!semantic_ok || !numeric_property(item, "Length", ITEM_NS, count == 1 ? 0 : -1, 0, &length) ||
            !numeric_property(item, "Padding", ITEM_NS, 0, 0, &padding) ||
            length < 0 || length > MAX_MEDIA_BYTES || padding > MAX_MEDIA_BYTES) {
            return 0;
        }
        if (count == 1) {
            tags->primary_mime = primary_mime(item);
            if (length || !property_is(item, "Semantic", ITEM_NS, "Primary") ||
                !tags->primary_mime) {
                return 0;
            }
            tags->padding = padding;
        } else if (padding || property_is(item, "Semantic", ITEM_NS, "Primary")) {
            return 0;
        } else if (property_is(item, "Semantic", ITEM_NS, "MotionPhoto")) {
            if (!length || (!property_is(item, "Mime", ITEM_NS, "video/mp4") &&
                            !property_is(item, "Mime", ITEM_NS, "video/quicktime"))) {
                return 0;
            }
            tags->video_length = length;
            found = 1;
        } else {
            // Secondary image resources, such as an Ultra HDR gain map, precede video.
            if (!primary_mime(item) || tags->preceding_length > MAX_MEDIA_BYTES - length) {
                return 0;
            }
            tags->preceding_length += length;
        }
    }
    return found;
}

/** Merges one scalar across XMP packets, rejecting conflicting repeated properties. */
static int merge_number(xmlNode *node, const char *name, unsigned bit, int unknown,
                        int64_t *value, MotionTags *tags)
{
    xmlChar *text = NULL;
    int64_t parsed = 0;
    int ok = scalar(node, name, CAMERA_NS, &text);
    if (ok && text) {
        ok = number(text, unknown, &parsed) && (!(tags->seen & bit) || *value == parsed);
        if (ok) {
            tags->seen |= bit;
            *value = parsed;
        }
    }
    xmlFree(text);
    return ok;
}

/** Validates and normalizes an Adobe hexadecimal Extended XMP link. */
static int normalize_guid(const unsigned char *text, char guid[33])
{
    for (unsigned index = 0; index < 32; index++) {
        unsigned char c = text[index];
        if (c >= 'a' && c <= 'f') {
            c -= 'a' - 'A';
        }
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'))) {
            return 0;
        }
        guid[index] = (char)c;
    }
    guid[32] = '\0';
    return 1;
}

/** Inspects one RDF description, allowing metadata to span standard and extended packets. */
static int read_description(xmlNode *node, MotionTags *tags)
{
    int64_t modern = tags->modern, legacy = tags->legacy;
    if (!merge_number(node, "MotionPhoto", 1, 0, &modern, tags) ||
        !merge_number(node, "MicroVideo", 2, 0, &legacy, tags) ||
        !merge_number(node, "MotionPhotoVersion", 32, 0, &tags->version, tags) ||
        modern > 1 || legacy > 1 ||
        !merge_number(node, "MicroVideoOffset", 4, 0, &tags->legacy_length, tags) ||
        !merge_number(node, "MotionPhotoPresentationTimestampUs", 8, 1,
                      &tags->timestamp_us, tags) ||
        !merge_number(node, "MicroVideoPresentationTimestampUs", 16, 1,
                      &tags->legacy_timestamp_us, tags)) {
        return 0;
    }
    tags->modern = (int)modern;
    tags->legacy = (int)legacy;
    xmlChar *link = NULL;
    int ok = scalar(node, "HasExtendedXMP", NOTE_NS, &link);
    if (ok && link) {
        char guid[33];
        ok = xmlStrlen(link) == 32 && normalize_guid(link, guid) &&
            (!tags->extended_guid[0] || !strcmp(tags->extended_guid, guid));
        if (ok) {
            memcpy(tags->extended_guid, guid, sizeof(guid));
        }
    }
    xmlFree(link);
    if (!ok) {
        return 0;
    }
    for (xmlNode *child = node->children; child; child = child->next) {
        if (named(child, "Directory", CONTAINER_NS)) {
            if (tags->directory) {
                return 0;
            }
            MotionTags directory = {0};
            tags->directory = read_directory(child, &directory) ? 1 : -1;
            tags->video_length = directory.video_length;
            tags->padding = directory.padding;
            tags->preceding_length = directory.preceding_length;
            tags->primary_mime = directory.primary_mime;
        }
    }
    return 1;
}

/** Walks the bounded XML tree and processes RDF descriptions. */
static int walk_xmp(xmlNode *node, MotionTags *tags, int depth)
{
    if (depth > 32) {
        return 0;
    }
    for (; node; node = node->next) {
        if (named(node, "Description", RDF_NS) && !read_description(node, tags)) {
            return 0;
        }
        if (node->children && !walk_xmp(node->children, tags, depth + 1)) {
            return 0;
        }
    }
    return 1;
}

/** Parses a bounded XML packet without external resource or DTD resolution. */
static int read_xmp(const unsigned char *data, size_t length, MotionTags *tags)
{
    if (!length || length > MAX_XMP_BYTES) {
        return 0;
    }
    xmlDoc *document = xmlReadMemory((const char *)data, (int)length, NULL, NULL,
                                    XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING);
    if (!document) {
        return 0;
    }
    int ok = !document->intSubset && !document->extSubset &&
             walk_xmp(xmlDocGetRootElement(document), tags, 0);
    xmlFreeDoc(document);
    return ok;
}

/** Assembles out-of-order Extended XMP chunks, rejecting overlaps and inconsistent lengths. */
static int extend_xmp(ExtendedXmp *extension, const unsigned char *data, size_t length)
{
    char guid[33];
    if (length <= 40 || !normalize_guid(data, guid)) {
        return 0;
    }
    uint32_t total = be32(data + 32), offset = be32(data + 36);
    size_t count = length - 40;
    if (!total || total > MAX_XMP_BYTES || offset > total || count > total - offset) {
        return 0;
    }
    if (!extension->data) {
        extension->data = malloc(total);
        extension->coverage = calloc(total, 1);
        if (!extension->data || !extension->coverage) {
            return 0;
        }
        extension->size = total;
        memcpy(extension->guid, guid, sizeof(guid));
    }
    if (extension->size != total || strcmp(extension->guid, guid)) {
        return 0;
    }
    for (size_t index = offset; index < offset + count; index++) {
        if (extension->coverage[index]) {
            return 0;
        }
        extension->coverage[index] = 1;
    }
    memcpy(extension->data + offset, data + 40, count);
    extension->received += (uint32_t)count;
    return 1;
}

/** Validates complete linked Extended XMP using Adobe's MD5 serialization identifier. */
static int finish_xmp(MotionTags *tags, ExtendedXmp *extension)
{
    if (!tags->extended_guid[0]) {
        return 1; // Unlinked data does not authorize metadata discovery.
    }
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int length = 0;
    if (!extension->data || extension->received != extension->size ||
        strcmp(tags->extended_guid, extension->guid) ||
        !EVP_Digest(extension->data, extension->size, digest, &length, EVP_md5(), NULL) ||
        length != 16) {
        return 0;
    }
    char guid[33];
    for (unsigned index = 0; index < 16; index++) {
        snprintf(guid + index * 2, 3, "%02X", digest[index]);
    }
    return !strcmp(guid, tags->extended_guid) &&
        read_xmp(extension->data, extension->size, tags);
}

/** Routes only recognized JPEG APP1 metadata packets. */
static int read_app1(const unsigned char *data, size_t length, MotionTags *tags,
                     ExtendedXmp *extension, char *identifier)
{
    static const char standard[] = "http://ns.adobe.com/xap/1.0/";
    static const char extended[] = "http://ns.adobe.com/xmp/extension/";
    if (tags && length >= sizeof(standard) && !memcmp(data, standard, sizeof(standard))) {
        size_t packet_size = length - sizeof(standard);
        if (packet_size > MAX_XMP_BYTES - extension->standard_bytes) {
            return 0;
        }
        extension->standard_bytes += packet_size;
        return read_xmp(data + sizeof(standard), packet_size, tags);
    }
    if (tags && length >= sizeof(extended) && !memcmp(data, extended, sizeof(extended))) {
        return extend_xmp(extension, data + sizeof(extended), length - sizeof(extended));
    }
    if (identifier && length >= 6 && !memcmp(data, "Exif\0\0", 6)) {
        char value[IMAGE_LIVE_IDENTIFIER_SIZE];
        int result = image_live_identifier_exif(data + 6, length - 6, value);
        if (result < 0 || (result == 1 && identifier[0] && strcmp(identifier, value))) {
            return 0;
        }
        if (result == 1) {
            strcpy(identifier, value);
        }
    }
    return 1;
}

/** Walks JPEG markers and entropy scans to establish the actual primary image end. */
static int64_t jpeg_end(FILE *file, int64_t total, MotionTags *tags,
                        ExtendedXmp *extension, char *identifier)
{
    if (total > MAX_MEDIA_BYTES * 2 || fseeko(file, 2, SEEK_SET) != 0) {
        return -1;
    }
    int in_scan = 0, markers = 0, saw_scan = 0;
    while (markers++ < MAX_JPEG_MARKERS) {
        int marker = fgetc(file);
        if (in_scan) {
            while (marker != EOF && marker != 0xff) {
                marker = fgetc(file);
            }
        }
        if (marker != 0xff) {
            return -1;
        }
        do {
            marker = fgetc(file);
        } while (marker == 0xff);
        if (in_scan && (marker == 0 || (marker >= 0xd0 && marker <= 0xd7))) {
            // Entropy escapes and restart markers do not count as JPEG segments.
            markers--;
            continue;
        }
        if (marker == 0xd9) {
            return saw_scan ? ftello(file) : -1;
        }
        if (marker <= 0 || marker == 0xd8 || (marker >= 0xd0 && marker <= 0xd7)) {
            return -1;
        }
        int high = fgetc(file), low = fgetc(file);
        if (high == EOF || low == EOF) {
            return -1;
        }
        int length = (high << 8) | low;
        if (length < 2 || ftello(file) < 0 || length - 2 > total - ftello(file)) {
            return -1;
        }
        if (marker == 0xe1) {
            unsigned char data[65533];
            if (fread(data, 1, (size_t)length - 2, file) != (size_t)length - 2 ||
                !read_app1(data, (size_t)length - 2, tags, extension, identifier)) {
                return -1;
            }
        } else if (fseeko(file, length - 2, SEEK_CUR) != 0) {
            return -1;
        }
        in_scan = marker == 0xda;
        saw_scan |= in_scan;
    }
    return -1;
}

/** Locates a Samsung video using the indexed SEF field, never a marker substring search. */
static int samsung_range(FILE *file, int64_t total, int64_t primary_end,
                         int64_t field_floor, int require_pointer, int64_t *offset,
                         int64_t *length)
{
    unsigned char footer[8], header[12];
    if (total < 32 || !read_at(file, total - 8, footer, 8) || memcmp(footer + 4, "SEFT", 4)) {
        return 0;
    }
    int64_t section_size = (int64_t)le32(footer) + 8;
    if (section_size < 32 || section_size > total - field_floor) {
        return -1;
    }
    int64_t section = total - section_size;
    if (!read_at(file, section, header, 12) || memcmp(header, "SEFH", 4)) {
        return -1;
    }
    uint32_t count = le32(header + 8);
    if (!count || count > MAX_ITEMS || section_size != 20 + (int64_t)count * 12) {
        return -1;
    }
    int found = 0, pointer = 0;
    int64_t starts[MAX_ITEMS], ends[MAX_ITEMS];
    for (uint32_t index = 0; index < count; index++) {
        unsigned char entry[12], field[24];
        if (!read_at(file, section + 12 + index * 12, entry, sizeof(entry))) {
            return -1;
        }
        int64_t distance = le32(entry + 4), size = le32(entry + 8);
        if (!distance || distance > section - field_floor || size > distance || size < 8) {
            return -1;
        }
        int64_t start = section - distance;
        starts[index] = start;
        ends[index] = start + size;
        for (uint32_t previous = 0; previous < index; previous++) {
            if (starts[index] < ends[previous] && starts[previous] < ends[index]) {
                return -1;
            }
        }
        if (entry[2] != 0x30 || entry[3] != 0x0a) {
            continue;
        }
        if (found || size <= 24 || !read_at(file, start, field, sizeof(field)) ||
            memcmp(field, entry, 4) || le32(field + 4) != 16 ||
            memcmp(field + 8, "MotionPhoto_Data", 16)) {
            return -1;
        }
        *offset = start + 24;
        *length = size - 24;
        if (size == 36) {
            unsigned char reference[12];
            if (!read_at(file, *offset, reference, sizeof(reference))) {
                return -1;
            }
            if (!memcmp(reference, "mpv2", 4)) {
                *offset = be32(reference + 4);
                *length = be32(reference + 8);
                pointer = 1;
            }
        }
        found = 1;
    }
    if (pointer) {
        if (*offset < primary_end || *offset > section || *length <= 0 ||
            *length > section - *offset) {
            return -1;
        }
        for (uint32_t index = 0; index < count; index++) {
            if (*offset < ends[index] && starts[index] < *offset + *length) {
                return -1;
            }
        }
    }
    return require_pointer && found && !pointer ? -1 : found;
}

/** Determines whether a BMFF image file declares a known HEIF or AVIF brand. */
static int image_brand(FILE *file, const Box *box)
{
    if (memcmp(box->type, "ftyp", 4) || box->size < box->header + 8 || box->size > 4096) {
        return 0;
    }
    unsigned char brand[4];
    int recognized = 0;
    for (int64_t pos = box->header; pos + 4 <= box->size; pos += 4) {
        if (pos == box->header + 4) {
            continue;
        }
        if (!read_at(file, pos, brand, 4)) {
            return 0;
        }
        if (!memcmp(brand, "avif", 4)) {
            recognized = 3;
        } else if (recognized != 3 && (!memcmp(brand, "heic", 4) ||
                   !memcmp(brand, "heix", 4) || !memcmp(brand, "mif1", 4))) {
            recognized = 2;
        }
    }
    return recognized;
}

/** Represents a read-only HEIF source prefix that excludes the appended video. */
typedef struct {
    FILE *file;
    int64_t limit;
} ImagePrefix;

/** Reports the current prefix reader position. */
static int64_t prefix_position(void *user_data)
{
    ImagePrefix *prefix = user_data;
    return ftello(prefix->file);
}

/** Reads only within the primary image range. */
static int prefix_read(void *data, size_t size, void *user_data)
{
    ImagePrefix *prefix = user_data;
    int64_t position = prefix_position(prefix);
    return position < 0 || position > prefix->limit ||
        size > (uint64_t)(prefix->limit - position) || fread(data, 1, size, prefix->file) != size;
}

/** Seeks only within the primary image range. */
static int prefix_seek(int64_t position, void *user_data)
{
    ImagePrefix *prefix = user_data;
    return position < 0 || position > prefix->limit || fseeko(prefix->file, position, SEEK_SET);
}

/** Declares the immutable end of the source prefix to libheif. */
static enum heif_reader_grow_status prefix_wait(int64_t size, void *user_data)
{
    ImagePrefix *prefix = user_data;
    return size >= 0 && size <= prefix->limit ? heif_reader_grow_status_size_reached :
        heif_reader_grow_status_size_beyond_eof;
}

/** Inspects only primary-image metadata items, without decoding pixels or video. */
static int heif_metadata(FILE *file, int64_t limit, MotionTags *tags, char *identifier)
{
    ImagePrefix prefix = {file, limit};
    const struct heif_reader reader = {
        .reader_api_version = 1,
        .get_position = prefix_position,
        .read = prefix_read,
        .seek = prefix_seek,
        .wait_for_file_size = prefix_wait,
    };
    struct heif_context *context = heif_context_alloc();
    struct heif_image_handle *handle = NULL;
    int ok = context && !prefix_seek(0, &prefix) &&
        heif_context_read_from_reader(context, &reader, &prefix, NULL).code == heif_error_Ok &&
        heif_context_get_number_of_top_level_images(context) == 1 &&
        heif_context_get_primary_image_handle(context, &handle).code == heif_error_Ok;
    if (ok) {
        int count = heif_image_handle_get_number_of_metadata_blocks(handle, NULL);
        heif_item_id ids[MAX_ITEMS];
        ok = count >= 0 && count <= MAX_ITEMS &&
            heif_image_handle_get_list_of_metadata_block_IDs(handle, NULL, ids, count) == count;
        size_t budget = MAX_XMP_BYTES;
        for (int index = 0; ok && index < count; index++) {
            const char *type = heif_image_handle_get_metadata_type(handle, ids[index]);
            const char *mime = heif_image_handle_get_metadata_content_type(handle, ids[index]);
            int xmp = tags && type && mime && !strcmp(type, "mime") &&
                !strcmp(mime, "application/rdf+xml");
            int exif = identifier && type && !strcmp(type, "Exif");
            if (!xmp && !exif) {
                continue;
            }
            size_t size = heif_image_handle_get_metadata_size(handle, ids[index]);
            if (!size || size > budget) {
                ok = 0;
                break;
            }
            budget -= size;
            unsigned char *data = malloc(size);
            ok = data && heif_image_handle_get_metadata(handle, ids[index], data).code ==
                heif_error_Ok;
            if (ok && xmp) {
                ok = read_xmp(data, size, tags);
            } else if (ok && exif) {
                char value[IMAGE_LIVE_IDENTIFIER_SIZE];
                uint64_t offset = size >= 4 ? (uint64_t)be32(data) + 4 : UINT64_MAX;
                int result = offset < size ? image_live_identifier_exif(data + offset,
                    size - (size_t)offset, value) : -1;
                ok = result >= 0 && (result != 1 || !identifier[0] || !strcmp(identifier, value));
                if (ok && result == 1) {
                    strcpy(identifier, value);
                }
            }
            free(data);
        }
    }
    if (handle) {
        heif_image_handle_release(handle);
    }
    if (context) {
        heif_context_free(context);
    }
    return ok;
}

/** Finds a terminal Samsung sefd box by traversing bounded movie boxes, never scanning magic. */
static int samsung_box_range(FILE *file, int64_t start, int64_t total,
                             int64_t *offset, int64_t *length)
{
    int count = 0;
    int64_t position = start;
    while (position < total && count++ < MAX_BOXES) {
        Box box;
        if (!read_box(file, position, total, &box)) {
            return -1;
        }
        if (!memcmp(box.type, "sefd", 4)) {
            if (position == start || position + box.size != total) {
                return -1;
            }
            int result = samsung_range(file, total, start, position + box.header,
                                       1, offset, length);
            if (result != 1 || *offset != start || *length != position - start) {
                return -1;
            }
            return 1;
        }
        position += box.size;
    }
    return position == total ? 0 : -1;
}

/** Locates terminal mpvd and cross-checks the primary-image XMP against its actual range. */
static int bmff_range(FILE *file, int64_t total, int64_t *offset, int64_t *length,
                      int64_t *timestamp_us, int *kind)
{
    Box first;
    int brand;
    if (!read_box(file, 0, total, &first) || !(brand = image_brand(file, &first))) {
        return 0;
    }
    int metadata = 0, movie = 0, count = 0;
    int64_t position = first.size;
    while (position < total && count++ < MAX_BOXES) {
        Box box;
        if (!read_box(file, position, total, &box)) {
            return -1;
        }
        if (!memcmp(box.type, "mpvd", 4)) {
            if (!metadata || movie || position + box.size != total || box.size <= box.header) {
                return -1;
            }
            MotionTags tags = { .timestamp_us = -1, .legacy_timestamp_us = -1 };
            if (!heif_metadata(file, position, &tags, NULL) || tags.extended_guid[0]) {
                return -1;
            }
            int64_t payload = position + box.header;
            int64_t payload_length = box.size - box.header;
            int samsung = samsung_box_range(file, payload, total, offset, length);
            if (samsung < 0) {
                return -1;
            }
            if (tags.modern) {
                if (((tags.seen & 32) && tags.version != 1) || tags.directory != 1 ||
                    tags.primary_mime != brand || tags.preceding_length ||
                    tags.padding != box.header || (tags.video_length != payload_length &&
                    !(samsung && tags.video_length == *length))) {
                    return -1;
                }
            } else if (!samsung || (tags.seen & 1) || tags.directory) {
                // Standard mpvd requires XMP. The vendor pointer is a separate layout;
                // a disabled or conflicting standard directory does not authorize it.
                return -1;
            }
            if (!samsung) {
                *offset = payload;
                *length = payload_length;
            }
            *timestamp_us = tags.timestamp_us;
            *kind = samsung ? 2 : 3;
            return 1;
        }
        metadata |= !memcmp(box.type, "meta", 4) && box.size > box.header;
        movie |= !memcmp(box.type, "moov", 4);
        position += box.size;
    }
    return position == total ? 0 : -1;
}

/** Extracts an Apple still identifier from JPEG EXIF or primary HEIF EXIF only. */
char *image_motion_identifier(const char *path, int *status)
{
    *status = -1;
    FILE *file = fopen(path, "rb");
    if (!file) {
        return NULL;
    }
    int64_t total = file_length(file);
    char identifier[IMAGE_LIVE_IDENTIFIER_SIZE] = {0};
    unsigned char signature[2];
    if (total >= 2 && total <= MAX_MEDIA_BYTES * 2 && read_at(file, 0, signature, 2)) {
        if (signature[0] == 0xff && signature[1] == 0xd8) {
            if (jpeg_end(file, total, NULL, NULL, identifier) >= 0) {
                *status = identifier[0] ? 1 : 0;
            }
        } else {
            Box first;
            if (!read_box(file, 0, total, &first) || !image_brand(file, &first)) {
                *status = 0;
            } else if (heif_metadata(file, total, NULL, identifier)) {
                *status = identifier[0] ? 1 : 0;
            }
        }
    }
    fclose(file);
    if (*status != 1) {
        return NULL;
    }
    char *result = strdup(identifier);
    if (!result) {
        *status = -1;
    }
    return result;
}

/** Discovers a structural motion-video range in one regular image container. */
int image_motion_probe(const char *path, int64_t *offset, int64_t *length,
                       int64_t *timestamp_us, int *kind)
{
    *offset = *length = 0;
    *timestamp_us = -1;
    *kind = 0;
    FILE *file = fopen(path, "rb");
    if (!file) {
        return -1;
    }
    int64_t total = file_length(file);
    unsigned char signature[2];
    int result = 0;
    if (total < 2 || total > MAX_MEDIA_BYTES * 2 || !read_at(file, 0, signature, 2)) {
        result = -1;
    } else if (signature[0] == 0xff && signature[1] == 0xd8) {
        MotionTags tags = { .timestamp_us = -1, .legacy_timestamp_us = -1 };
        ExtendedXmp extension = {0};
        int64_t end = jpeg_end(file, total, &tags, &extension, NULL);
        int xmp_ok = end >= 0 && finish_xmp(&tags, &extension) &&
            (!tags.modern || !(tags.seen & 32) || tags.version == 1);
        free(extension.data);
        free(extension.coverage);
        if (!xmp_ok) {
            end = -1;
        }
        if (end < 0) {
            result = -1;
        } else if ((tags.seen & 1) && !tags.modern) {
            result = 0; // Explicitly disabled modern metadata cannot authorize a legacy range.
        } else if (tags.directory < 0 && (tags.modern || tags.legacy)) {
            result = -1;
        } else if ((tags.modern && tags.directory == 1) || (!tags.modern && tags.legacy)) {
            if (tags.directory != 1) {
                tags.video_length = tags.legacy_length;
            }
            if ((tags.directory == 1 && tags.primary_mime != 1) ||
                tags.video_length <= 0 || tags.video_length > total - end ||
                tags.preceding_length > total - end - tags.video_length ||
                tags.padding != total - end - tags.video_length - tags.preceding_length) {
                result = -1;
            } else {
                *offset = total - tags.video_length;
                *length = tags.video_length;
                *kind = 1;
                result = 1;
            }
        } else {
            result = samsung_range(file, total, end, end, 0, offset, length);
            *kind = result == 1 ? 2 : 0;
            if (result == 0 && tags.modern) {
                result = -1;
            }
        }
        *timestamp_us = tags.modern ? tags.timestamp_us : tags.legacy_timestamp_us;
    } else {
        result = bmff_range(file, total, offset, length, timestamp_us, kind);
    }
    if (result == 1 && !valid_video(file, *offset, *length, total)) {
        result = -1;
    }
    fclose(file);
    return result;
}

/** Checks the framing and size of an explicitly supplied companion media file. */
int64_t image_motion_companion_size(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file) {
        return -1;
    }
    int64_t size = file_length(file);
    int ok = valid_video(file, 0, size, size);
    fclose(file);
    return ok ? size : -1;
}

/** Validates either media transport without allocating a second full frame. */
static int validate_media_pixels(const char *path, int staged)
{
    FILE *file = fopen(path, "rb");
    if (!file) {
        return 0;
    }
    unsigned char header[12];
    int64_t length = file_length(file);
    int ok = read_at(file, 0, header, sizeof(header)) && !memcmp(header, staged ? "MIF2" : "MIF1", 4);
    if (ok) {
        uint32_t width = be32(header + 4), height = be32(header + 8);
        uint64_t pixels = (uint64_t)width * height;
        ok = width && height && width <= 16384 && height <= 16384 &&
             pixels <= (staged ? 67108863u : 16777216u) &&
             length == (int64_t)(12 + pixels * 16);
        float samples[4096];
        while (ok && pixels) {
            size_t count = pixels > 1024 ? 1024 : (size_t)pixels;
            if (fread(samples, 4 * sizeof(float), count, file) != count) {
                ok = 0;
                break;
            }
            for (size_t index = 0; index < count * 4; index++) {
                if (!isfinite(samples[index]) || (index % 4 == 3 &&
                    (samples[index] < 0 || samples[index] > 1))) {
                    ok = 0;
                    break;
                }
            }
            pixels -= count;
        }
    }
    fclose(file);
    return ok;
}

/** Validates the existing in-memory media frame transport. */
int image_media_validate_pixels(const char *path)
{
    return validate_media_pixels(path, 0);
}

/** Validates the bounded file-backed media frame transport. */
int image_media_validate_staged_pixels(const char *path)
{
    return validate_media_pixels(path, 1);
}
