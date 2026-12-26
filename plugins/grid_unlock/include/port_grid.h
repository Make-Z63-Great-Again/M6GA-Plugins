/* camera.display.grid v1: session-only framing grid override & native d16/g17 unlock (no NVM/Flash writes). */
#ifndef FENESTRA_PORT_GRID_H
#define FENESTRA_PORT_GRID_H
#include <stdint.h>

#define GRID_NAME    "camera.display.grid"
#define GRID_VERSION 1u

enum { GRID_STATUS = 1u, GRID_SET = 2u, GRID_SET_UNLOCK = 3u };
enum { GRID_READY = 0u, GRID_TAKEN = 1u, GRID_FAILED = 2u };
enum { GRID_COUNT = 9u, GRID_OFF = 0xffu };

typedef struct {
    uint32_t photo;
    uint32_t video;
} GridSet;

typedef struct {
    uint32_t enable;
    uint32_t photo;
    uint32_t video;
    uint32_t reserved;
} GridUnlock;

typedef struct {
    uint32_t photo;
    uint32_t video;
    uint32_t reason;
    uint32_t unlocked;
} GridStatus;

#endif
