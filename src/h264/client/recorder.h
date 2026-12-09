//recorder.h

#ifndef RECORDER_H
#define RECORDER_H

#ifdef __cplusplus
extern "C" {
#endif

const char* has_microphone(void);
int start_record(void);
int stop_record(void);
int is_record_finished(void);

#ifdef __cplusplus
}
#endif

#endif
