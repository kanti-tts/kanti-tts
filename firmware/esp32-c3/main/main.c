/* SPDX-License-Identifier: Apache-2.0
 * Kanti Tiny on an ESP32-C3. A computer sends a line of text, the chip makes the speech and sends the samples back while it works.
 * With "Play through a speaker" switched on in menuconfig the board also plays each finished sentence, and says one when it starts.
 *
 * It listens on the USB port of the chip and on UART0 (boards with a USB-serial chip) and answers on the one that asked. listen.py is the other end.
 *   To the board:    the text and a line feed. An empty line asks for "R".
 *   From the board:  A5 'K' 'T' 5A | type u8 | length u16 | payload | crc32 of type, length and payload. Little endian.
 *     R ready (JSON)   S started (the text as the board got it)   A sound (number of the first sample u32, then 16-bit samples)
 *     P progress (JSON)   D done (JSON)   E error (text)   L system message (text) */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "driver/uart.h"
#include "driver/usb_serial_jtag.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_idf_version.h"
#include "esp_log.h"
#include "esp_rom_crc.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "kt.h"
#include "speaker.h"

#define SEED 0x5EED1234u            /* the seed of test/expected.txt */
#define LINE 512                    /* the longest text, in bytes */
#define PIECE 768                   /* samples in one frame */
#define STACK 9216
#define CHIP_RAM (384 * 1024)       /* 400 KB, of which 16 KB are the flash cache */
#ifdef CONFIG_KANTI_SPEAKER
#define SPEAKER 1
#else
#define SPEAKER 0
#endif

typedef enum { NONE, SERIAL, USB } port_t;
static port_t s_port;               /* who gets the answers */
static SemaphoreHandle_t s_tx;

/* ---- frames */
static void out(const uint8_t *p, size_t n) {
    if (s_port == SERIAL) uart_write_bytes(UART_NUM_0, p, n);
    while (n && s_port == USB) {
        const int k = usb_serial_jtag_write_bytes(p, n > 1024 ? 1024 : n, pdMS_TO_TICKS(1000));
        if (k <= 0) return;         /* nobody reads. The computer sees a broken frame */
        p += k; n -= (size_t)k;
    }
}
static void frame(char type, const void *a, size_t na, const void *b, size_t nb) {
    static uint8_t f[7 + 4 + 2 * PIECE + 4];
    const size_t n = na + nb;
    if (s_port == NONE || n > sizeof f - 11) return;
    xSemaphoreTake(s_tx, portMAX_DELAY);
    memcpy(f, "\xA5KT\x5A", 4); f[4] = (uint8_t)type; f[5] = (uint8_t)n; f[6] = (uint8_t)(n >> 8);
    if (na) memcpy(f + 7, a, na);
    if (nb) memcpy(f + 7 + na, b, nb);
    const uint32_t crc = esp_rom_crc32_le(0, f + 4, 3 + n);
    memcpy(f + 7 + n, &crc, 4);
    out(f, 11 + n);
    xSemaphoreGive(s_tx);
}
static void text(char type, const char *t) { frame(type, t, strlen(t), NULL, 0); }
static int system_message(const char *fmt, va_list v) {
    char t[200]; const int n = vsnprintf(t, sizeof t, fmt, v);
    if (n > 0 && xSemaphoreGetMutexHolder(s_tx) != xTaskGetCurrentTaskHandle()) text('L', t);
    return n;
}
static void ready(void) {
    char j[160];
    snprintf(j, sizeof j, "{\"program\":\"kanti-c3 1.0\",\"idf\":\"%s\",\"speaker\":%s,\"ram_most_used\":%u}", esp_get_idf_version(), SPEAKER ? "true" : "false",
             (unsigned)(CHIP_RAM - heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)));
    text('R', j);
}

/* ---- one sentence */
static int16_t s_piece[PIECE];
static uint32_t s_made, s_fill, s_sum;
static int64_t s_start, s_told, s_paused;
static const char *s_bad;           /* what went wrong on the way to the speaker */

static void flush(void) {
    const uint32_t first = s_made - s_fill;
    if (!s_fill) return;
    frame('A', &first, 4, s_piece, s_fill * 2);
    if (SPEAKER && !s_bad) s_bad = speaker_keep(s_piece, (int)s_fill);
    s_fill = 0;
}
static void sink(const int16_t *pcm, int n, void *user) {       /* the voice calls this with up to 192 samples */
    (void)user;
    for (int i = 0; i < n; i++) {
        const uint16_t v = (uint16_t)pcm[i];
        s_sum = (s_sum ^ (v & 255u)) * 16777619u; s_sum = (s_sum ^ (v >> 8)) * 16777619u;       /* the checksum of kanti.c */
        s_piece[s_fill++] = pcm[i]; s_made++;
        if (s_fill == PIECE) flush();
    }
}
void kt_tick(int done, int total) {                             /* the voice calls this many times a second */
    const int64_t now = esp_timer_get_time();
    if (now - s_told >= 2000000) {
        char j[64]; s_told = now;
        snprintf(j, sizeof j, "{\"ms\":%u,\"done\":%d,\"of\":%d}", (unsigned)((now - s_start) / 1000), done, total);
        text('P', j);
    }
    if (now - s_paused >= 1000000) { s_paused = now; vTaskDelay(1); }       /* the idle task runs and feeds the watchdog */
}
static void say(const char *line) {
    char j[200];
    text('S', line);
    s_made = s_fill = 0; s_sum = 2166136261u; s_bad = SPEAKER ? speaker_open() : NULL;
    vTaskDelay(1);
    s_start = s_told = s_paused = esp_timer_get_time();
    const int r = kt_say(line, SEED, sink, NULL);
    flush();
    const unsigned ms = (unsigned)((esp_timer_get_time() - s_start) / 1000);
    if (r <= 0) { text('E', "this text could not be spoken"); return; }
    if (SPEAKER && !s_bad) s_bad = speaker_check(s_sum);
    snprintf(j, sizeof j, "{\"samples\":%u,\"checksum\":%u,\"ms\":%u,\"ram_most_used\":%u,\"stack_used\":%u}", (unsigned)s_made, (unsigned)s_sum, ms,
             (unsigned)(CHIP_RAM - heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)), (unsigned)(STACK - uxTaskGetStackHighWaterMark(NULL)));
    text('D', j);
    if (SPEAKER && !s_bad) s_bad = speaker_play();
    if (s_bad) { char e[120]; snprintf(e, sizeof e, "speaker: %s", s_bad); text('E', e); }
}

/* ---- lines in */
static char s_line[2][LINE + 1];
static size_t s_len[2];
static bool listen(port_t p) {      /* true if anything came */
    uint8_t b[64]; char *const l = s_line[p == USB]; size_t *const n = &s_len[p == USB];
    const int got = p == USB ? usb_serial_jtag_read_bytes(b, sizeof b, 0) : uart_read_bytes(UART_NUM_0, b, sizeof b, 0);
    for (int i = 0; i < got; i++) {
        if (b[i] == '\r') continue;
        if (b[i] != '\n') { if (*n <= LINE) l[(*n)++] = (char)b[i]; continue; }
        const size_t len = *n; *n = 0; s_port = p;
        if (len > LINE) { text('E', "this text is too long: 512 characters at most"); continue; }
        l[len] = 0;
        if (len) say(l); else ready();
    }
    return got > 0;
}
static void kanti(void *user) {
    (void)user;
    if (SPEAKER) say("Hello, I am Kanti.");
    for (;;) if (!listen(SERIAL) && !listen(USB)) vTaskDelay(1);
}

void app_main(void) {
    const uart_config_t uc = {.baud_rate = 115200, .data_bits = UART_DATA_8_BITS, .parity = UART_PARITY_DISABLE, .stop_bits = UART_STOP_BITS_1, .flow_ctrl = UART_HW_FLOWCTRL_DISABLE, .source_clk = UART_SCLK_DEFAULT};
    usb_serial_jtag_driver_config_t ju = {.tx_buffer_size = 2048, .rx_buffer_size = 1024};
    s_tx = xSemaphoreCreateMutex();
    ESP_ERROR_CHECK(uart_driver_install(UART_NUM_0, 1024, 2048, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(UART_NUM_0, &uc));
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&ju));
    esp_log_set_vprintf(system_message);
    ESP_ERROR_CHECK(xTaskCreate(kanti, "kanti", STACK, NULL, 5, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
}
