#pragma once

#include <io.h>
#include <windows.h>
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef DT_UNKNOWN
#define DT_UNKNOWN 0
#define DT_REG 8
#define DT_DIR 4
#endif

struct dirent {
    char d_name[MAX_PATH];
    unsigned char d_type;
};

typedef struct DIR {
    HANDLE handle;
    WIN32_FIND_DATAA data;
    struct dirent entry;
    int first;
    int closed;
} DIR;

static inline DIR* opendir(const char* name) {
    if (!name || !*name) {
        errno = ENOENT;
        return NULL;
    }
    size_t len = strlen(name);
    if (len + 3 >= MAX_PATH) {
        errno = ENAMETOOLONG;
        return NULL;
    }
    char pattern[MAX_PATH];
    memcpy(pattern, name, len);
    if (pattern[len - 1] != '\\' && pattern[len - 1] != '/') {
        pattern[len++] = '\\';
    }
    pattern[len++] = '*';
    pattern[len] = '\0';

    DIR* dir = (DIR*)calloc(1, sizeof(DIR));
    if (!dir) {
        errno = ENOMEM;
        return NULL;
    }
    dir->handle = FindFirstFileA(pattern, &dir->data);
    if (dir->handle == INVALID_HANDLE_VALUE) {
        free(dir);
        errno = ENOENT;
        return NULL;
    }
    dir->first = 1;
    return dir;
}

static inline struct dirent* readdir(DIR* dir) {
    if (!dir || dir->closed) {
        return NULL;
    }
    if (dir->first) {
        dir->first = 0;
    } else if (!FindNextFileA(dir->handle, &dir->data)) {
        return NULL;
    }
    strncpy_s(dir->entry.d_name, sizeof(dir->entry.d_name), dir->data.cFileName, _TRUNCATE);
    dir->entry.d_type = (dir->data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? DT_DIR : DT_REG;
    return &dir->entry;
}

static inline int closedir(DIR* dir) {
    if (!dir) {
        errno = EBADF;
        return -1;
    }
    if (!dir->closed && dir->handle != INVALID_HANDLE_VALUE) {
        FindClose(dir->handle);
        dir->closed = 1;
    }
    free(dir);
    return 0;
}

#ifdef __cplusplus
}
#endif
