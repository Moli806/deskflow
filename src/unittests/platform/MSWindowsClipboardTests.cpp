/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Chris Rizzitello <sithlord48@gmail.com>
 * SPDX-FileCopyrightText: (C) 2012 - 2016 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2002 Chris Schoeneman
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "MSWindowsClipboardTests.h"

#include "platform/MSWindowsClipboard.h"
#include "platform/MSWindowsClipboardBitmapConverter.h"

#include <QScopeGuard>
#include <QtEndian>

void MSWindowsClipboardTests::initTestCase()
{
  m_log.setFilter(LogLevel::Level::Verbose);

  MSWindowsClipboard clipboard(NULL);

  QVERIFY(clipboard.open(0));
  QVERIFY(clipboard.empty());
}

void MSWindowsClipboardTests::cleanupTestCase()
{
  initTestCase();
}

void MSWindowsClipboardTests::emptyUnusedClipboard()
{
  MSWindowsClipboard clipboard(NULL);
  QVERIFY(clipboard.open(0));
  QVERIFY(clipboard.emptyUnowned());
}

void MSWindowsClipboardTests::emptyOpenCalled()
{
  MSWindowsClipboard clipboard(NULL);
  QVERIFY(clipboard.open(0));
  QVERIFY(clipboard.empty());
}

void MSWindowsClipboardTests::emptySingleFormat()
{
  MSWindowsClipboard clipboard(NULL);
  QVERIFY(clipboard.open(0));

  clipboard.add(IClipboard::Format::Text, m_testString);
  QVERIFY(clipboard.empty());
  QVERIFY(!clipboard.has(IClipboard::Format::Text));
}

void MSWindowsClipboardTests::addValue()
{
  MSWindowsClipboard clipboard(NULL);
  QVERIFY(clipboard.open(0));

  clipboard.add(IClipboard::Format::Text, m_testString);
  QCOMPARE(clipboard.get(IClipboard::Format::Text), m_testString);
}

void MSWindowsClipboardTests::replaceValue()
{
  using enum IClipboard::Format;

  MSWindowsClipboard clipboard(NULL);
  QVERIFY(clipboard.open(0));

  clipboard.add(Text, m_testString);
  clipboard.add(Text, m_testString2);

  QCOMPARE(clipboard.get(Text), m_testString2);
}

void MSWindowsClipboardTests::openTimeIsOne()
{
  MSWindowsClipboard clipboard(NULL);
  QVERIFY(clipboard.open(1));
}

void MSWindowsClipboardTests::closeIsOpen()
{
  MSWindowsClipboard clipboard(NULL);
  QVERIFY(clipboard.open(1));
  clipboard.close();
}

void MSWindowsClipboardTests::getTimeOpenWithNoEmpty()
{
  MSWindowsClipboard clipboard(NULL);
  QVERIFY(clipboard.open(1));
  // this behavior is different to that of Clipboard which only
  // returns the value passed into open(t) after empty() is called.
  QCOMPARE(clipboard.getTime(), 1);
}

void MSWindowsClipboardTests::getTimeOpenAndEmpty()
{
  MSWindowsClipboard clipboard(NULL);
  QVERIFY(clipboard.open(1));
  QVERIFY(clipboard.empty());
  QCOMPARE(clipboard.getTime(), 1);
}

void MSWindowsClipboardTests::has_withFormatAdded()
{
  MSWindowsClipboard clipboard(NULL);
  QVERIFY(clipboard.open(0));
  QVERIFY(clipboard.empty());

  clipboard.add(IClipboard::Format::Text, m_testString);
  QVERIFY(clipboard.has(IClipboard::Format::Text));
}

void MSWindowsClipboardTests::has_withNoFormatAdded()
{
  MSWindowsClipboard clipboard(NULL);
  QVERIFY(clipboard.open(0));
  QVERIFY(clipboard.empty());
  QCOMPARE(clipboard.get(IClipboard::Format::Text), "");
}

void MSWindowsClipboardTests::getNonEmptyText()
{
  MSWindowsClipboard clipboard(NULL);
  QVERIFY(clipboard.open(0));
  QVERIFY(clipboard.empty());

  clipboard.add(IClipboard::Format::Text, m_testString);
  QCOMPARE(clipboard.get(IClipboard::Format::Text), m_testString);
}

void MSWindowsClipboardTests::isOwnedByDeskflow()
{
  MSWindowsClipboard clipboard(NULL);
  QVERIFY(clipboard.open(0));
  QVERIFY(clipboard.isOwnedByDeskflow());
}

void MSWindowsClipboardTests::normalisesMalformedMacBitmap()
{
  // A 1x1 top-down macOS DIB that incorrectly declares a V5 header.
  constexpr qsizetype headerSize = sizeof(BITMAPINFOHEADER);
  std::string dib(headerSize + 4, '\0');
  auto *raw = reinterpret_cast<quint8 *>(&dib[0]);
  qToLittleEndian<quint32>(sizeof(BITMAPV5HEADER), raw); // claims V5 but only has an INFOHEADER
  qToLittleEndian<quint32>(1, raw + 4);
  qToLittleEndian<quint32>(-1, raw + 8);
  qToLittleEndian<quint16>(1, raw + 12);
  qToLittleEndian<quint16>(32, raw + 14);
  qToLittleEndian<quint32>(BI_BITFIELDS, raw + 16);
  raw[headerSize + 3] = 0xff;

  MSWindowsClipboardBitmapConverter converter;
  const auto handle = converter.fromIClipboard(dib);
  QVERIFY(handle != nullptr);
  QCOMPARE(GlobalSize(handle), SIZE_T(headerSize + 4));
  const auto *result = static_cast<const quint8 *>(GlobalLock(handle));
  QVERIFY(result != nullptr);
  QCOMPARE(qFromLittleEndian<quint32>(result), quint32(headerSize));
  QCOMPARE(qFromLittleEndian<qint32>(result + 8), qint32(1));
  QCOMPARE(qFromLittleEndian<quint32>(result + 16), quint32(BI_RGB));
  QCOMPARE(qFromLittleEndian<quint32>(result + 20), quint32(4));
  QCOMPARE(result[headerSize + 3], quint8(0xff));
  GlobalUnlock(handle);
  GlobalFree(handle);
}

void MSWindowsClipboardTests::preservesNonStandardMaskV5Bitmap()
{
  // A complete 1x1 top-down V5 DIB with non-standard RGBA colour masks should pass through unchanged.
  constexpr qsizetype headerSize = sizeof(BITMAPV5HEADER);
  std::string dib(headerSize + 4, '\0');
  auto *raw = reinterpret_cast<quint8 *>(&dib[0]);
  qToLittleEndian<quint32>(headerSize, raw);
  qToLittleEndian<quint32>(1, raw + 4);
  qToLittleEndian<quint32>(-1, raw + 8);
  qToLittleEndian<quint16>(1, raw + 12);
  qToLittleEndian<quint16>(32, raw + 14);
  qToLittleEndian<quint32>(BI_BITFIELDS, raw + 16);
  qToLittleEndian<quint32>(0xff000000, raw + 40);
  qToLittleEndian<quint32>(0x00ff0000, raw + 44);
  qToLittleEndian<quint32>(0x0000ff00, raw + 48);
  qToLittleEndian<quint32>(0x000000ff, raw + 52);
  raw[headerSize] = 0x12;
  raw[headerSize + 1] = 0x34;
  raw[headerSize + 2] = 0x56;
  raw[headerSize + 3] = 0x78;

  MSWindowsClipboardBitmapConverter converter;
  const auto handle = converter.fromIClipboard(dib);
  QVERIFY(handle != nullptr);
  QCOMPARE(GlobalSize(handle), SIZE_T(dib.size()));
  const auto *result = static_cast<const char *>(GlobalLock(handle));
  QVERIFY(result != nullptr);
  QCOMPARE(std::string(result, GlobalSize(handle)), dib);
  GlobalUnlock(handle);
  GlobalFree(handle);
}

namespace {
std::string makeMacSrgbV5Bitmap(qint32 height, quint32 trailingBytes)
{
  constexpr qsizetype headerSize = sizeof(BITMAPV5HEADER);
  constexpr qsizetype pixelSize = 16;
  std::string dib(static_cast<size_t>(headerSize + pixelSize) + trailingBytes, '\0');
  auto *raw = reinterpret_cast<quint8 *>(&dib[0]);
  qToLittleEndian<quint32>(headerSize, raw);
  qToLittleEndian<qint32>(2, raw + 4);
  qToLittleEndian<qint32>(height, raw + 8);
  qToLittleEndian<quint16>(1, raw + 12);
  qToLittleEndian<quint16>(32, raw + 14);
  qToLittleEndian<quint32>(BI_BITFIELDS, raw + 16);
  qToLittleEndian<quint32>(pixelSize, raw + 20);
  qToLittleEndian<quint32>(0x00ff0000, raw + 40);
  qToLittleEndian<quint32>(0x0000ff00, raw + 44);
  qToLittleEndian<quint32>(0x000000ff, raw + 48);
  qToLittleEndian<quint32>(0xff000000, raw + 52);
  qToLittleEndian<quint32>(LCS_sRGB, raw + 56);
  for (qsizetype i = 0; i < pixelSize; ++i) {
    raw[headerSize + i] = static_cast<quint8>(0x10 + i);
  }
  for (quint32 i = 0; i < trailingBytes; ++i) {
    raw[static_cast<size_t>(headerSize + pixelSize) + i] = 0xaa;
  }
  return dib;
}
} // namespace

void MSWindowsClipboardTests::normalisesMacV5Bitmap_data()
{
  QTest::addColumn<qint32>("height");
  QTest::addColumn<quint32>("trailingBytes");
  QTest::newRow("top-down") << qint32(-2) << quint32(0);
  QTest::newRow("bottom-up") << qint32(2) << quint32(0);
  QTest::newRow("top-down-with-profile") << qint32(-2) << quint32(32);
}

void MSWindowsClipboardTests::normalisesMacV5Bitmap()
{
  QFETCH(qint32, height);
  QFETCH(quint32, trailingBytes);

  const auto dib = makeMacSrgbV5Bitmap(height, trailingBytes);
  MSWindowsClipboardBitmapConverter converter;
  const auto handle = converter.fromIClipboard(dib);
  QVERIFY(handle != nullptr);
  const auto *result = static_cast<const char *>(GlobalLock(handle));
  if (result == nullptr) {
    GlobalFree(handle);
    QFAIL("Could not lock converted bitmap");
  }
  const std::string actual(result, GlobalSize(handle));
  GlobalUnlock(handle);
  GlobalFree(handle);

  constexpr qsizetype infoSize = sizeof(BITMAPINFOHEADER);
  constexpr qsizetype pixelSize = 16;
  QCOMPARE(actual.size(), size_t(infoSize + pixelSize));

  const auto *actualBytes = reinterpret_cast<const quint8 *>(actual.data());
  QCOMPARE(qFromLittleEndian<quint32>(actualBytes), quint32(infoSize));
  QCOMPARE(qFromLittleEndian<qint32>(actualBytes + 4), qint32(2));
  QCOMPARE(qFromLittleEndian<qint32>(actualBytes + 8), qint32(2));
  QCOMPARE(qFromLittleEndian<quint16>(actualBytes + 12), quint16(1));
  QCOMPARE(qFromLittleEndian<quint16>(actualBytes + 14), quint16(32));
  QCOMPARE(qFromLittleEndian<quint32>(actualBytes + 16), quint32(BI_RGB));
  QCOMPARE(qFromLittleEndian<quint32>(actualBytes + 20), quint32(pixelSize));

  const auto pixels = dib.substr(sizeof(BITMAPV5HEADER), pixelSize);
  const auto expectedPixels = height < 0 ? pixels.substr(8) + pixels.substr(0, 8) : pixels;
  QCOMPARE(actual.substr(infoSize), expectedPixels);

  const auto owner =
      CreateWindowExW(0, L"STATIC", L"Deskflow clipboard test", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
  QVERIFY(owner != nullptr);
  const auto cleanup = qScopeGuard([&] {
    CloseClipboard();
    DestroyWindow(owner);
  });
  MSWindowsClipboard clipboard(owner);
  clipboard.close();
  QVERIFY(clipboard.open(0));
  QVERIFY(clipboard.empty());
  clipboard.add(IClipboard::Format::Bitmap, dib);
  clipboard.close();
  QVERIFY(IsClipboardFormatAvailable(CF_DIB) != FALSE);
  QVERIFY(IsClipboardFormatAvailable(CF_BITMAP) != FALSE);
}

QTEST_MAIN(MSWindowsClipboardTests)
