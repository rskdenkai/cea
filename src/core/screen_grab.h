#ifndef CEA_CORE_SCREEN_GRAB_H
#define CEA_CORE_SCREEN_GRAB_H

#include "image_buffer.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace cea {

// Win9x GDI cannot BitBlt a 16/24bpp screen into a 32bpp DIB section; the bits stay zero.
bool IsWin9xGdi();

// Creates a bitmap suitable for drawing into: a 32bpp DIB section on NT-based
// systems, or a screen-depth compatible bitmap on Win9x.
bool CreateGrabBitmap(HDC dc, int width, int height, HBITMAP* bitmap,
                      void** dib_bits);

// Converts the bitmap back to RGBA, either from the DIB bits or via GetDIBits.
bool GrabBitmapToRgba(HDC dc, HBITMAP bitmap, const void* dib_bits, int width,
                      int height, RgbaImage* out);

// Blits a screen rectangle and returns the pixels as RGBA.
bool GrabRectToRgba(HDC dc, int left, int top, int width, int height,
                    bool capture_blt, RgbaImage* out);

// Waits until the compositor has presented pending window changes. Only needed
// on Vista/7 with Aero: a display-DC BitBlt there can read the previous frame,
// which makes two matte exposures identical. Returns true if DWM was flushed;
// older systems and other Windows versions just get GdiFlush().
bool SyncComposition();

}

#endif
