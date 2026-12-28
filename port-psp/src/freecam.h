/* The free camera (freecam.c, the module freecam/). */
#pragma once

extern volatile int freecam_on;
int freecam_switch(int on);     /* -1 = its module does not start */
void freecam_step(void);        /* before each step of the main loop */
void freecam_view(float *view); /* 4 x 4, changed while it is on */
int freecam_eye(float *at);
