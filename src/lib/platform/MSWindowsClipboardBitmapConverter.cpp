/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2012 - 2016 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-FileCopyrightText: (C) 2004 Chris Schoeneman
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "platform/MSWindowsClipboardBitmapConverter.h"

#include "base/Log.h"

#include <QtEndian>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace {
bool normaliseMacDib(const std::string &data, std::string &normalisedData)
{
  if (data.size() < sizeof(BITMAPINFOHEADER)) {
    return false;
  }

  const auto *bytes = reinterpret_cast<const quint8 *>(data.data());
  BITMAPINFOHEADER header{};
  std::memcpy(&header, bytes, sizeof(header));
  const auto headerSize = qFromLittleEndian<quint32>(bytes);

  if (header.biWidth <= 0 || header.biHeight == 0 || header.biPlanes != 1 || header.biBitCount != 32) {
    return false;
  }

  const int64_t height64 =
      header.biHeight < 0 ? -static_cast<int64_t>(header.biHeight) : static_cast<int64_t>(header.biHeight);
  if (height64 <= 0 || height64 > std::numeric_limits<LONG>::max()) {
    return false;
  }

  const auto width = static_cast<size_t>(header.biWidth);
  const auto heightAbs = static_cast<size_t>(height64);
  if (width > std::numeric_limits<size_t>::max() / 4) {
    return false;
  }
  const auto rowSize = width * 4;
  if (rowSize > std::numeric_limits<size_t>::max() / heightAbs) {
    return false;
  }
  const auto pixelSize = rowSize * heightAbs;
  if (pixelSize > std::numeric_limits<DWORD>::max()) {
    return false;
  }

  constexpr quint32 kMaskRed = 0x00FF0000u;
  constexpr quint32 kMaskGreen = 0x0000FF00u;
  constexpr quint32 kMaskBlue = 0x000000FFu;
  constexpr quint32 kMaskAlpha = 0xFF000000u;

  const auto hasStandardBgraMasks = [&](size_t maskOffset) {
    return qFromLittleEndian<quint32>(bytes + maskOffset) == kMaskRed &&
           qFromLittleEndian<quint32>(bytes + maskOffset + 4) == kMaskGreen &&
           qFromLittleEndian<quint32>(bytes + maskOffset + 8) == kMaskBlue;
  };

  size_t pixelOffset = 0;
  if (headerSize > sizeof(BITMAPINFOHEADER) && header.biCompression == BI_BITFIELDS &&
      data.size() - sizeof(BITMAPINFOHEADER) == pixelSize) {
    // macOS can describe an INFOHEADER-sized 32-bit pixel payload as a V5 DIB.
    // Windows then interprets the first pixels as V5 colour masks. The pixel
    // bytes are ordinary BGRA, so publish a canonical BI_RGB DIB instead.
    pixelOffset = sizeof(BITMAPINFOHEADER);
  } else if (headerSize > sizeof(BITMAPINFOHEADER) && headerSize <= data.size() &&
             data.size() - headerSize >= pixelSize) {
    // Normalise complete V2/V3/V4/V5 macOS DIBs (such as top-down V5 BI_BITFIELDS
    // screenshots, optionally with trailing ICC profile data) to canonical BI_RGB.
    if (header.biCompression == BI_BITFIELDS) {
      if (headerSize < 52 || !hasStandardBgraMasks(sizeof(BITMAPINFOHEADER))) {
        return false;
      }
      if (headerSize >= 56) {
        const auto alphaMask = qFromLittleEndian<quint32>(bytes + 52);
        if (alphaMask != kMaskAlpha && alphaMask != 0u) {
          return false;
        }
      }
    } else if (header.biCompression != BI_RGB) {
      return false;
    }
    pixelOffset = headerSize;
  } else if (headerSize == sizeof(BITMAPINFOHEADER) && header.biCompression == BI_BITFIELDS &&
             data.size() >= sizeof(BITMAPINFOHEADER) + 12 &&
             data.size() - (sizeof(BITMAPINFOHEADER) + 12) >= pixelSize) {
    if (!hasStandardBgraMasks(sizeof(BITMAPINFOHEADER))) {
      return false;
    }
    pixelOffset = sizeof(BITMAPINFOHEADER) + 12;
  } else if (headerSize == sizeof(BITMAPINFOHEADER) && header.biCompression == BI_RGB && header.biHeight < 0 &&
             data.size() - sizeof(BITMAPINFOHEADER) >= pixelSize) {
    pixelOffset = sizeof(BITMAPINFOHEADER);
  } else {
    return false;
  }

  const bool topDown = header.biHeight < 0;
  header.biSize = sizeof(BITMAPINFOHEADER);
  header.biHeight = static_cast<LONG>(heightAbs);
  header.biCompression = BI_RGB;
  header.biSizeImage = static_cast<DWORD>(pixelSize);
  header.biClrUsed = 0;
  header.biClrImportant = 0;

  normalisedData.clear();
  normalisedData.reserve(sizeof(header) + pixelSize);
  normalisedData.append(reinterpret_cast<const char *>(&header), sizeof(header));

  const auto *pixels = bytes + pixelOffset;
  if (topDown) {
    // Windows clipboard consumers expect bottom-up rows when synthesising CF_BITMAP.
    for (size_t y = heightAbs; y-- > 0;) {
      normalisedData.append(reinterpret_cast<const char *>(pixels + y * rowSize), rowSize);
    }
  } else {
    normalisedData.append(reinterpret_cast<const char *>(pixels), pixelSize);
  }

  LOG_INFO(
      "normalised clipboard bitmap (%zux%zu, srcHeader=%u, topDown=%d) to bottom-up BI_RGB",
      width,
      heightAbs,
      static_cast<unsigned>(headerSize),
      topDown ? 1 : 0
  );
  return true;
}
} // namespace

//
// MSWindowsClipboardBitmapConverter
//

IClipboard::Format MSWindowsClipboardBitmapConverter::getFormat() const
{
  return IClipboard::Format::Bitmap;
}

UINT MSWindowsClipboardBitmapConverter::getWin32Format() const
{
  return CF_DIB;
}

HANDLE
MSWindowsClipboardBitmapConverter::fromIClipboard(const std::string &data) const
{
  std::string normalisedData;
  const auto *clipboardData = &data;
  if (normaliseMacDib(data, normalisedData)) {
    clipboardData = &normalisedData;
  }

  // copy to memory handle
  HGLOBAL gData = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, clipboardData->size());
  if (gData != nullptr) {
    // get a pointer to the allocated memory
    char *dst = (char *)GlobalLock(gData);
    if (dst != nullptr) {
      memcpy(dst, clipboardData->data(), clipboardData->size());
      GlobalUnlock(gData);
    } else {
      GlobalFree(gData);
      gData = nullptr;
    }
  }

  return gData;
}

std::string MSWindowsClipboardBitmapConverter::toIClipboard(HANDLE data) const
{
  // get datator
  LPVOID src = GlobalLock(data);
  if (src == nullptr) {
    return std::string();
  }
  uint32_t srcSize = (uint32_t)GlobalSize(data);

  // check image type
  const BITMAPINFO *bitmap = static_cast<const BITMAPINFO *>(src);
  LOG(
      (CLOG_INFO "bitmap: %dx%d %d", bitmap->bmiHeader.biWidth, bitmap->bmiHeader.biHeight,
       (int)bitmap->bmiHeader.biBitCount)
  );
  if (bitmap->bmiHeader.biPlanes == 1 && (bitmap->bmiHeader.biBitCount == 24 || bitmap->bmiHeader.biBitCount == 32) &&
      bitmap->bmiHeader.biCompression == BI_RGB) {
    // already in canonical form
    std::string image(static_cast<char const *>(src), srcSize);
    GlobalUnlock(data);
    return image;
  }

  // create a destination DIB section
  LOG_INFO("convert image from: depth=%d comp=%d", bitmap->bmiHeader.biBitCount, bitmap->bmiHeader.biCompression);
  void *raw;
  BITMAPINFOHEADER info;
  LONG w = bitmap->bmiHeader.biWidth;
  LONG h = bitmap->bmiHeader.biHeight;
  const LONG absHeight = (h < 0) ? -h : h;
  info.biSize = sizeof(BITMAPINFOHEADER);
  info.biWidth = w;
  info.biHeight = h;
  info.biPlanes = 1;
  info.biBitCount = 32;
  info.biCompression = BI_RGB;
  info.biSizeImage = 0;
  info.biXPelsPerMeter = 1000;
  info.biYPelsPerMeter = 1000;
  info.biClrUsed = 0;
  info.biClrImportant = 0;
  HDC dc = GetDC(nullptr);
  HBITMAP dst = CreateDIBSection(dc, (BITMAPINFO *)&info, DIB_RGB_COLORS, &raw, nullptr, 0);
  if (dst == nullptr || raw == nullptr) {
    LOG_WARN("failed to allocate destination bitmap for clipboard image");
    ReleaseDC(nullptr, dc);
    GlobalUnlock(data);
    return std::string();
  }

  // find the start of the pixel data
  const char *srcBits = (const char *)bitmap + bitmap->bmiHeader.biSize;
  if (bitmap->bmiHeader.biBitCount >= 16) {
    if (bitmap->bmiHeader.biCompression == BI_BITFIELDS &&
        (bitmap->bmiHeader.biBitCount == 16 || bitmap->bmiHeader.biBitCount == 32)) {
      srcBits += 3 * sizeof(DWORD);
    }
  } else if (bitmap->bmiHeader.biClrUsed != 0) {
    srcBits += bitmap->bmiHeader.biClrUsed * sizeof(RGBQUAD);
  } else {
    // http://msdn.microsoft.com/en-us/library/ke55d167(VS.80).aspx
    srcBits += (1i64 << bitmap->bmiHeader.biBitCount) * sizeof(RGBQUAD);
  }

  // copy source image to destination image
  HDC dstDC = CreateCompatibleDC(dc);
  HGDIOBJ oldBitmap = SelectObject(dstDC, dst);
  SetDIBitsToDevice(dstDC, 0, 0, w, absHeight, 0, 0, 0, absHeight, srcBits, bitmap, DIB_RGB_COLORS);
  SelectObject(dstDC, oldBitmap);
  DeleteDC(dstDC);
  GdiFlush();

  // extract data
  std::string image((const char *)&info, info.biSize);
  image.append((const char *)raw, static_cast<size_t>(4) * static_cast<size_t>(w) * static_cast<size_t>(absHeight));

  // clean up GDI
  DeleteObject(dst);
  ReleaseDC(nullptr, dc);

  // release handle
  GlobalUnlock(data);

  return image;
}
