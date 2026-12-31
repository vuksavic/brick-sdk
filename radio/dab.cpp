// Turns raw samples of a DAB block into its station list and one station's sound, with welle.io's receiver.
//   radio-dab [STATION]     samples on stdin, 2048000 per second as the dongle gives them; STATION is its id in hex
// Its own program, as rtl_433 is, so a decoder that stops takes nothing else with it, and its GPL stays here.
// Out come records: a letter, the length as two bytes with the low one first, and the content.
//   E  the name of the block            S  "ID NAME" of a station        T  the text the station sends
//   Q  "1 12.3": in step or not, and the signal in dB                    A  sound, 48000 per second, 16 bit, mono
#include <cstring>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>
#include "radio-receiver.h"

static void say(char kind, const void *data, size_t n) {
    static std::mutex one;
    std::lock_guard<std::mutex> hold(one);
    const unsigned char head[3] = {(unsigned char)kind, (unsigned char)n, (unsigned char)(n >> 8)};
    if (n > 0xffff || fwrite(head, 3, 1, stdout) != 1 || (n && fwrite(data, n, 1, stdout) != 1) || fflush(stdout)) _exit(1);
}
static void say(char kind, const std::string &s) { say(kind, s.data(), std::min(s.size(), (size_t)1000)); }

// Reading waits for stdin, so the receiver goes exactly as fast as the samples come.
struct input : InputInterface {
    std::vector<unsigned char> data = std::vector<unsigned char>(1 << 18);
    size_t from = 0, to = 0;
    bool ended = false;

    int32_t getSamplesToRead() override {
        if (from) memmove(&data[0], &data[from], to - from), to -= from, from = 0;
        if (to < data.size() / 2 && !ended) {
            ssize_t n = read(0, &data[to], data.size() - to);
            if (n > 0) to += (size_t)n;
            else ended = true;
        }
        return (int32_t)(to / 2);
    }
    int32_t getSamples(DSPCOMPLEX *out, int32_t n) override {
        n = std::min(n, (int32_t)((to - from) / 2));
        for (int32_t i = 0; i < n; i++, from += 2) out[i] = DSPCOMPLEX((data[from] - 127.5f) / 128, (data[from + 1] - 127.5f) / 128);
        return n;
    }
    bool is_ok() override { return !ended; }
    bool restart() override { return true; }
    void stop() override {}
    void reset() override {}
    void setFrequency(int) override {}
    int getFrequency() const override { return 0; }
    std::vector<DSPCOMPLEX> getSpectrumSamples(int) override { return {}; }
    float setGain(int) override { return 0; }
    float getGain() const override { return 0; }
    int getGainCount() override { return 0; }
    void setAgc(bool) override {}
    std::string getDescription() override { return "stdin"; }
};

struct control : RadioControllerInterface {
    std::atomic<int> sync{0};
    std::atomic<float> snr{0};
    void onSNR(float v) override { snr = v; }
    void onSyncChange(char v) override { sync = v; }
    void onInputFailure() override { _exit(0); }
    void onFrequencyCorrectorChange(int, int) override {}
    void onSignalPresence(bool) override {}
    void onServiceDetected(uint32_t) override {}
    void onNewEnsemble(uint16_t) override {}
    void onSetEnsembleLabel(DabLabel &) override {}
    void onDateTimeUpdate(const dab_date_time_t &) override {}
    void onFIBDecodeSuccess(bool, const uint8_t *) override {}
    void onNewImpulseResponse(std::vector<float> &&) override {}
    void onConstellationPoints(std::vector<DSPCOMPLEX> &&) override {}
    void onNewNullSymbol(std::vector<DSPCOMPLEX> &&) override {}
    void onTIIMeasurement(tii_measurement_t &&) override {}
    void onMessage(message_level_t, const std::string &a, const std::string &b) override { fprintf(stderr, "dab: %s %s\n", a.c_str(), b.c_str()); }
};

struct station : ProgrammeHandlerInterface {
    double at = 0;   // where the next sound sample lies between the last ones, for stations that send fewer than 48000
    float last = 0;
    void onNewAudio(std::vector<int16_t> &&in, int rate, const std::string &) override { // always left and right
        std::vector<int16_t> out;
        if (rate <= 0) return;
        for (size_t i = 0; i + 1 < in.size(); i += 2) {
            float now = (in[i] + in[i + 1]) / 2.f;
            for (; at < 1; at += rate / 48000.) out.push_back((int16_t)(last + (now - last) * at));
            at -= 1;
            last = now;
        }
        for (size_t i = 0; i < out.size(); i += 1024) say('A', &out[i], std::min(out.size() - i, (size_t)1024) * 2);
    }
    void onNewDynamicLabel(const std::string &s) override { say('T', s); }
    void onFrameErrors(int) override {}
    void onRsErrors(bool, int) override {}
    void onAacErrors(int) override {}
    void onMOT(const mot_file_t &) override {}
    void onPADLengthError(size_t, size_t) override {}
};

int main(int argc, char **argv) {
    const uint32_t wanted = argc > 1 ? (uint32_t)strtoul(argv[1], nullptr, 16) : 0;
    static input in;
    static control ctl;
    static station out;
    static RadioReceiver rx(ctl, in, RadioReceiverOptions());
    std::map<uint32_t, std::string> known;
    std::string block;
    bool playing = false;
    rx.restart(false);
    for (;; usleep(200000)) {
        char line[32];
        snprintf(line, sizeof line, "%d %.1f", (int)ctl.sync, (double)ctl.snr);
        say('Q', line);
        const std::string name = rx.getEnsembleLabel().utf8_label();
        if (!name.empty() && name != block) say('E', block = name);
        for (const auto &s : rx.getServiceList()) {
            const std::string label = s.serviceLabel.utf8_label();
            if (label.empty() || !rx.serviceHasAudioComponent(s)) continue;
            if (known[s.serviceId] != label) {
                snprintf(line, sizeof line, "%x ", s.serviceId);
                say('S', line + (known[s.serviceId] = label));
            }
            if (s.serviceId == wanted && !playing) playing = rx.playSingleProgramme(out, "", s);
        }
    }
}
