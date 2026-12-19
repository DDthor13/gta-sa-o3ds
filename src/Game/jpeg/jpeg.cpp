#include "jpeg.h"

#if defined(PLATFORM_3DS) && defined(GTASA_PORT_IJG_JPEGLIB)
#include "../RwStuff/MemoryMgr.h"
#endif

#include <stdio.h>
#include <string.h>

#include "../Core/FileMgr.h"
#include "../FrontEnd/Frontend.h"
#include "../skeleton/skeleton.h"
// the original's file works out Camera.h and handlingMgr.h's constants at startup (850560-850600, #383)
#include "../Core/Camera.h"
#include "../Vehicles/handlingMgr.h"
#ifdef PLATFORM_3DS
#include <windows.h>
#endif

// defined last to first of the original's .bss (bd0160-c02b84): the precompiled header lays out the last defined first
unsigned int g_tmp_buffer_offset;
unsigned int g_tmp_buffer_size;
char **g_tmp_buffer;
static unsigned char jpegBuffer[JPEG_BUFFER_SIZE];
static s_native gFileId;
#ifdef PLATFORM_3DS
static bool g_jpegWriteFailed;
#endif
static int32 gBufferId;
static __declspec(align(16)) uint8 gJPegScanline[JPEG_SCANLINE_BUFFER_SIZE];

uint32 *pDst;

void InitSource(j_decompress_ptr cinfo)
{
}

void TermSource(j_decompress_ptr cinfo)
{
}

void BufferInitDestination(j_compress_ptr cinfo)
{
    cinfo->dest->next_output_byte = jpegBuffer;
    cinfo->dest->free_in_buffer = sizeof(jpegBuffer);
}

// The buffer destination appends each full jpegBuffer to *g_tmp_buffer; once the caller's buffer would overflow,
// the data is dropped (the JPEG comes out truncated) rather than failing
boolean BufferEmptyOutputBuffer(j_compress_ptr cinfo)
{
    if (g_tmp_buffer_offset + sizeof(jpegBuffer) < g_tmp_buffer_size)
    {
        memcpy(*g_tmp_buffer + g_tmp_buffer_offset, jpegBuffer, sizeof(jpegBuffer));
        g_tmp_buffer_offset += sizeof(jpegBuffer);
    }

    cinfo->dest->next_output_byte = jpegBuffer;
    cinfo->dest->free_in_buffer = sizeof(jpegBuffer);
    return TRUE;
}

void BufferTermDestination(j_compress_ptr cinfo)
{
    int32 size = (int32)(cinfo->dest->next_output_byte - jpegBuffer);

    if (g_tmp_buffer_offset + size < g_tmp_buffer_size)
    {
        memcpy(*g_tmp_buffer + g_tmp_buffer_offset, jpegBuffer, size);
        // original bug: advances by the whole buffer, not the size bytes copied, so the size the caller gets back
        // is rounded up to a multiple of sizeof(jpegBuffer)
        g_tmp_buffer_offset += sizeof(jpegBuffer);
    }
}

boolean BufferFillInputBuffer(j_decompress_ptr cinfo)
{
    int32 bytes = sizeof(jpegBuffer);  // unused: libGTASA's DWARF (190, const 204800)

    memcpy(jpegBuffer, FrontEndMenuManager.gallery_image_buffer + gBufferId, sizeof(jpegBuffer));

    cinfo->src->next_input_byte = jpegBuffer;
    cinfo->src->bytes_in_buffer = sizeof(jpegBuffer);

    gBufferId += sizeof(jpegBuffer);

    return TRUE;
}

void BufferSkipInputData(j_decompress_ptr cinfo, long int numBytes)
{
}

boolean HDFillInputBuffer(j_decompress_ptr cinfo)
{
    int32 bytes = CFileMgr::Read(gFileId, (char *)jpegBuffer, sizeof(jpegBuffer));

    if (bytes <= 0)
        return FALSE;

    cinfo->src->next_input_byte = jpegBuffer;
    cinfo->src->bytes_in_buffer = bytes;
    return TRUE;
}

void HDSkipInputData(j_decompress_ptr cinfo, long int numBytes)
{
    CFileMgr::Seek(gFileId, numBytes, SEEK_CUR);
}

void InitDestination(j_compress_ptr cinfo)
{
#ifdef PLATFORM_3DS
    g_jpegWriteFailed = false;
#endif
    cinfo->dest->next_output_byte = jpegBuffer;
    cinfo->dest->free_in_buffer = sizeof(jpegBuffer);
}

boolean HDEmptyOutputBuffer(j_compress_ptr cinfo)
{
#ifdef PLATFORM_3DS
    if (!g_jpegWriteFailed)
    {
        int32 written = CFileMgr::Write(gFileId, (char *)jpegBuffer, sizeof(jpegBuffer));
        if (written != (int32)sizeof(jpegBuffer) || CFileMgr::GetErrorReadWrite(gFileId))
            g_jpegWriteFailed = true;
    }
#else
    CFileMgr::Write(gFileId, (char *)jpegBuffer, sizeof(jpegBuffer));
#endif

    cinfo->dest->next_output_byte = jpegBuffer;
    cinfo->dest->free_in_buffer = sizeof(jpegBuffer);
    return TRUE;
}

void HDTermDestination(j_compress_ptr cinfo)
{
    int32 size = (int32)(cinfo->dest->next_output_byte - jpegBuffer);

#ifdef PLATFORM_3DS
    if (size > 0 && !g_jpegWriteFailed)
    {
        int32 written = CFileMgr::Write(gFileId, (char *)jpegBuffer, size);
        if (written != size || CFileMgr::GetErrorReadWrite(gFileId))
            g_jpegWriteFailed = true;
    }
#else
    if (size > 0)
        CFileMgr::Write(gFileId, (char *)jpegBuffer, size);
#endif
}

void JPegCompressScreen(RwCamera *pCamera, jpeg_destination_mgr &dest_mgr)
{
    jpeg_compress_struct cinfo;
    jpeg_error_mgr jerr;

    RwImage *pImage = RsGrabScreen(pCamera);
    if (!pImage)
        return;

    cinfo.err = jpeg_std_error(&jerr);

    jpeg_create_compress(&cinfo);

    cinfo.in_color_space = JCS_RGB;
    jpeg_set_defaults(&cinfo);

    cinfo.image_width = pImage->width;
    cinfo.image_height = pImage->height;
    cinfo.input_components = JPEG_BYTES_PER_PIXEL;
    cinfo.dct_method = JDCT_FLOAT;

    cinfo.dest = &dest_mgr;

    jpeg_start_compress(&cinfo, TRUE);

    int32 scanline = 0;
    uint8 *pBuffer = pImage->cpPixels;

    uint8 *pScanBuffer = pBuffer;
    while (cinfo.next_scanline < cinfo.image_height)
    {
        pScanBuffer = pBuffer + scanline * pImage->width * JPEG_BYTES_PER_PIXEL;
        if (jpeg_write_scanlines(&cinfo, &pScanBuffer, 1) != 1)
            break;
        scanline++;
    }

    jpeg_finish_compress(&cinfo);
    jpeg_destroy_compress(&cinfo);

    if (pImage)
        RwImageDestroy(pImage);
}

bool CopyCameraRasterScanlineToTexture(RwRaster *pRaster, int32 scanline, uint32 start_x, uint32 end_x)
{
    for (uint32 i = start_x; i < end_x; i++)
    {
        // RV: libGTASA declares rgb as a CRGBA (DWARF line 739; Android's CRGBA rgb(r, g, b, 255)); declared so, it
        // calls PC's out-of-line CRGBA::CRGBA(r, g, b, a) (7170c0), and PC's function makes no such call, so PC's
        // source didn't have it
        RwRGBA rgb = {gJPegScanline[i * JPEG_BYTES_PER_PIXEL], gJPegScanline[i * JPEG_BYTES_PER_PIXEL + 1],
                      gJPegScanline[i * JPEG_BYTES_PER_PIXEL + 2], 255};
        *pDst = RwRGBAToPixel(&rgb, RwRasterGetFormat(pRaster));
        pDst++;
    }

    return true;
}

bool8 JPegDecompressToRaster(RwRaster *pRaster, jpeg_source_mgr &src_mgr)
{
    jpeg_decompress_struct cinfo;
    jpeg_error_mgr jerr;

    cinfo.err = jpeg_std_error(&jerr);
    jpeg_create_decompress(&cinfo);

    cinfo.src = &src_mgr;

    if (jpeg_read_header(&cinfo, TRUE) != JPEG_HEADER_OK)
    {
        jpeg_destroy_decompress(&cinfo);
        return false;
    }

    cinfo.dct_method = JDCT_FLOAT;

    if (!jpeg_start_decompress(&cinfo))
    {
        jpeg_destroy_decompress(&cinfo);
        return false;
    }

    int32 scanline = 0;
    uint8 *pBuffer;
    bool8 success = false;

    pDst = (uint32 *)RwRasterLock(pRaster, 0, rwRASTERLOCKWRITE);

    while (cinfo.output_scanline < cinfo.output_height)
    {
        pBuffer = gJPegScanline;
        if (jpeg_read_scanlines(&cinfo, &pBuffer, 1) != 1)
        {
            success = false;
            break;
        }
        success = true;
        // only columns 64-576 of each scanline go into the raster (pDst advances 512 pixels a line)
        CopyCameraRasterScanlineToTexture(pRaster, scanline, JPEG_CAPTURE_START_X, JPEG_CAPTURE_END_X);
        scanline++;
    }

    RwRasterUnlock(pRaster);
    pDst = NULL;

    if (success)
        jpeg_finish_decompress(&cinfo);

    jpeg_destroy_decompress(&cinfo);

    return success;
}

void JPegCompressScreenToBuffer(RwCamera *pCamera, char **buffer, unsigned int *size)
{
    g_tmp_buffer = buffer;
    g_tmp_buffer_size = *size;
    g_tmp_buffer_offset = 0;

    jpeg_destination_mgr dest_mgr;

    dest_mgr.init_destination = BufferInitDestination;
    dest_mgr.empty_output_buffer = BufferEmptyOutputBuffer;
    dest_mgr.term_destination = BufferTermDestination;

    JPegCompressScreen(pCamera, dest_mgr);

    *size = g_tmp_buffer_offset;
}

// Decodes the menu's gallery image: buffer is only checked for NULL, the data comes from
// FrontEndMenuManager.gallery_image_buffer, read sizeof(jpegBuffer) at a time
bool8 JPegDecompressToVramFromBuffer(RwRaster *pRaster, char **buffer)
{
    jpeg_source_mgr src_mgr;

    if (buffer == NULL)
        return false;

    gBufferId = 0;

    int32 bytes = sizeof(jpegBuffer);  // unused: libGTASA's DWARF (451, const 204800)
    memcpy(jpegBuffer, FrontEndMenuManager.gallery_image_buffer, sizeof(jpegBuffer));

    src_mgr.init_source = InitSource;
    src_mgr.fill_input_buffer = BufferFillInputBuffer;
    src_mgr.skip_input_data = BufferSkipInputData;
    src_mgr.resync_to_restart = jpeg_resync_to_restart;
    src_mgr.term_source = TermSource;

    src_mgr.next_input_byte = jpegBuffer;

    JPegDecompressToRaster(pRaster, src_mgr);

    return true;
}

void JPegCompressScreenToFile(RwCamera *pCamera, const char *pFilename)
{
#ifdef PLATFORM_3DS
    if (!pFilename || !pFilename[0])
        return;

    // Capture the framebuffer before opening any file so failed grabs leave nothing.
    RwImage *pImage = RsGrabScreen(pCamera);
    if (!pImage)
        return;

    char tmpPath[FILEMGR_DIR_NAME_SIZE + 8];
    int tmpLen = snprintf(tmpPath, sizeof(tmpPath), "%s.tmp", pFilename);
    if (tmpLen <= 0 || tmpLen >= (int)sizeof(tmpPath))
    {
        RwImageDestroy(pImage);
        return;
    }

    gFileId = CFileMgr::OpenFile(tmpPath, "wb");
    if (gFileId <= 0)
    {
        RwImageDestroy(pImage);
        return;
    }

    g_jpegWriteFailed = false;
    jpeg_destination_mgr dest_mgr;
    dest_mgr.init_destination = InitDestination;
    dest_mgr.empty_output_buffer = HDEmptyOutputBuffer;
    dest_mgr.term_destination = HDTermDestination;

    jpeg_compress_struct cinfo;
    jpeg_error_mgr jerr;
    cinfo.err = jpeg_std_error(&jerr);
    jpeg_create_compress(&cinfo);

    cinfo.in_color_space = JCS_RGB;
    jpeg_set_defaults(&cinfo);
    cinfo.image_width = pImage->width;
    cinfo.image_height = pImage->height;
    cinfo.input_components = JPEG_BYTES_PER_PIXEL;
    cinfo.dct_method = JDCT_FLOAT;
    cinfo.dest = &dest_mgr;

    jpeg_start_compress(&cinfo, TRUE);

    int32 scanline = 0;
    uint8 *pBuffer = pImage->cpPixels;
    while (!g_jpegWriteFailed && cinfo.next_scanline < cinfo.image_height)
    {
        uint8 *pScanBuffer = pBuffer + scanline * pImage->width * JPEG_BYTES_PER_PIXEL;
        if (jpeg_write_scanlines(&cinfo, &pScanBuffer, 1) != 1)
        {
            g_jpegWriteFailed = true;
            break;
        }
        scanline++;
    }

    bool completed = !g_jpegWriteFailed && cinfo.next_scanline == cinfo.image_height;
    if (completed)
        jpeg_finish_compress(&cinfo);
    jpeg_destroy_compress(&cinfo);
    RwImageDestroy(pImage);

    int32 closeRes = CFileMgr::CloseFile(gFileId);
    gFileId = 0;

    // Publish the finished photo atomically and remove temporary data on any error.
    if (!completed || g_jpegWriteFailed || closeRes != 0 ||
        !MoveFileExA(tmpPath, pFilename, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        DeleteFileA(tmpPath);
    }
#else
    jpeg_destination_mgr dest_mgr;

    gFileId = CFileMgr::OpenFile(pFilename, "wb");
    if (gFileId <= 0)
        return;

    dest_mgr.init_destination = InitDestination;
    dest_mgr.empty_output_buffer = HDEmptyOutputBuffer;
    dest_mgr.term_destination = HDTermDestination;

    JPegCompressScreen(pCamera, dest_mgr);

    CFileMgr::CloseFile(gFileId);
#endif
}

#if defined(PLATFORM_3DS) && defined(GTASA_PORT_IJG_JPEGLIB)
// Provide C-linkage libjpeg memory hooks bridging to CMemoryMgr for C-compiled libjpeg.
extern "C" {
#include <jerror.h>
#include <jmemsys.h>

GLOBAL(void *)
jpeg_get_small(j_common_ptr cinfo, size_t sizeofobject)
{
    return (void *)CMemoryMgr::Malloc(sizeofobject, 0);
}

GLOBAL(void)
jpeg_free_small(j_common_ptr cinfo, void *object, size_t sizeofobject)
{
    CMemoryMgr::Free(object);
}

GLOBAL(void FAR *)
jpeg_get_large(j_common_ptr cinfo, size_t sizeofobject)
{
    return (void FAR *)CMemoryMgr::Malloc(sizeofobject, 0);
}

GLOBAL(void)
jpeg_free_large(j_common_ptr cinfo, void FAR *object, size_t sizeofobject)
{
    CMemoryMgr::Free(object);
}

GLOBAL(long)
jpeg_mem_available(j_common_ptr cinfo, long min_bytes_needed, long max_bytes_needed, long already_allocated)
{
    return max_bytes_needed;
}

GLOBAL(void)
jpeg_open_backing_store(j_common_ptr cinfo, backing_store_ptr info, long total_bytes_needed)
{
    ERREXIT(cinfo, JERR_NO_BACKING_STORE);
}

GLOBAL(long)
jpeg_mem_init(j_common_ptr cinfo)
{
    return 0;
}

GLOBAL(void)
jpeg_mem_term(j_common_ptr cinfo)
{
}
}
#endif
