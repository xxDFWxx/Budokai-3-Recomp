// Budokai 3 recomp: a stand-in for libzip's zip.h, so PCSX2's texture replacement code builds without libzip.
// Every open fails ("zip packs not supported in this build"), so texture packs must be folders, not .zip files.
// Only the parts of the libzip API that common/ZipHelpers.h and GS/Renderers/HW/GSTextureReplacements.cpp use.
// Replace with the real libzip if zip packs are wanted (needs libzip on the player's system).
#pragma once
#include <cstddef>
#include <cstdint>

typedef int64_t zip_int64_t;
typedef uint64_t zip_uint64_t;
typedef uint32_t zip_flags_t;
struct zip;
struct zip_file;
struct zip_source;
typedef struct zip zip_t;
typedef struct zip_file zip_file_t;
typedef struct zip_source zip_source_t;
struct zip_error
{
    int zip_err;
    int sys_err;
    char *str;
};
typedef struct zip_error zip_error_t;
struct zip_stat
{
    zip_uint64_t valid;
    const char *name;
    zip_uint64_t index;
    zip_uint64_t size;
    zip_uint64_t comp_size;
};
typedef struct zip_stat zip_stat_t;

#define ZIP_RDONLY 16
#define ZIP_FL_NOCASE 1u
#define ZIP_ER_COMPNOTSUPP 16
#define ZIP_ER_OPNOTSUPP 28

zip_source_t *zip_source_file_create(const char *fname, zip_uint64_t start, zip_int64_t len, zip_error_t *error);
zip_source_t *zip_source_buffer_create(const void *data, zip_uint64_t len, int freep, zip_error_t *error);
void zip_source_free(zip_source_t *source);
zip_t *zip_open_from_source(zip_source_t *source, int flags, zip_error_t *error);
int zip_close(zip_t *archive);
void zip_discard(zip_t *archive);
zip_file_t *zip_fopen(zip_t *archive, const char *fname, zip_flags_t flags);
zip_file_t *zip_fopen_index(zip_t *archive, zip_uint64_t index, zip_flags_t flags);
int zip_fclose(zip_file_t *file);
zip_int64_t zip_fread(zip_file_t *file, void *buf, zip_uint64_t nbytes);
zip_int64_t zip_name_locate(zip_t *archive, const char *fname, zip_flags_t flags);
int zip_stat_index(zip_t *archive, zip_uint64_t index, zip_flags_t flags, zip_stat_t *sb);
zip_int64_t zip_get_num_entries(zip_t *archive, zip_flags_t flags);
const char *zip_get_name(zip_t *archive, zip_uint64_t index, zip_flags_t flags);
zip_error_t *zip_get_error(zip_t *archive);
const char *zip_error_strerror(zip_error_t *error);
const char *zip_strerror(zip_t *archive);
