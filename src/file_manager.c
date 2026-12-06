#include "file_manager.h"

void file_manager_make_filename(float freq_mhz, uint32_t ts, char* buf, size_t len) {
    uint32_t mhz_int  = (uint32_t)freq_mhz;
    uint32_t mhz_frac = (uint32_t)((freq_mhz - (float)mhz_int) * 100.0f + 0.5f);
    snprintf(buf, len, "%s/Gate_%lu_%02lu_%lu.sub",
             FILE_MANAGER_SAVE_DIR, (unsigned long)mhz_int,
             (unsigned long)mhz_frac, (unsigned long)ts);
}

bool file_manager_write_header(File* file, uint32_t freq_hz, bool is_fsk) {
    char line[64];
    const char* hdr =
        "Filetype: Flipper SubGhz RAW File\n"
        "Version: 1\n";
    if(!storage_file_write(file, hdr, strlen(hdr))) return false;

    int n = snprintf(line, sizeof(line), "Frequency: %lu\n", (unsigned long)freq_hz);
    if(!storage_file_write(file, line, (uint16_t)n)) return false;

    const char* preset = is_fsk
        ? "Preset: FuriHalSubGhzPreset2FSKDev476Async\n"
          "Protocol: RAW\n"
        : "Preset: FuriHalSubGhzPresetOok650Async\n"
          "Protocol: RAW\n";
    return storage_file_write(file, preset, strlen(preset)) > 0;
}

bool file_manager_write_raw_data(File* file, const int32_t* pulses, uint16_t count) {
    if(count == 0) return false;

    char num[16];
    const char* prefix = "RAW_Data:";

    if(!storage_file_write(file, prefix, strlen(prefix))) return false;

    for(uint16_t i = 0; i < count; i++) {
        int n = snprintf(num, sizeof(num), " %ld", (long)pulses[i]);
        if(!storage_file_write(file, num, (uint16_t)n)) return false;

        /* Line wrap every FILE_MANAGER_LINE_PULSES values */
        if(((i + 1) % FILE_MANAGER_LINE_PULSES == 0) && (i + 1) < count) {
            if(!storage_file_write(file, "\nRAW_Data:", 10)) return false;
        }
    }
    return storage_file_write(file, "\n", 1) > 0;
}

/* "Gate_433_92_1733500000.sub" -> true, *ts = 1733500000. Anything else -> false. */
static bool capture_name_ts(const char* name, uint32_t* ts) {
    static const char prefix[] = "Gate_";
    static const char suffix[] = ".sub";
    size_t n = strlen(name);
    if(n < sizeof(prefix) + sizeof(suffix)) return false;
    if(strncmp(name, prefix, sizeof(prefix) - 1) != 0) return false;
    if(strcmp(name + n - (sizeof(suffix) - 1), suffix) != 0) return false;
    const char* us = strrchr(name, '_');
    if(!us || us[1] < '0' || us[1] > '9') return false;
    *ts = (uint32_t)strtoul(us + 1, NULL, 10); /* stops at ".sub" */
    return true;
}

void file_manager_list_captures(AppState* app) {
    uint32_t ts[RECENT_FILES_MAX];
    uint8_t  count = 0;

    Storage* storage = furi_record_open(RECORD_STORAGE);
    File*    dir     = storage_file_alloc(storage);

    if(storage_dir_open(dir, FILE_MANAGER_SAVE_DIR)) {
        FileInfo fi;
        char     name[sizeof(app->recent_files[0])];
        while(storage_dir_read(dir, &fi, name, sizeof(name))) {
            uint32_t t;
            if(file_info_is_dir(&fi) || !capture_name_ts(name, &t)) continue;

            /* insert into the list kept sorted newest first; drop the oldest if full */
            uint8_t pos = count;
            while(pos > 0 && ts[pos - 1] < t) pos--;
            if(pos >= RECENT_FILES_MAX) continue;
            uint8_t last = (count < RECENT_FILES_MAX) ? count : (RECENT_FILES_MAX - 1);
            for(uint8_t i = last; i > pos; i--) {
                ts[i] = ts[i - 1];
                memcpy(app->recent_files[i], app->recent_files[i - 1], sizeof(name));
            }
            ts[pos] = t;
            memcpy(app->recent_files[pos], name, sizeof(name));
            app->recent_files[pos][sizeof(name) - 1] = '\0';
            if(count < RECENT_FILES_MAX) count++;
        }
        storage_dir_close(dir);
    }

    storage_file_free(dir);
    furi_record_close(RECORD_STORAGE);
    app->recent_files_count = count;
}

bool file_manager_save(AppState* app) {
    if(app->capture_len == 0) return false;

    Storage* storage = furi_record_open(RECORD_STORAGE);

    /* Ensure output directory exists */
    if(!storage_dir_exists(storage, FILE_MANAGER_SAVE_DIR)) {
        storage_simply_mkdir(storage, FILE_MANAGER_SAVE_DIR);
    }

    /* Build timestamped filename */
    uint32_t ts = furi_hal_rtc_get_timestamp();

    file_manager_make_filename(
        app->current_freq_mhz, ts, app->save_path, sizeof(app->save_path));

    /* Open file */
    File* file = storage_file_alloc(storage);
    bool ok = storage_file_open(file, app->save_path, FSAM_WRITE, FSOM_CREATE_ALWAYS);
    if(!ok) {
        FURI_LOG_E("FileManager", "Cannot open %s", app->save_path);
        storage_file_free(file);
        furi_record_close(RECORD_STORAGE);
        return false;
    }

    ok = file_manager_write_header(file, app->capture_freq_hz, app->modulation == ModFSK)
      && file_manager_write_raw_data(file, app->capture_buf, app->capture_len);

    storage_file_close(file);
    storage_file_free(file);
    furi_record_close(RECORD_STORAGE);

    if(ok) {
        FURI_LOG_I("FileManager", "Saved %u pulses → %s",
                   app->capture_len, app->save_path);
    }
    return ok;
}
