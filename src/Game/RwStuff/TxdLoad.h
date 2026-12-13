// TxdLoad.cpp's texture dictionary readers. Android declares these where it calls them; this is their home.
#pragma once

#include <rwcore.h>

RwTexDictionary *RwTexDictionaryGtaStreamRead(RwStream *pStream);
RwTexDictionary *RwTexDictionaryGtaStreamRead1(RwStream *pStream);
RwTexDictionary *RwTexDictionaryGtaStreamRead2(RwStream *pStream, RwTexDictionary *texDict);
#ifdef PLATFORM_3DS
// Split dictionary loading across frames using a microsecond deadline:
// - Begin reads only the dictionary header without decoding textures.
// - Some decodes at least one texture until the microsecond deadline expires.
// - Passing a zero deadline decodes every remaining texture immediately.
RwTexDictionary *RwTexDictionaryGtaStreamReadBegin(RwStream *pStream);
RwTexDictionary *RwTexDictionaryGtaStreamReadSome(RwStream *pStream, RwTexDictionary *texDict, RwUInt32 deadlineUs,
                                                  RwInt32 *remaining);
#endif
