#ifndef SIM_H
#define SIM_H

/// Width of the simulator viewport in pixels.
#define SIM_X_SIZE 1536 // 512
/// Height of the simulator viewport in pixels.
#define SIM_Y_SIZE 768 // 256

#ifndef __sim__
void simInit();
void app();
void simExit();
void simFlush();
void simPutPixel(int x, int y, int argb);
int simRand();
int simHasClick();
int simGetClick();
#endif // __sim__

#endif // SIM_H
