/* facereg: the comparison and the rule for "this is somebody we know", with drawn faces (portable/face_draw.h). */
#include <stdio.h>
#include <stdlib.h>
#include "people.h"
#include "portable/face_draw.h"

static int passed, total;
#define CHECK(c) do { ++total; if (c) ++passed; else printf("FAIL line %d: %s\n", __LINE__, #c); } while (0)

enum { N = 100 };
static uint8_t img[N * N];
static double at[4];
static void view(const Person_drawn *p, double hard, double turn, double eyes)
{
    View v = new_view(hard);
    v.roll += turn;
    draw(p, &v, img, N, N, N / 2, N / 2 - 8 * cos(turn), eyes, at);
}
static FacePicture pic(void)
{
    const FacePicture q = {img, N, N, (int32_t)lround(at[0] * 16), (int32_t)lround(at[1] * 16), (int32_t)lround(at[2] * 16), (int32_t)lround(at[3] * 16)};
    return q;
}
static uint32_t look_at(const Person_drawn *p, double hard, double turn, FacePrint *f)
{
    view(p, hard, turn, 18);
    const FacePicture q = pic();
    return face_print(&q, f);
}

static void model(void)
{
    static FacePrint a, b;
    draw_seed = 4242;
    const Person_drawn p = new_person(1), other = new_person(1);
    CHECK(look_at(&p, 0, 0, &a) == FACE_GOOD && face_score(&a, &a) >= 999);
    CHECK(look_at(&p, .5, 0, &b) == FACE_GOOD && face_score(&a, &b) > FACE_SAME && face_score(&a, &b) == face_score(&b, &a));
    for (int k = 1; k < 4; ++k) CHECK(look_at(&p, .5, k * 1.5707963, &b) == FACE_GOOD && face_score(&a, &b) > FACE_SAME);
    CHECK(look_at(&other, .5, 0, &b) == FACE_GOOD && face_score(&a, &b) < FACE_SAME);
    /* half the light and an offset change next to nothing */
    view(&p, 0, 0, 18);
    FacePicture q = pic();
    for (int i = 0; i < N * N; ++i) img[i] = (uint8_t)(img[i] / 2 + 30);
    CHECK(face_print(&q, &b) == FACE_GOOD && face_score(&a, &b) > 900);
    /* what is refused */
    q.right_x = q.left_x + 100; q.right_y = q.left_y; CHECK(face_print(&q, &b) == FACE_SMALL);
    q = pic(); q.left_x = -3000; q.right_x = -2700; CHECK(face_print(&q, &b) == FACE_CUT);
    q = pic(); q.left_x = INT32_MIN / 2; q.right_x = INT32_MAX / 2; CHECK(face_print(&q, &b) != FACE_GOOD);
    q = pic(); memset(img, 77, sizeof img); CHECK(face_print(&q, &b) == FACE_FLAT);
    q.width = q.height = 1; CHECK(face_print(&q, &b) == FACE_CUT);
    static FacePrint none; CHECK(face_score(&none, &a) == 0 && face_score(&none, &none) == 0);
}

static void file(void)
{
    static People p;
    CHECK(!people_valid(&p, sizeof p) && !people_count(&p));
    p.person[2].prints = 3; p.person[2].print[1].v[7] = 9;
    people_seal(&p); CHECK(people_valid(&p, sizeof p) && people_count(&p) == 1u && !people_valid(&p, sizeof p - 1u));
    p.person[2].print[1].v[7] = 8; CHECK(!people_valid(&p, sizeof p));
    people_seal(&p); p.model = FACE_MODEL + 1u; CHECK(!people_valid(&p, sizeof p));
    p.person[1].prints = PRINTS_MAX + 1u; people_seal(&p); CHECK(!people_valid(&p, sizeof p));
}

/* two registered, three in the picture; every look is a new view */
static void rule(void)
{
    static People p; static Track t[TRACKS_MAX]; static FacePrint f;
    int right = 0, wrong = 0, unsure = 0, strangers = 0;
    draw_seed = 777;
    for (int round = 0; round < 40; ++round) {
        Person_drawn d[4];
        memset(&p, 0, sizeof p); memset(t, 0, sizeof t);
        for (int i = 0; i < 4; ++i) d[i] = new_person(1);
        for (int i = 0; i < 2; ++i) for (int k = 0; k < 12 && p.person[i].prints < PRINTS_MAX; ++k) if (look_at(&d[i], .8, 0, &f) == FACE_GOOD) (void)person_add(&p.person[i], &f);
        for (int l = 0; l < 6; ++l) {
            for (int i = 0; i < 3; ++i) if (look_at(&d[i + 1], .8, 0, &f) == FACE_GOOD) track_add(track_find(t, i, 100u + (unsigned)i), &p, &f);
            tracks_judge(t, &p);
            if (l < (int)LOOKS_NEEDED - 1) CHECK(!t[0].who && track_state(&t[0], &p) == TRACK_NEW);
        }
        if (t[0].who == 2u) ++right; else if (t[0].who) ++wrong; else ++unsure;
        strangers += (t[1].who != 0u) + (t[2].who != 0u);     /* while the other registered one is not there */
        int twice = 0; for (int i = 0; i < 3; ++i) for (int k = 0; k < i; ++k) twice |= t[i].who && t[i].who == t[k].who;
        CHECK(!twice);
    }
    printf("rule: right %d, wrong %d, unsure %d of 40; %d of 80 strangers taken for somebody known\n", right, wrong, unsure, strangers);
    CHECK(right >= 24 && wrong <= 1 && strangers <= 12);
    /* a number given to somebody else starts from nothing */
    Track *a = track_find(t, 0, 100u); CHECK(a->looks && track_find(t, 0, 100u) == a);
    a = track_find(t, 0, 500u); CHECK(a && !a->looks && !a->who && track_mean(a, 0) == -1000);
    for (int i = 0; i < 40; ++i) (void)track_find(t, 9, 1000u + (unsigned)i);
    CHECK(!track_find(t, 9, 5000u));
}
int main(void)
{
    model(); file(); rule();
    printf("facereg people: %d/%d passed\n", passed, total);
    return passed != total;
}
