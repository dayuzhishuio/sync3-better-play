extern void *McOpenSender(const char *queue_name) __asm__("McOpenSender");
extern int McSend(
    void *handle,
    const char *tag,
    int message_id,
    int message_size,
    void *message
) __asm__("McSend");

void *fbp_host_open_sender(const char *queue_name)
{
    return McOpenSender(queue_name);
}

int fbp_host_send(
    void *handle,
    const char *tag,
    int message_id,
    int message_size,
    void *message
)
{
    return McSend(handle, tag, message_id, message_size, message);
}
