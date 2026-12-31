#define _POSIX_C_SOURCE 200809L
#include "platform.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t token_mutex = PTHREAD_MUTEX_INITIALIZER;

uint64_t platform_seconds(void) {
    return platform_milliseconds() / 1000;
}

uint64_t platform_nanoseconds(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);

    return (uint64_t)now.tv_sec * 1000000000ULL + (uint64_t)now.tv_nsec;
}

uint64_t platform_milliseconds(void) {
    return platform_nanoseconds() / 1000000;
}

void platform_sleep(unsigned milliseconds) {
    struct timespec delay = {(time_t)(milliseconds / 1000), (long)(milliseconds % 1000) * 1000000};

    while (nanosleep(&delay, &delay) && errno == EINTR) {
    }
}

void platform_wipe(void *data, size_t size) {
    volatile unsigned char *p = data;

    while (size--) {
        *p++ = 0;
    }
}

typedef struct {
    void (*function)(void *);
    void *argument;
} Task;

static void *run_task(void *context) {
    Task task = *(Task *)context;
    free(context);

    task.function(task.argument);

    return NULL;
}

bool platform_start_thread(void (*function)(void *), void *argument) {
    Task *task = malloc(sizeof(*task));

    if (!task) {
        return false;
    }

    *task = (Task){function, argument};

    pthread_t thread;

    if (pthread_create(&thread, NULL, run_task, task)) {
        free(task);

        return false;
    }

    pthread_detach(thread);

    return true;
}

typedef struct {
    void (*function)(void *);
    void *argument;
    pthread_t thread;
    bool started;
} ParallelCall;

static void *run_parallel_call(void *context) {
    ParallelCall *call = context;
    call->function(call->argument);

    return NULL;
}

void platform_run_parallel(void (*function)(void *), void *const *arguments, unsigned count) {
    if (!count) {
        return;
    }

    ParallelCall *calls = count > 1 ? calloc(count, sizeof(*calls)) : NULL;

    if (!calls) {
        for (unsigned i = 0; i < count; ++i) {
            function(arguments[i]);
        }

        return;
    }

    for (unsigned i = 1; i < count; ++i) {
        calls[i] = (ParallelCall){.function = function, .argument = arguments[i]};
        calls[i].started = pthread_create(&calls[i].thread, NULL, run_parallel_call, &calls[i]) == 0;
    }

    function(arguments[0]);

    for (unsigned i = 1; i < count; ++i) {
        if (calls[i].started) {
            pthread_join(calls[i].thread, NULL);
        } else {
            function(arguments[i]);
        }
    }

    free(calls);
}

void platform_lock(void) {
    pthread_mutex_lock(&mutex);
}

void platform_unlock(void) {
    pthread_mutex_unlock(&mutex);
}

void platform_token_lock(void) {
    pthread_mutex_lock(&token_mutex);
}

void platform_token_unlock(void) {
    pthread_mutex_unlock(&token_mutex);
}

bool platform_make_dir(const char *path) {
    char partial[PLATFORM_PATH_CAPACITY];

    if (!path[0] || strlen(path) >= sizeof(partial)) {
        return false;
    }

    snprintf(partial, sizeof(partial), "%s", path);

    for (char *p = partial + 1; *p; ++p) {
        if (*p != '/') {
            continue;
        }

        *p = 0;

        if (mkdir(partial, 0700) && errno != EEXIST) {
            return false;
        }

        *p = '/';
    }

    if (mkdir(partial, 0700) && errno != EEXIST) {
        return false;
    }

    struct stat info;
    return !stat(partial, &info) && S_ISDIR(info.st_mode);
}

bool platform_file_exists(const char *path) {
    struct stat info;
    return !stat(path, &info) && S_ISREG(info.st_mode);
}

bool platform_read_file(const char *path, char *out, size_t capacity) {
    int file = open(path, O_RDONLY | O_CLOEXEC);

    if (file < 0) {
        return false;
    }

    ssize_t size = read(file, out, capacity - 1);
    close(file);

    if (size < 0) {
        return false;
    }

    out[size] = 0;
    return true;
}

bool platform_read_bytes(const char *path, void **data, size_t *size, size_t limit) {
    if (!data || !size) {
        return false;
    }

    *data = NULL;
    *size = 0;
    int file = open(path, O_RDONLY | O_CLOEXEC);

    if (file < 0) {
        return false;
    }

    struct stat info;
    bool ok = !fstat(file, &info) && S_ISREG(info.st_mode) && info.st_size > 0 &&
              (uintmax_t)info.st_size <= (uintmax_t)limit;
    size_t length = ok ? (size_t)info.st_size : 0;
    unsigned char *buffer = ok ? malloc(length) : NULL;
    size_t offset = 0;
    ok = ok && buffer;

    while (ok && offset < length) {
        ssize_t received = read(file, buffer + offset, length - offset);

        if (received < 0 && errno == EINTR) {
            continue;
        }

        if (received <= 0) {
            ok = false;
            break;
        }

        offset += (size_t)received;
    }

    ok = close(file) == 0 && ok;

    if (!ok) {
        free(buffer);
        return false;
    }

    *data = buffer;
    *size = length;
    return true;
}

// Writes bytes to a temporary file beside the target and renames it over the
// original, so readers see either the old or the new content.
bool platform_write_bytes(const char *path, const void *data, size_t size) {
    if (!data && size) {
        return false;
    }

    char temporary[PLATFORM_PATH_CAPACITY];
    int length = snprintf(temporary, sizeof(temporary), "%s.XXXXXX", path);

    if (length <= 0 || length >= (int)sizeof(temporary)) {
        return false;
    }

    // mkstemp creates the file with mode 0600 and a unique name, so concurrent
    // writers never share a temporary file.
    int file = mkstemp(temporary);

    if (file < 0) {
        return false;
    }

    const unsigned char *cursor = data;
    size_t remaining = size;
    bool ok = true;

    while (ok && remaining > 0) {
        ssize_t written = write(file, cursor, remaining);

        if (written < 0 && errno == EINTR) {
            continue;
        }

        if (written <= 0) {
            ok = false;
            break;
        }

        cursor += written;
        remaining -= (size_t)written;
    }

    if (ok) {
        ok = fsync(file) == 0;
    }

    ok = close(file) == 0 && ok;

    if (ok) {
        ok = rename(temporary, path) == 0;
    }

    if (!ok) {
        unlink(temporary);
    }

    return ok;
}

bool platform_write_file(const char *path, const char *text) {
    return platform_write_bytes(path, text, strlen(text));
}
