#ifndef GTASA_3DS_VIEW_ASPECT_H
#define GTASA_3DS_VIEW_ASPECT_H

// task-6.117: top-screen 3D view aspect
void PortViewAspectSetMode(int mode);
int PortViewAspectMode();
float PortViewAspect(float gameAspect, float screenWidth, float screenHeight);
float PortViewSpriteHeight(float screenWidth, float screenHeight);

// task-6.118: in-game 2D horizontal layout
void PortHudLayoutSetMode(int mode);
int PortHudLayoutMode();
float PortHudMultX(float screenWidth, float screenHeight, bool frontend);
float PortHudCanvasLeft(float screenWidth, float screenHeight, bool frontend);
void PortHudSqueezeRange(float screenWidth, float screenHeight, bool frontend, float *left, float *right);
void PortHudCanvasSpan(float *left, float *right, float screenWidth, float screenHeight, bool frontend);
bool PortHudFrontendActive();

#endif
