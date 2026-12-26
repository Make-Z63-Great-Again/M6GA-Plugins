#include "xmp_meta_core.h"

#include <stdio.h>
#include <string.h>

static unsigned checks;
static unsigned failed;

static void check(int condition, const char *name)
{
    ++checks;
    if (condition) {
        printf("PASS %s\n", name);
    } else {
        ++failed;
        printf("FAIL %s\n", name);
    }
}

int main(void)
{
    xmp_meta_crop_request request = {
        6048u, 4032u, XMP_META_ASPECT_239_100, 0u
    };
    xmp_meta_crop crop = {1u, 2u, 3u, 4u};
    xmp_meta_crop copy = crop;
    char xml[2048];
    char small[16];
    const char *raw = "DSC_<&\"'.NEF";
    size_t required = 0u;
    size_t measured = 0u;

    check(xmp_meta_center_crop(&request, &crop) == XMP_META_OK,
          "2.39:1 center crop");
    check(crop.left == 0u && crop.right == XMP_META_SCALE &&
          crop.top > 0u && crop.top + crop.bottom == XMP_META_SCALE,
          "2.39:1 crop is centered vertically");
    copy = (xmp_meta_crop){1u, 2u, 3u, 4u};
    check(xmp_meta_center_crop(NULL, &copy) == XMP_META_INVALID &&
          copy.left == 1u && copy.right == 3u,
          "crop invalid input leaves output unchanged");
    {
        union {
            xmp_meta_crop_request request;
            xmp_meta_crop crop;
        } aliased;
        aliased.request = request;
        check(xmp_meta_center_crop(&aliased.request, &aliased.crop) ==
              XMP_META_OVERLAP,
              "crop rejects aliased output");
    }
    request.aspect = (xmp_meta_aspect)99;
    check(xmp_meta_center_crop(&request, &copy) == XMP_META_RANGE,
          "crop rejects unknown aspect");
    request.aspect = XMP_META_ASPECT_4_3;
    request.desqueeze_milli = 1250u;
    check(xmp_meta_center_crop(&request, &copy) == XMP_META_OK &&
          copy.left > 0u && copy.top == 0u &&
          copy.left + copy.right == XMP_META_SCALE,
          "4:3 with desqueeze crops horizontally");
    request.desqueeze_milli = 2001u;
    check(xmp_meta_center_crop(&request, &copy) == XMP_META_RANGE,
          "crop rejects out-of-range desqueeze");
    request.desqueeze_milli = 0u;
    request.aspect = XMP_META_ASPECT_65_24;
    check(xmp_meta_center_crop(&request, &copy) == XMP_META_OK &&
          copy.left == 0u && copy.top > 0u,
          "65:24 crop is centered vertically");

    request.aspect = XMP_META_ASPECT_239_100;
    check(xmp_meta_measure(&request, raw, strlen(raw), &required) ==
          XMP_META_OK && required > 1u && required <= sizeof(xml),
          "measure includes NUL and escaped filename");
    measured = required;
    memset(xml, 0x55, sizeof(xml));
    check(xmp_meta_write(&request, raw, strlen(raw), xml, sizeof(xml)) ==
          XMP_META_OK && strlen(xml) + 1u == measured,
          "write matches measured capacity and NUL terminates");
    check(strstr(xml, XMP_META_CRS_NS) != NULL &&
          strstr(xml, "crs:HasCrop=\"True\"") != NULL &&
          strstr(xml, "crs:RawFileName=\"DSC_&lt;&amp;&quot;&apos;.NEF\"") != NULL,
          "write emits crop namespace and XML escaping");
    memset(small, 0x5a, sizeof(small));
    check(xmp_meta_write(&request, raw, strlen(raw), small, sizeof(small)) ==
          XMP_META_CAPACITY && (unsigned char)small[0] == 0x5au,
          "write leaves output unchanged when capacity is short");
    check(xmp_meta_write(&request, "A/B.NEF", 7u, xml, sizeof(xml)) ==
          XMP_META_INVALID,
          "write rejects path separators in raw basename");
    check(xmp_meta_write(&request, "..", 2u, xml, sizeof(xml)) ==
          XMP_META_INVALID,
          "write rejects dot-only raw basename");
    check(xmp_meta_write(&request, "A\x01.NEF", 7u, xml, sizeof(xml)) ==
          XMP_META_XML_TEXT,
          "write rejects XML control characters");
    check(xmp_meta_measure(&request, NULL, 1u, &required) ==
          XMP_META_INVALID,
          "measure rejects missing filename span");
    check(xmp_meta_write(&request, raw, strlen(raw), xml, 0u) ==
          XMP_META_CAPACITY,
          "write refuses zero capacity");

    {
        static const unsigned char source[8] = {
            '0', '1', '2', '3', '4', '5', '6', '7'
        };
        static const unsigned char replacement[2] = { 'A', 'B' };
        static const unsigned char replacement2[2] = { 'X', 'Y' };
        const xmp_meta_patch patches[2] = {
            {5u, 2u, UINT32_C(0x2c5245d0), replacement},
            {1u, 2u, UINT32_C(0x4f5344cd), replacement2},
        };
        const xmp_meta_patch unordered[2] = { patches[0], patches[1] };
        const xmp_meta_patch overlap[2] = {
            {1u, 2u, UINT32_C(0x4f5344cd), replacement2},
            {2u, 2u, UINT32_C(0x13792798), replacement},
        };
        const xmp_meta_patch wrong[1] = {
            {1u, 2u, UINT32_C(0x12345678), replacement2}
        };
        unsigned char dst[8];
        memset(dst, 0xcc, sizeof(dst));
        check(xmp_meta_check_overlay(source, sizeof(source), unordered, 2u) ==
              XMP_META_OK,
              "overlay accepts unsorted disjoint spans with matching CRC");
        check(xmp_meta_copy_overlay(source, sizeof(source), unordered, 2u,
                                    dst, sizeof(dst)) == XMP_META_OK &&
              memcmp(dst, "0XY34AB7", 8u) == 0,
              "overlay applies all patches after validation");
        memset(dst, 0xcc, sizeof(dst));
        check(xmp_meta_copy_overlay(source, sizeof(source), wrong, 1u,
                                    dst, sizeof(dst)) == XMP_META_CRC_MISMATCH &&
              (unsigned char)dst[0] == 0xccu,
              "CRC mismatch leaves destination unchanged");
        check(xmp_meta_check_overlay(source, sizeof(source), overlap, 2u) ==
              XMP_META_OVERLAP,
              "overlay rejects overlapping spans");
        check(xmp_meta_copy_overlay(source, sizeof(source), patches, 2u,
                                    dst, 4u) == XMP_META_CAPACITY,
              "overlay rejects short destination");
        check(xmp_meta_copy_overlay(source, sizeof(source), patches, 2u,
                                    (unsigned char *)source, sizeof(source)) ==
              XMP_META_OVERLAP,
              "overlay rejects in-place destination");
        check(xmp_meta_check_overlay(source, 0u, NULL, 0u) == XMP_META_RANGE,
              "overlay rejects empty source");
    }

    if (failed) {
        fprintf(stderr, "xmp_meta_core: %u of %u checks failed\n",
                failed, checks);
        return 1;
    }
    printf("xmp_meta_core: %u checks passed\n", checks);
    return 0;
}
