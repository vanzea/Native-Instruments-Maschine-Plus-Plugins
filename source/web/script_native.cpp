// Runs a fixed test script through the wrapper natively and writes the output as raw floats.
#include "veldwerk_wasm.cpp"
#include <cstdio>
#include <cstdlib>
extern "C" void run_script (int scene, int seconds, FILE* f);
int main (int argc, char** argv) {
    int scene = atoi (argv[1]), seconds = atoi (argv[2]); FILE* f = fopen (argv[3], "wb");
    vw_init (48000); vw_set (0, scene / 5.0);
    for (int b = 0; b < seconds * 375; b++) {
        if (b == 375 * 3) vw_note (36 + (scene % 8), .9f, 17);            // a pad
        if (b == 375 * 6) vw_set (1, 0.8);                                // a knob turned while playing
        if (b == 375 * 9) vw_set (12, 0.7);
        vw_process (128, 1);
        fwrite (vw_left (), 4, 128, f); fwrite (vw_right (), 4, 128, f);
    }
    fclose (f); return 0;
}
