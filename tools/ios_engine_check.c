/* Builds Nolve's engine (ios/Nolve/Engine/scape_engine.c) on the host and checks it plays: boot, load SPLINTER,
 * play, audition a note, read the state, keep the store. CI runs it (see .github/workflows/ci.yml). */
#include <math.h>
#include <stdio.h>
#include "nolve_engine.h"

int main(void)
{
    static float l[441], r[441];
    double sum = 0;
    nv_state_t st;
    uint32_t n, i, k;
    nv_boot(0, 0);
    for (i = 0; i < 1200; i++) {             /* 12 s in blocks of 10 ms */
        if (i == 100)
            nv_load_demo(4);
        if (i == 150)
            nv_play(1);
        if (i == 600)
            nv_note(0, 1);
        if (i == 640)
            nv_note(0, 0);
        nv_render(l, r, 441);
        if (i > 200)
            for (k = 0; k < 441; k++)
                sum += (double)l[k] * l[k] + (double)r[k] * r[k];
    }
    nv_state(&st);
    nv_saved(&n);
    printf("playing %d, %d bpm, key %d %s, bar %d, demo %s, rms %.4f, store %u bytes\n", st.playing, st.bpm, st.key,
           nv_scale_name(st.scale), st.bar, nv_demo_name(st.scene), sqrt(sum / (1000.0 * 882)), n);
    if (!st.playing || st.scene != 4 || st.bar < 3 || sum < 1.0 || n != 1048576u) {
        printf("FAIL\n");
        return 1;
    }
    printf("ok\n");
    return 0;
}
