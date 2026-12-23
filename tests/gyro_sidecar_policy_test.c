#include "gyro_sidecar_policy.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static unsigned checks;
static unsigned failures;

#define CHECK(expr)                                                            \
    do {                                                                       \
        ++checks;                                                              \
        if (!(expr)) {                                                         \
            ++failures;                                                        \
            printf("FAIL gyro_sidecar_policy_test.c:%u: %s\n",                 \
                   (unsigned)__LINE__, #expr);                                 \
        }                                                                      \
    } while (0)

#define TEXT_UNAVAILABLE \
    "\xe9\x99\x80\xe8\x9e\xba\xe4\xbb\xaa\xe7\x8a\xb6\xe6\x80\x81" \
    "\xe4\xb8\x8d\xe5\x8f\xaf\xe7\x94\xa8"
#define TEXT_WRITE_ERROR_PREFIX \
    "\xe5\x86\x99\xe5\x85\xa5\xe9\x94\x99\xe8\xaf\xaf "
#define TEXT_RECORDING_PREFIX \
    "\xe5\xbd\x95\xe5\x88\xb6\xe4\xb8\xad "
#define TEXT_EXPORTED_PREFIX \
    "\xe5\xb7\xb2\xe5\xaf\xbc\xe5\x87\xba "
#define TEXT_CLIP_SEPARATOR \
    " \xe6\xae\xb5\xef\xbc\x8c\xe6\x9c\xac\xe6\xae\xb5 "

static const char EXPECTED_HEADER_24M[] =
    "GYROFLOW IMU LOG\n"
    "version,1.3\n"
    "id,Nikon_Z6III_Fenestra\n"
    "orientation,XYZ\n"
    "gscale,0.001\n"
    "tscale,0.000000041666667\n"
    "t,gx,gy,gz\n";

static void test_movie_file(void)
{
    CHECK(gyro_sidecar_movie_file(
        "A:\\DCIM\\153_JXCZ\\DSC_3110.~OV"));
    CHECK(gyro_sidecar_movie_file(
        "A:/DCIM/153_JXCZ/DSC_3110.~EV"));
    CHECK(gyro_sidecar_movie_file(
        "A:\\DCIM\\153_JXCZ\\DSC_3111.~P4"));
    CHECK(gyro_sidecar_movie_file(
        "A:\\DCIM\\153_JXCZ\\DSC_3112.MOV"));
    CHECK(gyro_sidecar_movie_file(
        "A:\\DCIM\\153_JXCZ\\DSC_3113.mov"));
    CHECK(gyro_sidecar_movie_file(
        "A:\\DCIM\\153_JXCZ\\DSC_3114.MoV"));
    CHECK(gyro_sidecar_movie_file("A:\\abcde.mov"));
    CHECK(gyro_sidecar_movie_file("A:\\DCIM\\100NZ6_3\\DSC_0432.NEV"));
    CHECK(gyro_sidecar_movie_file("A:\\DCIM\\100NZ6_3\\DSC_0432.nev"));
    CHECK(!gyro_sidecar_movie_file("A:\\DCIM\\100NZ6_3\\DSC_0432.NEF"));
    CHECK(!gyro_sidecar_movie_file("A:\\abcd.mov"));
    CHECK(!gyro_sidecar_movie_file(""));
    CHECK(!gyro_sidecar_movie_file(NULL));
    CHECK(!gyro_sidecar_movie_file("A:\\DCIM\\DSC_3110.~ov"));
    CHECK(!gyro_sidecar_movie_file("A:\\DCIM\\DSC_3110.~Ov"));
    CHECK(!gyro_sidecar_movie_file("A:\\DCIM\\DSC_3110.~XX"));
    CHECK(!gyro_sidecar_movie_file("A:\\DCIM\\DSC_3110.~MP4"));
    CHECK(!gyro_sidecar_movie_file("A:\\DCIM\\DSC_3110.mp4"));
    CHECK(!gyro_sidecar_movie_file("A:\\DCIM\\DSC_3110.gcsv"));
    CHECK(!gyro_sidecar_movie_file("A:\\DCIM\\DSC_3110.MOV "));
    CHECK(!gyro_sidecar_movie_file("A:\\DCIM\\DSC_3110.movx"));

    char path[300];
    memset(path, 'a', sizeof(path));
    path[0] = 'A';
    path[1] = ':';
    path[2] = '\\';
    memcpy(path + 255u, ".mov", 5u);
    CHECK(strlen(path) == 259u);
    CHECK(gyro_sidecar_movie_file(path));
    memset(path, 'a', sizeof(path));
    path[0] = 'A';
    path[1] = ':';
    path[2] = '\\';
    memcpy(path + 256u, ".mov", 5u);
    CHECK(strlen(path) == 260u);
    CHECK(!gyro_sidecar_movie_file(path));
}

static void test_paths(void)
{
    char out[GYRO_SIDECAR_PATH_MAX];

    CHECK(gyro_sidecar_derive_path(
        "A:\\DCIM\\153_JXCZ\\DSC_3110.~OV", out, sizeof(out)));
    CHECK(strcmp(out, "A:\\DCIM\\153_JXCZ\\DSC_3110.gcsv") == 0);
    CHECK(gyro_sidecar_derive_path(
        "A:/DCIM/153_JXCZ/DSC_3110.~OV", out, sizeof(out)));
    CHECK(strcmp(out, "A:/DCIM/153_JXCZ/DSC_3110.gcsv") == 0);
    CHECK(gyro_sidecar_derive_path(
        "A:\\DCIM\\153_JXCZ\\DSC_3111.MOV", out, sizeof(out)));
    CHECK(strcmp(out, "A:\\DCIM\\153_JXCZ\\DSC_3111.gcsv") == 0);
    CHECK(gyro_sidecar_derive_path("DSC_3110.~OV", out, sizeof(out)));
    CHECK(strcmp(out, "DSC_3110.gcsv") == 0);
    CHECK(gyro_sidecar_derive_path(
        "A:\\DCIM\\153_JXCZ\\a.b.~OV", out, sizeof(out)));
    CHECK(strcmp(out, "A:\\DCIM\\153_JXCZ\\a.b.gcsv") == 0);
    CHECK(gyro_sidecar_derive_path(
        "A:\\DCIM\\153_JXCZ\\DSC_1.", out, sizeof(out)));
    CHECK(strcmp(out, "A:\\DCIM\\153_JXCZ\\DSC_1.gcsv") == 0);
    CHECK(gyro_sidecar_derive_path(
        "A:\\DCIM\\12345678901.~OV", out, sizeof(out)));
    CHECK(strcmp(out, "A:\\DCIM\\12345678901.gcsv") == 0);

    out[0] = 'X';
    CHECK(!gyro_sidecar_derive_path(
        "A:\\DCIM\\123456789012.~OV", out, sizeof(out)));
    CHECK(out[0] == 'X');
    CHECK(!gyro_sidecar_derive_path(
        "A:\\DCIM\\153_JXCZ\\DSC_3110", out, sizeof(out)));
    CHECK(!gyro_sidecar_derive_path(
        "A:\\DCIM\\153_JXCZ\\.~OV", out, sizeof(out)));
    CHECK(!gyro_sidecar_derive_path("", out, sizeof(out)));
    CHECK(!gyro_sidecar_derive_path(NULL, out, sizeof(out)));
    CHECK(!gyro_sidecar_derive_path(
        "A:\\DCIM\\153_JXCZ\\DSC_3110.~OV", NULL, sizeof(out)));
    CHECK(!gyro_sidecar_derive_path(
        "A:\\DCIM\\153_JXCZ\\DSC_3110.~OV", out, 0u));
    CHECK(!gyro_sidecar_derive_path(
        "A:\\DCIM\\153_JXCZ\\DSC_3110.~OV", out, 30u));
    CHECK(out[0] == 'X');
    CHECK(gyro_sidecar_derive_path(
        "A:\\DCIM\\153_JXCZ\\DSC_3110.~OV", out, 31u));
    CHECK(strcmp(out, "A:\\DCIM\\153_JXCZ\\DSC_3110.gcsv") == 0);

    char video[100];
    memset(video, 'd', sizeof(video));
    video[0] = 'A';
    video[1] = ':';
    video[2] = '/';
    video[90] = '\0';
    video[79] = '/';
    memcpy(video + 80u, "DSC_10.~OV", 10u);
    CHECK(strlen(video) == 90u);
    CHECK(gyro_sidecar_derive_path(video, out, sizeof(out)));
    CHECK(strncmp(out, "A:/", 3u) == 0);
    CHECK(out[strlen(out) - 5u] == '.');
    CHECK(strcmp(out + strlen(out) - 5u, ".gcsv") == 0);

    memset(video, 'd', sizeof(video));
    video[0] = 'A';
    video[1] = ':';
    video[2] = '/';
    video[91] = '\0';
    video[80] = '/';
    memcpy(video + 81u, "DSC_10.~OV", 10u);
    CHECK(strlen(video) == 91u);
    CHECK(!gyro_sidecar_derive_path(video, out, sizeof(out)));

    CHECK(gyro_sidecar_make_temp_path(
        "A:\\DCIM\\153_JXCZ\\DSC_3110.gcsv", out, sizeof(out)));
    CHECK(strcmp(out, "A:\\DCIM\\153_JXCZ\\DSC_3110.tmp") == 0);
    CHECK(gyro_sidecar_make_temp_path(
        "A:\\DCIM\\153_JXCZ\\DSC_3110.GCSV", out, sizeof(out)));
    CHECK(strcmp(out, "A:\\DCIM\\153_JXCZ\\DSC_3110.tmp") == 0);
    CHECK(gyro_sidecar_make_temp_path(".gcsv", out, sizeof(out)));
    CHECK(strcmp(out, ".tmp") == 0);
    CHECK(gyro_sidecar_make_temp_path("a.gcsv", out, sizeof(out)));
    CHECK(strcmp(out, "a.tmp") == 0);
    CHECK(!gyro_sidecar_make_temp_path("gcsv", out, sizeof(out)));
    CHECK(!gyro_sidecar_make_temp_path(
        "A:\\DCIM\\153_JXCZ\\DSC_3110.gcsvx", out, sizeof(out)));
    CHECK(!gyro_sidecar_make_temp_path(
        "A:\\DCIM\\153_JXCZ\\DSC_3110.tmp", out, sizeof(out)));
    CHECK(!gyro_sidecar_make_temp_path(NULL, out, sizeof(out)));
    CHECK(!gyro_sidecar_make_temp_path("a.gcsv", NULL, sizeof(out)));
    CHECK(!gyro_sidecar_make_temp_path("a.gcsv", out, 0u));
    out[0] = 'X';
    CHECK(!gyro_sidecar_make_temp_path("a.gcsv", out, 5u));
    CHECK(out[0] == 'X');
    CHECK(gyro_sidecar_make_temp_path("a.gcsv", out, 6u));
    CHECK(strcmp(out, "a.tmp") == 0);

    char alias[GYRO_SIDECAR_PATH_MAX] = "A:\\DCIM\\DSC_3110.gcsv";
    CHECK(gyro_sidecar_make_temp_path(alias, alias, sizeof(alias)));
    CHECK(strcmp(alias, "A:\\DCIM\\DSC_3110.tmp") == 0);

    char long_path[100];
    memset(long_path, 'd', sizeof(long_path));
    long_path[0] = 'A';
    long_path[1] = ':';
    long_path[2] = '/';
    long_path[95] = '\0';
    memcpy(long_path + 90u, ".gcsv", 5u);
    CHECK(strlen(long_path) == 95u);
    CHECK(gyro_sidecar_make_temp_path(long_path, out, sizeof(out)));
    CHECK(strlen(out) == 94u);
    CHECK(strcmp(out + strlen(out) - 4u, ".tmp") == 0);
    memcpy(long_path + 91u, ".gcsv", 5u);
    long_path[96] = '\0';
    CHECK(strlen(long_path) == 96u);
    CHECK(!gyro_sidecar_make_temp_path(long_path, out, sizeof(out)));
}

static void test_format_row(void)
{
    char out[GYRO_SIDECAR_LINE_MAX];
    const int16_t zeros[6] = {0, 0, 0, 0, 0, 0};
    const int16_t values[6] = {-100, 200, -300, 4, 5, 6};
    const int16_t other_tail[6] = {-100, 200, -300, 9, 9, 9};
    const int16_t extremes[6] = {INT16_MIN, INT16_MAX, -1, 1, 2, 3};
    const int16_t mixed[6] = {INT16_MAX, INT16_MIN, 0, 0, 0, 0};

    int length = gyro_sidecar_format_row(out, sizeof(out), 0u, zeros);
    CHECK(length == 8);
    CHECK(strcmp(out, "0,0,0,0\n") == 0);
    CHECK(strlen(out) == (size_t)length);

    length = gyro_sidecar_format_row(out, sizeof(out), 123456789u, values);
    CHECK(length == 24);
    CHECK(strcmp(out, "123456789,-100,200,-300\n") == 0);
    length = gyro_sidecar_format_row(out, sizeof(out), 123456789u,
                                     other_tail);
    CHECK(length == 24);
    CHECK(strcmp(out, "123456789,-100,200,-300\n") == 0);

    length = gyro_sidecar_format_row(out, sizeof(out), UINT64_MAX, extremes);
    CHECK(length == (int)strlen(
        "18446744073709551615,-32768,32767,-1\n"));
    CHECK(strcmp(out,
        "18446744073709551615,-32768,32767,-1\n") == 0);
    length = gyro_sidecar_format_row(out, sizeof(out), 1u, mixed);
    CHECK(length == 17);
    CHECK(strcmp(out, "1,32767,-32768,0\n") == 0);

    const int16_t tiny[6] = {1, 2, 3, 0, 0, 0};
    length = gyro_sidecar_format_row(out, sizeof(out), 9u, tiny);
    CHECK(length == 8);
    CHECK(strcmp(out, "9,1,2,3\n") == 0);
    CHECK(gyro_sidecar_format_row(out, 9u, 9u, tiny) == 8);
    CHECK(gyro_sidecar_format_row(out, 8u, 9u, tiny) == -1);
    CHECK(out[0] == '\0');
    CHECK(gyro_sidecar_format_row(out, 1u, 0u, zeros) == -1);
    CHECK(out[0] == '\0');
    CHECK(gyro_sidecar_format_row(out, 0u, 0u, zeros) == -1);
    CHECK(gyro_sidecar_format_row(NULL, sizeof(out), 0u, zeros) == -1);
    CHECK(gyro_sidecar_format_row(out, sizeof(out), 0u, NULL) == -1);
    CHECK(gyro_sidecar_format_row(out, GYRO_SIDECAR_LINE_MAX,
                                  UINT64_MAX, extremes) > 0);
}

static void test_format_header(void)
{
    char out[GYRO_SIDECAR_HEADER_MAX];
    int length = gyro_sidecar_format_header(out, sizeof(out), 24000000u);
    CHECK(length == 118);
    CHECK((size_t)length == strlen(EXPECTED_HEADER_24M));
    CHECK(strcmp(out, EXPECTED_HEADER_24M) == 0);
    CHECK(gyro_sidecar_format_header(out, 119u, 24000000u) == 118);
    CHECK(gyro_sidecar_format_header(out, 118u, 24000000u) == -1);
    CHECK(out[0] == '\0');

    CHECK(gyro_sidecar_format_header(out, sizeof(out), 1000000u) == 118);
    CHECK(strstr(out, "tscale,0.000001000000000\n") != NULL);
    CHECK(gyro_sidecar_format_header(out, sizeof(out), 1000u) == 118);
    CHECK(strstr(out, "tscale,0.001000000000000\n") != NULL);
    CHECK(gyro_sidecar_format_header(out, sizeof(out), 2u) == 118);
    CHECK(strstr(out, "tscale,0.500000000000000\n") != NULL);
    CHECK(gyro_sidecar_format_header(out, sizeof(out), 3u) == 118);
    CHECK(strstr(out, "tscale,0.333333333333333\n") != NULL);
    CHECK(gyro_sidecar_format_header(out, sizeof(out), 6u) == 118);
    CHECK(strstr(out, "tscale,0.166666666666667\n") != NULL);
    CHECK(gyro_sidecar_format_header(out, sizeof(out), 7u) == 118);
    CHECK(strstr(out, "tscale,0.142857142857143\n") != NULL);
    CHECK(gyro_sidecar_format_header(out, sizeof(out), 48000000u) == 118);
    CHECK(strstr(out, "tscale,0.000000020833333\n") != NULL);
    CHECK(gyro_sidecar_format_header(out, sizeof(out), 1u) == 118);
    CHECK(strstr(out, "tscale,0.000000000000000\n") != NULL);
    CHECK(gyro_sidecar_format_header(out, sizeof(out), UINT32_MAX) == 118);
    CHECK(strstr(out, "tscale,0.000000000232831\n") != NULL);

    CHECK(gyro_sidecar_format_header(out, sizeof(out), 0u) == -1);
    CHECK(out[0] == '\0');
    CHECK(gyro_sidecar_format_header(NULL, sizeof(out), 1000u) == -1);
    CHECK(gyro_sidecar_format_header(out, 0u, 1000u) == -1);
    CHECK(gyro_sidecar_format_header(out, 10u, 1000u) == -1);
    CHECK(out[0] == '\0');
}

static void test_ring(void)
{
    gyro_sidecar_ring ring;
    gyro_sidecar_ring_reset(&ring, 4u);
    CHECK(ring.capacity == 4u && ring.head == 0u && ring.tail == 0u &&
          ring.dropped == 0u);
    CHECK(gyro_sidecar_ring_count(&ring) == 0u);
    CHECK(!gyro_sidecar_ring_pop(&ring));
    CHECK(gyro_sidecar_ring_push(&ring));
    CHECK(gyro_sidecar_ring_push(&ring));
    CHECK(gyro_sidecar_ring_push(&ring));
    CHECK(gyro_sidecar_ring_count(&ring) == 3u);
    CHECK(!gyro_sidecar_ring_push(&ring));
    CHECK(ring.dropped == 1u);
    CHECK(gyro_sidecar_ring_count(&ring) == 3u);
    CHECK(gyro_sidecar_ring_pop(&ring));
    CHECK(gyro_sidecar_ring_count(&ring) == 2u);
    CHECK(gyro_sidecar_ring_push(&ring));
    CHECK(gyro_sidecar_ring_count(&ring) == 3u);
    CHECK(gyro_sidecar_ring_pop(&ring));
    CHECK(gyro_sidecar_ring_pop(&ring));
    CHECK(gyro_sidecar_ring_pop(&ring));
    CHECK(gyro_sidecar_ring_count(&ring) == 0u);
    CHECK(!gyro_sidecar_ring_pop(&ring));

    gyro_sidecar_ring_reset(&ring, 5u);
    CHECK(ring.dropped == 0u);
    for (unsigned i = 0u; i < 4u; ++i)
        CHECK(gyro_sidecar_ring_push(&ring));
    CHECK(gyro_sidecar_ring_count(&ring) == 4u);
    CHECK(!gyro_sidecar_ring_push(&ring));
    CHECK(ring.dropped == 1u);
    for (unsigned i = 0u; i < 4u; ++i)
        CHECK(gyro_sidecar_ring_pop(&ring));
    CHECK(gyro_sidecar_ring_count(&ring) == 0u);
    CHECK(ring.head == 4u && ring.tail == 4u);
    CHECK(gyro_sidecar_ring_push(&ring));
    CHECK(ring.head == 0u);
    CHECK(gyro_sidecar_ring_count(&ring) == 1u);
    CHECK(gyro_sidecar_ring_pop(&ring));
    CHECK(ring.tail == 0u);
    CHECK(gyro_sidecar_ring_count(&ring) == 0u);
    CHECK(gyro_sidecar_ring_push(&ring));
    CHECK(ring.head == 1u);
    CHECK(gyro_sidecar_ring_pop(&ring));
    CHECK(ring.tail == 1u);

    gyro_sidecar_ring_reset(&ring, 2u);
    CHECK(gyro_sidecar_ring_push(&ring));
    CHECK(gyro_sidecar_ring_count(&ring) == 1u);
    CHECK(!gyro_sidecar_ring_push(&ring));
    CHECK(gyro_sidecar_ring_count(&ring) == 1u);
    CHECK(gyro_sidecar_ring_pop(&ring));
    CHECK(gyro_sidecar_ring_count(&ring) == 0u);

    gyro_sidecar_ring_reset(&ring, 1u);
    CHECK(!gyro_sidecar_ring_push(&ring));
    CHECK(ring.dropped == 1u);
    CHECK(gyro_sidecar_ring_count(&ring) == 0u);
    gyro_sidecar_ring_reset(&ring, 0u);
    CHECK(!gyro_sidecar_ring_push(&ring));
    CHECK(!gyro_sidecar_ring_pop(&ring));
    CHECK(gyro_sidecar_ring_count(&ring) == 0u);

    gyro_sidecar_ring_reset(NULL, 4u);
    CHECK(!gyro_sidecar_ring_push(NULL));
    CHECK(!gyro_sidecar_ring_pop(NULL));
    CHECK(gyro_sidecar_ring_count(NULL) == 0u);

    gyro_sidecar_ring_reset(&ring, 17u);
    unsigned pushes = 0u;
    for (unsigned i = 0u; i < 500u; ++i) {
        if (gyro_sidecar_ring_push(&ring))
            ++pushes;
        if ((i % 5u) == 4u)
            CHECK(gyro_sidecar_ring_pop(&ring));
        CHECK(gyro_sidecar_ring_count(&ring) <= 16u);
    }
    CHECK(pushes + ring.dropped == 500u);
    while (gyro_sidecar_ring_pop(&ring))
        CHECK(gyro_sidecar_ring_count(&ring) <= 16u);
    CHECK(gyro_sidecar_ring_count(&ring) == 0u);
}

static void test_gating_and_ticks(void)
{
    CHECK(!gyro_sidecar_tick_allowed(0u, 0u));
    CHECK(!gyro_sidecar_tick_allowed(0u, 1u));
    CHECK(!gyro_sidecar_tick_allowed(1u, 0u));
    CHECK(gyro_sidecar_tick_allowed(1u, 1u));
    CHECK(gyro_sidecar_tick_allowed(2u, 9u));

    gyro_sidecar_gate gate = {1u, 1u, 1u, GYRO_MOVIE_LIVE};
    CHECK(gyro_sidecar_capture_allowed(&gate));
    gate.movie_state = GYRO_MOVIE_STARTING;
    CHECK(!gyro_sidecar_capture_allowed(&gate));
    gate.movie_state = GYRO_MOVIE_IDLE;
    CHECK(!gyro_sidecar_capture_allowed(&gate));
    gate.movie_state = GYRO_MOVIE_STOPPING;
    CHECK(!gyro_sidecar_capture_allowed(&gate));
    gate.movie_state = 4u;
    CHECK(!gyro_sidecar_capture_allowed(&gate));
    gate.movie_state = UINT32_MAX;
    CHECK(!gyro_sidecar_capture_allowed(&gate));
    gate.movie_state = GYRO_MOVIE_LIVE;
    gate.armed = 0u;
    CHECK(!gyro_sidecar_capture_allowed(&gate));
    gate.armed = 2u;
    gate.app_ready = 0u;
    CHECK(!gyro_sidecar_capture_allowed(&gate));
    gate.app_ready = 1u;
    gate.enabled = 0u;
    CHECK(!gyro_sidecar_capture_allowed(&gate));
    gate.enabled = 3u;
    CHECK(gyro_sidecar_capture_allowed(&gate));
    CHECK(!gyro_sidecar_capture_allowed(NULL));

    CHECK(gyro_sidecar_open_allowed(
        1u, 1u, 1, GYRO_MOVIE_LIVE, "A:\\DCIM\\DSC_1.~OV"));
    CHECK(gyro_sidecar_open_allowed(
        1u, 1u, 1, GYRO_MOVIE_STARTING, "A:\\DCIM\\DSC_1.~OV"));
    CHECK(gyro_sidecar_open_allowed(
        1u, 1u, 1, GYRO_MOVIE_STOPPING, "A:\\DCIM\\DSC_1.~OV"));
    CHECK(!gyro_sidecar_open_allowed(
        1u, 1u, 1, GYRO_MOVIE_IDLE, "A:\\DCIM\\DSC_1.~OV"));
    CHECK(!gyro_sidecar_open_allowed(
        0u, 1u, 1, GYRO_MOVIE_LIVE, "A:\\DCIM\\DSC_1.~OV"));
    CHECK(!gyro_sidecar_open_allowed(
        1u, 0u, 1, GYRO_MOVIE_LIVE, "A:\\DCIM\\DSC_1.~OV"));
    CHECK(!gyro_sidecar_open_allowed(
        1u, 1u, 0, GYRO_MOVIE_LIVE, "A:\\DCIM\\DSC_1.~OV"));
    CHECK(!gyro_sidecar_open_allowed(
        1u, 1u, 1, GYRO_MOVIE_LIVE, "A:\\DCIM\\DSC_1.txt"));
    CHECK(!gyro_sidecar_open_allowed(
        1u, 1u, 1, GYRO_MOVIE_LIVE, NULL));

    gyro_sidecar_tick_events ev =
        gyro_sidecar_tick_events_for(GYRO_MOVIE_IDLE, 0u);
    CHECK(ev.live == 0u && ev.started == 0u && ev.ended == 0u);
    ev = gyro_sidecar_tick_events_for(GYRO_MOVIE_STARTING, 0u);
    CHECK(ev.live == 1u && ev.started == 1u && ev.ended == 0u);
    ev = gyro_sidecar_tick_events_for(GYRO_MOVIE_STARTING, 1u);
    CHECK(ev.live == 1u && ev.started == 0u && ev.ended == 0u);
    ev = gyro_sidecar_tick_events_for(GYRO_MOVIE_LIVE, 0u);
    CHECK(ev.live == 1u && ev.started == 1u && ev.ended == 0u);
    ev = gyro_sidecar_tick_events_for(GYRO_MOVIE_LIVE, 1u);
    CHECK(ev.live == 1u && ev.started == 0u && ev.ended == 0u);
    ev = gyro_sidecar_tick_events_for(GYRO_MOVIE_IDLE, 1u);
    CHECK(ev.live == 0u && ev.started == 0u && ev.ended == 1u);
    ev = gyro_sidecar_tick_events_for(GYRO_MOVIE_STOPPING, 1u);
    CHECK(ev.live == 0u && ev.started == 0u && ev.ended == 1u);
    ev = gyro_sidecar_tick_events_for(GYRO_MOVIE_STOPPING, 0u);
    CHECK(ev.live == 0u && ev.started == 0u && ev.ended == 0u);
    ev = gyro_sidecar_tick_events_for(4u, 1u);
    CHECK(ev.live == 0u && ev.started == 0u && ev.ended == 1u);
    ev = gyro_sidecar_tick_events_for(UINT32_MAX, 0u);
    CHECK(ev.live == 0u && ev.started == 0u && ev.ended == 0u);
    ev = gyro_sidecar_tick_events_for(GYRO_MOVIE_LIVE, 7u);
    CHECK(ev.live == 1u && ev.started == 0u && ev.ended == 0u);
}

static void test_capture_and_timeline(void)
{
    gyro_sidecar_capture capture;
    gyro_sidecar_capture_init(&capture);
    CHECK(capture.capturing == 0u);
    CHECK(capture.samples == 0u);
    CHECK(capture.start_ticks == UINT64_MAX);
    CHECK(capture.tick_hz == 0u);

    CHECK(gyro_sidecar_capture_accept(&capture, 1000u, 24000000u));
    CHECK(capture.capturing == 1u);
    CHECK(capture.samples == 1u);
    CHECK(capture.start_ticks == 1000u);
    CHECK(capture.tick_hz == 24000000u);
    CHECK(gyro_sidecar_capture_accept(&capture, 2000u, 48000000u));
    CHECK(capture.capturing == 2u);
    CHECK(capture.samples == 2u);
    CHECK(capture.start_ticks == 1000u);
    CHECK(capture.tick_hz == 24000000u);

    gyro_sidecar_capture_reset(&capture);
    CHECK(capture.capturing == 0u);
    CHECK(capture.samples == 2u);
    CHECK(capture.start_ticks == UINT64_MAX);
    CHECK(capture.tick_hz == 0u);
    CHECK(gyro_sidecar_capture_accept(&capture, 5000u, 1000u));
    CHECK(capture.capturing == 1u);
    CHECK(capture.samples == 3u);
    CHECK(capture.start_ticks == 5000u);
    CHECK(capture.tick_hz == 1000u);

    capture.capturing = 0u;
    capture.start_ticks = 777u;
    capture.tick_hz = 0u;
    CHECK(gyro_sidecar_capture_accept(&capture, 999u, 42u));
    CHECK(capture.capturing == 1u);
    CHECK(capture.samples == 4u);
    CHECK(capture.start_ticks == 777u);
    CHECK(capture.tick_hz == 42u);

    gyro_sidecar_capture_init(&capture);
    CHECK(gyro_sidecar_capture_accept(&capture, 1u, UINT64_C(0x100000001)));
    CHECK(capture.tick_hz == 1u);
    CHECK(!gyro_sidecar_capture_accept(NULL, 1u, 2u));
    gyro_sidecar_capture_init(NULL);
    gyro_sidecar_capture_reset(NULL);

    uint64_t relative = 12345u;
    CHECK(gyro_sidecar_relative_ticks(1000u, 1000u, &relative));
    CHECK(relative == 0u);
    CHECK(gyro_sidecar_relative_ticks(1500u, 1000u, &relative));
    CHECK(relative == 500u);
    relative = 0xdeadu;
    CHECK(!gyro_sidecar_relative_ticks(999u, 1000u, &relative));
    CHECK(relative == 0xdeadu);
    CHECK(!gyro_sidecar_relative_ticks(1000u, UINT64_MAX, &relative));
    CHECK(relative == 0xdeadu);
    CHECK(!gyro_sidecar_relative_ticks(1000u, 1000u, NULL));
    CHECK(gyro_sidecar_relative_ticks(UINT64_MAX, 0u, &relative));
    CHECK(relative == UINT64_MAX);
    CHECK(!gyro_sidecar_relative_ticks(0u, 1u, &relative));
    CHECK(!gyro_sidecar_relative_ticks(UINT64_MAX, UINT64_MAX, &relative));
}

static void test_results_enable_stop_commit(void)
{
    gyro_sidecar_clip_results results = gyro_sidecar_clip_results_begin();
    CHECK(results.rows == 0u);
    CHECK(results.open_rc == GYRO_SIDECAR_RESULT_NONE);
    CHECK(results.write_rc == GYRO_SIDECAR_RESULT_NONE);
    CHECK(results.close_rc == GYRO_SIDECAR_RESULT_NONE);
    CHECK(results.commit_rc == GYRO_SIDECAR_RESULT_NONE);
    CHECK(results.last_result == 0u);

    uint32_t slot = 0xaau;
    CHECK(gyro_sidecar_record_io_result(&slot, 0u, 0u) == 0u);
    CHECK(slot == 0u);
    slot = 0xaau;
    CHECK(gyro_sidecar_record_io_result(&slot, 0u, UINT32_C(0x80000023)) ==
          UINT32_C(0x80000023));
    CHECK(slot == UINT32_C(0x80000023));
    slot = 0xbbu;
    CHECK(gyro_sidecar_record_io_result(&slot, UINT32_C(0x80000023),
                                        UINT32_C(0x80000024)) ==
          UINT32_C(0x80000023));
    CHECK(slot == UINT32_C(0x80000024));
    slot = 0xccu;
    CHECK(gyro_sidecar_record_io_result(&slot, UINT32_C(0x80000023), 0u) ==
          UINT32_C(0x80000023));
    CHECK(slot == 0u);
    CHECK(gyro_sidecar_record_io_result(NULL, 0u, 5u) == 5u);
    CHECK(gyro_sidecar_record_io_result(NULL, 7u, 5u) == 7u);
    CHECK(gyro_sidecar_record_io_result(NULL, 7u, 0u) == 7u);

    gyro_sidecar_enable_plan plan =
        gyro_sidecar_plan_enable(1, 0u, 0u, 0u);
    CHECK(plan.enabled == 0u);
    CHECK(plan.disarm_hook == 0u && plan.close_recording == 0u);
    CHECK(plan.reset_capture == 0u && plan.clear_path == 0u);
    CHECK(plan.reset_clip_results == 0u && plan.reset_last_live == 0u);
    CHECK(plan.reset_last_movie_state == 0u);
    plan = gyro_sidecar_plan_enable(1, 0u, 1u, 1u);
    CHECK(plan.enabled == 1u);
    CHECK(plan.disarm_hook == 0u && plan.close_recording == 0u);
    CHECK(plan.reset_capture == 0u && plan.clear_path == 0u);
    CHECK(plan.reset_last_live == 0u);
    plan = gyro_sidecar_plan_enable(2, 1u, 0u, 0u);
    CHECK(plan.enabled == 1u);
    CHECK(plan.disarm_hook == 0u && plan.close_recording == 0u);
    CHECK(plan.reset_capture == 1u && plan.clear_path == 1u);
    CHECK(plan.reset_clip_results == 1u && plan.reset_last_live == 1u);
    CHECK(plan.reset_last_movie_state == 1u);
    plan = gyro_sidecar_plan_enable(0, 1u, 1u, 1u);
    CHECK(plan.enabled == 0u);
    CHECK(plan.disarm_hook == 1u && plan.close_recording == 1u);
    CHECK(plan.reset_capture == 1u && plan.clear_path == 1u);
    CHECK(plan.reset_clip_results == 0u && plan.reset_last_live == 1u);
    CHECK(plan.reset_last_movie_state == 0u);
    plan = gyro_sidecar_plan_enable(0, 1u, 1u, 0u);
    CHECK(plan.enabled == 0u);
    CHECK(plan.disarm_hook == 1u && plan.close_recording == 0u);
    CHECK(plan.reset_capture == 1u && plan.clear_path == 1u);
    CHECK(plan.reset_last_live == 1u);
    plan = gyro_sidecar_plan_enable(0, 0u, 0u, 1u);
    CHECK(plan.enabled == 0u);
    CHECK(plan.disarm_hook == 1u && plan.close_recording == 0u);
    CHECK(plan.reset_capture == 1u && plan.clear_path == 1u);
    CHECK(plan.reset_last_live == 1u);

    gyro_sidecar_stop_plan stop = gyro_sidecar_plan_stop(
        "A:\\DCIM\\153_JXCZ\\DSC_3110.gcsv", 2u, 1000u, 24000000u);
    CHECK(stop.status == GYRO_SIDECAR_STOP_READY);
    CHECK(strcmp(stop.path, "A:\\DCIM\\153_JXCZ\\DSC_3110.gcsv") == 0);
    CHECK(strcmp(stop.temp, "A:\\DCIM\\153_JXCZ\\DSC_3110.tmp") == 0);
    CHECK(stop.header_length == 118u);
    CHECK(strcmp(stop.header, EXPECTED_HEADER_24M) == 0);
    stop = gyro_sidecar_plan_stop(
        "A:\\DCIM\\153_JXCZ\\DSC_3111.GCSV", 1u, 0u, 1u);
    CHECK(stop.status == GYRO_SIDECAR_STOP_READY);
    CHECK(strcmp(stop.path, "A:\\DCIM\\153_JXCZ\\DSC_3111.GCSV") == 0);
    CHECK(strcmp(stop.temp, "A:\\DCIM\\153_JXCZ\\DSC_3111.tmp") == 0);
    CHECK(strstr(stop.header, "tscale,0.000000000000000\n") != NULL);
    stop = gyro_sidecar_plan_stop(
        "A:\\DCIM\\153_JXCZ\\DSC_3110.gcsv", 1u, 777u, 1000u);
    CHECK(stop.status == GYRO_SIDECAR_STOP_READY);
    CHECK(strstr(stop.header, "tscale,0.001000000000000\n") != NULL);

    stop = gyro_sidecar_plan_stop(NULL, 1u, 0u, 1000u);
    CHECK(stop.status == GYRO_SIDECAR_STOP_NO_PATH);
    stop = gyro_sidecar_plan_stop("", 1u, 0u, 1000u);
    CHECK(stop.status == GYRO_SIDECAR_STOP_NO_PATH);
    stop = gyro_sidecar_plan_stop(
        "A:\\DCIM\\DSC_3110.tmp", 1u, 0u, 1000u);
    CHECK(stop.status == GYRO_SIDECAR_STOP_BAD_TEMP);
    stop = gyro_sidecar_plan_stop(
        "A:\\DCIM\\DSC_3110.gcsvx", 1u, 0u, 1000u);
    CHECK(stop.status == GYRO_SIDECAR_STOP_BAD_TEMP);
    stop = gyro_sidecar_plan_stop(
        "A:\\DCIM\\DSC_3110.gcsv", 0u, UINT64_MAX, 0u);
    CHECK(stop.status == GYRO_SIDECAR_STOP_NO_ORIGIN);
    stop = gyro_sidecar_plan_stop(
        "A:\\DCIM\\DSC_3110.gcsv", 0u, 1u, 0u);
    CHECK(stop.status == GYRO_SIDECAR_STOP_NO_SAMPLES);
    stop = gyro_sidecar_plan_stop(
        "A:\\DCIM\\DSC_3110.gcsv", 1u, 1u, 0u);
    CHECK(stop.status == GYRO_SIDECAR_STOP_NO_RATE);

    char too_long[GYRO_SIDECAR_PATH_MAX + 8];
    memset(too_long, 'd', sizeof(too_long));
    too_long[0] = 'A';
    too_long[1] = ':';
    too_long[2] = '/';
    too_long[96] = '\0';
    memcpy(too_long + 91u, ".gcsv", 5u);
    CHECK(strlen(too_long) == 96u);
    stop = gyro_sidecar_plan_stop(too_long, 1u, 0u, 1000u);
    CHECK(stop.status == GYRO_SIDECAR_STOP_NO_PATH);

    CHECK(gyro_sidecar_close_succeeded(1, 0u));
    CHECK(!gyro_sidecar_close_succeeded(0, 0u));
    CHECK(!gyro_sidecar_close_succeeded(1, 1u));
    CHECK(!gyro_sidecar_close_succeeded(0, UINT32_C(0x80000024)));
    CHECK(!gyro_sidecar_close_succeeded(1, UINT32_C(0x80000024)));

    uint32_t clips_done = 0u;
    CHECK(gyro_sidecar_commit_clip(1, &clips_done) == 0);
    CHECK(clips_done == 1u);
    CHECK(gyro_sidecar_commit_clip(1, &clips_done) == 0);
    CHECK(clips_done == 2u);
    CHECK(gyro_sidecar_commit_clip(0, &clips_done) == -1);
    CHECK(clips_done == 2u);
    CHECK(gyro_sidecar_commit_clip(1, NULL) == 0);
    CHECK(gyro_sidecar_commit_clip(0, NULL) == -1);
}

static uint32_t b_word(int32_t offset)
{
    return UINT32_C(0x14000000) |
           ((uint32_t)offset & UINT32_C(0x03ffffff));
}

static void test_route(void)
{
    const uint64_t site = UINT64_C(0x40010000);
    const uint64_t veneer_begin = UINT64_C(0x40020000);
    const uint64_t veneer_end = UINT64_C(0x40024000);
    const uint64_t stock_target = UINT64_C(0x40010028);
    uint64_t target = 0u;

    CHECK(gyro_sidecar_decode_branch(b_word(0), site, &target));
    CHECK(target == site);
    CHECK(gyro_sidecar_decode_branch(b_word(0x10), site, &target));
    CHECK(target == UINT64_C(0x40010040));
    CHECK(gyro_sidecar_decode_branch(b_word(-0x10), site, &target));
    CHECK(target == UINT64_C(0x4000ffc0));
    CHECK(gyro_sidecar_decode_branch(b_word(-1), site, &target));
    CHECK(target == UINT64_C(0x4000fffc));
    CHECK(gyro_sidecar_decode_branch(b_word(0x01ffffff), site, &target));
    CHECK(target == UINT64_C(0x4800fffc));
    CHECK(gyro_sidecar_decode_branch(b_word(-0x02000000), site, &target));
    CHECK(target == UINT64_C(0x38010000));
    CHECK(gyro_sidecar_decode_branch(b_word(0x02000000), site, &target));
    CHECK(target == UINT64_C(0x38010000));

    CHECK(!gyro_sidecar_decode_branch(UINT32_C(0x94000000),
                                      site, &target));
    CHECK(gyro_sidecar_decode_branch(UINT32_C(0x15000000),
                                     site, &target));
    CHECK(target == UINT64_C(0x44010000));
    CHECK(!gyro_sidecar_decode_branch(UINT32_C(0x54000000),
                                      site, &target));
    CHECK(!gyro_sidecar_decode_branch(UINT32_C(0x14000000) |
                                      UINT32_C(0x80000000), site, &target));
    CHECK(!gyro_sidecar_decode_branch(0u, site, &target));
    CHECK(!gyro_sidecar_decode_branch(b_word(0), site, NULL));

    CHECK(gyro_sidecar_route_target_ok(b_word(0x4000), site, stock_target,
                                       veneer_begin, veneer_end));
    CHECK(gyro_sidecar_route_target_ok(b_word(0x4040), site, stock_target,
                                       veneer_begin, veneer_end));
    CHECK(gyro_sidecar_route_target_ok(b_word(0x4fff), site, stock_target,
                                       veneer_begin, veneer_end));
    CHECK(!gyro_sidecar_route_target_ok(b_word(0x5000), site, stock_target,
                                        veneer_begin, veneer_end));
    CHECK(!gyro_sidecar_route_target_ok(b_word(0x3fff), site, stock_target,
                                        veneer_begin, veneer_end));
    CHECK(!gyro_sidecar_route_target_ok(b_word(0x0a), site, stock_target,
                                        veneer_begin, veneer_end));
    CHECK(!gyro_sidecar_route_target_ok(b_word(0x4000), site, veneer_begin,
                                        veneer_begin, veneer_end));
    CHECK(!gyro_sidecar_route_target_ok(b_word(0), site, stock_target,
                                        veneer_begin, veneer_end));

    const uint64_t high_site = UINT64_C(0x40030000);
    CHECK(gyro_sidecar_route_target_ok(b_word(-0x4000), high_site,
                                       stock_target,
                                       veneer_begin, veneer_end));
    CHECK(!gyro_sidecar_route_target_ok(b_word(-0x4001), high_site,
                                        stock_target,
                                        veneer_begin, veneer_end));
    CHECK(!gyro_sidecar_route_target_ok(UINT32_C(0x94000000) |
                                        UINT32_C(0x4000), site,
                                        stock_target,
                                        veneer_begin, veneer_end));

    gyro_sidecar_route_plan plan =
        gyro_sidecar_plan_route(0, 1, 1, 1, 1u);
    CHECK(plan.result == 0 && plan.hook_armed == 0u &&
          plan.route_installed == 0u);
    plan = gyro_sidecar_plan_route(1, 0, 1, 1, 1u);
    CHECK(plan.result == -1 && plan.hook_armed == 0u &&
          plan.route_installed == 1u);
    plan = gyro_sidecar_plan_route(1, 1, 0, 1, 1u);
    CHECK(plan.result == -1 && plan.hook_armed == 0u &&
          plan.route_installed == 1u);
    plan = gyro_sidecar_plan_route(1, 1, 1, 0, 1u);
    CHECK(plan.result == -1 && plan.hook_armed == 0u &&
          plan.route_installed == 0u);
    plan = gyro_sidecar_plan_route(1, 1, 1, 1, 0u);
    CHECK(plan.result == 0 && plan.hook_armed == 1u &&
          plan.route_installed == 1u);
    plan = gyro_sidecar_plan_route(2, 3, 4, 5, 0u);
    CHECK(plan.result == 0 && plan.hook_armed == 1u &&
          plan.route_installed == 1u);
}

static void test_open_and_retry(void)
{
    gyro_sidecar_open_plan plan =
        gyro_sidecar_plan_open_reply(0, 0, UINT64_C(0x123456789abc), 1000u);
    CHECK(plan.outcome == GYRO_SIDECAR_OPEN_ACCEPT);
    CHECK(plan.binding == UINT64_C(0x123456789abc));
    CHECK(plan.error == 0);
    CHECK(plan.retry_at_ms == 0u);

    plan = gyro_sidecar_plan_open_reply(-7, 1, 0u, 1000u);
    CHECK(plan.outcome == GYRO_SIDECAR_OPEN_RETRY);
    CHECK(plan.binding == 0u);
    CHECK(plan.error == -7);
    CHECK(plan.retry_at_ms == 6000u);

    plan = gyro_sidecar_plan_open_reply(-7, 1, 55u, 1000u);
    CHECK(plan.outcome == GYRO_SIDECAR_OPEN_ERROR);
    CHECK(plan.error == -7);
    CHECK(plan.binding == 0u);
    CHECK(plan.retry_at_ms == 0u);

    plan = gyro_sidecar_plan_open_reply(0, 0, 0u, 1000u);
    CHECK(plan.outcome == GYRO_SIDECAR_OPEN_ERROR);
    CHECK(plan.error == GYRO_SIDECAR_OPEN_ERR_NO_BINDING);
    CHECK(plan.binding == 0u);

    plan = gyro_sidecar_plan_open_reply(-5, 0, 0u, 1000u);
    CHECK(plan.outcome == GYRO_SIDECAR_OPEN_ERROR);
    CHECK(plan.error == -5);
    plan = gyro_sidecar_plan_open_reply(-5, 0, 9u, 1000u);
    CHECK(plan.outcome == GYRO_SIDECAR_OPEN_ERROR);
    CHECK(plan.error == -5);
    CHECK(plan.binding == 0u);

    CHECK(gyro_sidecar_retry_due(0u, 0u));
    CHECK(!gyro_sidecar_retry_due(5999u, 6000u));
    CHECK(gyro_sidecar_retry_due(6000u, 6000u));
    CHECK(gyro_sidecar_retry_due(6001u, 6000u));
    CHECK(!gyro_sidecar_retry_due(0u, UINT32_MAX));
    CHECK(gyro_sidecar_retry_due(UINT32_MAX, UINT32_MAX));
}

static void put_le32(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)(value & UINT32_C(0xff));
    out[1] = (uint8_t)((value >> 8) & UINT32_C(0xff));
    out[2] = (uint8_t)((value >> 16) & UINT32_C(0xff));
    out[3] = (uint8_t)((value >> 24) & UINT32_C(0xff));
}

static void put_status(uint8_t *out, uint32_t clips_done, uint32_t rows,
                       uint32_t recording, uint32_t last_error)
{
    put_le32(out + 0u, clips_done);
    put_le32(out + 4u, rows);
    put_le32(out + 8u, recording);
    put_le32(out + 12u, last_error);
}

static void test_status_reply_and_text(void)
{
    uint8_t payload[32];
    memset(payload, 0xaa, sizeof(payload));
    put_status(payload, 3u, 42u, 1u, 0u);
    gyro_sidecar_status_reply reply =
        gyro_sidecar_status_from_reply(1, payload, 16u);
    CHECK(reply.available == 1);
    CHECK(reply.auto_delay == GYRO_SIDECAR_STATUS_DELAY);
    CHECK(reply.status.clips_done == 3u);
    CHECK(reply.status.rows == 42u);
    CHECK(reply.status.recording == 1u);
    CHECK(reply.status.last_error == 0u);

    memset(payload, 0, sizeof(payload));
    reply = gyro_sidecar_status_from_reply(1, payload, 16u);
    CHECK(reply.available == 1);
    CHECK(reply.status.clips_done == 0u && reply.status.rows == 0u);
    CHECK(reply.status.recording == 0u && reply.status.last_error == 0u);
    CHECK(reply.auto_delay == 64u);

    put_status(payload, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX);
    reply = gyro_sidecar_status_from_reply(1, payload, 32u);
    CHECK(reply.available == 1);
    CHECK(reply.status.clips_done == UINT32_MAX);
    CHECK(reply.status.rows == UINT32_MAX);
    CHECK(reply.status.recording == UINT32_MAX);
    CHECK(reply.status.last_error == UINT32_MAX);

    memset(payload, 0, sizeof(payload));
    payload[0] = 1u;
    payload[4] = 2u;
    payload[8] = 3u;
    payload[12] = 4u;
    reply = gyro_sidecar_status_from_reply(1, payload, 16u);
    CHECK(reply.available == 1);
    CHECK(reply.status.clips_done == 1u);
    CHECK(reply.status.rows == 2u);
    CHECK(reply.status.recording == 3u);
    CHECK(reply.status.last_error == 4u);

    put_status(payload, 9u, 10u, 11u, 12u);
    reply = gyro_sidecar_status_from_reply(0, payload, 16u);
    CHECK(reply.available == 0);
    CHECK(reply.auto_delay == 64u);
    CHECK(reply.status.clips_done == 0u && reply.status.rows == 0u);
    CHECK(reply.status.recording == 0u && reply.status.last_error == 0u);
    reply = gyro_sidecar_status_from_reply(1, payload, 15u);
    CHECK(reply.available == 0);
    CHECK(reply.auto_delay == 64u);
    reply = gyro_sidecar_status_from_reply(1, payload, 0u);
    CHECK(reply.available == 0);
    reply = gyro_sidecar_status_from_reply(1, NULL, 16u);
    CHECK(reply.available == 0);
    reply = gyro_sidecar_status_from_reply(1, NULL, 0u);
    CHECK(reply.available == 0);

    char text[64];
    reply.available = 0;
    reply.auto_delay = 64u;
    int length = gyro_sidecar_format_status_text(text, sizeof(text), &reply);
    CHECK(length == 24);
    CHECK(strcmp(text, TEXT_UNAVAILABLE) == 0);
    CHECK(gyro_sidecar_format_status_text(text, 25u, &reply) == 24);
    CHECK(gyro_sidecar_format_status_text(text, 24u, &reply) == -1);
    CHECK(text[0] == '\0');

    reply = gyro_sidecar_status_from_reply(1, payload, 16u);
    CHECK(reply.status.last_error == 12u);
    length = gyro_sidecar_format_status_text(text, sizeof(text), &reply);
    CHECK(length == (int)strlen(TEXT_WRITE_ERROR_PREFIX) + 2);
    CHECK(strcmp(text, TEXT_WRITE_ERROR_PREFIX "12") == 0);

    put_status(payload, 5u, 7u, 1u,
               UINT32_C(0x80000023));
    reply = gyro_sidecar_status_from_reply(1, payload, 16u);
    length = gyro_sidecar_format_status_text(text, sizeof(text), &reply);
    CHECK(length == 23);
    CHECK(strcmp(text, TEXT_WRITE_ERROR_PREFIX "2147483683") == 0);
    put_status(payload, 5u, 7u, 1u, UINT32_MAX);
    reply = gyro_sidecar_status_from_reply(1, payload, 16u);
    length = gyro_sidecar_format_status_text(text, sizeof(text), &reply);
    CHECK(length == 23);
    CHECK(strcmp(text, TEXT_WRITE_ERROR_PREFIX "4294967295") == 0);
    CHECK(gyro_sidecar_format_status_text(text, 24u, &reply) == 23);
    CHECK(gyro_sidecar_format_status_text(text, 23u, &reply) == -1);

    put_status(payload, 0u, 0u, 0u, 0u);
    reply = gyro_sidecar_status_from_reply(1, payload, 16u);
    length = gyro_sidecar_format_status_text(text, sizeof(text), &reply);
    CHECK(length == 26);
    CHECK(strcmp(text, TEXT_EXPORTED_PREFIX "0" TEXT_CLIP_SEPARATOR "0") == 0);

    put_status(payload, 12u, 345u, 1u, 0u);
    reply = gyro_sidecar_status_from_reply(1, payload, 16u);
    length = gyro_sidecar_format_status_text(text, sizeof(text), &reply);
    CHECK(length == 29);
    CHECK(strcmp(text, TEXT_RECORDING_PREFIX "12"
                 TEXT_CLIP_SEPARATOR "345") == 0);
    CHECK(gyro_sidecar_format_status_text(text, 30u, &reply) == 29);
    CHECK(gyro_sidecar_format_status_text(text, 29u, &reply) == -1);
    CHECK(text[0] == '\0');

    put_status(payload, UINT32_MAX, UINT32_MAX, 1u, 0u);
    reply = gyro_sidecar_status_from_reply(1, payload, 16u);
    length = gyro_sidecar_format_status_text(text, sizeof(text), &reply);
    CHECK(length == 44);
    CHECK(strcmp(text, TEXT_RECORDING_PREFIX "4294967295"
                 TEXT_CLIP_SEPARATOR "4294967295") == 0);
    CHECK(gyro_sidecar_format_status_text(text, 45u, &reply) == 44);
    CHECK(gyro_sidecar_format_status_text(text, 44u, &reply) == -1);

    put_status(payload, 3u, 4u, 0u, 0u);
    reply = gyro_sidecar_status_from_reply(1, payload, 16u);
    reply.available = 0;
    CHECK(gyro_sidecar_format_status_text(text, sizeof(text), &reply) == 24);
    CHECK(strcmp(text, TEXT_UNAVAILABLE) == 0);

    CHECK(gyro_sidecar_format_status_text(NULL, sizeof(text), &reply) == -1);
    CHECK(gyro_sidecar_format_status_text(text, 0u, &reply) == -1);
    CHECK(gyro_sidecar_format_status_text(text, sizeof(text), NULL) == -1);
}

static void test_ui_and_poll(void)
{
    gyro_sidecar_ui_plan plan = gyro_sidecar_plan_ui_event(1, 1);
    CHECK(plan.submit_status == 1);
    CHECK(plan.refresh_ui == 0);
    CHECK(plan.reset_auto_delay == 1);
    plan = gyro_sidecar_plan_ui_event(1, 0);
    CHECK(plan.submit_status == 0);
    CHECK(plan.refresh_ui == 1);
    CHECK(plan.reset_auto_delay == 0);
    plan = gyro_sidecar_plan_ui_event(0, 1);
    CHECK(plan.submit_status == 0);
    CHECK(plan.refresh_ui == 1);
    CHECK(plan.reset_auto_delay == 0);
    plan = gyro_sidecar_plan_ui_event(0, 0);
    CHECK(plan.submit_status == 0);
    CHECK(plan.refresh_ui == 1);
    CHECK(plan.reset_auto_delay == 0);
    plan = gyro_sidecar_plan_ui_event(7, 9);
    CHECK(plan.submit_status == 1);
    CHECK(plan.refresh_ui == 0);
    CHECK(plan.reset_auto_delay == 1);

    uint32_t delay = 0u;
    CHECK(gyro_sidecar_poll_step(&delay) ==
          GYRO_SIDECAR_POLL_SUBMIT_STATUS);
    CHECK(delay == 0u);
    CHECK(gyro_sidecar_poll_step(&delay) ==
          GYRO_SIDECAR_POLL_SUBMIT_STATUS);
    delay = 1u;
    CHECK(gyro_sidecar_poll_step(&delay) == GYRO_SIDECAR_POLL_WAIT);
    CHECK(delay == 0u);
    CHECK(gyro_sidecar_poll_step(&delay) ==
          GYRO_SIDECAR_POLL_SUBMIT_STATUS);
    delay = 64u;
    for (unsigned i = 0u; i < 64u; ++i) {
        CHECK(gyro_sidecar_poll_step(&delay) == GYRO_SIDECAR_POLL_WAIT);
        CHECK(delay == 63u - i);
    }
    CHECK(gyro_sidecar_poll_step(&delay) ==
          GYRO_SIDECAR_POLL_SUBMIT_STATUS);
    delay = UINT32_MAX;
    CHECK(gyro_sidecar_poll_step(&delay) == GYRO_SIDECAR_POLL_WAIT);
    CHECK(delay == UINT32_MAX - 1u);
    CHECK(gyro_sidecar_poll_step(&delay) == GYRO_SIDECAR_POLL_WAIT);
    CHECK(delay == UINT32_MAX - 2u);
    CHECK(gyro_sidecar_poll_step(NULL) == GYRO_SIDECAR_POLL_WAIT);

    delay = 64u;
    plan = gyro_sidecar_plan_ui_event(1, 1);
    if (plan.reset_auto_delay)
        delay = 0u;
    CHECK(delay == 0u);
    CHECK(gyro_sidecar_poll_step(&delay) ==
          GYRO_SIDECAR_POLL_SUBMIT_STATUS);
}

int main(void)
{
    test_movie_file();
    test_paths();
    test_format_row();
    test_format_header();
    test_ring();
    test_gating_and_ticks();
    test_capture_and_timeline();
    test_results_enable_stop_commit();
    test_route();
    test_open_and_retry();
    test_status_reply_and_text();
    test_ui_and_poll();
    printf("gyro_sidecar host tests: %lu/%lu passed\n",
           (unsigned long)(checks - failures),
           (unsigned long)checks);
    return failures ? 1 : 0;
}
