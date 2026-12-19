// SDL audio underrun probe for the Brick: audiotest SAMPLES SECONDS [tone]
// Opens 44.1 kHz s16 stereo with SAMPLES frames per buffer, plays silence (or a
// quiet 440 Hz tone) for SECONDS, then prints the obtained spec, the callback
// count and the largest gap between callbacks. alsa-lib prints its own
// "underrun occurred" lines to stderr.
#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Uint64 last, max_gap, calls;
static int tone;
static double phase;

static void fill(void *user, Uint8 *stream, int len) {
    (void)user;
    Uint64 now = SDL_GetPerformanceCounter();
    if (last && now - last > max_gap) max_gap = now - last;
    last = now;
    calls++;
    Sint16 *out = (Sint16 *)stream;
    int frames = len / 4;
    for (int i = 0; i < frames; i++) {
        Sint16 v = 0;
        if (tone) {
            v = (Sint16)(sin(phase) * 2000);
            phase += 2 * M_PI * 440 / 44100;
        }
        out[2 * i] = out[2 * i + 1] = v;
    }
}

int main(int argc, char **argv) {
    int samples = argc > 1 ? atoi(argv[1]) : 1024;
    int seconds = argc > 2 ? atoi(argv[2]) : 10;
    tone = argc > 3 && strcmp(argv[3], "tone") == 0;
    if (SDL_Init(SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_AudioSpec want = {0}, have;
    want.freq = 44100;
    want.format = AUDIO_S16LSB;
    want.channels = 2;
    want.samples = (Uint16)samples;
    want.callback = fill;
    SDL_AudioDeviceID dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (!dev) {
        fprintf(stderr, "open: %s\n", SDL_GetError());
        return 1;
    }
    SDL_PauseAudioDevice(dev, 0);
    SDL_Delay(seconds * 1000);
    SDL_CloseAudioDevice(dev);
    printf("driver %s, %d Hz, %d ch, %d frames per buffer, %llu callbacks, max gap %.1f ms (buffer %.1f ms)\n",
           SDL_GetCurrentAudioDriver(), have.freq, have.channels, have.samples,
           (unsigned long long)calls, max_gap * 1000.0 / SDL_GetPerformanceFrequency(),
           have.samples * 1000.0 / have.freq);
    SDL_Quit();
    return 0;
}
