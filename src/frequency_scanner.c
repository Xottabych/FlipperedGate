#include "frequency_scanner.h"
#include <furi_hal_subghz.h>
#include <lib/subghz/devices/cc1101_configs.h>

/* ── Frequency tables ────────────────────────────────────────────────────── */

const FreqEntry freq_table_all[] = {
    {315000000}, {390000000}, {418000000},
    {433075000}, {433920000}, {434420000}, {434775000},
    {868350000}, {868950000}, {915000000},
};
const uint8_t freq_table_all_count = 10;

const FreqEntry freq_table_433[] = {
    {433075000}, {433420000}, {433920000}, {434420000}, {434775000},
};
const uint8_t freq_table_433_count = 5;

const FreqEntry freq_table_868[] = {
    {868300000}, {868350000}, {868950000},
};
const uint8_t freq_table_868_count = 3;

const FreqEntry freq_table_315[] = {
    {315000000}, {318000000}, {390000000}, {418000000},
};
const uint8_t freq_table_315_count = 4;

/* ── Internal helpers ────────────────────────────────────────────────────── */

static void scanner_select_table(AppState* app, const FreqEntry** table, uint8_t* count) {
    switch(app->freq_range) {
    case FreqRange_433:
        *table = freq_table_433;
        *count = freq_table_433_count;
        break;
    case FreqRange_315:
        *table = freq_table_315;
        *count = freq_table_315_count;
        break;
    case FreqRange_All:
    default:
        *table = freq_table_all;
        *count = freq_table_all_count;
        break;
    }
}

/* ── Public API ─────────────────────────────────────────────────────────── */

void freq_scanner_init(AppState* app) {
    app->freq_index  = 0;
    app->current_rssi = -120;

    const FreqEntry* table;
    uint8_t count;
    scanner_select_table(app, &table, &count);

    uint32_t start_freq_hz;
    if(app->scan_mode == ScanModeFixed) {
        start_freq_hz = app->fixed_freq_hz;
    } else {
        start_freq_hz = table[0].freq_hz;
    }

    if(app->antenna_mode == AntennaInternal) {
        /* The preset is what makes GD0 output the demodulated pulse stream
         * (IOCFG0=0x0D) and sets OOK/2-FSK. furi_hal_subghz_load_custom_preset()
         * resets the radio itself. Without it the radio stays in its factory
         * packet mode, RSSI works but async RX never sees a pulse. */
        furi_hal_subghz_load_custom_preset(
            (app->modulation == ModFSK) ?
                subghz_device_cc1101_preset_2fsk_dev47_6khz_async_regs :
                subghz_device_cc1101_preset_ook_650khz_async_regs);
        furi_hal_subghz_set_frequency_and_path(start_freq_hz);
        furi_hal_subghz_rx();
        app->subghz_started = true;
    } else if(app->cc1101_present) {
        cc1101_apply_modulation(app);
        cc1101_set_frequency(app, start_freq_hz / 1000000.0f);
        cc1101_enter_rx(app);
    }

    app->current_freq_mhz = start_freq_hz / 1000000.0f;
    app->capture_freq_hz  = start_freq_hz;
    app->dwell_start_tick = furi_get_tick();
}

void freq_scanner_start(AppState* app) {
    freq_scanner_init(app);
}

void freq_scanner_stop(AppState* app) {
    if(app->antenna_mode == AntennaInternal) {
        /* Only touch the radio if this scan actually started it.
         * Caller contract: signal_capture_stop() runs first. furi_hal_subghz_sleep()
         * furi_check()s state == Idle and async RX is a different state.
         * furi_hal_subghz_idle() itself has no state check (safe to repeat). */
        if(app->subghz_started) {
            furi_hal_subghz_idle();
            furi_hal_subghz_sleep();
            app->subghz_started = false;
        }
    } else if(app->cc1101_present) {
        cc1101_idle(app);
    }
    app->capturing         = false;
    app->capture_done_flag = false;
}

bool freq_scanner_tick(AppState* app) {
    /* Main thread only (see header). The caller guarantees no capture is running,
     * so the radio is in plain Rx and nobody else is using it. */
    const FreqEntry* table;
    uint8_t count;
    scanner_select_table(app, &table, &count);

    /* Read RSSI from whichever radio is active */
    int8_t rssi;
    if(app->antenna_mode == AntennaInternal) {
        rssi = (int8_t)furi_hal_subghz_get_rssi();
    } else {
        if(!app->cc1101_present) {
            rssi = app->current_rssi; /* no radio available — reuse last value */
        } else {
            rssi = cc1101_get_rssi(app);
        }
    }
    app->current_rssi = rssi;

    if(rssi > app->rssi_threshold) {
        if(app->scan_mode == ScanModeFixed) {
            app->capture_freq_hz = app->fixed_freq_hz;
        } else {
            app->capture_freq_hz = table[app->freq_index].freq_hz;
        }
        return true;
    }

    /* In fixed mode, don't hop — just stay on the configured frequency */
    if(app->scan_mode == ScanModeFixed) {
        app->dwell_start_tick = furi_get_tick();
        return false;
    }

    uint32_t now = furi_get_tick();
    if((now - app->dwell_start_tick) >= furi_ms_to_ticks(app->dwell_ms)) {
        app->freq_index = (app->freq_index + 1) % count;
        uint32_t next_hz = table[app->freq_index].freq_hz;
        float    next_mhz = next_hz / 1000000.0f;

        if(app->antenna_mode == AntennaInternal) {
            furi_hal_subghz_idle();
            furi_hal_subghz_set_frequency_and_path(next_hz);
            furi_hal_subghz_rx();
        } else {
            cc1101_set_frequency(app, next_mhz);
            cc1101_enter_rx(app);
        }
        app->current_freq_mhz = next_mhz;
        app->dwell_start_tick  = now;
    }
    return false;
}
