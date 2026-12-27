/*
 * Link-time stand-in for Ford's libNS_FrameworkUnified.so.
 * The real vehicle library replaces this SONAME at runtime.
 */

void *McOpenSender(const char *queue_name)
{
    (void)queue_name;
    return (void *)0;
}

int McSend(
    void *handle,
    const char *tag,
    int message_id,
    int message_size,
    const void *message
)
{
    (void)handle;
    (void)tag;
    (void)message_id;
    (void)message_size;
    (void)message;
    return -1;
}

int McClose(void *handle)
{
    (void)handle;
    return -1;
}
