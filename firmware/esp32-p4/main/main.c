/* SPDX-License-Identifier: Apache-2.0
 * Kanti Tiny on an ESP32-P4: speaks test/sentences.txt on both cores, prints number, samples and checksum like "kanti --lines", then the speed. */
#include <stdio.h>
#include <string.h>
#include "esp_chip_info.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "kt.h"

void kt_dual_start(void);               /* engine/kt_dual_freertos.c */
extern const char lines[] __asm__("_binary_sentences_txt_start");

static void checksum(const int16_t *pcm, int n, void *user) {
    uint32_t *sum = user;
    for (int i = 0; i < n; i++) { const uint16_t v = (uint16_t)pcm[i]; *sum = (*sum ^ (v & 255u)) * 16777619u; *sum = (*sum ^ (v >> 8)) * 16777619u; }
}
static void speak(void *user) {
    static char line[512]; int i = 0; int64_t work = 0, made = 0; (void)user;
    vTaskDelay(pdMS_TO_TICKS(2000));    /* time for the monitor to connect */
    kt_dual_start(); kt_init();
    for (const char *p = lines; *p;) {
        const size_t n = strcspn(p, "\r\n"); uint32_t sum = 2166136261u;
        memcpy(line, p, n < sizeof line ? n : sizeof line - 1); line[n < sizeof line ? n : sizeof line - 1] = 0; p += n; p += strspn(p, "\r\n");
        const int64_t t0 = esp_timer_get_time();
        const int samples = kt_say(line, 0x5EED1234u, checksum, &sum);
        work += esp_timer_get_time() - t0; made += samples;
        printf("%d %d %u\n", ++i, samples, (unsigned)sum);
    }
    esp_chip_info_t chip; esp_chip_info(&chip);
#ifdef KT_PIE_P4
    const char *how = "vector unit";
#else
    const char *how = "plain C";
#endif
    printf("speed: %.3f seconds of work for each second of speech (%.1f s for %.1f s), %s, %d MHz, chip v%d.%d\n", (double)work / 1e6 / ((double)made / 24000), (double)work / 1e6,
           (double)made / 24000, how, CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ, chip.revision / 100, chip.revision % 100);
    printf("internal RAM: %u bytes free at the lowest point, largest free block %u, stack never used %u\n", (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
           (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL), (unsigned)uxTaskGetStackHighWaterMark(NULL));
    vTaskDelete(NULL);
}
void app_main(void) { xTaskCreatePinnedToCore(speak, "kanti", 12288, NULL, 5, NULL, 0); }
