// libjpeg's interface, as far as the game's wrapper in jpeg.cpp uses it. libjpeg is a library, linked from its asm, so
// these are declarations only. Written from the asm, not from libjpeg's source: only the members jpeg.cpp touches are
// named, at the offsets its code reads and writes, and the sizes are the ones it passes to jpeg_CreateCompress and
// jpeg_CreateDecompress. Names are those Android's jpeg.cpp uses.
#pragma once

#if defined(GTASA_PORT_IJG_JPEGLIB)
// The Linux port builds libjpeg 6b from thirdparty/ and compiles jpeg.cpp against its real header (port/linux's
// CMakeLists.txt): the layout below is i386's, so on a 64-bit target the sizes passed to jpeg_CreateCompress and
// jpeg_CreateDecompress, and the error manager jpeg_std_error fills, would be too small
#include <stdio.h>
#if defined(PLATFORM_3DS) && defined(__cplusplus)
extern "C" {
#include <jpeglib.h>
}
#else
#include <jpeglib.h>
#endif
#else

#include <stddef.h>

// returned in al and tested with test al, al: Windows' unsigned char, not an int
typedef unsigned char boolean;
typedef unsigned char JSAMPLE;
typedef JSAMPLE *JSAMPROW;
typedef JSAMPROW *JSAMPARRAY;
typedef unsigned int JDIMENSION;
typedef unsigned char JOCTET;

#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif

#define JPEG_LIB_VERSION 62
#define JPEG_HEADER_OK 1

enum J_COLOR_SPACE
{
    JCS_RGB = 2,
};

enum J_DCT_METHOD
{
    JDCT_FLOAT = 2,
};

struct jpeg_compress_struct;
struct jpeg_decompress_struct;
typedef jpeg_compress_struct *j_compress_ptr;
typedef jpeg_decompress_struct *j_decompress_ptr;

// 0x84 bytes, from the frames of JPegCompressScreen and JPegDecompressToRaster
struct jpeg_error_mgr
{
    char pad0[0x84];
};

struct jpeg_destination_mgr
{
    JOCTET *next_output_byte;
    size_t free_in_buffer;
    void (*init_destination)(j_compress_ptr cinfo);
    boolean (*empty_output_buffer)(j_compress_ptr cinfo);
    void (*term_destination)(j_compress_ptr cinfo);
};

struct jpeg_source_mgr
{
    const JOCTET *next_input_byte;
    size_t bytes_in_buffer;
    void (*init_source)(j_decompress_ptr cinfo);
    boolean (*fill_input_buffer)(j_decompress_ptr cinfo);
    void (*skip_input_data)(j_decompress_ptr cinfo, long num_bytes);
    boolean (*resync_to_restart)(j_decompress_ptr cinfo, int desired);
    void (*term_source)(j_decompress_ptr cinfo);
};

// 0x168 bytes
struct jpeg_compress_struct
{
    jpeg_error_mgr *err;
    char pad4[0x14];
    jpeg_destination_mgr *dest;
    JDIMENSION image_width;
    JDIMENSION image_height;
    int input_components;
    J_COLOR_SPACE in_color_space;
    char pad2c[0x8c];
    J_DCT_METHOD dct_method;
    char padbc[0x14];
    JDIMENSION next_scanline;
    char padd4[0x94];
};

// 0x1b0 bytes
struct jpeg_decompress_struct
{
    jpeg_error_mgr *err;
    char pad4[0x14];
    jpeg_source_mgr *src;
    char pad1c[0x28];
    J_DCT_METHOD dct_method;
    char pad48[0x18];
    JDIMENSION output_height;
    char pad64[0x14];
    JDIMENSION output_scanline;
    char pad7c[0x134];
};

jpeg_error_mgr *jpeg_std_error(jpeg_error_mgr *err);
void jpeg_CreateCompress(j_compress_ptr cinfo, int version, size_t structsize);
void jpeg_CreateDecompress(j_decompress_ptr cinfo, int version, size_t structsize);
void jpeg_destroy_compress(j_compress_ptr cinfo);
void jpeg_destroy_decompress(j_decompress_ptr cinfo);
void jpeg_set_defaults(j_compress_ptr cinfo);
void jpeg_start_compress(j_compress_ptr cinfo, boolean write_all_tables);
JDIMENSION jpeg_write_scanlines(j_compress_ptr cinfo, JSAMPARRAY scanlines, JDIMENSION num_lines);
void jpeg_finish_compress(j_compress_ptr cinfo);
int jpeg_read_header(j_decompress_ptr cinfo, boolean require_image);
boolean jpeg_start_decompress(j_decompress_ptr cinfo);
JDIMENSION jpeg_read_scanlines(j_decompress_ptr cinfo, JSAMPARRAY scanlines, JDIMENSION max_lines);
boolean jpeg_finish_decompress(j_decompress_ptr cinfo);
boolean jpeg_resync_to_restart(j_decompress_ptr cinfo, int desired);

#define jpeg_create_compress(cinfo) jpeg_CreateCompress((cinfo), JPEG_LIB_VERSION, sizeof(jpeg_compress_struct))
#define jpeg_create_decompress(cinfo) jpeg_CreateDecompress((cinfo), JPEG_LIB_VERSION, sizeof(jpeg_decompress_struct))

#endif
