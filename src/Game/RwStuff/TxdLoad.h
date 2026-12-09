// TxdLoad.cpp's texture dictionary readers. Android declares these where it calls them; this is their home.
#pragma once

#include <rwcore.h>

RwTexDictionary *RwTexDictionaryGtaStreamRead(RwStream *pStream);
RwTexDictionary *RwTexDictionaryGtaStreamRead1(RwStream *pStream);
RwTexDictionary *RwTexDictionaryGtaStreamRead2(RwStream *pStream, RwTexDictionary *texDict);
#ifdef PLATFORM_3DS
// task-6.34: a dictionary read over several frames
// - Begin reads the header, no texture
// - Some reads at least one texture, until the deadline
// - deadlineUs 0 reads every remaining texture
RwTexDictionary *RwTexDictionaryGtaStreamReadBegin(RwStream *pStream);
RwTexDictionary *RwTexDictionaryGtaStreamReadSome(RwStream *pStream, RwTexDictionary *texDict, RwUInt32 deadlineUs,
                                                  RwInt32 *remaining);
#endif
