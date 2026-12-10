#ifndef GTASA_3DS_VIEW_ASPECT_H
#define GTASA_3DS_VIEW_ASPECT_H

// task-6.117: top-screen 3D view aspect
void PortViewAspectSetMode(int mode);
int PortViewAspectMode();
float PortViewAspect(float gameAspect, float screenWidth, float screenHeight);
float PortViewSpriteHeight(float screenWidth, float screenHeight);

#endif
