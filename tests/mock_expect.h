#ifndef MOCK_EXPECT_H
#define MOCK_EXPECT_H
#include <stdint.h>
/* the old whole-picture code with the settings in MOCK_SET, in place; 1 when it works on this picture */
int mock_expect(uint8_t *y, uint8_t *c, uint32_t stride, uint32_t w, uint32_t h, uint32_t flags, uint32_t posture);
#endif
