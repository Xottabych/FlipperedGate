#include "sub_file_parser.h"
#include "sub_parse_core.h"
#include <storage/storage.h>

/* Every storage_file_read() is a request to the storage service, so read in
 * blocks, not byte by byte. */
#define SUB_READ_CHUNK 256

bool sub_file_parse(AppState* app, const char* path) {
    app->capture_len = 0;

    Storage* storage = furi_record_open(RECORD_STORAGE);
    File*    file    = storage_file_alloc(storage);

    if(!storage_file_open(file, path, FSAM_READ, FSOM_OPEN_EXISTING)) {
        storage_file_free(file);
        furi_record_close(RECORD_STORAGE);
        return false;
    }

    SubParseCtx ctx;
    sub_parse_init(&ctx);
    char chunk[SUB_READ_CHUNK];

    for(;;) {
        uint16_t n = storage_file_read(file, chunk, sizeof(chunk));
        if(n == 0) { /* end of file (or read error) */
            sub_parse_finish(&ctx, app->capture_buf, &app->capture_len, CAPTURE_BUFFER_SIZE);
            break;
        }
        if(!sub_parse_feed(
               &ctx, chunk, n, app->capture_buf, &app->capture_len, CAPTURE_BUFFER_SIZE)) {
            break; /* capture buffer is full */
        }
    }

    bool ok = (app->capture_len > 0);
    if(ok) {
        app->capture_freq_hz  = ctx.freq_hz;
        app->current_freq_mhz = (float)ctx.freq_hz / 1000000.0f;
    }

    storage_file_close(file);
    storage_file_free(file);
    furi_record_close(RECORD_STORAGE);
    return ok;
}
