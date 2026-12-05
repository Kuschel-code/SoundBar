/* Smoke test of the remote API against a running engine (CI). Plain C on purpose: checks the C ABI. */
#include <stdio.h>
#include <string.h>

#include "soundbar/sb_remote.h"

#define STEP(n, cond)                                              \
    do {                                                           \
        if (!(cond)) {                                             \
            fprintf(stderr, "remote smoke: step %d failed: %s\n", n, #cond); \
            sb_remote_logout();                                    \
            return n;                                              \
        }                                                          \
    } while (0)

int main(void) {
    float v = 0.0f;
    char label[64];
    int r = 0;
    setvbuf(stdout, NULL, _IONBF, 0);
    r = sb_remote_login();
    if (r != SB_REMOTE_OK) { fprintf(stderr, "login failed: %d\n", r); return 1; }
    printf("remote API %s\n", sb_remote_version());
    STEP(2, sb_remote_set_float("Strip(0).Gain", -6.0f) == SB_REMOTE_OK);
    STEP(3, sb_remote_get_float("strip[0].gain", &v) == SB_REMOTE_OK && v == -6.0f);
    STEP(4, sb_remote_set_string("Strip(0).Label", "Mic") == SB_REMOTE_OK);
    STEP(5, sb_remote_get_string("strip[0].label", label, (int)sizeof label) == SB_REMOTE_OK && strcmp(label, "Mic") == 0);
    STEP(6, sb_remote_script("Bus(0).Mute = 1; Bus(0).Mute = 0") == SB_REMOTE_OK);
    STEP(7, sb_remote_get_float("nonsense.value", &v) == SB_REMOTE_UNKNOWN_PARAMETER);
    STEP(8, sb_remote_get_level(1, 0, 0, &v) == SB_REMOTE_OK);
    sb_remote_logout();
    printf("remote API ok\n");
    return 0;
}
