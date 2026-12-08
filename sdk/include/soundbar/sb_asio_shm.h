/* Shared memory between the SoundBar engine and the virtual ASIO driver (soundbar_asio64.dll).
 * The engine creates it; the driver opens it when a DAW starts the driver.
 *   to_daw:   the first virtual bus (B1), written by the engine every mix cycle → ASIO inputs of the DAW
 *   from_daw: the DAW's ASIO outputs → mixed into the first virtual input strip
 * The engine clock drives both directions: the engine signals the tick event after every cycle and
 * the driver calls bufferSwitch as soon as a full buffer is available. Rings hold SB_ASIO_RING frames. */
#ifndef SOUNDBAR_SB_ASIO_SHM_H
#define SOUNDBAR_SB_ASIO_SHM_H

#include <stdint.h>

#define SB_ASIO_SHM_PREFIX L"Local\\SoundBarAsio3Client"
#define SB_ASIO_TICK_PREFIX L"Local\\SoundBarAsio3Tick"
#define SB_ASIO_INSERT_SHM_PREFIX L"Local\\SoundBarAsio3Insert"
#define SB_ASIO_INSERT_TICK_PREFIX L"Local\\SoundBarAsio3InsertTick"
#define SB_ASIO_CLIENTS 4
#define SB_ASIO_MAGIC 0x53414253u /* "SBAS" */
#define SB_ASIO_VERSION 2u
#define SB_ASIO_CH 8
#define SB_ASIO_RING 16384

typedef struct SbAsioShm {
    uint32_t magic;
    uint32_t version;
    uint32_t sample_rate;
    uint32_t channels;
    volatile int64_t engine_pos; /* frames written into to_daw (total) */
    volatile int64_t daw_pos;    /* frames written into from_daw (total) */
    volatile int32_t daw_active; /* 1 while a DAW runs the driver */
    volatile int32_t owner_pid; /* an individual driver instance owns this slot */
    int32_t reserved[6];
    float to_daw[SB_ASIO_CH][SB_ASIO_RING];
    float from_daw[SB_ASIO_CH][SB_ASIO_RING];
} SbAsioShm;

#endif
