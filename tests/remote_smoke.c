/* Smoke test of the remote API against a running engine (CI). Plain C on purpose: checks the C ABI. */
#include <stdio.h>
#include <string.h>

#include "soundbar/sb_remote.h"

int main(void) {
    float v = 0.0f;
    char label[64];
    if (sb_remote_login() != SB_REMOTE_OK) { printf("login failed\n"); return 1; }
    printf("remote API %s\n", sb_remote_version());
    if (sb_remote_set_float("Strip(0).Gain", -6.0f) != SB_REMOTE_OK) return 2;
    if (sb_remote_get_float("strip[0].gain", &v) != SB_REMOTE_OK || v != -6.0f) { printf("gain %f\n", v); return 3; }
    if (sb_remote_set_string("Strip(0).Label", "Mic") != SB_REMOTE_OK) return 4;
    if (sb_remote_get_string("strip[0].label", label, (int)sizeof label) != SB_REMOTE_OK || strcmp(label, "Mic") != 0) return 5;
    if (sb_remote_script("Bus(0).Mute = 1; Bus(0).Mute = 0") != SB_REMOTE_OK) return 6;
    if (sb_remote_get_float("nonsense.value", &v) != SB_REMOTE_UNKNOWN_PARAMETER) return 7;
    if (sb_remote_get_level(1, 0, 0, &v) != SB_REMOTE_OK) return 8;
    sb_remote_logout();
    printf("remote API ok\n");
    return 0;
}
