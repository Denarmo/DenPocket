#pragma once

#include <direct.h>
#include <io.h>
#include <process.h>
#include <windows.h>

#ifndef F_OK
#define F_OK 0
#define W_OK 2
#define R_OK 4
#endif

#ifndef ssize_t
#if defined(_WIN64)
typedef __int64 ssize_t;
#else
typedef int ssize_t;
#endif
#endif

static inline int usleep(unsigned int usec) {
    DWORD ms = (usec + 999) / 1000;
    Sleep(ms);
    return 0;
}
