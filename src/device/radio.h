#pragma once
#include <stddef.h>
#ifdef __cplusplus
    extern "C"
    {
#endif

    typedef struct Radio Radio;
    Radio* radio_open(const char* serial, int frame_bytes, char error[512]);
    void radio_close(Radio* radio);
    int radio_configure(Radio*, size_t channel, double* rate, double* gain, int bits);
    int radio_tune(Radio*, double* hz);
    int radio_start(Radio*, size_t count);
    void radio_stop(Radio*);
    // Positive sample count, zero on overflow, negative on other errors.
    int radio_read(Radio*, void* iq, size_t count, double* timestamp);
    int radio_configure_pair(Radio*, double center, double rate, double gain);
    int radio_capture_pair(Radio*, void* reference, void* response, size_t count, double* timestamp, double* latency);
    const char* radio_error(Radio*);

#ifdef __cplusplus
    }
#endif
