#include "noise_filter_policy.h"

/* Low cut 24 Hz (Q 1.0) and four notches at the camera's own noise lines.
 * Values by ShuGuangP, M6GA-Fenestra pull request 67. */
const int32_t k_noise_filter_cascade[NOISE_FILTER_STAGES][NOISE_FILTER_COEFFICIENTS] = {
    {1072055197, -2144110394, 1072055197, -2144105104, 1070373860}, /*   24.0   Hz low cut */
    {1072578741, -2145142226, 1072578741, -2145142226, 1071415658}, /*   28.812 Hz, Q 1.739 */
    {1073165085, -2146210610, 1073165085, -2146210610, 1072588346}, /*   80.635 Hz, Q 9.82 */
    {1072065380, -2143686310, 1072065380, -2143686310, 1070388937}, /*  155.55  Hz, Q 6.51 */
    {1065785425, -2082141309, 1065785425, -2082141309, 1057829025}, /* 1648.4   Hz, Q 14.34 */
};

int noise_filter_needs_set(uint32_t writable, uint32_t active)
{
    return writable == 1u && active == 0u;
}
