#pragma once
#include <stdint.h>

// UDP port cameras broadcast on and controller listens to
#define CAMERA_ANNOUNCE_PORT 4210

// Packet header magic – used to reject stray UDP traffic
#define CAMERA_ANNOUNCE_MAGIC ((uint16_t)0xCAFE)

// Bump this when the CameraAnnouncement layout changes so both sides
// can detect version mismatches before reading stale fields.
#define CAMERA_PROTO_VERSION ((uint8_t)1)

// battery_pct sentinel: camera is mains-powered / battery unknown
#define BATTERY_WIRED ((uint8_t)255)

/**
 * Camera announcement packet – broadcast by every camera periodically.
 *
 * Layout (little-endian, packed, 22 bytes):
 *   Offset  Size  Field
 *   ------  ----  -----------------------------------
 *   0       2     magic        (CAMERA_ANNOUNCE_MAGIC)
 *   2       1     version      (CAMERA_PROTO_VERSION)
 *   3       16    camera_id    (null-terminated ASCII)
 *   19      1     battery_pct  (0-100, 255 = wired/N/A)
 *   20      2     web_port     (camera HTTP interface port)
 *
 * To add new fields: append them after web_port and bump CAMERA_PROTO_VERSION.
 * Receivers must ignore packets whose version they don't understand.
 */
#pragma pack(push, 1)
typedef struct
{
    uint16_t magic;      // always CAMERA_ANNOUNCE_MAGIC
    uint8_t version;     // always CAMERA_PROTO_VERSION
    char camera_id[16];  // unique camera name, null-terminated
    uint8_t battery_pct; // 0-100  or  BATTERY_WIRED
    uint16_t web_port;   // HTTP port for camera's own web interface
} CameraAnnouncement;
#pragma pack(pop)
