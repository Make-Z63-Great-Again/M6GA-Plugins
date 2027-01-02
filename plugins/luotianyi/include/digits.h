#ifndef LUOTIANYI_DIGITS_H
#define LUOTIANYI_DIGITS_H
#include "fenestra_scene.h"

static const uint32_t sb_cut[100] = {7919357,7058135,6290569,5606476,4996777,4453382,3969081,3537447,3152753,2809894,2504321,2231978,1989253,1772924,1580120,1408283,1255134,1118639,996988,888567,791936,705814,629057,560648,499678,445339,396909,353745,315276,280990,250433,223198,198926,177293,158012,140829,125514,111864,99699,88857,79194,70582,62906,56065,49968,44534,39691,35375,31528,28099,25044,22320,19893,17730,15802,14083,12552,11187,9970,8886,7920,7059,6291,5607,4997,4454,3970,3538,3153,2810,2505,2232,1990,1773,1581,1409,1256,1119,997,889,792,706,630,561,500,446,397,354,316,281,251,224,199,178,159,141,126,112,100,89};

static unsigned attenuation(uint32_t amp){
    unsigned lo=0,hi=100;
    while(lo<hi){
        unsigned m=(lo+hi)/2;
        if(amp>=sb_cut[m])hi=m;else lo=m+1;
    }
    return lo;
}
static FxSceneCommand sb_list[3];
static FxSceneSubmission sb_frame(unsigned l,unsigned r){
    sb_list[0]=(FxSceneCommand){FX_SCENE_CLEAR,0,0,0,FX_SCENE_CLEAR_TRANSPARENT,0};
    sb_list[1]=(FxSceneCommand){0x5304u,0,0,(uint16_t)l,0,0};
    sb_list[2]=(FxSceneCommand){0x5304u,0,0,(uint16_t)r,0,0};
    return (FxSceneSubmission){FX_SCENE_ABI,sizeof(FxSceneSubmission),FX_SCENE_GLOBAL_PAGE,1024,682,3,(uintptr_t)sb_list};
}
#endif
