#ifndef KEYLOGGER_H
#define KEYLOGGER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int          type;
    unsigned int keycode;
    unsigned int rawcode;
    uint16_t     keychar;
    unsigned int mask;
} kl_event;

typedef int (*kl_callback)(const kl_event *event, void *user_data);

int keylogger_start(kl_callback cb, void *user_data);
int keylogger_stop(void);
int keylogger_is_running(void);
int keylogger_get_buffer(const char **out_buf, size_t *out_len);
void keylogger_free_buffer(void);
void keylogger_enable_save_file(int enable);

#ifdef __cplusplus
}
#endif

#endif /* KEYLOGGER_H */