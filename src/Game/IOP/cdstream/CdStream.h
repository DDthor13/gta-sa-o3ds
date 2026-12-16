// The CD image streaming layer's interface (eecdstream_osw.cpp). Android declares these where it calls them; this is
// their home, with PC's signatures (eecdstream_osw.cpp's matched definitions).
#pragma once

#include "../../Core/dma.h"

// names ours, not the original's (unconfirmed)
#define MAX_CDIMAGES 32  // image files open at once
#define CDSTREAM_SECTOR_SIZE 2048  // the unit of a stream position and size
// a stream position holds the image in its top 8 bits and the sector in the rest
#define CDSTREAM_IMAGE_SHIFT 24
#define CDSTREAM_SECTOR_MASK 0xffffff
// CdStreamGetStatus's codes, besides 0 (idle). Real names unknown: named from their use in CdStreamGetStatus, as
// Android's streaming.cpp names them (was 255, 250 and 254)
#define CDSTREAM_STATUS_READING 255
#define CDSTREAM_STATUS_QUEUED 250
#define CDSTREAM_STATUS_READ_ERROR 254

extern char gCdImageNames[MAX_CDIMAGES][64];  // #4452: an image name's 64 bytes, as Android has them

// PC only: the first image's size
int32 GetGTA3ImgSize();
void CdStreamInit(int numChannels);
void CdStreamShutdown();
// The image's handle (its index in a position's top 8 bits), or -1 if it can't be opened or all MAX_CDIMAGES are in
// use (#5711, #5713: PC returned 0, the first image's handle, or wrote past its table)
int CdStreamOpen(const char *pFilename, bool bUseHardDrive);
int CdStreamRead(int cid, void *pBuffer, unsigned int posn, unsigned int size);
int CdStreamGetStatus(int cid);
int CdStreamGetLastPosn();
int CdStreamSync(int cid);
// Not PC's (#5706): wait at most `microseconds` for channel cid's read to end. 1 if no read is queued or in flight on
// it (then CdStreamGetStatus gives its result), 0 if the time ran out first. Unlike CdStreamSync it doesn't take the
// read's error: CdStreamGetStatus still reports it. Real name unknown: there's no such function in PC or Android
int CdStreamWait(int cid, unsigned int microseconds);
void CdStreamRemoveImages();
