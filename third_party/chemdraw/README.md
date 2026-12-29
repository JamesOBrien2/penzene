# ChemDraw file format library

The CDX/CDXML object model and readers/writers released by Revvity (CambridgeSoft) under the
BSD 3-Clause license (`chemdraw/license.txt`), from https://github.com/Glysade/chemdraw v1.0.14,
the version RDKit 2026.03 uses. Penzene builds it as a private static library to read and write
binary CDX on every platform.

Changes for Penzene:
- `CoreChemistryAPI.h`: a static build exports nothing on any platform (marked in the file).
- `expatpp.h` / `expatpp.cpp`: Penzene's own minimal replacement for the expatpp wrapper over
  expat (MIT). The original expatpp is MPL 1.0, which isn't GPL-compatible, so it isn't included.
- Unused files are left out: `BasicTypes.h`, `CDXAttachedDataHelper`, `CDXBasicTypes.h`, `CDXTest.cpp`, `CDXUtils_Win`,
  `XMLDoc` and `ffMDL.h`.
- `UTF8Iterator.h`: fixed (its length and position were wrong, garbling text on writing).
- `CDXUnicode.cpp` includes CoreFoundation on macOS; `XMLParser.cpp` calls the replacement
  expatpp's constructor. Both are marked "Modified for Penzene".
- Damaged or unusual files no longer crash it or come out unreadable (each marked "Modified for Penzene"):
  `CoreChemistryAPI.h` (`DeleteAndNull` nulls the pointer), `CDXIO.cpp` (3-byte integers), `CDXIO.h` (strings
  of 64 KB and more), `CDXObject.cpp` (a nesting limit), `CDXSpectrum.cpp` (no data points), `CDXFontTable.cpp`
  (font names are escaped) and `CDXDocument.cpp` (a freed font table stayed listed).
- `CDXObject.cpp` drops control characters XML can't hold, and `CDXUnicode.cpp` reads text of an unknown
  character set as Windows-1252 on macOS too (both marked).
- Reading and writing faults fixed (each marked): `CDXArrow.cpp` (a dipole flag's value byte), `CDXMLParser.cpp`
  (colours are rounded), `CDXStdObjects.cpp` (unresolved bonds look atoms up in one index), `CDXText.cpp` (style runs
  outside the text) and `CDXUnicode.cpp` (a character the encoding lacks becomes ? on macOS).
- `cs_auto_buffer.h`: an include guard, so the library can be built several files at a time.
