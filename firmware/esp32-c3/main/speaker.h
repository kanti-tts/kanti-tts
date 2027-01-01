/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
/* A finished sentence in the flash partition "sound", then out through an I2S amplifier. */
const char *speaker_open(void);                         /* before a sentence. All of these give NULL, or what went wrong */
const char *speaker_keep(const int16_t *pcm, int n);    /* the next samples; n even */
const char *speaker_check(uint32_t checksum);           /* does the flash hold what the voice made? */
const char *speaker_play(void);                         /* returns when the sentence has been played */
