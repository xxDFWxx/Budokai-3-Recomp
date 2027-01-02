// Budokai 3 recomp: libzip stand-in (see shim/include/zip.h). Nothing can be opened, so no zip archive object ever
// exists; the per-archive functions are never reached with a real archive and just fail safely.
#include "zip.h"

namespace
{
    const char kMessage[] = "zip texture packs are not supported in this build; unzip the pack into a folder";
    zip_error_t g_error{ZIP_ER_OPNOTSUPP, 0, nullptr};
    void setError(zip_error_t *e)
    {
        if (e)
        {
            e->zip_err = ZIP_ER_OPNOTSUPP;
            e->sys_err = 0;
        }
    }
}

zip_source_t *zip_source_file_create(const char *, zip_uint64_t, zip_int64_t, zip_error_t *error) { setError(error); return nullptr; }
zip_source_t *zip_source_buffer_create(const void *, zip_uint64_t, int, zip_error_t *error) { setError(error); return nullptr; }
void zip_source_free(zip_source_t *) {}
zip_t *zip_open_from_source(zip_source_t *, int, zip_error_t *error) { setError(error); return nullptr; }
int zip_close(zip_t *) { return 0; }
void zip_discard(zip_t *) {}
zip_file_t *zip_fopen(zip_t *, const char *, zip_flags_t) { return nullptr; }
zip_file_t *zip_fopen_index(zip_t *, zip_uint64_t, zip_flags_t) { return nullptr; }
int zip_fclose(zip_file_t *) { return 0; }
zip_int64_t zip_fread(zip_file_t *, void *, zip_uint64_t) { return -1; }
zip_int64_t zip_name_locate(zip_t *, const char *, zip_flags_t) { return -1; }
int zip_stat_index(zip_t *, zip_uint64_t, zip_flags_t, zip_stat_t *) { return -1; }
zip_int64_t zip_get_num_entries(zip_t *, zip_flags_t) { return 0; }
const char *zip_get_name(zip_t *, zip_uint64_t, zip_flags_t) { return nullptr; }
zip_error_t *zip_get_error(zip_t *) { return &g_error; }
const char *zip_error_strerror(zip_error_t *) { return kMessage; }
const char *zip_strerror(zip_t *) { return kMessage; }
