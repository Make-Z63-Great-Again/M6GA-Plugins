/* "camera.power.status" version 1: how much battery is left, and a floor below which the Port starts no card write of
 * its own. A service a Port offers to portable modules.
 *
 * Reading changes nothing in the camera. The floor concerns only files that Fenestra and its modules write: the
 * camera's own functions, a write that has begun, and removing or renaming files are never affected. */
#ifndef PORT_POWER_STATUS_H
#define PORT_POWER_STATUS_H
#include <stdint.h>

#define PORT_POWER_SERVICE "camera.power.status"
#define PORT_POWER_VERSION 1u

enum {
    PORT_POWER_READ = 1u,       /* no data          -> PortPowerInfo in the reply's data */
    PORT_POWER_FLOOR            /* PortPowerFloor   -> PortPowerInfo; one floor per module, gone when the module stops */
};

enum {                          /* PortPowerInfo.source */
    PORT_POWER_UNKNOWN,         /* the camera has reported nothing yet, or something this Port does not know */
    PORT_POWER_BATTERY,
    PORT_POWER_EXTERNAL         /* an adapter in the battery's place */
};
enum {                          /* PortPowerInfo.flags */
    PORT_POWER_EXHAUSTED = 1u,  /* the camera itself counts the battery as empty and refuses functions of its own */
    PORT_POWER_HOLD_FILES = 2u, /* now below the highest floor: modules' new files are refused */
    PORT_POWER_HOLD_SETTINGS = 4u /* a floor is set and the battery is exhausted: settings are not saved either */
};
#define PORT_POWER_NO_PERCENT 0xffffffffu
#define PORT_POWER_FLOOR_MAX 50u

typedef struct {
    uint32_t abi, bytes;        /* 1, sizeof(PortPowerInfo) */
    uint32_t source;
    uint32_t percent;           /* 0..100 as in the camera's battery page; PORT_POWER_NO_PERCENT unless source is BATTERY */
    uint32_t flags;
    uint32_t floor;             /* the highest floor of all modules, 0: none */
    uint32_t refused;           /* new files and settings refused since the camera was switched on */
    uint32_t reserved;
} PortPowerInfo;

/* percent 0: no floor; 1..PORT_POWER_FLOOR_MAX: hold below this percentage */
typedef struct { uint32_t percent, reserved; } PortPowerFloor;

_Static_assert(sizeof(PortPowerInfo) == 32u, "camera.power.status info");
_Static_assert(sizeof(PortPowerFloor) == 8u, "camera.power.status floor");
#endif
