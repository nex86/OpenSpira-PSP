/* Shared by freecam.prx and src/freecam.c. */
#pragma once

typedef struct {               /* the argument of module_start is its address */
    void (*start)(const float *view);  /* from the picture that is shown; views as the game makes them, 4 x 4: world -> right, down, forward */
    void (*step)(unsigned buttons, const unsigned char *stick, float seconds); /* the PS2's buttons; 0 to 255, right and down */
    void (*view)(float *out);
    void (*eye)(float *out);
} FreeCam;
