/* PC test only: one number for the state of the running game. SPDX-License-Identifier: GPL-2.0-or-later */
#include "doomstat.h"
#include "p_local.h"
extern int prndindex;
unsigned long long pc_state(void)
{
    unsigned long long h = 14695981039346656037ull; thinker_t *t; int n = 0;
#define ADD(v) h = (h ^ (unsigned)(v)) * 1099511628211ull
    ADD(gametic); ADD(gamestate); ADD(prndindex); ADD(leveltime);
    if (gamestate != GS_LEVEL || !thinkercap.next) return h;
    for (t = thinkercap.next; t != &thinkercap; t = t->next, ++n)
        if (t->function.acp1 == (actionf_p1)P_MobjThinker) {
            mobj_t *m = (mobj_t *)t;
            ADD(m->x); ADD(m->y); ADD(m->z); ADD(m->angle); ADD(m->health); ADD(m->type); ADD(m->tics); ADD(m->momx); ADD(m->momy); ADD(m->momz);
        }
    ADD(n);
    return h;
}
