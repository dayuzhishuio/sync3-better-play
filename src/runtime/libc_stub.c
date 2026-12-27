/*
 * Link-time only. The car loader resolves libc.so.3 to the real QNX libc.
 */

int open(const char *path, int flags, ...)
{
    (void)path;
    (void)flags;
    return -1;
}

int read(int fd, void *buffer, unsigned int size)
{
    (void)fd;
    (void)buffer;
    (void)size;
    return -1;
}

long long lseek64(int fd, long long offset, int whence)
{
    (void)fd;
    (void)offset;
    (void)whence;
    return -1;
}

int close(int fd)
{
    (void)fd;
    return -1;
}

int write(int fd, const void *buffer, unsigned int size)
{
    (void)fd;
    (void)buffer;
    (void)size;
    return -1;
}

int unlink(const char *path)
{
    (void)path;
    return -1;
}

int readlink(const char *path, char *buffer, unsigned int size)
{
    (void)path;
    (void)buffer;
    (void)size;
    return -1;
}

int kill(int pid, int signal)
{
    (void)pid;
    (void)signal;
    return -1;
}

int getpid(void)
{
    return 0;
}

char *getenv(const char *name)
{
    (void)name;
    return (char *)0;
}

int usleep(unsigned int microseconds)
{
    (void)microseconds;
    return 0;
}

int pthread_create(
    unsigned long *thread,
    const void *attributes,
    void *(*start_routine)(void *),
    void *argument
)
{
    (void)thread;
    (void)attributes;
    (void)start_routine;
    (void)argument;
    return -1;
}

int pthread_mutex_init(void *mutex, const void *attributes)
{
    (void)mutex;
    (void)attributes;
    return -1;
}

int pthread_mutex_lock(void *mutex)
{
    (void)mutex;
    return -1;
}

int pthread_mutex_unlock(void *mutex)
{
    (void)mutex;
    return -1;
}

void qnx_exit_link_stub(int status) __asm__("_exit");

void qnx_exit_link_stub(int status)
{
    (void)status;
    for (;;) {
    }
}
