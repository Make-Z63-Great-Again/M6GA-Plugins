#ifndef XMP_META_CORE_H
#define XMP_META_CORE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define XMP_META_MAX_DIMENSION 1000000u
#define XMP_META_SCALE UINT32_C(1000000000)
#define XMP_META_MAX_FILENAME_BYTES 255u
#define XMP_META_MAX_PATCHES 64u
#define XMP_META_MAX_COPY_BYTES UINT32_C(268435456)
#define XMP_META_CRS_NS "http://ns.adobe.com/camera-raw-settings/1.0/"
#define XMP_META_PRIVATE_NS "urn:z63-wave2:raw-edit:1.0"
#define XMP_META_XML_DECL "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"

typedef enum {
    XMP_META_OK = 0,
    XMP_META_INVALID,
    XMP_META_RANGE,
    XMP_META_CAPACITY,
    XMP_META_XML_TEXT,
    XMP_META_OVERLAP,
    XMP_META_CRC_MISMATCH
} xmp_meta_status;

typedef enum {
    XMP_META_ASPECT_4_3 = 0,
    XMP_META_ASPECT_239_100,
    XMP_META_ASPECT_65_24
} xmp_meta_aspect;

typedef struct {
    /* Dimensions of the upright, already-oriented, still-squeezed image.
       Horizontal desqueeze is along this image's width; 0 means no desqueeze.
       This core neither reads nor applies EXIF orientations or lens correction. */
    uint32_t width, height;
    xmp_meta_aspect aspect;
    uint16_t desqueeze_milli; /* 0 or 1250..2000, inclusive. */
} xmp_meta_crop_request;

/* Edges in units of 1/XMP_META_SCALE; origin is the upright top left. */
typedef struct {
    uint32_t left, top, right, bottom;
} xmp_meta_crop;

/* All output arguments must point to writable, suitably aligned memory.
   On failure each output is unchanged. Input spans must be valid and stable
   for the call. The core never allocates heap memory or performs file I/O. */
xmp_meta_status xmp_meta_center_crop(const xmp_meta_crop_request *request,
                                    xmp_meta_crop *out);

/* Allocating nothing, measure exact sidecar byte capacity (including NUL), or
   serialize a new packet at out. raw_name is either omitted with length 0, or a
   UTF-8 basename with explicit length (no terminal NUL, '/' or '\\'). The
   writer disallows aliasing of its written span with request or raw_name.
   There is no reader/updater for existing sidecars: do not overwrite edits. */
xmp_meta_status xmp_meta_measure(const xmp_meta_crop_request *request,
                                const char *raw_name, size_t raw_name_len,
                                size_t *required);
xmp_meta_status xmp_meta_write(const xmp_meta_crop_request *request,
                              const char *raw_name, size_t raw_name_len,
                              char *out, size_t capacity);

typedef struct {
    size_t offset, size; /* Nonzero equal old/replacement span length. */
    uint32_t old_crc32;  /* CRC-32/ISO-HDLC of original bytes in this span. */
    const unsigned char *replacement;
} xmp_meta_patch;

/* Generic, synthetic byte overlay only; not an NEF or firmware patch parser.
   No I/O or in-place operation. Validate sorted or unsorted disjoint spans
   and each original CRC before altering any output byte. CRC is integrity,
   not a signature or authorization. dst must not overlap source, descriptors,
   or any payload. Zero patches is a plain copy; empty copies are invalid. */
xmp_meta_status xmp_meta_check_overlay(const unsigned char *source,
                                      size_t source_len,
                                      const xmp_meta_patch *patches,
                                      size_t patch_count);
xmp_meta_status xmp_meta_copy_overlay(const unsigned char *source,
                                     size_t source_len,
                                     const xmp_meta_patch *patches,
                                     size_t patch_count,
                                     unsigned char *dst, size_t dst_capacity);

#ifdef __cplusplus
}
#endif
#endif
