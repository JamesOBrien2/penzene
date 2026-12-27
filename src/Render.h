#pragma once
// Drawing a Document: styles, themes, painting and export. No widgets, so the
// command line and (later) the Python API render exactly like the app.
#include "Document.h"

#include <QColor>
#include <QFont>
#include <QImage>
#include <QPainterPath>
#include <QStringList>
#include <optional>
#include <vector>

class QPainter;

struct RenderStyle {
    QColor ink = Qt::black;
    QColor error = QColor(220, 40, 40);
    double lineWidth = 0;  // > 0 overrides the drawing style's (toolbar icons)
    std::vector<QRectF>* labels = nullptr;  // if set: each atom's drawn label box (empty: none), for the selection's outline
    bool markValenceErrors = true;
    std::vector<QPainterPath>* shiftText = nullptr;  // if set: gets the predicted shifts' outlines, to fill with ink, instead of drawing them
};

// Screen colours. Exports and copies always use black ink on a clear
// background, so a dark theme never leaks into a paper.
struct Chrome {
    QColor border, secondary, accentBg;
};
struct Theme {
    QString name;
    bool dark = false;
    QColor paper = Qt::white, ink = Qt::black, error = QColor(220, 40, 40);
    QColor accent = QColor(40, 120, 255), hotspot = QColor(40, 170, 60);
    QColor window, surface, text;  // UI palette; invalid = leave Qt's own
    Chrome chromeColors;  // invalid colours use the preset's derived chrome
    bool isBuiltIn() const;
    QByteArray toJson() const;
    static std::optional<Theme> fromJson(const QByteArray& data);
};
std::vector<Theme> themes();  // "System" first; includes saved user themes
Theme theme(const QString& name);
bool saveUserTheme(const Theme& theme);  // atomically replaces a user theme of the same name
// The interface's colours beyond the palette: borders, secondary text and the accent's tint.
Chrome chrome(const Theme& t);

// A document style preset, like ChemDraw stationery. Lengths in points.
// Geometry is always drawn with 14.4 pt bonds, so every length here is in
// those model units; exports scale by bondLength / 14.4 to the style's size.
struct DrawingStyle {
    QString name;
    double bondLength;  // the style's own bond length, in points
    double lineWidth, boldWidth, wedgeWidth, hashSpacing;
    double bondSpacing;  // double-bond gap, as a fraction of the bond length
    double labelRadius;  // bonds stop this short of a label's centre
    QString font;
    QFont::Weight weight;
    double fontSize;
    double labelMargin = 1;
    double chainAngle = 120, snapAngle = 30, bondSpacingAbsolute = 0;
    bool italic = false;
    QString captionFont;
    int captionWeight = 400;
    double captionSize = 0;  // zero: inherit the atom-label size
    bool captionItalic = false;
    double scriptScale = 0.7, subscriptOffset = 0.35, superscriptOffset = 0.7;
    bool chargesOnAtom = false, rGroupSuperscript = false, hideImplicitHydrogens = false;
    std::optional<bool> aromaticCircles;  // unset: keep the document choice
    std::optional<bool> circledCharges;  // unset: keep the document choice
    QString carbonLabels;  // empty: keep the document choice; otherwise none, terminal or all
};
std::vector<DrawingStyle> drawingStyles();  // built-ins, then saved user styles; ACS 1996 first
DrawingStyle drawingStyle(const QString& name);  // unknown or empty: ACS 1996
DrawingStyle documentStyle(const Document& doc);  // its style, with labels sized by doc.labelRatio if set

// Paints a document in its drawing style. Shared by the canvas and export.
void paintDocument(QPainter& p, const Document& doc, const RenderStyle& style = {});
QRectF documentBounds(const Document& doc);
// What paintDocument actually paints (atom numbers, marks and labels): for export and print.
QRectF outputBounds(const Document& doc);
// Pages for laying a figure out at final size: paper, or a journal's column
// widths at its maximum figure height. Sizes and margins in points.
struct PageSize {
    QString name;
    QSizeF size;
    double margin = 0;
};
const std::vector<PageSize>& pageSizes();
QRectF pageRect(const Document& doc);  // model units; empty without a (known) page
double exportScale(const Document& doc);  // points per model unit in exports
struct ExportOptions {
    double dpi = 300;                     // PNG only
    QColor background = Qt::transparent;  // clear, or a colour to fill behind the drawing
    double scale = 1;                     // e.g. 0.85 to fit a journal column
    double margin = 0;                    // points of padding around the drawing
    bool markValenceErrors = true;
};
// Writes .svg, .png or .pdf (by extension), cropped to the drawing plus the margin.
bool exportDocument(const Document& doc, const QString& path, const ExportOptions& options = {});
// Replaces the file at `path` only once all of `data` is written.
bool writeWhole(const QString& path, const QByteArray& data);
QImage renderImage(const Document& doc, const ExportOptions& options = {});
QStringList nmrshiftdbNotice();
// A spectrum's legend (the molecule) in a top corner of `plot`, and how far to shrink every stick so that
// none, nor `clear` above it, reaches the legend. Sticks are (x, height as a fraction of the plot's).
struct Legend {
    QRectF rect;
    double scale = 1;
};
Legend placeLegend(const QRectF& plot, QSizeF size, const std::vector<QPointF>& sticks, double clear);  // the lines nmrshiftdb2's licence asks for wherever predicted shifts are shown
// A spectrum's trace as polylines, broken at each NaN height. Of the consecutive points sharing a pixel column (x
// in device pixels) only the first, lowest, highest and last are kept: all the column shows.
std::vector<std::vector<QPointF>> thinTrace(const std::vector<QPointF>& points);
QByteArray renderPng(const Document& doc, const ExportOptions& options = {});  // drawing in a text chunk
QByteArray renderSvg(const Document& doc, const ExportOptions& options = {});
QByteArray renderPdf(const Document& doc, const ExportOptions& options = {});  // vector, drawing attached
#ifdef Q_OS_WIN
QByteArray renderEmf(const Document& doc, const ExportOptions& options = {});  // Enhanced Metafile, for Office
#endif
QPainterPath arrowPath(const Arrow& a);
QFont labelFont(const DrawingStyle& s, double scale = 1);
DrawingStyle captionStyle(DrawingStyle style);
constexpr double kHeadLength = 6;  // an arrowhead of size 1, in drawing units
constexpr int kTabSpaces = 8;  // text tab stops, in spaces: the canvas and the text dialog agree
QPainterPath textPath(const Text& t, const DrawingStyle& s = drawingStyle({}), bool caption = true);
// How one line of text is set, character by character: formula counts subscripted, charges
// superscripted, and a ^ that marks a charge hidden (see Render.cpp).
enum class Script : char { Base, Sub, Super, Hidden };
std::vector<Script> scripts(const QString& line, bool rGroupSuperscript = false);
