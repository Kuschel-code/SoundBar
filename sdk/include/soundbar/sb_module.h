/*
 * SoundBar – interface for audio modules of apps (C ABI).
 *
 * An audio module is a DLL with exactly one exported function sb_module_get().
 * The engine loads it through the AppHost (core/include/sb/apphost.hpp), checks the ABI, app ID
 * and version against the app's manifest and registers the node types.
 *
 * Real-time rules for process(): no allocation, no locks, no system calls,
 * no logging. create/destroy/prepare never run on the audio thread.
 *
 * Specification: docs/apps.md, section 8.1.
 */
#ifndef SOUNDBAR_SB_MODULE_H
#define SOUNDBAR_SB_MODULE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SB_MODULE_ABI 1u

/* Where a node type may be inserted (bit mask). */
enum {
    SB_SLOT_STRIP = 1u,     /* module in an input channel */
    SB_SLOT_BUS = 2u,       /* module in a bus */
    SB_SLOT_SOURCE = 4u,    /* own source, e.g. soundboard */
    SB_SLOT_SINK = 8u,      /* own sink, e.g. replay buffer */
    SB_SLOT_ANALYZER = 16u  /* read only, e.g. spectrum */
};

/* Engine functions for modules. Valid from create() until destroy(). */
typedef struct sb_host {
    uint32_t abi;
    void* user;
    void (*log)(void* user, int level, const char* message);   /* not on the audio thread */
} sb_host;

typedef struct sb_process_ctx {
    const float* const* in;    /* frames samples per channel */
    float* const* out;
    uint32_t frames;
    uint32_t channels;
    const float* params;       /* values of the parameter scope, smoothed by the engine */
    uint64_t sample_time;      /* running sample time of the engine clock */
} sb_process_ctx;

typedef struct sb_node_type {
    const char* id;            /* unique within the app, e.g. "deesser" */
    const char* name;          /* display name (English) */
    uint32_t slot;             /* SB_SLOT_* */
    const char* params_scope;  /* parameter scope, e.g. "strip[].deesser" */
    void* (*create)(const sb_host* host);
    void (*destroy)(void* self);
    int (*prepare)(void* self, double sample_rate, uint32_t max_frames, uint32_t channels); /* 0 = ok */
    void (*process)(void* self, const sb_process_ctx* ctx);
    uint32_t (*latency)(void* self);  /* Samples */
    void (*reset)(void* self);
} sb_node_type;

typedef struct sb_module_info {
    uint32_t abi;              /* SB_MODULE_ABI the module was built with */
    const char* app_id;        /* must match the app ID in the manifest */
    const char* version;       /* must match the app version in the manifest */
    uint32_t node_type_count;
    const sb_node_type* node_types;
} sb_module_info;

typedef const sb_module_info* (*sb_module_get_fn)(uint32_t host_abi);

#if defined(_WIN32)
#define SB_MODULE_EXPORT __declspec(dllexport)
#else
#define SB_MODULE_EXPORT __attribute__((visibility("default")))
#endif

/* In the DLL:  SB_MODULE_EXPORT const sb_module_info* sb_module_get(uint32_t host_abi) { … }
 * Return NULL if host_abi is not supported. */

#ifdef __cplusplus
}
#endif

#endif /* SOUNDBAR_SB_MODULE_H */
