#ifndef GTASA_3DS_VIEW_ASPECT_H
#define GTASA_3DS_VIEW_ASPECT_H

// Top-screen 3D view aspect ratio configuration and helpers.
void PortViewAspectSetMode(int mode);
int PortViewAspectMode();
float PortViewAspect(float gameAspect, float screenWidth, float screenHeight);
float PortViewSpriteHeight(float screenWidth, float screenHeight);

// In-game 2D HUD horizontal scaling and canvas layout helpers.
void PortHudLayoutSetMode(int mode);
int PortHudLayoutMode();
float PortHudMultX(float screenWidth, float screenHeight, bool frontend);
float PortHudCanvasLeft(float screenWidth, float screenHeight, bool frontend);
void PortHudSqueezeRange(float screenWidth, float screenHeight, bool frontend, float *left, float *right);
void PortHudCanvasSpan(float *left, float *right, float screenWidth, float screenHeight, bool frontend);
bool PortHudFrontendActive();

#endif
