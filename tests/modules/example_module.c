/* Beispiel-Audio-Modul für Tests: ein Verstärker-Knoten für Kanäle (App "kw.example", Version 1.0.0). */
#include <klangwerk/kw_module.h>
#include <stdlib.h>

typedef struct gain_node {
    float gain;
} gain_node;

static void* gain_create(const kw_host* host) {
    gain_node* n = (gain_node*)calloc(1, sizeof *n);
    (void)host;
    if (n != NULL) n->gain = 1.0f;
    return n;
}

static void gain_destroy(void* self) { free(self); }

static int gain_prepare(void* self, double sample_rate, uint32_t max_frames, uint32_t channels) {
    (void)self;
    (void)sample_rate;
    (void)max_frames;
    return channels > 0 ? 0 : -1;
}

static void gain_process(void* self, const kw_process_ctx* ctx) {
    const gain_node* n = (const gain_node*)self;
    const float g = ctx->params != NULL ? ctx->params[0] : n->gain;
    uint32_t c, i;
    for (c = 0; c < ctx->channels; ++c)
        for (i = 0; i < ctx->frames; ++i) ctx->out[c][i] = ctx->in[c][i] * g;
}

static uint32_t gain_latency(void* self) {
    (void)self;
    return 0;
}

static void gain_reset(void* self) { (void)self; }

static const kw_node_type node_types[] = {
    {"example_gain", "Beispiel-Verstärkung", KW_SLOT_STRIP, "strip[].example", gain_create, gain_destroy, gain_prepare,
     gain_process, gain_latency, gain_reset},
};

static const kw_module_info info = {KW_MODULE_ABI, "kw.example", "1.0.0", 1, node_types};

KW_MODULE_EXPORT const kw_module_info* kw_module_get(uint32_t host_abi) {
    return host_abi == KW_MODULE_ABI ? &info : NULL;
}
