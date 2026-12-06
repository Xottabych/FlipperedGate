#pragma once

#include "../subghz_gate_scanner.h"
#include "cc1101_ext.h"

typedef struct {
    uint32_t freq_hz;
} FreqEntry;

/* Frequency tables per band */
extern const FreqEntry freq_table_all[];
extern const uint8_t   freq_table_all_count;
extern const FreqEntry freq_table_433[];
extern const uint8_t   freq_table_433_count;
extern const FreqEntry freq_table_315[];
extern const uint8_t   freq_table_315_count;

/* Put the radio on the first frequency and start listening (call before the timer). */
void freq_scanner_start(AppState* app);
void freq_scanner_stop(AppState* app);
/* One scan step: read RSSI on the current frequency, hop when the dwell time is
 * over. Returns true when RSSI is above the threshold (caller starts a capture).
 * MAIN THREAD ONLY: it talks to the radio, which must never happen from the
 * FuriTimer thread. The timer only posts AppCustomEventScanTick. */
bool freq_scanner_tick(AppState* app);
