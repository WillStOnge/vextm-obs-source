#include <stdio.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <signal.h>
#include <errno.h>
#include <spawn.h>
#include "vextm-log.h"
#include "platform.h"

shm_file_t shm_fd_open(char* name, size_t len) {
#ifdef __APPLE__
    shm_unlink(name);   // drop any stale, already-sized segment from a previous run
#endif
    shm_file_t fd = shm_open(name, O_RDWR | O_CREAT, S_IRUSR | S_IWUSR);
    if (fd == -1) {
        warn("shm_open failed: %d", errno);
        return SHM_FD_INVALID;
    }

    return fd;
}

void shm_fd_close(shm_file_t fd, char* name) {
    shm_unlink(name);
}

uint8_t* shm_mmap(shm_file_t fd, size_t len) {
#ifdef __APPLE__
    // TM sizes the segment itself; wait until it's big enough (up to ~10 s)
    struct stat st = {0};
    for (int i = 0; i < 200; i++) {
        if (fstat(fd, &st) == 0 && (size_t)st.st_size >= len) {
            break;
        }
        usleep(50 * 1000);
    }
    if ((size_t)st.st_size < len) {
        warn("shm segment never reached %zu bytes (is %lld)", len, (long long)st.st_size);
        return NULL;
    }
#else
    // Set size of shared memory file
    if (ftruncate(fd, len) == -1) {
        warn("ftruncate failed: %d", errno);
    }
#endif

    // Obtain a pointer to memory-mapped file data
    uint8_t* imgbuf = (uint8_t*) mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if(imgbuf == NULL) {
        warn("mmap failed: %d", errno);
        return NULL;
    }

    return imgbuf;
}

void shm_mmap_close(uint8_t* mmap, size_t len) {
    munmap(mmap, len);
}

shm_sem_t shm_sem_create(char* name) {
    shm_sem_t sem = sem_open(name, O_CREAT, S_IRUSR | S_IWUSR, 0);
    if(sem == SEM_FAILED) {
        warn("sem_open failed: %d", errno);
        return NULL;
    }

    return sem;
}

int shm_sem_wait(shm_sem_t sem) {
    int ret;
    for(int i = 0; i < 20; i++) {
        ret = sem_trywait(sem);
        if (ret == 0) {
            break;
        }

        // Semaphore not ready, sleep for 5ms
        usleep(5 * 1000);
    }
    if(ret == 0) {
        return 0;
    }
    return 1;
}

void shm_sem_close(shm_sem_t sem, char* name) {
    sem_unlink(name);
}

extern char **environ;

plat_pid_t plat_spawn(const char* file, char* const args[]) {
    pid_t pid;
    warn("spawning: %s (argv[0]=%s)", file, args[0] ? args[0] : "(null)");
    for (int i = 0; args[i]; i++) {
        warn("  argv[%d] = %s", i, args[i]);
    }
    int err = posix_spawnp(&pid, file, NULL, NULL, args, environ);
    warn("posix_spawnp returned %d, pid=%d", err, (int)pid);
    if (err != 0) {
        warn("posix_spawnp failed for %s: %d", file, err);
        return -1;
    }
    return pid;
}

void plat_kill(plat_pid_t pid) {
    if (pid > 0) {
        kill(pid, SIGTERM);
    }
}
