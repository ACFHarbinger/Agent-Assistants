#pragma once

#include <QImageReader>

namespace rp::dashboard {

// Qt refuses to decode an image past 256 MB and hands back a null one. Source art goes past that
// (a 9852x6969 scan needs 262 MB, and 16-bit files need twice as much). 1024 MB is 268 megapixels
// at 8 bits a channel, and still stops a broken file. QT_IMAGEIO_MAXALLOC overrides it.
inline void allow_large_art_images() { QImageReader::setAllocationLimit(1024); }

}  // namespace rp::dashboard
