// Decodes a PNG stored in the exe's resources into a bitmap GDI can alpha-blend.
#pragma once

#include <windows.h>

namespace idesk {

// Loads the RCDATA resource `id` and scales it, keeping its aspect ratio, to
// fit inside max_width x max_height. Returns a 32-bit premultiplied-alpha
// bitmap (draw it with AlphaBlend) and its size, or nullptr on failure.
// When `dark_ink` is not CLR_INVALID, every pixel that is not bright cyan is
// recoloured to it (keeping its alpha): the logo's dark lettering then reads
// on a dark background while its light-blue initial keeps its colour.
// The caller owns the bitmap (DeleteObject). COM must be initialized.
[[nodiscard]] HBITMAP load_png_resource(HINSTANCE instance, int id, int max_width, int max_height,
                                        SIZE& size, COLORREF dark_ink = CLR_INVALID);

} // namespace idesk
