/* SPDX-License-Identifier: Apache-2.0
 * The C3 needs about 6 seconds of work for each second of speech, so a sentence is finished first and played then.
 * It waits in flash: one second of sound is 48 KB, and only about 97 KB of RAM is free. */
#include "speaker.h"
#include "sdkconfig.h"
#ifdef CONFIG_KANTI_SPEAKER
#include "driver/i2s_std.h"
#include "esp_partition.h"

#define RATE 48000      /* twice the rate of the voice: the MAX98357A does not list 24 kHz */
#define SECTOR 4096
#define PART 256        /* samples read at a time */

static const esp_partition_t *s_flash;
static uint32_t s_at, s_erased;     /* bytes */

const char *speaker_open(void) {
    if (!s_flash) s_flash = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, 0x40, "sound");
    s_at = s_erased = 0;
    return s_flash ? NULL : "the flash partition \"sound\" is missing";
}

const char *speaker_keep(const int16_t *pcm, int n) {
    const uint32_t bytes = (uint32_t)n * 2;
    if (!s_flash || bytes > s_flash->size - s_at) return "the sentence is too long for the flash partition \"sound\"";
    while (s_erased < s_at + bytes) {
        if (esp_partition_erase_range(s_flash, s_erased, SECTOR)) return "the flash could not be erased";
        s_erased += SECTOR;
    }
    if (esp_partition_write(s_flash, s_at, pcm, bytes)) return "the flash could not be written";
    s_at += bytes;
    return NULL;
}

const char *speaker_check(uint32_t checksum) {
    uint8_t b[PART * 2]; uint32_t sum = 2166136261u;
    for (uint32_t at = 0; at < s_at;) {
        const uint32_t n = s_at - at < sizeof b ? s_at - at : sizeof b;
        if (esp_partition_read(s_flash, at, b, n)) return "the flash could not be read";
        for (uint32_t i = 0; i < n; i++) sum = (sum ^ b[i]) * 16777619u;
        at += n;
    }
    return sum == checksum ? NULL : "the flash gave back other samples than it was given";
}

const char *speaker_play(void) {
    int16_t in[PART], out[4 * PART]; int16_t last = 0; const char *bad = NULL; i2s_chan_handle_t ch = NULL;
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    cc.auto_clear = true;                               /* silence, not the last samples again, when nothing new comes */
    const i2s_std_config_t sc = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {.mclk = I2S_GPIO_UNUSED, .bclk = CONFIG_KANTI_PIN_BCLK, .ws = CONFIG_KANTI_PIN_LRC, .dout = CONFIG_KANTI_PIN_DIN, .din = I2S_GPIO_UNUSED},
    };
    if (i2s_new_channel(&cc, &ch, NULL)) return "the I2S port could not be opened";
    if (i2s_channel_init_std_mode(ch, &sc) || i2s_channel_enable(ch)) { i2s_del_channel(ch); return "the I2S port could not be started"; }
    for (uint32_t at = 0; at < s_at + RATE / 5 && !bad;) {     /* the sentence, then 0.2 s of silence, so that its end is out before the port closes */
        const uint32_t left = at < s_at ? s_at - at : 0, n = left < sizeof in ? left : sizeof in;
        for (int i = 0; i < PART; i++) in[i] = 0;
        if (n && esp_partition_read(s_flash, at, in, n)) { bad = "the flash could not be read"; break; }
        for (int i = 0; i < PART; i++) {                /* one sample between two, the same on both sides */
            out[4 * i] = out[4 * i + 1] = (int16_t)((last + in[i]) / 2);
            out[4 * i + 2] = out[4 * i + 3] = last = in[i];
        }
        size_t done = 0;
        if (i2s_channel_write(ch, out, sizeof out, &done, 1000) || done != sizeof out) bad = "the I2S port did not take the sound";
        at += sizeof in;
    }
    i2s_channel_disable(ch); i2s_del_channel(ch);
    return bad;
}
#else
const char *speaker_open(void) { return NULL; }
const char *speaker_keep(const int16_t *pcm, int n) { (void)pcm; (void)n; return NULL; }
const char *speaker_check(uint32_t checksum) { (void)checksum; return NULL; }
const char *speaker_play(void) { return NULL; }
#endif
