#include "radio.h"
#include <uhd.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

struct Radio {
    uhd_usrp_handle device;
    uhd_rx_streamer_handle stream;
    uhd_rx_metadata_handle metadata;
    uhd_sensor_value_handle lock;
    size_t channel;
    bool running;
    char error[512];
};

static int fail(Radio* r, const char* message) {
    snprintf(r->error, sizeof r->error, "%s", message);
    return -1;
}

#define CHECK(call)                                                                                          \
    do {                                                                                                     \
        if ((call) != UHD_ERROR_NONE) {                                                                      \
            uhd_get_last_error(r->error, sizeof r->error);                                                   \
            return -1;                                                                                       \
        }                                                                                                    \
    } while (0)

static int connect_device(Radio* r, const char* serial, int frame_bytes, uhd_string_vector_handle* list) {
    char args[160], address[512] = {0};
    size_t count;
    if (!serial || !*serial || strlen(serial) > 40 ||
        strspn(serial, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") != strlen(serial))
        return fail(r, "VECTORRF_SERIAL fehlt oder ist ungueltig");
    snprintf(args, sizeof args, "type=b200,serial=%s,num_recv_frames=256", serial);
    CHECK(uhd_string_vector_make(list));
    CHECK(uhd_usrp_find(args, list));
    CHECK(uhd_string_vector_size(*list, &count));
    if (count != 1)
        return fail(r, "B220 Mini nicht gefunden oder belegt");
    CHECK(uhd_string_vector_at(*list, 0, address, sizeof address));
    if (!strstr(address, "LibreSDR_B220mini"))
        return fail(r, "Unerwartetes Board");
    if (frame_bytes) {
        size_t used = strlen(args);
        snprintf(args + used, sizeof args - used, ",recv_frame_size=%d", frame_bytes);
    }
    CHECK(uhd_usrp_make(&r->device, args));
    CHECK(uhd_rx_metadata_make(&r->metadata));
    CHECK(uhd_sensor_value_make(&r->lock));
    return 0;
}

Radio* radio_open(const char* serial, int frame_bytes, char error[512]) {
    Radio* r = calloc(1, sizeof(Radio));
    if (!r) {
        snprintf(error, 512, "RAM");
        return NULL;
    }
    uhd_string_vector_handle list = NULL;
    int status = connect_device(r, serial, frame_bytes, &list);
    if (list)
        uhd_string_vector_free(&list);
    if (status) {
        snprintf(error, 512, "%s", r->error);
        radio_close(r);
        return NULL;
    }
    return r;
}

void radio_stop(Radio* r) {
    if (!r || !r->running)
        return;
    uhd_stream_cmd_t stop = {UHD_STREAM_MODE_STOP_CONTINUOUS, 0, true, 0, 0};
    uhd_rx_streamer_issue_stream_cmd(r->stream, &stop);
    r->running = false;
}

void radio_close(Radio* r) {
    if (!r)
        return;
    radio_stop(r);
    if (r->stream)
        uhd_rx_streamer_free(&r->stream);
    if (r->lock)
        uhd_sensor_value_free(&r->lock);
    if (r->metadata)
        uhd_rx_metadata_free(&r->metadata);
    if (r->device)
        uhd_usrp_free(&r->device);
    free(r);
}

int radio_configure(Radio* r, size_t channel, double* rate, double* gain, int bits) {
    radio_stop(r);
    if (r->stream)
        CHECK(uhd_rx_streamer_free(&r->stream));
    r->stream = NULL;
    r->channel = channel;
    CHECK(uhd_usrp_set_rx_rate(r->device, *rate, channel));
    CHECK(uhd_usrp_get_rx_rate(r->device, channel, rate));
    CHECK(uhd_usrp_set_rx_antenna(r->device, "RX2", channel));
    CHECK(uhd_usrp_set_rx_gain(r->device, *gain, channel, ""));
    CHECK(uhd_usrp_get_rx_gain(r->device, channel, "", gain));
    uhd_stream_args_t args = {"fc32", bits == 8 ? "sc8" : "sc16", "", &r->channel, 1};
    CHECK(uhd_rx_streamer_make(&r->stream));
    CHECK(uhd_usrp_get_rx_stream(r->device, &args, r->stream));
    return 0;
}

int radio_tune(Radio* r, double* hz) {
    uhd_tune_request_t req = {*hz, UHD_TUNE_REQUEST_POLICY_AUTO, 0, UHD_TUNE_REQUEST_POLICY_AUTO, 0, ""};
    uhd_tune_result_t result;
    CHECK(uhd_usrp_set_rx_freq(r->device, &req, r->channel, &result));
    CHECK(uhd_usrp_get_rx_freq(r->device, r->channel, hz));
    for (int i = 0; i < 50; ++i) {
#ifdef _WIN32
        Sleep(1);
#else
        usleep(1000);
#endif
        bool locked = false;
        CHECK(uhd_usrp_get_rx_sensor(r->device, "lo_locked", r->channel, &r->lock));
        CHECK(uhd_sensor_value_to_bool(r->lock, &locked));
        if (locked)
            return 0;
    }
    return fail(r, "LO nicht eingerastet");
}

int radio_start(Radio* r, size_t count) {
    uhd_stream_cmd_t cmd = {count ? UHD_STREAM_MODE_NUM_SAMPS_AND_DONE : UHD_STREAM_MODE_START_CONTINUOUS,
                            count, true, 0, 0};
    CHECK(uhd_rx_streamer_issue_stream_cmd(r->stream, &cmd));
    r->running = !count;
    return 0;
}

int radio_read(Radio* r, void* iq, size_t count, double* timestamp) {
    size_t n = 0;
    uhd_rx_metadata_error_code_t code;
    CHECK(uhd_rx_streamer_recv(r->stream, &iq, count, &r->metadata, 0.5, false, &n));
    CHECK(uhd_rx_metadata_error_code(r->metadata, &code));
    if (code == UHD_RX_METADATA_ERROR_CODE_OVERFLOW)
        return 0;
    if (code != UHD_RX_METADATA_ERROR_CODE_NONE || !n) {
        uhd_rx_metadata_strerror(r->metadata, r->error, sizeof r->error);
        return -1;
    }
    int64_t seconds = 0;
    double fraction = 0;
    bool timed = false;
    CHECK(uhd_rx_metadata_has_time_spec(r->metadata, &timed));
    if (!timed)
        return fail(r, "RX timestamp missing");
    CHECK(uhd_rx_metadata_time_spec(r->metadata, &seconds, &fraction));
    *timestamp = (double)seconds + fraction;
    return (int)n;
}

const char* radio_error(Radio* r) {
    return r->error;
}

int radio_configure_pair(Radio* r, double center, double rate, double gain) {
    if (r->stream)
        return fail(r, "Empfang bereits konfiguriert");
    size_t channels[] = {0, 1}, count = 0;
    for (size_t i = 0; i < 2; ++i) {
        CHECK(uhd_usrp_set_rx_rate(r->device, rate, i));
        CHECK(uhd_usrp_set_rx_antenna(r->device, "RX2", i));
        CHECK(uhd_usrp_set_rx_gain(r->device, gain, i, ""));
        r->channel = i;
        double actual = center;
        if (radio_tune(r, &actual) < 0)
            return -1;
    }
    uhd_stream_args_t args = {"fc32", "sc16", "", channels, 2};
    CHECK(uhd_rx_streamer_make(&r->stream));
    CHECK(uhd_usrp_get_rx_stream(r->device, &args, r->stream));
    CHECK(uhd_rx_streamer_num_channels(r->stream, &count));
    if (count != 2)
        return fail(r, "Zwei RX-Kanaele erforderlich");
    for (size_t ch = 0; ch < 2; ++ch) {
        double hz = 0, fs = 0, g = 0;
        CHECK(uhd_usrp_get_rx_freq(r->device, ch, &hz));
        CHECK(uhd_usrp_get_rx_rate(r->device, ch, &fs));
        CHECK(uhd_usrp_get_rx_gain(r->device, ch, "", &g));
        if (fabs(hz - center) > 1 || fabs(fs - rate) > 1 || fabs(g - gain) > .1)
            return fail(r, "Abweichende VNA-Empfangseinstellungen");
    }
    return 0;
}

int radio_capture_pair(Radio* r, void* reference, void* response, size_t count, double* timestamp,
                       double* latency) {
    for (size_t i = 0; i < 2; ++i) {
        bool locked = false;
        CHECK(uhd_usrp_get_rx_sensor(r->device, "lo_locked", i, &r->lock));
        CHECK(uhd_sensor_value_to_bool(r->lock, &locked));
        if (!locked)
            return fail(r, "VNA LO-Lock fehlt");
    }
    int64_t seconds = 0;
    double fraction = 0;
    CHECK(uhd_usrp_get_time_now(r->device, 0, &seconds, &fraction));
    fraction += .05;
    if (fraction >= 1) {
        ++seconds;
        fraction -= 1;
    }
    uhd_stream_cmd_t cmd = {UHD_STREAM_MODE_NUM_SAMPS_AND_DONE, count, false, seconds, fraction};
    CHECK(uhd_rx_streamer_issue_stream_cmd(r->stream, &cmd));
    for (size_t pos = 0; pos < count;) {
        void* buffers[] = {(char*)reference + pos * 2 * sizeof(float),
                           (char*)response + pos * 2 * sizeof(float)};
        size_t got = 0;
        CHECK(uhd_rx_streamer_recv(r->stream, buffers, count - pos, &r->metadata, 1., true, &got));
        uhd_rx_metadata_error_code_t code;
        CHECK(uhd_rx_metadata_error_code(r->metadata, &code));
        if (code != UHD_RX_METADATA_ERROR_CODE_NONE) {
            uhd_rx_metadata_strerror(r->metadata, r->error, sizeof r->error);
            return -1;
        }
        bool timed = false;
        CHECK(uhd_rx_metadata_has_time_spec(r->metadata, &timed));
        if (!timed || !got)
            return fail(r, "VNA-Zeitstempel fehlt oder Daten unvollstaendig");
        int64_t start = 0;
        double frac = 0;
        CHECK(uhd_rx_metadata_time_spec(r->metadata, &start, &frac));
        double t = (double)start + frac;
        if (!pos) {
            *timestamp = t;
            *latency = t - ((double)seconds + fraction);
            // External excitation is continuous. Both RX channels share the first
            // timestamp. Bound startup latency by the 8192-sample settling period.
            if (*latency < -0.5e-6 || *latency > 8192. / 2e6)
                return fail(r, "VNA-Start ausserhalb des Einschwingintervalls");
        } else if (fabs((t - *timestamp) * 2e6 - pos) > .25) {
            return fail(r, "Zeitstempelsprung im VNA-Empfang");
        }
        pos += got;
    }
    return 0;
}
