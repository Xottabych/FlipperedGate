#pragma once

#include "../subghz_gate_scanner.h"

#define FILE_MANAGER_SAVE_DIR    "/ext/subghz"
#define FILE_MANAGER_LINE_PULSES 512U

bool file_manager_save(AppState* app);

/* Fill app->recent_files / recent_files_count with this app's own captures
 * (Gate_<MHz>_<frac>_<unix time>.sub in FILE_MANAGER_SAVE_DIR), newest first,
 * at most RECENT_FILES_MAX. Other .sub files in that folder are ignored. */
void file_manager_list_captures(AppState* app);

/* Internal helpers */
void file_manager_make_filename(float freq_mhz, uint32_t ts, char* buf, size_t len);
bool file_manager_write_header(File* file, uint32_t freq_hz, bool is_fsk);
bool file_manager_write_raw_data(File* file, const int32_t* pulses, uint16_t count);
