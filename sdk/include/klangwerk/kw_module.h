/*
 * KlangWerk – Schnittstelle für Audio-Module von Apps (C-ABI).
 *
 * Ein Audio-Modul ist eine DLL mit genau einer exportierten Funktion kw_module_get().
 * Die Engine lädt sie über den AppHost (core/include/kw/apphost.hpp), prüft ABI, App-ID
 * und Version gegen das Manifest der App und registriert die Knotentypen.
 *
 * Echtzeitregeln für process(): keine Allokation, keine Sperren, keine Systemaufrufe,
 * kein Logging. create/destroy/prepare laufen nie im Audio-Thread.
 *
 * Spezifikation: docs/apps.md, Abschnitt 8.1.
 */
#ifndef KLANGWERK_KW_MODULE_H
#define KLANGWERK_KW_MODULE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KW_MODULE_ABI 1u

/* Wo ein Knotentyp eingehängt werden darf (Bitmaske). */
enum {
    KW_SLOT_STRIP = 1u,     /* Modul in einem Eingangskanal */
    KW_SLOT_BUS = 2u,       /* Modul in einem Bus */
    KW_SLOT_SOURCE = 4u,    /* eigene Quelle, z. B. Soundboard */
    KW_SLOT_SINK = 8u,      /* eigene Senke, z. B. Replay-Puffer */
    KW_SLOT_ANALYZER = 16u  /* nur lesend, z. B. Spektrum */
};

/* Funktionen der Engine für Module. Gültig von create() bis destroy(). */
typedef struct kw_host {
    uint32_t abi;
    void* user;
    void (*log)(void* user, int level, const char* message);   /* nicht im Audio-Thread */
} kw_host;

typedef struct kw_process_ctx {
    const float* const* in;    /* je Kanal frames Samples */
    float* const* out;
    uint32_t frames;
    uint32_t channels;
    const float* params;       /* Werte des Parameterbereichs, von der Engine geglättet */
    uint64_t sample_time;      /* fortlaufende Samplezeit des Engine-Takts */
} kw_process_ctx;

typedef struct kw_node_type {
    const char* id;            /* eindeutig innerhalb der App, z. B. "deesser" */
    const char* name;          /* Anzeigename */
    uint32_t slot;             /* KW_SLOT_* */
    const char* params_scope;  /* Parameterbereich, z. B. "strip[].deesser" */
    void* (*create)(const kw_host* host);
    void (*destroy)(void* self);
    int (*prepare)(void* self, double sample_rate, uint32_t max_frames, uint32_t channels); /* 0 = gut */
    void (*process)(void* self, const kw_process_ctx* ctx);
    uint32_t (*latency)(void* self);  /* Samples */
    void (*reset)(void* self);
} kw_node_type;

typedef struct kw_module_info {
    uint32_t abi;              /* KW_MODULE_ABI, mit dem das Modul gebaut wurde */
    const char* app_id;        /* muss zur App-ID im Manifest passen */
    const char* version;       /* muss zur App-Version im Manifest passen */
    uint32_t node_type_count;
    const kw_node_type* node_types;
} kw_module_info;

typedef const kw_module_info* (*kw_module_get_fn)(uint32_t host_abi);

#if defined(_WIN32)
#define KW_MODULE_EXPORT __declspec(dllexport)
#else
#define KW_MODULE_EXPORT __attribute__((visibility("default")))
#endif

/* In der DLL:  KW_MODULE_EXPORT const kw_module_info* kw_module_get(uint32_t host_abi) { … }
 * NULL zurückgeben, wenn host_abi nicht unterstützt wird. */

#ifdef __cplusplus
}
#endif

#endif /* KLANGWERK_KW_MODULE_H */
