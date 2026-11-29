/*
 * vsyncsnd: does SDL's vsync wait in a desktop window starve a program's sound thread?
 *
 * A stand-in for a game: an OpenGL window (800x600, in the desktop) whose every frame takes a
 * fixed amount of main-thread CPU time (the "game"), and an SDL audio callback doing a fixed
 * amount of mixing per buffer (as OpenAL Soft's mixer does, which plays through SDL). It runs
 * phases with vsync (swap interval) and sound on or off and prints, for each, the frame rate,
 * how many frames took 80 ms or more, and the longest gap between audio callbacks.
 *
 * With sound on there is also dhewm3's "async" thread, as it is: 60 ticks a second on a fixed
 * timetable (next += 16.67 ms; a late tick runs at once, so missed ticks run back to back), each
 * doing `-a` ms of sound work under a mutex the main thread also takes once a frame, sleeping
 * with usleep() and then busy-waiting the last 0.1 ms (Sys_SleepUntilPrecise).
 *
 * On a Pi 4 with RISC3D 0.34 and !MesaLibs 20.3.5-26 (its shared SDL), dhewm3 fell into
 * stretches of ~100 ms frames with vsync and sound both on, and not with either off.
 *
 *   vsyncsnd [-t seconds] [-w work_ms] [-g gpu_layers] [-v voices] [-a async_ms] [phases]
 *   phases: a list of VS pairs, V = vsync 0/1, S = sound 0/1 (default "11 10 01 00")
 *   Keys while running: V toggles vsync, S toggles sound, Escape quits.
 *
 * Copyright (C) 2026 David Sharp. MIT licence.
 */
#include <SDL.h>
#include <SDL_opengl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define RATE 44100
#define TABLE 4096

static float wave[TABLE];
static int voices = 48;
static volatile Uint32 callbacks, max_gap_ms, last_cb_ms;
static int async_ms = 2, gpu_layers = 0;
static volatile int async_run, async_on;
static volatile Uint32 async_ticks, async_late_max;
static SDL_mutex *lock;

/* The mixer: `voices` voices, each a table-lookup oscillator with its own step and volume,
   mixed into float, then clipped to 16 bits. About what OpenAL does per output sample. */
static void SDLCALL mix(void *userdata, Uint8 *stream, int len)
{
    static float phase[256], acc[4096 * 2];
    Sint16 *out = (Sint16 *) stream;
    int frames = len / 4, v, i;
    Uint32 now = SDL_GetTicks();
    (void) userdata;
    if (last_cb_ms != 0 && now - last_cb_ms > max_gap_ms)
        max_gap_ms = now - last_cb_ms;
    last_cb_ms = now;
    callbacks++;
    if (frames > 4096)
        frames = 4096;
    memset(acc, 0, sizeof(float) * frames * 2);
    for (v = 0; v < voices; v++) {
        float step = (110.0f + 37.0f * v) * TABLE / RATE, vol = 0.5f / voices;
        float pan = (float) v / voices, p = phase[v];
        for (i = 0; i < frames; i++) {
            float s = wave[(int) p & (TABLE - 1)] * vol;
            acc[2 * i] += s * (1.0f - pan);
            acc[2 * i + 1] += s * pan;
            p += step;
            if (p >= TABLE)
                p -= TABLE;
        }
        phase[v] = p;
    }
    for (i = 0; i < frames * 2; i++) {
        float s = acc[i] * 32767.0f;
        out[i] = (Sint16) (s > 32767.0f ? 32767 : s < -32768.0f ? -32768 : s);
    }
}

static double now_ms(void)
{
    return SDL_GetPerformanceCounter() * 1000.0 / SDL_GetPerformanceFrequency();
}

static void busy_ms(double ms)
{
    double end = now_ms() + ms;
    volatile float x = 1.0f;
    while (now_ms() < end)
        x = x * 1.0000001f + 0.5f;
}

/* dhewm3's idCommonLocal::AsyncThread with Sys_SleepUntilPrecise (sys/posix/posix_main.cpp) */
static int SDLCALL async_thread(void *unused)
{
    double next = now_ms();
    (void) unused;
    while (async_run) {
        double late;
        if (async_on) {
            SDL_LockMutex(lock);
            busy_ms(async_ms);
            SDL_UnlockMutex(lock);
            async_ticks++;
        }
        next += 1000.0 / 60;
        late = now_ms() - next;
        if (late > async_late_max)
            async_late_max = (Uint32) late;
        if (next - now_ms() > 0.1)
            usleep((useconds_t) ((next - now_ms() - 0.1) * 1000.0));
        while (next - now_ms() >= 0.01)
            ;
    }
    return 0;
}

/* The game's work: busy for `ms` of main-thread time. */
static void work(int ms)
{
    Uint64 end = SDL_GetPerformanceCounter() + SDL_GetPerformanceFrequency() * (Uint64) ms / 1000;
    volatile float x = 1.0f;
    while (SDL_GetPerformanceCounter() < end)
        x = x * 1.0000001f + 0.5f;
}

static void draw(int frame)
{
    int i;
    glClearColor(0.1f, 0.1f, 0.15f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    /* GPU load: `-g` blended full-window quads (fill rate, as a game's many passes) */
    if (gpu_layers > 0) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glBegin(GL_QUADS);
        for (i = 0; i < gpu_layers; i++) {
            glColor4f((i % 3) * 0.5f, (i % 5) * 0.25f, (i % 7) * 0.15f, 0.05f);
            glVertex2f(-1, -1); glVertex2f(1, -1); glVertex2f(1, 1); glVertex2f(-1, 1);
        }
        glEnd();
        glDisable(GL_BLEND);
    }
    glBegin(GL_TRIANGLES);
    for (i = 0; i < 64; i++) {
        float a = (frame + i * 7) * 0.02f, r = 0.2f + 0.01f * i;
        glColor3f(0.5f + 0.5f * sinf(a), 0.5f + 0.5f * cosf(a * 1.3f), (float) i / 64);
        glVertex2f(r * cosf(a), r * sinf(a));
        glVertex2f(r * cosf(a + 2.1f), r * sinf(a + 2.1f));
        glVertex2f(r * cosf(a + 4.2f), r * sinf(a + 4.2f));
    }
    glEnd();
}

int main(int argc, char *argv[])
{
    int seconds = 20, work_ms = 20, nphases = 0, p, i, frame = 0, quit = 0;
    char phases[16][3];
    SDL_Window *win;
    SDL_GLContext gl;
    SDL_AudioDeviceID dev;
    SDL_AudioSpec want, have;

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-t") && i + 1 < argc) seconds = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-w") && i + 1 < argc) work_ms = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-v") && i + 1 < argc) voices = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-a") && i + 1 < argc) async_ms = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-g") && i + 1 < argc) gpu_layers = atoi(argv[++i]);
        else if (strlen(argv[i]) == 2 && nphases < 16) { memcpy(phases[nphases], argv[i], 3); nphases++; }
    }
    if (voices < 1) voices = 1;
    if (voices > 256) voices = 256;
    if (nphases == 0) {
        static const char *def[] = { "11", "10", "01", "00" };
        for (i = 0; i < 4; i++) memcpy(phases[i], def[i], 3);
        nphases = 4;
    }
    for (i = 0; i < TABLE; i++)
        wave[i] = sinf(i * 6.2831853f / TABLE);

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) {
        printf("SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    win = SDL_CreateWindow("vsyncsnd", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 800, 600, SDL_WINDOW_OPENGL);
    if (win == NULL || (gl = SDL_GL_CreateContext(win)) == NULL) {
        printf("window: %s\n", SDL_GetError());
        return 1;
    }
    SDL_zero(want);
    want.freq = RATE; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024;
    want.callback = mix;
    dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (dev == 0) {
        printf("audio: %s\n", SDL_GetError());
        return 1;
    }
    lock = SDL_CreateMutex();
    async_run = 1;
    SDL_CreateThread(async_thread, "async", NULL);
    printf("vsyncsnd: %d s a phase, %d ms of work a frame, %d GPU layers, %d voices, %d ms an async tick; audio %d Hz, %d frames a buffer\n",
           seconds, work_ms, gpu_layers, voices, async_ms, have.freq, have.samples);
    printf("GL: %s, %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));

    for (p = 0; p < nphases && !quit; p++) {
        int vsync = phases[p][0] == '1', sound = phases[p][1] == '1';
        Uint32 start, last, slow = 0, worst = 0, frames = 0;
        SDL_GL_SetSwapInterval(vsync);
        SDL_PauseAudioDevice(dev, !sound);
        async_on = sound; async_ticks = 0; async_late_max = 0;
        callbacks = 0; max_gap_ms = 0; last_cb_ms = 0;
        start = last = SDL_GetTicks();
        while (!quit && SDL_GetTicks() - start < (Uint32) seconds * 1000) {
            SDL_Event e;
            Uint32 now, ft;
            while (SDL_PollEvent(&e)) {
                if (e.type == SDL_QUIT) quit = 1;
                if (e.type == SDL_KEYDOWN) {
                    if (e.key.keysym.sym == SDLK_ESCAPE) quit = 1;
                    if (e.key.keysym.sym == SDLK_v) { vsync = !vsync; SDL_GL_SetSwapInterval(vsync); }
                    if (e.key.keysym.sym == SDLK_s) { sound = !sound; SDL_PauseAudioDevice(dev, !sound); async_on = sound; }
                }
            }
            SDL_LockMutex(lock);            /* the main thread's share of the sound system */
            SDL_UnlockMutex(lock);
            work(work_ms);
            draw(frame++);
            SDL_GL_SwapWindow(win);
            now = SDL_GetTicks();
            ft = now - last;
            last = now;
            frames++;
            if (ft >= 80) slow++;
            if (ft > worst) worst = ft;
        }
        printf("vsync %d, sound %d: %.1f fps, %u frames of 80 ms or more, worst %u ms; "
               "%u audio callbacks, longest gap %u ms; %u async ticks, latest %u ms late\n",
               vsync, sound, frames * 1000.0 / (SDL_GetTicks() - start), (unsigned) slow, (unsigned) worst,
               (unsigned) callbacks, (unsigned) max_gap_ms, (unsigned) async_ticks, (unsigned) async_late_max);
        fflush(stdout);
    }
    async_run = 0;
    SDL_CloseAudioDevice(dev);
    SDL_GL_DeleteContext(gl);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
