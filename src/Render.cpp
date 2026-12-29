#include "Render.h"
#include "Styles.h"
#include "Chem.h"
#include "Geometry.h"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QCryptographicHash>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QImage>
#include <QPaintEngine>
#include <QPainter>
#include <QPicture>
#include <QSet>
#include <QPainterPath>
#include <QRegularExpression>
#include <QPdfWriter>
#include <QSaveFile>
#include <QSvgGenerator>
#include <algorithm>
#include <limits>
#include <numbers>
#include <optional>
#include <tuple>
#include <utility>
#include <numeric>

// Publisher values are physical points, converted once to model coordinates below.
// Model units per point for a style's native values (bond length / 14.4 undone).
constexpr double kJdp = kBondLength / 14.17, kRsc = kBondLength / 12.2;

const std::vector<DrawingStyle>& builtInDrawingStyles() {
    static const std::vector<DrawingStyle> styles = [] {
        std::vector<DrawingStyle> out{
            // ACS 1996 stationery and Revvity's published settings, in physical points.
            {"ACS 1996", 14.4, 0.6, 2.0, 3.0, 2.5, 0.18, 0, "Arial", QFont::Normal, 10, 1.6},
            // JDPReport.cds; convert its real-point dimensions to model coordinates once.
            {"JDP", 14.17, 0.879 * kJdp, 1.814 * kJdp, 1.5 * 1.814 * kJdp, 1.814 * kJdp,
             0.18, 0, "IBM Plex Sans", QFont::Light, 10 * kJdp, 1.162 * kJdp},
            // Current RSC author instructions give these point values, including stereo width.
            {"RSC", 12.2, 0.5 * kRsc, 1.6 * kRsc, 1.6 * kRsc, 1.8 * kRsc,
             0.20, 0, "Helvetica", QFont::Normal, 7 * kRsc, 1.25 * kRsc}
        };
        out.back().snapAngle = 15;
        // Final-size publisher settings; sources and editorial conventions are in docs/journal-styles.md.
        StyleSettings nature{"Nature", 10.8, 0.021 * 72 / 2.54, 0.055 * 72 / 2.54, 1.5 * 0.055 * 72 / 2.54,
                             0.06 * 72 / 2.54, 0.18, 0, 0.042 * 72 / 2.54, "Helvetica", 400, 6};
        nature.captionFont = "Helvetica";
        nature.captionSize = 6;
        nature.chargesOnAtom = nature.rGroupSuperscript = true;
        nature.carbonLabels = "none";
        nature.circledCharges = nature.aromaticCircles = false;
        out.push_back(modelStyle(nature));
        StyleSettings angew{"Angewandte", 17, 0.75, 2.6015625, 1.5 * 2.6015625, 2.6015625, 0.18, 0, 2, "Arial", 400, 12};
        // The publisher asks for 7–8 pt at final size; scale its linked 12 pt template once.
        for (auto member : {&StyleSettings::bondLength, &StyleSettings::lineWidth, &StyleSettings::boldWidth,
                            &StyleSettings::wedgeWidth, &StyleSettings::hashSpacing, &StyleSettings::labelMargin, &StyleSettings::fontSize})
            angew.*member *= 8.0 / 12;
        out.push_back(modelStyle(angew));
        out.push_back(modelStyle({"SYNLETT/SYNTHESIS", 0.357 * 72 / 2.54, 0.02 * 72 / 2.54, 0.049 * 72 / 2.54, 1.5 * 0.049 * 72 / 2.54,
                                 0.062 * 72 / 2.54, 0.18, 0, 0.032 * 72 / 2.54, "Arial", 400, 6}));
        return out;
    }();
    return styles;
}

std::vector<DrawingStyle> drawingStyles() {
    auto out = builtInDrawingStyles();
    for (const auto& s : userDrawingStyles()) out.push_back(modelStyle(s));
    return out;
}

// Called many times per paint, so only a name that isn't built in reads the user's styles folder;
// a saved style can't take a built-in name.
DrawingStyle drawingStyle(const QString& name) {
    const auto& builtins = builtInDrawingStyles();
    if (name.isEmpty()) return builtins[0];
    for (const auto& s : builtins)
        if (s.name == name) return s;
    for (const auto& s : userDrawingStyles())
        if (s.name == name) return modelStyle(s);
    return builtins[0];
}
// Carbons are skeletal unless alone or the document asks for their labels.
static bool hasLabel(const Document& doc, int i, const std::vector<int>& degree) {
    if (doc.atoms[i].z == 0 && doc.atoms[i].label.isEmpty()) return false;  // attachment point, η centroid: a bare point
    if (doc.atoms[i].z != 6 || degree[i] == 0 || !doc.atoms[i].label.isEmpty() || doc.atoms[i].isotope) return true;
    return doc.carbonLabels == Document::CarbonLabels::All ||
           (doc.carbonLabels == Document::CarbonLabels::Terminal && degree[i] == 1);
}

// ---------------------------------------------------------------- rendering

DrawingStyle documentStyle(const Document& doc) {
    DrawingStyle st = doc.styleSettings ? modelStyle(*doc.styleSettings) : drawingStyle(doc.style);
    if (doc.labelRatio > 0) {  // text and the bonds' clearance around labels scale together
        const double k = doc.labelRatio * kBondLength / st.fontSize;
        st.fontSize *= k, st.labelRadius *= k;
    }
    return st;
}

QFont labelFont(const DrawingStyle& s, double scale) {
    QFont f(s.font);
    f.setWeight(s.weight);
    f.setItalic(s.italic);
    // QFont's integer pixel size truncates publisher sizes after physical scaling.
    f.setPointSizeF(s.fontSize * scale * 72.0 / QFontMetricsF(f).fontDpi());
    return f;
}

DrawingStyle captionStyle(DrawingStyle style) {
    if (!style.captionFont.isEmpty()) style.font = style.captionFont;
    if (style.captionSize > 0) style.fontSize = style.captionSize;
    style.weight = QFont::Weight(style.captionWeight);
    style.italic = style.captionItalic;
    return style;
}

// Text as outlines, so it scales identically on screen, SVG, PDF and PNG.
static void drawText(QPainter& p, const QString& s, QPointF baselineLeft, const QFont& f) {
    QPainterPath path;
    path.addText(baselineLeft, f, s);
    p.fillPath(path, p.pen().color());
}

// A line's outline cut into its letters: Qt fills one path far more slowly the more letters it holds (#786).
static std::vector<QPainterPath> letters(const QPainterPath& line) {
    std::vector<QPainterPath> out;
    double right = 0;  // of the letter so far
    for (int i = 0, end; i < line.elementCount(); i = end) {
        QPainterPath contour(line.elementAt(i));
        for (end = i + 1; end < line.elementCount() && !line.elementAt(end).isMoveTo(); ++end) {
            if (line.elementAt(end).isLineTo()) contour.lineTo(line.elementAt(end));
            else contour.cubicTo(line.elementAt(end), line.elementAt(end + 1), line.elementAt(end + 2)), end += 2;
        }
        const QRectF box = contour.controlPointRect();
        if (out.empty() || box.left() > right) {  // clear of the last: not a hole in it, or a dot over it
            out.emplace_back().setFillRule(line.fillRule());
            right = box.right();
        }
        right = std::max(right, box.right());
        out.back().addPath(contour);
    }
    return out;
}

// Deuterium and tritium use letters; other isotopes keep their element's symbol.
static QString atomSymbol(const Atom& a) {
    if (a.z == 1 && (a.isotope == 2 || a.isotope == 3)) return a.isotope == 2 ? "D" : "T";
    return QString::fromStdString(chem::symbol(a.z));
}

// A label other than the atom's own element: an abbreviation or free text. An element's own
// symbol ("C" shown at a chain end) is drawn as that element, with its charge placed clear of
// its bonds (#656).
static bool abbreviated(const Atom& a) { return !a.label.isEmpty() && a.label != QString::fromStdString(chem::symbol(a.z)); }

// An isotope's mass number, written before the symbol (¹³C); none for D and T, which have letters.
static QString massNumber(const Atom& a) {
    return a.isotope && !abbreviated(a) && !(a.z == 1 && (a.isotope == 2 || a.isotope == 3)) ? QString::number(a.isotope) : QString();
}

// Where the mass number sits, relative to the atom (as drawLabel puts it), with a point to spare.
static QRectF massBox(const Atom& a, const DrawingStyle& st) {
    QFontMetricsF fm(labelFont(st)), sm(labelFont(st, st.scriptScale));
    const double symbol = fm.horizontalAdvance(QString::fromStdString(chem::symbol(a.z))), cap = fm.capHeight();
    const double right = -symbol / 2, baseline = cap / 2 - st.superscriptOffset * cap;
    return QRectF(QPointF(right - sm.horizontalAdvance(massNumber(a)), baseline - sm.capHeight()), QPointF(right, baseline))
        .adjusted(-1, -1, 0.5, 0.5);
}

// How far along the unit vector `u` a ray from the origin has left `box`; 0 if it misses it.
static double exitAlong(const QRectF& box, QPointF u) {
    double lo = 0, hi = std::numeric_limits<double>::infinity();
    for (auto [o, a0, a1] : {std::tuple{u.x(), box.left(), box.right()}, std::tuple{u.y(), box.top(), box.bottom()}}) {
        if (std::abs(o) < 1e-9) {
            if (a0 > 0 || a1 < 0) return 0;
            continue;
        }
        const double t0 = std::min(a0 / o, a1 / o), t1 = std::max(a0 / o, a1 / o);
        lo = std::max(lo, t0), hi = std::min(hi, t1);
    }
    return lo <= hi ? hi : 0;
}

// Abbreviation written from the right, bond side last: OMe -> MeO.
static QString reversedLabel(const QString& s) {
    static const QHash<QString, QString> r{
        {"OMe", "MeO"}, {"CO2Me", "MeO2C"}, {"CO2Et", "EtO2C"}, {"CO2H", "HO2C"}, {"NO2", "O2N"},
        {"CF3", "F3C"}, {"OAc", "AcO"},     {"CHO", "OHC"},     {"SO2Me", "MeO2S"}, {"OTf", "TfO"},
        {"OTs", "TsO"}, {"OTBS", "TBSO"},   {"CN", "NC"},       {"Bpin", "pinB"},
        {"OEt", "EtO"}, {"NMe2", "Me2N"},   {"NHBoc", "BocHN"}, {"SO3H", "HO3S"}, {"COOH", "HOOC"},
        {"CH2OH", "HOH2C"}, {"MgBr", "BrMg"}, {"CO", "OC"},     {"PPh3", "Ph3P"}, {"PCy3", "Cy3P"},
        {"PMe3", "Me3P"},
    };
    return r.value(s, s);
}

// Abbreviation centred on its attaching letter (the first, or the last when written from the right).
struct ChargeShape {
    QPainterPath glyph;
    QRectF circle;
    QRectF bounds() const { return circle.isEmpty() ? glyph.boundingRect() : glyph.boundingRect().united(circle); }
};

static double chargeRadius(const DrawingStyle& st) { return 0.6 * QFontMetricsF(labelFont(st)).capHeight(); }

static bool circleCharge(const QString& text, bool enabled) { return enabled && text.size() - text.count(QChar(0x2022)) == 1; }

static int labelCharge(const Atom& a) {
    if (a.label.isEmpty()) return a.charge;
    const auto head = chem::abbreviationHead(a.label);
    return a.charge - (head ? head->charge : 0);
}

static QString chargeText(const Atom& a, int charge) {
    QString text = charge > 0 ? "+" : "−";
    if (std::abs(charge) > 1) text.prepend(QString::number(std::abs(charge)));
    return QString(a.radicals, QChar(0x2022)) + text;
}

static ChargeShape chargeShape(const QString& text, const DrawingStyle& st, bool circled) {
    const QFont font = labelFont(st, st.scriptScale);
    ChargeShape shape;
    if (!circleCharge(text, circled)) {
        shape.glyph.addText({}, font, text);
        return shape;
    }
    const int dots = text.count(QChar(0x2022));
    shape.glyph.addText({}, font, text.mid(dots));
    const double radius = chargeRadius(st);
    const double prefix = dots ? QFontMetricsF(font).horizontalAdvance(text.left(dots)) + 0.8 : 0;
    const QPointF at(prefix + radius, -QFontMetricsF(font).capHeight() / 2);
    const QPointF shift = at - shape.glyph.boundingRect().center();
    shape.glyph.translate(shift);
    if (dots) shape.glyph.addText({0, shift.y()}, font, text.left(dots));
    shape.circle = QRectF(at - QPointF(radius, radius), QSizeF(2 * radius, 2 * radius));
    return shape;
}

static void drawCharge(QPainter& p, const QString& text, QPointF at, const DrawingStyle& st, bool circled, QRectF* bounds = nullptr) {
    const auto shape = chargeShape(text, st, circled);
    if (bounds && !shape.circle.isEmpty()) {
        const double pad = p.pen().widthF() / 2;
        *bounds = shape.bounds().translated(at).adjusted(-pad, -pad, pad, pad);
    }
    p.fillPath(shape.glyph.translated(at), p.pen().color());
    if (!shape.circle.isEmpty()) p.drawEllipse(shape.circle.translated(at));
}

// An abbreviation's outlines around its atom, with the attaching letter centred on it.
static QPainterPath abbreviationPath(const Atom& a, bool fromRight, const DrawingStyle& st) {
    QFontMetricsF fm(labelFont(st));
    const QString s = fromRight ? reversedLabel(a.label) : a.label;
    QPainterPath path = textPath({{0, fm.capHeight() / 2}, s}, st, false);
    path.translate(fromRight ? fm.horizontalAdvance(s.back()) / 2 - path.boundingRect().right()
                             : -fm.horizontalAdvance(s.front()) / 2, 0);
    return path;
}

// Where a label's implicit H goes: after the symbol, before it, or stacked
// below/above when bonds leave neither side free (a middle CH2).
enum class HSide { Right, Left, Below, Above };

// Which way an atom's charge sits from it (y grows down): none for the usual upper right (after
// an H on the right), unless a bond or an H above comes within 50° of it (N=O of a nitro, R4N+,
// =N+=), then the widest gap outside a ring. Abbreviations prefer the upper corner away from bonds.
static std::optional<QPointF> chargeDirection(const Document& doc, int i, int hydrogens, HSide side) {
    const double preferred = abbreviated(doc.atoms[i]) && side == HSide::Left ? -3 * std::numbers::pi / 4 : -std::numbers::pi / 4;
    if (hydrogens && side == HSide::Right) return std::nullopt;
    std::vector<std::pair<double, int>> taken;  // (angle, neighbour or -1)
    for (const Bond& b : doc.bonds)
        if (b.a == i || b.b == i) {
            const int nb = b.a == i ? b.b : b.a;
            const QPointF d = doc.atoms[nb].pos - doc.atoms[i].pos;
            taken.push_back({std::atan2(d.y(), d.x()), nb});
        }
    if (hydrogens) taken.push_back({side == HSide::Left ? std::numbers::pi : side == HSide::Below ? std::numbers::pi / 2 : -std::numbers::pi / 2, -1});
    if (hydrogens > 1 && (side == HSide::Above || side == HSide::Below))  // the H's count, down or up to its right
        taken.push_back({side == HSide::Above ? -std::numbers::pi / 3 : std::numbers::pi / 3, -1});
    const auto away = [](double x, double y) { return std::abs(std::remainder(x - y, 2 * std::numbers::pi)); };
    if (std::all_of(taken.begin(), taken.end(), [&](auto t) { return away(t.first, preferred) > 50 * std::numbers::pi / 180; })) {
        if (abbreviated(doc.atoms[i])) return QPointF(std::cos(preferred), std::sin(preferred));
        return std::nullopt;
    }
    if (!massNumber(doc.atoms[i]).isEmpty()) taken.push_back({-3 * std::numbers::pi / 4, -1});
    // Whether neighbours u and v close a ring of up to 8 through atom i: the gap between them is its inside.
    const auto ring = [&](int u, int v) {
        std::vector<int> seen{i, u}, front{u};
        for (int step = 0; step < 6 && !front.empty(); ++step) {
            std::vector<int> next;
            for (int x : front)
                for (const Bond& b : doc.bonds) {
                    const int y = b.a == x ? b.b : b.b == x ? b.a : -1;
                    if (y == v) return true;
                    if (y >= 0 && std::find(seen.begin(), seen.end(), y) == seen.end()) seen.push_back(y), next.push_back(y);
                }
            front = std::move(next);
        }
        return false;
    };
    std::sort(taken.begin(), taken.end());
    double best = preferred, score = -1e9;
    for (size_t k = 0; k < taken.size(); ++k) {
        const auto [from, u] = taken[k];
        const auto [to, v] = taken[(k + 1) % taken.size()];
        const double width = (k + 1 < taken.size() ? to : to + 2 * std::numbers::pi) - from;
        // As near the upper right as the gap allows, 60° clear of its edges: opposite a lone bond it reads as a bond (−O–N⁺).
        const double clear = std::min(width / 2, std::numbers::pi / 3);
        const double at = std::clamp(from + std::fmod(preferred - from + 4 * std::numbers::pi, 2 * std::numbers::pi), from + clear, from + width - clear);
        const double sc = width - 0.25 * away(at, preferred) - (u >= 0 && v >= 0 && width < std::numbers::pi && ring(u, v) ? 10 : 0);
        if (sc > score) best = at, score = sc;
    }
    return QPointF(std::cos(best), std::sin(best));
}

// The charge's centre leaves the label expanded by its actual ink and circle stroke.
static QPointF chargeAt(QPointF pos, QPointF dir, const QRectF& label, const QString& c, const DrawingStyle& st, bool circled) {
    const QRectF box = chargeShape(c, st, circled).bounds();
    const QRectF centered = box.translated(-box.center());
    const double pad = 0.8 + (circleCharge(c, circled) ? st.lineWidth / 2 : 0);
    const QRectF blocked = label.adjusted(-centered.right() - pad, -centered.bottom() - pad,
                                         -centered.left() + pad, -centered.top() + pad);
    return pos + dir * exitAlong(blocked, dir) - box.center();
}

static void drawAbbreviation(QPainter& p, const Document& doc, int i, bool fromRight, const DrawingStyle& st, QRectF* chargeBounds) {
    const Atom& a = doc.atoms[i];
    const QPainterPath path = abbreviationPath(a, fromRight, st);
    p.fillPath(path.translated(a.pos), p.pen().color());
    if (const int extra = labelCharge(a)) {
        const QString c = chargeText(a, extra);
        const QPointF d = chargeDirection(doc, i, 0, fromRight ? HSide::Left : HSide::Right).value_or(unit(QPointF(1, -1)));
        drawCharge(p, c, chargeAt(a.pos, d, path.boundingRect(), c, st, doc.circledCharges), st, doc.circledCharges, chargeBounds);
    }
}

static void drawLabel(QPainter& p, const Document& doc, int i, int hydrogens, HSide side, const DrawingStyle& st, QRectF* chargeBounds = nullptr) {
    const bool hLeft = side == HSide::Left;
    const auto& a = doc.atoms[i];
    if (abbreviated(a)) return drawAbbreviation(p, doc, i, hLeft, st, chargeBounds);
    QFont f = labelFont(st), sub = labelFont(st, st.scriptScale);
    QFontMetricsF fm(f), sm(sub);
    const QString sym = atomSymbol(a);
    const QString mass = massNumber(a);
    double w = fm.horizontalAdvance(sym);
    double base = a.pos.y() + fm.capHeight() / 2;
    double x = a.pos.x() - w / 2;
    drawText(p, sym, {x, base}, f);
    double left = x;
    if (!mass.isEmpty()) left -= sm.horizontalAdvance(mass), drawText(p, mass, {left, base - fm.capHeight() * st.superscriptOffset}, sub);

    double right = x + w;
    const bool chargeBeforeH = st.chargesOnAtom && a.charge && hydrogens > 0 && side == HSide::Right;
    if (chargeBeforeH) {
        const QString charge = chargeText(a, a.charge);
        drawCharge(p, charge, {right, base - fm.capHeight() * st.superscriptOffset}, st, doc.circledCharges, chargeBounds);
        right += std::max(sm.horizontalAdvance(charge), chargeShape(charge, st, doc.circledCharges).bounds().right());
    }
    if (hydrogens > 0) {
        QString n = hydrogens > 1 ? QString::number(hydrogens) : QString();
        double hw = fm.horizontalAdvance("H"), nw = sm.horizontalAdvance(n);
        if (side == HSide::Below || side == HSide::Above) {
            const double hx = a.pos.x() - (hw + nw) / 2, dy = fm.capHeight() * 1.35 * (side == HSide::Below ? 1 : -1);
            drawText(p, "H", {hx, base + dy}, f);
            if (!n.isEmpty()) drawText(p, n, {hx + hw, base + dy + fm.capHeight() * st.subscriptOffset}, sub);
        } else {
            double hx = hLeft ? left - hw - nw : right;
            drawText(p, "H", {hx, base}, f);
            if (!n.isEmpty()) drawText(p, n, {hx + hw, base + fm.capHeight() * st.subscriptOffset}, sub);
            if (!hLeft) right += hw + nw;
        }
    }
    if (a.charge && !chargeBeforeH) {
        const QString c = chargeText(a, a.charge);
        if (const auto d = chargeDirection(doc, i, hydrogens, side))
            drawCharge(p, c, chargeAt(a.pos, *d, QRectF(-w / 2, -fm.capHeight() / 2, w, fm.capHeight()), c, st, doc.circledCharges), st, doc.circledCharges, chargeBounds);
        else drawCharge(p, c, {right, base - fm.capHeight() * st.superscriptOffset}, st, doc.circledCharges, chargeBounds);  // after any H
    }
}

static void drawAtomLabel(QPainter& p, const Document& doc, int i, int hydrogens, HSide side, bool labeled, const DrawingStyle& st, QRectF* chargeBounds = nullptr) {
    if (st.hideImplicitHydrogens) hydrogens = 0;
    if (labeled) { drawLabel(p, doc, i, hydrogens, side, st, chargeBounds); return; }
    const auto& a = doc.atoms[i];
    if (!a.charge) return;
    const QString c = chargeText(a, a.charge);
    const auto d = chargeDirection(doc, i, 0, HSide::Right);
    const QPointF at = (d || circleCharge(c, doc.circledCharges)) ? chargeAt(a.pos, d.value_or(unit(QPointF(1, -1))), QRectF(-2.5, -2.5, 5, 5), c, st, doc.circledCharges)
                                               : a.pos + QPointF(2, -3);
    drawCharge(p, c, at, st, doc.circledCharges, chargeBounds);
}

// A ring drawn in perspective (a regular ring seen at a tilt, as under a metal): its shape, or none
// for a ring drawn flat, a chair or other concave ring, or a macrocycle.
struct TiltedRing {
    QPointF centre;
    double bond;  // its bonds' length before the tilt
    double flat;  // its height over its width: 1 for a regular ring
};
static std::optional<TiltedRing> tiltedRing(const Document& doc, const std::vector<int>& ring) {
    const int n = int(ring.size());
    if (n < 3 || n > 8) return std::nullopt;
    QPointF centre;
    for (int i : ring) centre += doc.atoms[i].pos / n;
    double xx = 0, yy = 0, xy = 0, turn = 0;
    for (int k = 0; k < n; ++k) {
        const QPointF p = doc.atoms[ring[k]].pos, q = doc.atoms[ring[(k + 1) % n]].pos, r = doc.atoms[ring[(k + 2) % n]].pos;
        const double c = cross(q - p, r - q);
        if (c * turn < 0) return std::nullopt;
        turn = c;
        const QPointF v = p - centre;
        xx += v.x() * v.x() / n, yy += v.y() * v.y() / n, xy += v.x() * v.y() / n;
    }
    // The spread of the corners along the ring's long and short axes; a regular ring's is R²/2 along both.
    const double mean = (xx + yy) / 2, off = std::hypot((xx - yy) / 2, xy);
    const double flat = std::sqrt(std::max(0.0, mean - off) / (mean + off));
    if (flat > 0.8 || flat < 0.05) return std::nullopt;
    return TiltedRing{centre, 2 * std::sqrt(2 * (mean + off)) * std::sin(std::numbers::pi / n), flat};
}

constexpr double kCircle = 0.62;  // an aromatic circle, as a fraction of the ring's inner radius
// The circle inside the regular ring, tilted as the ring is: u and v are where its two axes go.
static QPainterPath ringCircle(const Document& doc, const std::vector<int>& ring) {
    const int n = int(ring.size());
    const double step = 2 * std::numbers::pi / n, inner = kCircle * std::cos(step / 2);
    QPointF centre, u, v;
    for (int k = 0; k < n; ++k) {
        const QPointF p = doc.atoms[ring[k]].pos;
        centre += p / n, u += p * std::cos(k * step) * 2 / n, v += p * std::sin(k * step) * 2 / n;
    }
    QPainterPath circle;
    circle.addEllipse(QPointF(), inner, inner);
    return QTransform(u.x(), u.y(), v.x(), v.y(), centre.x(), centre.y()).map(circle);
}

// How a π system held by a metal is drawn (IUPAC 2008, GR-1.7.2): an allyl or other odd run, and a whole ring,
// as single bonds with a curve along them, since no one pattern of double bonds describes it. Evens (an alkene,
// a diene) keep their double bonds, as does a run whose bonds have a style of their own (partial, dashed).
struct EtaCurve {
    std::vector<int> bonds;  // drawn single
    QPainterPath path;
    QPointF end;  // where the metal's bond meets the curve
};
static std::optional<EtaCurve> etaCurve(const Document& doc, const Atom& point, const DrawingStyle& st, const BondsAt& at,
                                       const std::vector<bool>& labeled) {
    const auto& held = point.attachments;
    const int m = int(held.size());
    if (m < 3) return std::nullopt;
    auto inside = [&](const std::vector<int>& set, int i) { return std::find(set.begin(), set.end(), i) != set.end(); };
    // The set's bonds, if there are `count` of them, all plain or bold, and `doubles` are double with no other
    // double bond at its atoms.
    auto delocalised = [&](const std::vector<int>& set, int count, int doubles) {
        std::vector<int> bonds;
        for (int i : set)
            for (int k : at[i]) {
                const Bond& b = doc.bonds[k];
                const bool within = inside(set, b.a) && inside(set, b.b);
                if (!within && b.order > 1) return std::vector<int>{};
                if (!within || b.a != i) continue;
                if (b.order > 2 || (b.stereo != BondStereo::None && b.stereo != BondStereo::Bold &&
                                    (b.order > 1 || (b.stereo != BondStereo::Wedge && b.stereo != BondStereo::Hash))))
                    return std::vector<int>{};
                bonds.push_back(k), doubles -= b.order == 2;
            }
        return int(bonds.size()) == count && !doubles ? bonds : std::vector<int>{};
    };
    auto pos = [&](int i) { return doc.atoms[i].pos; };
    if (auto bonds = delocalised(held, m - 1, m / 2); m % 2 && !bonds.empty()) {
        std::vector<int> run;  // from end to end
        for (int i : held) {
            const auto nbs = neighbors(doc, at, i);
            const auto n = std::count_if(nbs.begin(), nbs.end(), [&](int j) { return inside(held, j); });
            if (n > 2) return std::nullopt;
            if (n == 1 && run.empty()) run.push_back(i);
        }
        for (size_t k = 0; k < run.size(); ++k)
            for (int j : neighbors(doc, at, run[k]))
                if (inside(held, j) && !inside(run, j)) run.push_back(j);
        if (int(run.size()) != m) return std::nullopt;
        // From each atom into the bend there. In these terms the curve tilts with a ring drawn in perspective.
        auto in = [&](int k) { return (pos(run[k - 1]) + pos(run[k + 1])) / 2 - pos(run[k]); };
        double turn = 0;
        for (int k = 1; k + 1 < m; ++k) {
            const double c = cross(pos(run[k]) - pos(run[k - 1]), pos(run[k + 1]) - pos(run[k]));
            if (std::abs(c) < 1 || c * turn < 0) return std::nullopt;  // straight, or bent both ways: no inside
            turn = c;
        }
        // Clear of a bold bond, which takes half its width out of the bend.
        auto clear = [&](int k, int bend) {
            const auto& on = at[run[k]];
            const bool bold = std::any_of(on.begin(), on.end(), [&](int b) { return doc.bonds[b].stereo == BondStereo::Bold; });
            return bold ? unit(in(bend)) * (st.boldWidth - st.lineWidth) * 0.6 : QPointF();
        };
        auto tip = [&](int k, int bend, int beyond) {
            return pos(run[k]) + 0.085 * (pos(run[beyond]) - pos(run[k])) + (m == 3 ? 0.28 : 0.5) * in(bend) + clear(k, bend);
        };
        std::vector<QPointF> c{tip(0, 1, 2)};
        for (int k = 1; k + 1 < m; ++k) c.push_back(pos(run[k]) + (m == 3 ? 0.054 : 0.7) * in(k) + clear(k, k));  // an allyl's middle: its centre
        c.push_back(tip(m - 1, m - 2, m - 3));
        auto shorter = [&](int k) { return labeled[run[k]] || (m > 3 && !clear(k, k ? m - 2 : 1).isNull()); };
        if (shorter(0)) c[0] += 0.35 * (c[1] - c[0]);
        if (shorter(m - 1)) c[m - 1] += 0.35 * (c[m - 2] - c[m - 1]);
        EtaCurve out{bonds, QPainterPath(c[0]), {}};
        for (int k = 1; k + 1 < m; ++k) out.path.quadTo(c[k], k + 2 < m ? (c[k] + c[k + 1]) / 2 : c[k + 1]);
        out.end = out.path.pointAtPercent(0.5);
        return out;
    }
    std::vector<int> ring;  // the one they are all in: a bond where two rings join may give the other
    for (int k : at[held[0]]) {
        if (!inside(held, doc.bonds[k].a) || !inside(held, doc.bonds[k].b)) continue;
        ring = smallestRing(doc, doc.bonds[k], at);
        if (std::all_of(held.begin(), held.end(), [&](int i) { return inside(ring, i); })) break;
        ring.clear();
    }
    const int n = int(ring.size());
    if (ring.empty() || (m < n && m % 2 == 0)) return std::nullopt;
    const auto bonds = delocalised(ring, n, n / 2);
    if (bonds.empty()) return std::nullopt;
    const double step = 2 * std::numbers::pi / n, inner = kCircle * std::cos(step / 2);
    QPointF centre;
    for (int i : ring) centre += pos(i) / n;
    EtaCurve out{bonds, ringCircle(doc, ring), point.pos};
    // A bond to a few of the ring's atoms runs on to the curve.
    if (m < n) out.end = centre + (point.pos - centre) * std::min(1.0, inner * m * std::sin(step / 2) / std::sin(m * step / 2));
    return out;
}

constexpr double kWedgeReach = 1.3;  // how far a wedge's wide corner may stretch to meet a neighbouring bond
static void drawBond(QPainter& p, const Document& doc, const Bond& b, const DrawingStyle& st, const std::vector<int>& degree,
                     const std::vector<bool>& labeled, const std::vector<bool>& reversedLabels, const BondsAt& at,
                     const std::vector<QPointF>& gaps = {}, const std::vector<QRectF>& chargeBoxes = {}) {
    QPointF pa = doc.atoms[b.a].pos, pb = doc.atoms[b.b].pos;
    QPointF d = unit(pb - pa), n = perp(d);
    const double gap = st.bondSpacingAbsolute > 0 ? st.bondSpacingAbsolute : st.bondSpacing * len(pb - pa);  // relative to the untrimmed bond
    // Keep a point of margin beyond the symbol in the bond's direction, and at least the style's radius.
    // An abbreviation's whole text is clear of the bond that attaches it, as a wide atom label's is.
    // A bond crossing an isotope's raised mass number (¹³C) also stops beyond it; a level one passes beneath.
    auto trim = [&](int atom, QPointF toward) {
        const Atom& a = doc.atoms[atom];
        double clear = labeled[atom] ? st.labelRadius : 0;
        if (labeled[atom] && abbreviated(a))
            clear = std::max(clear, st.labelMargin + exitAlong(abbreviationPath(a, reversedLabels[atom], st).boundingRect(), toward));
        else if (labeled[atom]) {
            const QFont font = labelFont(st);
            QFontMetricsF fm(font);
            const QString sym = atomSymbol(a);
            QPainterPath symbol;
            symbol.addText({-fm.horizontalAdvance(sym) / 2, fm.capHeight() / 2}, font, sym);
            clear = std::max(clear, st.labelMargin + exitAlong(symbol.boundingRect(), toward));
        }
        if (!massNumber(a).isEmpty()) clear = std::max(clear, st.labelMargin + exitAlong(massBox(a, st), toward));
        if (!chargeBoxes.empty() && !chargeBoxes[atom].isEmpty()) {
            const double edge = exitAlong(chargeBoxes[atom].translated(-a.pos), toward);
            if (edge > 0) clear = std::max(clear, st.labelMargin + edge);
        }
        return clear;
    };
    QPointF a = (labeled[b.a] || !chargeBoxes.empty()) ? pa + d * trim(b.a, d) : pa;
    QPointF e = (labeled[b.b] || !chargeBoxes.empty()) ? pb - d * trim(b.b, -d) : pb;
    if (QPointF::dotProduct(e - a, d) <= 0) return;  // labels so close that the trimmed ends cross (#496)

    // A wedge's wide end at a bare atom lies along the bonds beside it rather than jutting past them.
    // Each side runs to the drawn line of the bond nearest it on that side (a double bond's nearer
    // line, so it doesn't overlap it); a side with no bond of its own follows the other side's bond, inward only.
    // Two wide ends that meet share a mitre: each side runs to the matching edge of the other wedge.
    QPointF corner[2] = {e + n * st.wedgeWidth / 2, e - n * st.wedgeWidth / 2};
    if ((b.stereo == BondStereo::Wedge || b.stereo == BondStereo::Hash) && !labeled[b.b]) {
        std::optional<QPointF> dir[2];  // each side's bond direction,
        QPointF on[2];                  // and a point on its nearer line
        std::optional<QPointF> far[2];  // the outer edge of a bond that also ends wide here
        QPointF farOn[2];
        for (int s : {0, 1}) {
            double back = -2;
            for (int k : at[b.b]) {
                const Bond& o = doc.bonds[k];
                const int nb = o.a == b.b ? o.b : o.a;
                const QPointF v = unit(doc.atoms[nb].pos - pb);
                if (nb == b.a || QPointF::dotProduct(v, n) * (s ? -1 : 1) <= 1e-6 || QPointF::dotProduct(v, -d) <= back) continue;
                back = QPointF::dotProduct(v, -d);
                QPointF q = perp(v);
                if (QPointF::dotProduct(q, corner[s] - pb) < 0) q = -q;  // toward this corner
                double off = o.order == 3 ? gap : 0;
                if (o.order == 2) {  // centred lines sit gap/2 either side; an offset one, gap to one side
                    const int side = doubleBondSide(doc, o, at);
                    const QPointF second = perp(unit(doc.atoms[o.b].pos - doc.atoms[o.a].pos)) * (side >= 0 ? 1 : -1);
                    off = side == 0 ? gap / 2 : QPointF::dotProduct(second, q) > 0 ? gap : 0;
                }
                dir[s] = v, on[s] = pb + q * off;
                far[s].reset();
                if (o.b == b.b && (o.stereo == BondStereo::Wedge || o.stereo == BondStereo::Hash)) {
                    if (QPointF::dotProduct(q, d) > 0) q = -q;  // into the angle between the two
                    const QPointF start = doc.atoms[nb].pos - v * (labeled[nb] ? trim(nb, -v) : 0);
                    on[s] = pb + q * st.wedgeWidth / 2, farOn[s] = pb - q * st.wedgeWidth / 2;
                    dir[s] = on[s] - start, far[s] = farOn[s] - start;
                }
            }
        }
        for (int s : {0, 1}) {
            const bool own = bool(dir[s]);
            const bool mitre = !own && far[1 - s];
            const std::optional<QPointF> u = own ? dir[s] : mitre ? far[1 - s] : dir[1 - s];
            const QPointF side = corner[s] - a;
            if (!u || std::abs(cross(side, *u)) < 1e-9) continue;
            const double t = cross((own ? on[s] : mitre ? farOn[1 - s] : pb) - a, *u) / cross(side, *u);
            if (t > 0.5 && t < (own || mitre ? kWedgeReach : 1)) corner[s] = a + side * t;
        }
    }
    if (b.stereo == BondStereo::Wedge) {
        p.setBrush(p.pen().color());
        p.drawPolygon(QPolygonF{a, corner[0], e, corner[1]});
        p.setBrush(Qt::NoBrush);
        return;
    }
    if (b.stereo == BondStereo::Hash) {
        double L = len(e - a);
        // shortcut: cap extreme imported bonds at 4096 intervals; normal hashes keep their physical spacing.
        const double step = std::max(st.hashSpacing, L / 4096);
        const int count = std::max(1, int(std::floor(L / step)));
        const double inset = std::max(0.0, (L - count * step) / 2);
        for (int k = 0; k <= count; ++k) {
            const double t = std::clamp((inset + k * step) / L, 0.0, 1.0);
            p.drawLine(a + (corner[0] - a) * t, a + (corner[1] - a) * t);
        }
        return;
    }

    if (b.stereo == BondStereo::Interaction) {  // dotted, whatever the order
        QPen dots = p.pen();
        dots.setCapStyle(Qt::RoundCap);
        dots.setDashPattern({0.01, 2.2});
        p.setPen(dots);
        p.drawLine(a, e);
        return;
    }
    if (b.stereo == BondStereo::Dative) {  // donor → acceptor, its head at the acceptor
        const double head = st.wedgeWidth, half = 0.4 * st.wedgeWidth;
        const QPointF base = e - d * std::min(head, 0.5 * len(e - a));
        p.drawLine(a, base);
        p.save();
        p.setBrush(p.pen().color());
        p.setPen(Qt::NoPen);
        p.drawPolygon(QPolygonF{e, base + n * half, base - n * half});
        p.restore();
        return;
    }
    if (b.stereo == BondStereo::Wavy) {
        QPainterPath wave(a);
        const double L = len(e - a);
        const int bumps = std::max(2, int(std::round(L / 3)));
        for (int k = 0; k < bumps; ++k) {
            QPointF from = a + (e - a) * (double(k) / bumps), to = a + (e - a) * (double(k + 1) / bumps);
            wave.quadTo((from + to) / 2 + n * (k % 2 ? -2.0 : 2.0) * 1.3, to);
        }
        p.drawPath(wave);
        return;
    }
    // Whether a bond's main line runs from atom to atom: a single bond, or a double with its second line to one side.
    auto onAxis = [&](const Bond& o) { return o.order == 1 || (o.order == 2 && doubleBondSide(doc, o, at) != 0); };
    // ... and that line is drawn at the ordinary width (a dashed or partial double breaks only its second line).
    auto plain = [&](const Bond& o) {
        return onAxis(o) && (o.stereo == BondStereo::None ||
                             (o.order == 2 && (o.stereo == BondStereo::Dashed || o.stereo == BondStereo::Partial)));
    };
    // Mitre a bold bond's main line against the plain lines it meets at bare junctions.
    // Each side meets the corresponding edge of its nearest neighbour. Limit
    // the intersection to avoid spikes at near-collinear or very short bonds.
    QPointF ends[2][2] = {{a + n * st.boldWidth / 2, a - n * st.boldWidth / 2},
                          {e + n * st.boldWidth / 2, e - n * st.boldWidth / 2}};
    bool mitred[2] = {false, false};
    QPointF join[2] = {a, e};
    if (b.stereo == BondStereo::Bold && onAxis(b)) {
        for (int end = 0; end < 2; ++end) {
            const int atom = end ? b.b : b.a;
            const QPointF c = end ? pb : pa, tip = end ? e : a, out = end ? -d : d;
            if (labeled[atom] || len(tip - c) > 1e-6) continue;
            QPointF result[2];
            bool ok = true;
            for (int side = 0; side < 2; ++side) {
                const QPointF edge = ends[end][side];
                const double localSide = (side == 0 ? 1.0 : -1.0) * (end ? -1.0 : 1.0);
                double best = -2;
                bool found = false;
                // Prefer a neighbour on this side; if there is none, use the
                // neighbour on the other side, as at an ordinary ring corner.
                for (int pass = 0; pass < 2 && !found; ++pass) {
                    for (int k : at[atom]) {
                        const Bond& o = doc.bonds[k];
                        if (std::minmax(o.a, o.b) == std::minmax(b.a, b.b) || !plain(o)) continue;
                        const QPointF v = unit(doc.atoms[o.a == atom ? o.b : o.a].pos - c);
                        const double cr = cross(out, v), alignment = QPointF::dotProduct(out, v);
                        if (std::abs(cr) < 1e-5 || (pass == 0 && cr * localSide <= 0) || alignment <= best) continue;
                        const QPointF neighborEdge = c - perp(v) * (localSide * p.pen().widthF() / 2);
                        const double t = cross(neighborEdge - edge, v) / cr;
                        if (std::abs(t) > std::min(2 * st.boldWidth, len(pb - pa) / 3)) continue;
                        result[side] = edge + out * t;
                        if (cr * localSide < 0)
                            join[end] = c + out * (cross(neighborEdge - c, v) / cr);
                        best = alignment;
                        found = true;
                    }
                }
                if (!found) { ok = false; break; }
            }
            if (ok) { ends[end][0] = result[0]; ends[end][1] = result[1]; mitred[end] = true; }
        }
    }
    // Bold styles the main line, Dashed, Partial and DoubleDashed the other one (or the only one).
    const QPen pen = p.pen();
    auto line = [&](QPointF x, QPointF y, bool main, double least = 0) {  // no piece shorter than least
        QPen q = pen;
        if (b.stereo == BondStereo::Bold && main) q.setWidthF(st.boldWidth), q.setCapStyle(Qt::FlatCap);
        const bool dashed = b.stereo == BondStereo::Dashed || b.stereo == BondStereo::Partial ||
                            b.stereo == BondStereo::DoubleDashed;
        if (dashed && (b.stereo == BondStereo::DoubleDashed || !main || b.order == 1))
            q.setDashPattern({st.hashSpacing / q.widthF(), st.hashSpacing / q.widthF()});
        p.setPen(q);
        // A bond drawn later (in front) crossing this one leaves a gap in it.
        std::vector<double> cuts;  // along x→y, 0..1
        const double length = len(y - x), half = st.labelMargin + (pen.widthF() + q.widthF()) / 2;
        for (QPointF g : gaps) cuts.push_back(QPointF::dotProduct(g - x, y - x) / (length * length));
        std::sort(cuts.begin(), cuts.end());
        double from = 0;
        auto segment = [&](double first, double last) {
            if ((last - first) * length < least) return;
            if (b.stereo == BondStereo::Bold && main && (mitred[0] || mitred[1])) {
                QPolygonF polygon{ends[0][0]};
                if (mitred[0]) polygon << join[0];
                polygon << ends[0][1] << ends[1][1];
                if (mitred[1]) polygon << join[1];
                polygon << ends[1][0];
                // Clip the complete outline to each surviving crossing interval.
                // Constructing a new polygon per interval can cross its edges
                // when a mitre extends past a nearby gap.
                const QPointF direction = unit(y - x);
                const double lo = first == 0 ? -2 * st.boldWidth : first * length;
                const double hi = last == 1 ? length + 2 * st.boldWidth : last * length;
                const QPointF across = perp(direction) * (2 * st.boldWidth);
                QPainterPath clip;
                clip.addPolygon(QPolygonF{x + direction * lo + across, x + direction * hi + across,
                                          x + direction * hi - across, x + direction * lo - across});
                p.save();
                p.setClipPath(clip, Qt::IntersectClip);
                p.setPen(Qt::NoPen);
                p.setBrush(q.color());
                p.drawPolygon(polygon);
                p.restore();
            } else p.drawLine(x + (y - x) * first, x + (y - x) * last);
        };
        for (double c : cuts) {
            const double to = c - half / length;
            if (to > from) segment(from, std::min(to, 1.0));
            from = std::max(from, c + half / length);
        }
        if (from < 1) segment(from, 1);
        p.setPen(pen);
    };

    if (b.stereo == BondStereo::DoubleDashed) {
        const QPointF o = n * gap / 2;
        line(a + o, e + o, true);
        line(a - o, e - o, true);
        return;
    }

    if (b.order == 1) {
        line(a, e, true);
    } else if (b.order == 3) {
        line(a, e, true);
        line(a + n * gap, e + n * gap, true);
        line(a - n * gap, e - n * gap, true);
    } else if (b.order == 4) {
        for (double side : {-1.5, -0.5, 0.5, 1.5}) line(a + n * (gap * side), e + n * (gap * side), true);
    } else {
        // Offset the second line toward the side where the neighbours are
        // (inside the ring); centre it for terminal bonds like C=O.
        const int side = doubleBondSide(doc, b, at);
        if (side == 0) {
            QPointF o = n * gap / 2;
            line(a + o, e + o, true);
            line(a - o, e - o, false);
        } else {
            const QPointF in = n * (side >= 0 ? 1 : -1);
            const auto ring = tiltedRing(doc, smallestRing(doc, b, at));
            const QPointF toCentre = ring ? ring->centre - (pa + pb) / 2 : QPointF();
            const double depth = QPointF::dotProduct(toCentre, in);
            line(a, e, true);
            if (depth > 1e-6) {
                // The inner line is the regular ring's, tilted with it: moved toward the ring's centre, not
                // square to the bond, and as long for its bond as there. Its distance from the bond is the
                // same all round the ring, and shrinks less than the ring does so that the lines stay apart.
                double inset = (st.bondSpacingAbsolute > 0 ? st.bondSpacingAbsolute : st.bondSpacing * ring->bond) * std::sqrt(ring->flat);
                if (b.stereo == BondStereo::Bold) inset += std::max(0.0, st.boldWidth - pen.widthF()) / 2;
                const double length = len(pb - pa), shift = QPointF::dotProduct(toCentre, d) * inset / depth;
                const double before = len(a - pa), after = len(pb - e), trimmed = 0.15 * length;
                double from = labeled[b.a] ? std::max(before, trimmed + shift) : before + trimmed + shift;
                double to = length - (labeled[b.b] ? std::max(after, trimmed - shift) : after + trimmed - shift);
                // Beside a bold bond, or a wedge's wide end, it stops as far from that bond's edge as from its own (#765).
                for (int end : {b.a, b.b}) {
                    const QPointF along = end == b.a ? d : -d;
                    for (int other : at[end]) {
                        const Bond& o = doc.bonds[other];
                        const bool bold = o.stereo == BondStereo::Bold;
                        if (!bold && (o.b != end || (o.stereo != BondStereo::Wedge && o.stereo != BondStereo::Hash))) continue;
                        const QPointF dir = unit(doc.atoms[o.a == end ? o.b : o.a].pos - doc.atoms[end].pos);
                        const double turn = std::abs(cross(dir, along));
                        if (QPointF::dotProduct(dir, in) <= 0 || turn < 1e-6) continue;
                        const QPointF away = unit(along - dir * QPointF::dotProduct(along, dir));
                        const double clear = (bold ? st.boldWidth : st.wedgeWidth) / 2 + inset - pen.widthF() / 2;
                        const double stop = (clear - inset * QPointF::dotProduct(in, away)) / turn;
                        if (end == b.a) from = std::max(from, stop);
                        else to = std::min(to, length - stop);
                    }
                }
                if (to > from) line(pa + d * from + in * inset, pa + d * to + in * inset, false, 3 * pen.widthF());
            } else {
                const QPointF o = in * gap, shrink = d * (0.15 * kBondLength);
                line((labeled[b.a] ? a : a + shrink) + o, (labeled[b.b] ? e : e - shrink) + o, false);
            }
        }
    }

    // A bold line ends flat, so at a skeletal atom fill the bevel to each other bond there, as a pen
    // joins a polyline: no notch at ring corners (#217). Labels keep their clearance.
    if (b.stereo != BondStereo::Bold || (b.order == 2 && doubleBondSide(doc, b, at) == 0) || b.order >= 3) return;
    p.save();
    p.setPen(Qt::NoPen);
    p.setBrush(pen.color());
    for (int end : {b.a, b.b}) {
        if (labeled[end]) continue;
        const QPointF c = doc.atoms[end].pos, out = unit(doc.atoms[end == b.a ? b.b : b.a].pos - c);
        for (int other : at[end]) {
            const Bond& o = doc.bonds[other];
            if (std::minmax(o.a, o.b) == std::minmax(b.a, b.b)) continue;  // this bond (b may be a copy)
            if (mitred[end == b.a ? 0 : 1] && plain(o)) continue;
            const QPointF dir = unit(doc.atoms[o.a == end ? o.b : o.a].pos - c);
            const double w = st.boldWidth / 2, w2 = o.stereo == BondStereo::Bold ? w : pen.widthF() / 2;
            std::vector<QPointF> quad{c + perp(out) * w, c - perp(out) * w, c + perp(dir) * w2, c - perp(dir) * w2};
            std::sort(quad.begin(), quad.end(), [&](QPointF x, QPointF y) {
                return std::atan2(x.y() - c.y(), x.x() - c.x()) < std::atan2(y.y() - c.y(), y.x() - c.x());
            });
            p.drawPolygon(QPolygonF(QList<QPointF>(quad.begin(), quad.end())));
        }
    }
    p.restore();
}

// ---- arrows and text

constexpr double kHeadWidth = 2.2, kEquilibriumGap = 1.6;

// Quadratic control point: puts the curve's midpoint `bend` to the left of from->to.
// Points along the arrow. A curve is a circular arc through both ends whose
// midpoint sits `bend` off the chord, so arcs past 180° (ChemDraw's cycle
// arrows) are exact too.
static std::vector<QPointF> arrowPoints(const Arrow& a) {
    if (!a.bend || len(a.to - a.from) < 1e-6) return {a.from, a.to};
    const QPointF mid = (a.from + a.to) / 2, u = -perp(unit(a.to - a.from)) * (a.bend > 0 ? 1 : -1);
    const double h = len(a.to - a.from) / 2, sag = std::abs(a.bend), radius = (h * h + sag * sag) / (2 * sag);
    const QPointF top = mid + u * sag, c = top - u * radius;
    auto angle = [&](QPointF p) { return std::atan2(p.y() - c.y(), p.x() - c.x()); };
    const double from = angle(a.from), through = angle(top);
    double sweep = angle(a.to) - from;
    // Go the way that passes through the arc's midpoint.
    auto wrap = [](double x) { return std::remainder(x, 2 * M_PI); };
    const double half = wrap(through - from);
    if (half > 0 && sweep < 0) sweep += 2 * M_PI;
    if (half < 0 && sweep > 0) sweep -= 2 * M_PI;
    // About 1.5 pt per segment, capped so a huge bend from a file can't exhaust memory (#314).
    const int n = std::clamp(int(std::min(std::abs(sweep) * radius / 1.5, 720.0)), 8, 720);
    std::vector<QPointF> pts;
    for (int k = 0; k <= n; ++k) {
        double t = from + sweep * k / n;
        pts.push_back(c + QPointF(std::cos(t), std::sin(t)) * radius);
    }
    pts.front() = a.from, pts.back() = a.to;
    return pts;
}

// An orbital's lobes, each with its phase (true: the main one). A lobe is a
// slim teardrop from the node to a rounded tip.
static std::vector<std::pair<QPainterPath, bool>> orbitalLobes(const Arrow& a) {
    const double L = len(a.to - a.from);
    if (a.kind == ArrowKind::SOrbital) {
        QPainterPath s;
        s.addEllipse(a.from, L, L);
        return {{s, true}};
    }
    auto lobe = [&](double length, double width, bool back) {
        QPainterPath l;
        l.moveTo(0, 0);
        l.cubicTo(0.35 * length, width, length, 0.85 * width, length, 0);
        l.cubicTo(length, -0.85 * width, 0.35 * length, -width, 0, 0);
        QTransform t;
        t.translate(a.from.x(), a.from.y());
        t.rotateRadians(std::atan2(a.to.y() - a.from.y(), a.to.x() - a.from.x()) + (back ? M_PI : 0));
        return t.map(l);
    };
    std::vector<std::pair<QPainterPath, bool>> lobes{{lobe(L, 0.42 * L, false), true}};
    if (a.kind == ArrowKind::POrbital) lobes.push_back({lobe(L, 0.42 * L, true), false});
    if (a.kind == ArrowKind::HybridOrbital) lobes.push_back({lobe(0.4 * L, 0.2 * L, true), false});
    return lobes;
}

QPainterPath arrowPath(const Arrow& a) {
    if (isOrbital(a.kind)) {
        QPainterPath path;
        for (const auto& [lobe, main] : orbitalLobes(a)) path.addPath(lobe);
        return path;
    }
    if (isShape(a.kind) && a.kind != ArrowKind::Line) {
        const QRectF r = QRectF(a.from, a.to).normalized();
        QPainterPath path;
        if (a.kind == ArrowKind::Box) path.addRect(r);
        else if (a.kind == ArrowKind::RoundedBox) path.addRoundedRect(r, 0.35 * kBondLength, 0.35 * kBondLength);
        else path.addEllipse(r);
        return path;
    }
    const auto pts = arrowPoints(a);
    QPainterPath path(pts[0]);
    for (size_t k = 1; k < pts.size(); ++k) path.lineTo(pts[k]);
    return path;
}

// Drops `by` points' worth of length from the end of a polyline.
static void trimEnd(std::vector<QPointF>& pts, double by) {
    while (pts.size() > 2 && len(pts.back() - pts[pts.size() - 2]) <= by)
        by -= len(pts.back() - pts[pts.size() - 2]), pts.pop_back();
    pts.back() -= unit(pts.back() - pts[pts.size() - 2]) * std::min(by, len(pts.back() - pts[pts.size() - 2]) - 0.01);
}

// Where a polyline is `by` back from its end, measured along it.
static QPointF pointBack(const std::vector<QPointF>& pts, double by) {
    for (size_t i = pts.size() - 1; i > 0; --i) {
        const double seg = len(pts[i] - pts[i - 1]);
        if (seg >= by) return pts[i] - unit(pts[i] - pts[i - 1]) * by;
        by -= seg;
    }
    return pts.front();
}

// Filled head at `tip` pointing along `dir`; `sides` +1/-1 for a half head (one barb, and no
// sliver back along the shaft).
// Heads are solid even on a dashed arrow.
static QPen solid(QPen pen) {
    pen.setStyle(Qt::SolidLine);
    return pen;
}

static void drawHead(QPainter& p, QPointF tip, QPointF dir, int sides, double size) {
    const double length = kHeadLength * size, width = kHeadWidth * size;
    QPointF d = unit(dir), n = perp(d), base = tip - d * length, notch = tip - d * (length * 0.8);
    QPolygonF head = sides > 0   ? QPolygonF{tip, base + n * width, notch}
                     : sides < 0 ? QPolygonF{tip, notch, base - n * width}
                                 : QPolygonF{tip, base + n * width, notch, base - n * width};
    const QPen shaft = p.pen();
    p.setPen(solid(shaft));
    p.setBrush(shaft.color());
    p.drawPolygon(head);
    p.setBrush(Qt::NoBrush);
    p.setPen(shaft);
}

static QColor mix(const QColor& c, double white) {
    return QColor::fromRgbF(c.redF() + (1 - c.redF()) * white, c.greenF() + (1 - c.greenF()) * white,
                            c.blueF() + (1 - c.blueF()) * white, c.alphaF());
}

// The Enhanced Metafile engine (Windows copy, #394); GDI has no gradients either.
constexpr auto kEmfEngine = QPaintEngine::Type(QPaintEngine::User + 1);

// Each phase filled for its look, then outlined.
static void drawOrbital(QPainter& p, const Arrow& a, const QColor& color, double lineWidth) {
    QPainterPathStroker outline;
    outline.setWidth(lineWidth);
    outline.setJoinStyle(Qt::RoundJoin);
    const QPointF light(-1, -1);  // highlights toward the top left
    for (const auto& [lobe, main] : orbitalLobes(a)) {
        const QRectF r = lobe.boundingRect();
        const double radius = 0.5 * std::max(r.width(), r.height());
        if (a.look == OrbitalLook::Shaded && main) {
            p.fillPath(lobe, color);
        } else if (a.look == OrbitalLook::Gradient) {
            const QColor inner = main ? mix(color, 0.75) : QColor(Qt::white), outer = main ? color : mix(color, 0.7);
            const QPointF focus = r.center() + light * 0.3 * radius;
            if (p.paintEngine() && (p.paintEngine()->type() == QPaintEngine::Pdf || p.paintEngine()->type() == kEmfEngine)) {
                // Qt writes gradient fills with an uncoloured pattern colour space, which
                // Apple's PDF renderer (Preview, Keynote, Word on macOS) skips; so PDFs get 16 vector
                // bands instead. Drop this once Qt writes a plain /Pattern colour space.
                constexpr int kBands = 16;
                p.fillPath(lobe, outer);
                for (int k = kBands - 1; k > 0; --k) {
                    const double t = double(k) / kBands;
                    QPainterPath band;
                    band.addEllipse(focus + (r.center() - focus) * t, radius * t, radius * t);
                    p.fillPath(lobe.intersected(band), QColor::fromRgbF(inner.redF() + (outer.redF() - inner.redF()) * t,
                                                                         inner.greenF() + (outer.greenF() - inner.greenF()) * t,
                                                                         inner.blueF() + (outer.blueF() - inner.blueF()) * t));
                }
            } else {
                QRadialGradient g(r.center(), radius, focus);
                g.setColorAt(0, inner);
                g.setColorAt(1, outer);
                p.fillPath(lobe, g);
            }
        }
        p.fillPath(outline.createStroke(lobe), color);
    }
}

static void drawArrow(QPainter& p, const Arrow& a, const DrawingStyle& st) {
    if (a.dashed) {
        QPen dashes = p.pen();
        dashes.setDashPattern({st.hashSpacing / dashes.widthF(), st.hashSpacing / dashes.widthF()});
        p.setPen(dashes);
    }
    if (isShape(a.kind)) {
        if (a.filled && a.kind != ArrowKind::Line && !isOrbital(a.kind)) p.fillPath(arrowPath(a), a.fill.isValid() ? a.fill : p.pen().color());
        p.drawPath(arrowPath(a));
        return;
    }
    QPointF d = unit(a.to - a.from), n = perp(d);
    const double headLength = kHeadLength * a.head, headWidth = kHeadWidth * a.head;
    if (a.kind == ArrowKind::Equilibrium) {  // ⇌: two half-headed lines
        QPointF o = n * kEquilibriumGap;
        p.drawLine(a.from - o, a.to - o - d * headLength * 0.8);
        drawHead(p, a.to - o, d, -1, a.head);
        p.drawLine(a.to + o, a.from + o + d * headLength * 0.8);
        drawHead(p, a.from + o, -d, -1, a.head);
        return;
    }
    if (a.kind == ArrowKind::Retro) {  // ⇒: open double arrow
        QPointF o = n * kEquilibriumGap, back = a.to - d * headLength;
        p.drawLine(a.from + o, back + o + d * kEquilibriumGap);
        p.drawLine(a.from - o, back - o + d * kEquilibriumGap);
        p.setPen(solid(p.pen()));
        p.drawPolyline(QPolygonF{back + n * (headWidth + kEquilibriumGap), a.to, back - n * (headWidth + kEquilibriumGap)});
        return;
    }
    // Heads follow the tangent at each end; the shaft stops inside them so it
    // doesn't poke through the tip.
    // A head is aimed along the chord it covers, not the tangent at the tip: on a tight curve the
    // tangent turns the head off the shaft, which then leaves through one barb.
    std::vector<QPointF> pts = arrowPoints(a);
    const QPointF endDir = pts.back() - pointBack(pts, headLength * 0.8);
    const QPointF startDir = pts.front() - pointBack(std::vector<QPointF>(pts.rbegin(), pts.rend()), headLength * 0.8);
    trimEnd(pts, headLength * 0.7);
    if (a.kind == ArrowKind::Resonance) {
        std::reverse(pts.begin(), pts.end());
        trimEnd(pts, headLength * 0.7);
    }
    p.drawPolyline(pts.data(), int(pts.size()));
    // Fishhook: the barb sits on the outside of the curve.
    drawHead(p, a.to, endDir, a.kind == ArrowKind::Fishhook ? (a.bend >= 0 ? -1 : 1) : 0, a.head);
    if (a.kind == ArrowKind::Resonance) drawHead(p, a.from, startDir, 0, a.head);
}

// Whether letters before a count read as a formula's parts: elements (and D), groups chemists
// write in formulas (Me, Ph, TMS, pin, with an n/i/s/t prefix: tBu) and generic R, X, L, M.
// TS, INT, E and Step don't, so TS1, INT2 and E2 keep their digits on the baseline (#743).
static bool formulaLetters(const QString& run) {
    static const QSet<QString> parts = [] {
        QSet<QString> set{"D", "R", "X", "Y", "Z", "L", "M", "Nu", "Hal", "Me", "Et", "Pr", "Bu", "Ph", "Bn",
                          "Bz", "Ac", "Ts", "Ms", "Tf", "Ns", "Nf", "Cy", "Cp", "Py", "py", "Ar", "Tol", "Mes", "Piv",
                          "Boc", "Cbz", "Fmoc", "Troc", "TMS", "TES", "TBS", "TIPS", "TBDPS", "PMB", "MOM", "SEM",
                          "THP", "THF", "pin", "dba", "cod", "nbd", "acac", "dppf", "dppe", "bpy", "phen", "d"};
        for (int z = 1; z <= 118; ++z) set.insert(QString::fromStdString(chem::symbol(z)));
        return set;
    }();
    std::vector<bool> reach(run.size() + 1);  // reach[k]: the first k letters split into parts
    reach[0] = true;
    if (run.size() > 1 && QStringLiteral("nist").contains(run[0]) && run[1].isUpper()) reach[1] = true;
    for (qsizetype k = 0; k < run.size(); ++k)
        for (qsizetype len = 1; reach[k] && k + len <= run.size() && len <= 5; ++len)
            if (parts.contains(run.mid(k, len))) reach[k + len] = true;
    return reach.back();
}

// Formula-style text, as chemists type it (and mhchem reads it): digits after a formula's letters
// or a bracket are counts (H2O); a + or - ending a formula is its charge (NH4+, OH-), with the
// digits before it too for one element or a bracket (Cu2+, [Fe(CN)6]3-). ^ marks a charge
// outright where it would be ambiguous (SO4^2-); the ^ isn't drawn.
std::vector<Script> scripts(const QString& s, bool rGroupSuperscript) {
    const int n = int(s.size());
    std::vector<Script> out(n, Script::Base);
    for (int i = 1; i < n; ++i) {
        if (!s[i].isDigit()) continue;
        if (s[i - 1] == ')' || s[i - 1] == ']' || out[i - 1] == Script::Sub) {
            out[i] = Script::Sub;
        } else if (s[i - 1].isLetter()) {
            int w = i - 1;
            while (w > 0 && s[w - 1].isLetter()) --w;
            if (formulaLetters(s.mid(w, i - w))) out[i] = Script::Sub;
        }
    }
    if (rGroupSuperscript) {
        static const QRegularExpression groups("\\bR([0-9]+)\\b");
        auto matches = groups.globalMatch(s);
        while (matches.hasNext()) {
            const auto match = matches.next();
            std::fill(out.begin() + match.capturedStart(1), out.begin() + match.capturedEnd(1), Script::Super);
        }
    }
    auto sign = [&](int i) { return s[i] == '+' || s[i] == '-' || s[i] == QChar(0x2212); };
    for (int i = 0; i < n; ++i) {
        if (s[i] == '^') {
            int j = i + 1;
            while (j < n && sign(j)) ++j;  // an exponent's (M^-1), or a charge's after its digits
            const bool exponent = j > i + 1;
            while (j < n && s[j].isDigit()) ++j;
            while (!exponent && j < n && sign(j)) ++j;
            if (j == i + 1) continue;
            out[i] = Script::Hidden;
            std::fill(out.begin() + i + 1, out.begin() + j, Script::Super);
            i = j - 1;
            continue;
        }
        static const QString after(" \t,;:/)"), before(" \t,;:/(");
        if (!sign(i) || i == 0 || (i + 1 < n && !after.contains(s[i + 1]))) continue;
        if (!(s[i - 1].isLetterOrNumber() || s[i - 1] == ')' || s[i - 1] == ']')) continue;
        int w = i;  // the formula's first character
        while (w > 0 && !before.contains(s[w - 1])) --w;
        if (!(s[w].isUpper() || s[w] == '[')) continue;  // "cis-", "-78", "2e-": not formulas
        out[i] = Script::Super;
        int d = i;
        while (d > w && s[d - 1].isDigit()) --d;
        static const QRegularExpression element("^[A-Z][a-z]?$");
        if (d < i && (element.match(s.mid(w, d - w)).hasMatch() || (d > w && s[d - 1] == ']')))
            std::fill(out.begin() + d, out.begin() + i, Script::Super);
    }
    return out;
}

// Text as outlines, formula-style subscripts and charges, one line per '\n'. Laid out
// in runs (not per letter) so kerning and spaces match ordinary text.
QPainterPath textPath(const Text& t, const DrawingStyle& st, bool isCaption) {
    const DrawingStyle caption = isCaption ? captionStyle(st) : st;
    QFont f = labelFont(caption, t.scale), small = labelFont(caption, st.scriptScale * t.scale);
    for (QFont* font : {&f, &small}) {
        if (!t.font.isEmpty()) font->setFamily(t.font);
        if (t.bold || t.compound) font->setBold(true);
        if (t.italic) font->setItalic(true);
    }
    QFontMetricsF fm(f), sm(small);
    const double tab = kTabSpaces * fm.horizontalAdvance(' ');
    QPainterPath path;
    const auto lines = t.text.split('\n');
    for (int li = 0; li < lines.size(); ++li) {
        const QString& s = lines[li];
        const auto sc = scripts(s, st.rGroupSuperscript);
        double x = 0, y = t.pos.y() + li * fm.lineSpacing();
        for (int i = 0; i < s.size();) {
            if (s[i] == '\t') {
                x = (std::floor(x / tab + 1e-6) + 1) * tab;
                ++i;
                continue;
            }
            if (s[i] == ' ') {  // by hand: some platforms drop leading spaces from a shaped run
                x += fm.horizontalAdvance(' ');
                ++i;
                continue;
            }
            if (sc[i] == Script::Hidden) {
                ++i;
                continue;
            }
            int j = i + 1;
            while (j < s.size() && s[j] != '\t' && s[j] != ' ' && sc[j] == sc[i]) ++j;
            QString run = s.mid(i, j - i);
            if (sc[i] == Script::Super) run.replace('-', QChar(0x2212));  // a charge's minus, not a hyphen
            const bool base = sc[i] == Script::Base;
            const double dy = sc[i] == Script::Sub ? fm.capHeight() * st.subscriptOffset : sc[i] == Script::Super ? -fm.capHeight() * st.superscriptOffset : 0;
            path.addText(t.pos.x() + x, y + dy, base ? f : small, run);
            x += (base ? fm : sm).horizontalAdvance(run);
            i = j;
        }
    }
    return path;
}

void paintDocument(QPainter& p, const Document& doc, const RenderStyle& style) {
    const DrawingStyle st = documentStyle(doc);
    const double lineWidth = style.lineWidth > 0 ? style.lineWidth : st.lineWidth;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const BondsAt bondsAt = doc.bondsAt();
    std::vector<int> degree(doc.atoms.size(), 0);
    for (const auto& b : doc.bonds) ++degree[b.a], ++degree[b.b];
    std::vector<bool> labeled(doc.atoms.size());
    for (size_t i = 0; i < doc.atoms.size(); ++i) labeled[i] = hasLabel(doc, int(i), degree);
    auto info = chem::atomInfo(doc);

    // H goes away from the bonds, or above/below when both sides are occupied.
    auto hSide = [&](int i) {
        double dx = 0;
        bool left = false, right = false, up = false;
        for (int nb : neighbors(doc, bondsAt, i)) {
            const QPointF d = doc.atoms[nb].pos - doc.atoms[i].pos;
            dx += d.x();
            left |= d.x() < -0.3 * kBondLength, right |= d.x() > 0.3 * kBondLength, up |= d.y() < -0.3 * kBondLength;
        }
        return left && right ? (up ? HSide::Below : HSide::Above) : dx > 0.1 ? HSide::Left : HSide::Right;
    };
    std::vector<bool> reversedLabels(doc.atoms.size());
    for (size_t i = 0; i < doc.atoms.size(); ++i) reversedLabels[i] = hSide(int(i)) == HSide::Left;
    std::vector<QRectF> chargeBoxes;
    if (doc.circledCharges) {
        chargeBoxes.resize(doc.atoms.size());
        for (size_t i = 0; i < doc.atoms.size(); ++i) {
            if (std::abs(labelCharge(doc.atoms[i])) != 1) continue;
            QPicture label;
            QPainter q(&label);
            q.setPen(QPen(Qt::black, lineWidth));
            drawAtomLabel(q, doc, int(i), info[i].hydrogens, hSide(int(i)), labeled[i], st, &chargeBoxes[i]);
            q.end();
        }
    }

    p.setPen(Qt::NoPen);
    for (const auto& f : doc.fills) {  // under everything else
        QPolygonF poly;
        for (int i : f.atoms) poly << doc.atoms[i].pos;
        p.setBrush(f.color);
        p.drawPolygon(poly);
    }
    p.setBrush(Qt::NoBrush);
    // A colour the user gave an item wins; otherwise the ink (the theme's on screen, black in exports).
    auto ink = [&](const QColor& own) { return own.isValid() ? own : style.ink; };
    // Arrows, shapes and orbitals sent behind the molecule, then (at the end) those over it.
    auto drawArrows = [&](bool behind) {
        for (const auto& a : doc.arrows) {
            if (a.behind != behind) continue;
            if (isOrbital(a.kind)) {
                drawOrbital(p, a, ink(a.color), lineWidth);
                continue;
            }
            p.setPen(QPen(ink(a.color), lineWidth, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
            drawArrow(p, a, st);
            if (a.crossed && !isShape(a.kind)) {  // ✕ over the middle of the shaft, solid even on a dashed arrow
                const auto pts = arrowPoints(a);
                const QPointF c = pts.size() == 2 ? (pts[0] + pts[1]) / 2 : pts[pts.size() / 2];
                const QPointF d = unit(pts.size() == 2 ? pts[1] - pts[0] : pts[pts.size() / 2 + 1] - pts[pts.size() / 2 - 1]);
                const QPointF u = rotated(d, 45) * kHeadLength * 0.75, v = rotated(d, -45) * kHeadLength * 0.75;
                p.setPen(QPen(ink(a.color), lineWidth, Qt::SolidLine, Qt::RoundCap));
                p.drawLine(c - u, c + u);
                p.drawLine(c - v, c + v);
            }
        }
    };
    drawArrows(true);
    // Aromatic circles: ring bonds drawn single, with a circle inside each ring.
    std::vector<std::vector<int>> circles;
    QSet<int> inCircle;  // bonds drawn single because of a circle
    if (doc.aromaticCircles || !doc.aromaticCircleOverrides.empty()) {
        for (const auto& ring : chem::aromaticRings(doc)) {
            auto ids = ring;
            std::sort(ids.begin(), ids.end());
            const bool override = std::find(doc.aromaticCircleOverrides.begin(),
                                            doc.aromaticCircleOverrides.end(), ids) != doc.aromaticCircleOverrides.end();
            if (doc.aromaticCircles != override) circles.push_back(ring);
        }
        for (const auto& r : circles)
            for (size_t k = 0; k < r.size(); ++k) inCircle.insert(doc.bondBetween(r[k], r[(k + 1) % r.size()]));
    }
    // Crossings: where a later bond (in front; Bring to Front moves one last) crosses an
    // earlier one that shares no atom with it, the earlier one gets a gap.
    // Sweep and prune: bonds sorted by left edge, so only pairs overlapping in x are tested.
    const int nb = int(doc.bonds.size());
    std::vector<QRectF> box(nb);
    for (int i = 0; i < nb; ++i)
        box[i] = QRectF(doc.atoms[doc.bonds[i].a].pos, doc.atoms[doc.bonds[i].b].pos).normalized();
    std::vector<int> byLeft(nb);
    std::iota(byLeft.begin(), byLeft.end(), 0);
    std::sort(byLeft.begin(), byLeft.end(), [&](int i, int j) { return box[i].left() < box[j].left(); });
    // An η bond ends on the bonds of the atoms it holds: neither passes in front of the other.
    auto holds = [&](const Bond& eta, const Bond& b) {
        for (int end : {eta.a, eta.b}) {
            const Atom& point = doc.atoms[end];
            auto on = [&](int i) { return std::find(point.attachments.begin(), point.attachments.end(), i) != point.attachments.end(); };
            if (isEtaPoint(point) && on(b.a) && on(b.b)) return true;
        }
        return false;
    };
    std::vector<std::vector<QPointF>> gaps(nb);
    for (int k = 0; k < nb; ++k)
        for (int m = k + 1; m < nb && box[byLeft[m]].left() <= box[byLeft[k]].right(); ++m) {
            const int i = std::min(byLeft[k], byLeft[m]), j = std::max(byLeft[k], byLeft[m]);
            if (box[i].top() > box[j].bottom() || box[j].top() > box[i].bottom()) continue;
            const Bond &x = doc.bonds[i], &y = doc.bonds[j];
            if (x.a == y.a || x.a == y.b || x.b == y.a || x.b == y.b || holds(x, y) || holds(y, x)) continue;
            QPointF at;
            if (QLineF(doc.atoms[x.a].pos, doc.atoms[x.b].pos).intersects(QLineF(doc.atoms[y.a].pos, doc.atoms[y.b].pos), &at) ==
                QLineF::BoundedIntersection)
                gaps[i].push_back(at);  // the earlier bond is behind
        }
    // The bonds as drawn: those along an η curve single, and the metal's to the curve.
    std::vector<EtaCurve> curves;
    std::optional<Document> changed;
    for (size_t i = 0; i < doc.atoms.size(); ++i) {
        if (!isEtaPoint(doc.atoms[i]) || bondsAt[i].empty()) continue;
        auto curve = etaCurve(doc, doc.atoms[i], st, bondsAt, labeled);
        if (!curve || std::any_of(curve->bonds.begin(), curve->bonds.end(), [&](int k) { return inCircle.contains(k); })) continue;
        if (!changed) changed = doc;
        for (int k : curve->bonds) changed->bonds[k].order = 1;
        changed->atoms[i].pos = curve->end;
        curves.push_back(std::move(*curve));
    }
    const Document& shown = changed ? *changed : doc;
    for (int bi = 0; bi < int(doc.bonds.size()); ++bi) {
        const Bond& b = shown.bonds[bi];
        p.setPen(QPen(ink(b.color), lineWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        if (inCircle.contains(bi) && b.order == 2 && b.stereo == BondStereo::None) {
            Bond single = b;
            single.order = 1;
            drawBond(p, shown, single, st, degree, labeled, reversedLabels, bondsAt, gaps[bi], chargeBoxes);
        } else {
            drawBond(p, shown, b, st, degree, labeled, reversedLabels, bondsAt, gaps[bi], chargeBoxes);
        }
    }
    p.setPen(QPen(style.ink, lineWidth));
    for (const auto& r : circles) {
        if (tiltedRing(doc, r)) {
            p.drawPath(ringCircle(doc, r));
            continue;
        }
        QPointF c;
        for (int i : r) c += doc.atoms[i].pos / double(r.size());
        const double apothem = kBondLength / (2 * std::tan(std::numbers::pi / r.size()));
        p.drawEllipse(c, kCircle * apothem, kCircle * apothem);
    }
    for (const auto& c : curves) p.strokePath(c.path, QPen(ink(doc.bonds[c.bonds[0]].color), lineWidth, Qt::SolidLine, Qt::RoundCap));

    std::vector<bool> bracketed(doc.atoms.size());
    for (const Bracket& b : doc.brackets)
        for (int i : b.atoms) bracketed[i] = true;
    std::vector<QRectF> drawn(doc.atoms.size()), labelInk(doc.atoms.size());  // labelInk: the label alone, without dot or δ marks
    if (style.labels) style.labels->assign(doc.atoms.size(), {});
    for (size_t i = 0; i < doc.atoms.size(); ++i) {
        const auto& a = doc.atoms[i];
        p.setPen(QPen(style.markValenceErrors && info[i].valenceError ? style.error : ink(a.color), lineWidth));
        drawAtomLabel(p, doc, int(i), info[i].hydrogens, hSide(int(i)), labeled[i], st);
        if ((style.labels || bracketed[i]) && (labeled[i] || a.charge)) {
            QPicture label;
            QPainter q(&label);
            q.setPen(p.pen());
            drawAtomLabel(q, doc, int(i), info[i].hydrogens, hSide(int(i)), labeled[i], st);
            q.end();
            drawn[i] = labelInk[i] = label.boundingRect();
            if (style.labels) (*style.labels)[i] = drawn[i];
        }
        if (style.markValenceErrors && info[i].valenceError && !labeled[i]) p.drawEllipse(a.pos, 3, 3);
    }
    drawArrows(false);
    for (const auto& t : doc.texts) p.fillPath(textPath(t, st), ink(t.color));
    // Atom-map numbers (:n) and, when shown, indices from 1: small, in the atom's widest gap,
    // ties (a ring atom's equal gaps) going to the side facing out of the drawing.
    QPointF middle;
    for (const auto& a : doc.atoms) middle += a.pos / double(doc.atoms.size());
    auto numberDirection = [&](int i) {
        const QPointF p = doc.atoms[i].pos;
        std::vector<double> ang;
        for (int nb : neighbors(doc, bondsAt, i)) ang.push_back(std::atan2(doc.atoms[nb].pos.y() - p.y(), doc.atoms[nb].pos.x() - p.x()));
        if (ang.size() < 2) return doc.awayDirection(i);
        std::sort(ang.begin(), ang.end());
        QPointF best;
        double bestGap = -1, bestOut = 0;
        for (size_t k = 0; k < ang.size(); ++k) {
            const double next = k + 1 < ang.size() ? ang[k + 1] : ang[0] + 2 * std::numbers::pi, mid = (ang[k] + next) / 2;
            const QPointF d(std::cos(mid), std::sin(mid));
            const double out = QPointF::dotProduct(d, p - middle);
            if (next - ang[k] > bestGap + 0.1 || (next - ang[k] > bestGap - 0.1 && out > bestOut))
                best = d, bestGap = std::max(bestGap, next - ang[k]), bestOut = out;
        }
        return best;
    };
    // Electron marks and δ±, each in the widest gap left by the bonds, the H and the charge.
    for (size_t i = 0; i < doc.atoms.size(); ++i) {
        const Atom& a = doc.atoms[i];
        const int radicals = labelCharge(a) ? 0 : a.radicals;  // radical ions are one superscript group
        const int marks = a.lonePairs + radicals + (a.partial ? 1 : 0);
        if (!marks) continue;
        std::vector<double> taken;
        for (int nb : neighbors(doc, bondsAt, int(i)))
            taken.push_back(std::atan2(doc.atoms[nb].pos.y() - a.pos.y(), doc.atoms[nb].pos.x() - a.pos.x()));
        if (labeled[i] && info[i].hydrogens) {
            const HSide s = hSide(int(i));
            taken.push_back(s == HSide::Right ? 0 : s == HSide::Left ? std::numbers::pi : s == HSide::Below ? std::numbers::pi / 2 : -std::numbers::pi / 2);
        }
        if (a.charge) {  // its corner
            const QPointF c = chargeDirection(doc, int(i), labeled[i] ? info[i].hydrogens : 0, hSide(int(i))).value_or(QPointF(1, -1));
            taken.push_back(std::atan2(c.y(), c.x()));
        }
        if (doc.showAtomNumbers || a.map) {  // the atom's number keeps its place (#349)
            const QPointF d = numberDirection(int(i));
            taken.push_back(std::atan2(d.y(), d.x()));
        }
        std::vector<QPointF> dirs;
        if (taken.empty() || (labeled[i] && radicals)) {
            QPointF d = labeled[i] ? QPointF(1, -1) : QPointF(0, -1);
            if (labeled[i] && radicals) d = chargeDirection(doc, int(i), info[i].hydrogens, hSide(int(i))).value_or(unit(d));
            dirs.push_back(d);
            taken.push_back(std::atan2(d.y(), d.x()));
        }
        std::vector<std::pair<double, double>> gaps;  // (start, width)
        std::sort(taken.begin(), taken.end());
        for (size_t k = 0; k < taken.size(); ++k) {
            const double next = k + 1 < taken.size() ? taken[k + 1] : taken[0] + 2 * std::numbers::pi;
            gaps.push_back({taken[k], next - taken[k]});
        }
        while (int(dirs.size()) < marks) {
            auto widest = std::max_element(gaps.begin(), gaps.end(), [](auto x, auto y) { return x.second < y.second; });
            const auto [start, width] = *widest;
            const double mid = start + width / 2;
            dirs.push_back({std::cos(mid), std::sin(mid)});
            *widest = {start, mid - start};
            gaps.push_back({mid, start + width - mid});
        }
        const double r = (labeled[i] ? 0.66 : 0.3) * kBondLength, dot = 0.9 * lineWidth + 0.4;
        p.setPen(Qt::NoPen);
        p.setBrush(ink(a.color));
        size_t k = 0;
        const auto mark = [&](QPointF c) {
            p.drawEllipse(c, dot, dot);
            drawn[i] |= QRectF(c - QPointF(dot, dot), QSizeF(2 * dot, 2 * dot));
        };
        for (int n = 0; n < radicals; ++n, ++k) mark(a.pos + dirs[k] * r);
        for (int n = 0; n < a.lonePairs; ++n, ++k)
            for (double side : {-1.0, 1.0}) mark(a.pos + dirs[k] * r + perp(dirs[k]) * side * 1.6);
        p.setBrush(Qt::NoBrush);
        if (a.partial) {
            const QFont f = labelFont(st, st.scriptScale);
            const QString s = a.partial > 0 ? "δ+" : "δ−";
            QFontMetricsF fm(f);
            const QPointF at = a.pos + dirs[k] * (r + 2.5);
            p.setPen(QPen(ink(a.color), lineWidth));
            drawText(p, s, at - QPointF(fm.horizontalAdvance(s) / 2, -fm.capHeight() / 2), f);
            drawn[i] |= QRectF(at.x() - fm.horizontalAdvance(s) / 2, at.y() - fm.capHeight() / 2 - (fm.ascent() - fm.capHeight()),
                               fm.horizontalAdvance(s), fm.ascent() + fm.descent());
        }
    }
    // Brackets: a pair of [ ] or ( ) just outside their atoms, the label at the bottom right.
    for (const Bracket& b : doc.brackets) {
        QPolygonF pts;
        for (int i : b.atoms) pts << doc.atoms[i].pos;
        const double padX = 0.55 * kBondLength, padY = 0.6 * kBondLength;
        QRectF box = pts.boundingRect().adjusted(-padX, -padY, padX, padY);
        for (int i : b.atoms)
            if (!drawn[i].isNull()) box |= drawn[i].adjusted(-1.5, -1.5, 1.5, 1.5) | labelInk[i].adjusted(-padX, -padY, padX, padY);
        const double lip = 0.2 * kBondLength;
        p.setPen(QPen(style.ink, lineWidth));
        p.setBrush(Qt::NoBrush);
        for (double side : {-1.0, 1.0}) {
            const double x = side < 0 ? box.left() : box.right();
            QPainterPath path;
            if (b.square) {
                path.moveTo(x - side * lip, box.top());
                path.lineTo(x, box.top());
                path.lineTo(x, box.bottom());
                path.lineTo(x - side * lip, box.bottom());
            } else {
                path.moveTo(x - side * lip, box.top());
                path.quadTo(QPointF(x + side * lip * 0.6, box.center().y()), QPointF(x - side * lip, box.bottom()));
            }
            p.drawPath(path);
        }
        if (!b.label.isEmpty()) drawText(p, b.label, QPointF(box.right() + 1.5, box.bottom() + 1), labelFont(st, st.scriptScale));
        if (!b.superscript.isEmpty()) {  // its top level with the bracket's; a typed - is a minus
            const QFont sup = labelFont(st, st.scriptScale);
            drawText(p, QString(b.superscript).replace('-', QChar(0x2212)),
                     QPointF(box.right() + 1.5, box.top() + QFontMetricsF(sup).capHeight()), sup);
        }
    }
    for (size_t i = 0; i < doc.atoms.size(); ++i) {
        const Atom& a = doc.atoms[i];
        QStringList parts;
        if (doc.showAtomNumbers) parts << QString::number(i + 1);
        if (a.map) parts << ":" + QString::number(a.map);
        if (parts.isEmpty()) continue;
        const QFont f = labelFont(st, 0.6);
        const QString s = parts.join(' ');
        QFontMetricsF fm(f);
        const QPointF at = a.pos + numberDirection(int(i)) * ((labeled[i] ? 0.8 : 0.4) * kBondLength);
        p.setPen(QPen(ink(a.color), lineWidth));
        drawText(p, s, at - QPointF(fm.horizontalAdvance(s) / 2, -fm.capHeight() / 2), f);
    }
    // Beside a stereocentre, clear of its bonds, and past the atom's number (#325); `further` stacks a second mark.
    auto besideCentre = [&](int i, double further) {
        if (doc.showAtomNumbers || doc.atoms[i].map) {
            const double number = (labeled[i] ? 0.8 : 0.4) * kBondLength;
            return doc.atoms[i].pos + numberDirection(i) * (number + (0.6 + further) * kBondLength);
        }
        return doc.atoms[i].pos + doc.awayDirection(i) * ((0.55 + further) * kBondLength);
    };
    for (size_t i = 0; i < doc.atoms.size(); ++i) {  // stereo groups, small and upright as ChemDraw sets them: abs, &1, or1
        const QString s = stereoGroupTag(doc.atoms[i]);
        if (s.isEmpty()) continue;
        const QFont f = labelFont(st, 0.6);
        QFontMetricsF fm(f);
        p.setPen(QPen(ink(doc.atoms[i].color), lineWidth));
        drawText(p, s, besideCentre(int(i), 0) - QPointF(fm.horizontalAdvance(s) / 2, -fm.capHeight() / 2), f);
    }
    if (doc.showStereo) {  // small italic (R)/(E), clear of the atom's bonds or the double bond's second line
        QFont f = labelFont(st, st.scriptScale);
        f.setItalic(true);
        for (const auto& l : chem::stereoLabels(doc)) {
            QPointF at;
            if (l.atom >= 0) {
                at = besideCentre(l.atom, doc.atoms[l.atom].stereoGroup != StereoGroup::None ? 0.7 : 0);
            } else {
                const Bond& b = doc.bonds[l.bond];
                const QPointF a = doc.atoms[b.a].pos, e = doc.atoms[b.b].pos, n = perp(unit(e - a));
                at = (a + e) / 2 - n * (doubleBondSide(doc, b, bondsAt) > 0 ? 1 : -1) * (0.45 * kBondLength);
            }
            const QString s = "(" + l.text + ")";
            QFontMetricsF fm(f);
            p.setPen(QPen(style.ink, lineWidth));
            drawText(p, s, at - QPointF(fm.horizontalAdvance(s) / 2, -fm.capHeight() / 2), f);
        }
    }
    if (doc.showShifts) {  // predicted 13C (1H) beside each atom (#403), with the notice nmrshiftdb2's licence asks for
        const auto shifts = chem::predictShifts(doc);
        QSet<int> labelled;  // stereocentres with an (R)/(S) drawn: past it
        if (doc.showStereo)
            for (const auto& l : chem::stereoLabels(doc)) labelled.insert(l.atom);
        const QFont f = labelFont(st, 0.55);
        QFontMetricsF fm(f);
        p.setPen(QPen(style.ink, lineWidth));
        auto value = [](double v, int spheres, int decimals) { return (spheres < 3 ? "~" : "") + QString::number(v, 'f', decimals); };
        // The widest gap between the atom's bonds; at a branch or ring fusion, the gap facing out of the molecule.
        QPointF middle;
        for (const Atom& a : doc.atoms) middle += a.pos / double(doc.atoms.size());
        auto shiftDirection = [&](int i) {
            const auto nbs = neighbors(doc, bondsAt, i);
            if (nbs.size() < 3) return doc.awayDirection(i);
            std::vector<double> ang;
            for (int nb : nbs) ang.push_back(std::atan2(doc.atoms[nb].pos.y() - doc.atoms[i].pos.y(), doc.atoms[nb].pos.x() - doc.atoms[i].pos.x()));
            std::sort(ang.begin(), ang.end());
            const QPointF out = doc.atoms[i].pos - middle;
            QPointF best = doc.awayDirection(i);
            double bestScore = -1e9;
            for (size_t k = 0; k < ang.size(); ++k) {
                const double next = k + 1 < ang.size() ? ang[k + 1] : ang[0] + 2 * std::numbers::pi, mid = (ang[k] + next) / 2;
                const QPointF d(std::cos(mid), std::sin(mid));
                const double score = (next - ang[k]) * kBondLength + QPointF::dotProduct(d, out);  // wide, and outward
                if (score > bestScore) bestScore = score, best = d;
            }
            return best;
        };
        for (const auto& s : shifts) {
            QStringList parts;
            if (s.carbonSpheres) parts << value(s.carbon, s.carbonSpheres, 1);
            if (s.protonSpheres) parts << "(" + value(s.proton, s.protonSpheres, 2) + ")";
            const QString text = parts.join(' ');
            const double further = (doc.atoms[s.atom].stereoGroup != StereoGroup::None ? 0.7 : 0) + (labelled.contains(s.atom) ? 0.9 : 0) +
                                   (doc.showAtomNumbers || doc.atoms[s.atom].map ? 0.6 : 0);
            // The text's near edge clear of the atom: pushed out by half its size along the way out.
            const QPointF d = shiftDirection(s.atom), w(fm.horizontalAdvance(text) / 2, fm.capHeight() / 2);
            const QPointF centre = doc.atoms[s.atom].pos + d * ((labeled[s.atom] ? 0.6 : 0.3) + further) * kBondLength + QPointF(d.x() * w.x(), d.y() * w.y());
            const QPointF at = centre - QPointF(w.x(), -w.y());
            if (style.shiftText) style.shiftText->emplace_back().addText(at, f, text);
            else drawText(p, text, at, f);
        }
        if (!shifts.empty()) {
            QPointF at(documentBounds(doc).left(), documentBounds(doc).bottom() + 1.2 * fm.height());
            for (const QString& line : QStringList{QObject::tr("Predicted shifts in ppm: 13C (1H); ~ marks a weaker match.")} + nmrshiftdbNotice()) {
                if (style.shiftText) {
                    QPainterPath outline;
                    outline.addText(at, f, line);
                    for (QPainterPath& letter : letters(outline)) style.shiftText->push_back(std::move(letter));
                } else {
                    drawText(p, line, at, f);
                }
                at.ry() += 1.2 * fm.height();
            }
        }
    }
    p.restore();
}

QRectF documentBounds(const Document& doc) {
    const DrawingStyle st = documentStyle(doc);
    const double fs = st.fontSize;
    if (doc.empty()) return {};
    // Not QRectF::united: it ignores zero-size rects.
    double inf = std::numeric_limits<double>::infinity();
    QPointF lo(inf, inf), hi(-inf, -inf);
    auto grow = [&](QRectF r) {
        lo = {std::min(lo.x(), r.left()), std::min(lo.y(), r.top())};
        hi = {std::max(hi.x(), r.right()), std::max(hi.y(), r.bottom())};
    };
    std::vector<int> degree(doc.atoms.size(), 0);
    for (const auto& b : doc.bonds) ++degree[b.a], ++degree[b.b];
    for (size_t i = 0; i < doc.atoms.size(); ++i) {  // room for labels, which can run either way
        const Atom& a = doc.atoms[i];
        const qsizetype chars = !abbreviated(a) && a.isotope ? 3 + massNumber(a).size() : a.label.size();  // H₃¹³C
        double w = fs * std::max(1.5, 0.7 * chars);
        // A labelled atom with bonds on both sides may stack its H above or below.
        double h = fs * (degree[i] >= 2 && hasLabel(doc, int(i), degree) ? 2.2 : 1);
        if (doc.circledCharges && std::abs(labelCharge(a)) == 1) w += chargeRadius(st), h += chargeRadius(st);
        grow(QRectF(a.pos, a.pos).adjusted(-w, -h, w, h));
    }
    for (const auto& a : doc.arrows) grow(arrowPath(a).boundingRect().adjusted(-4, -4, 4, 4));
    for (const auto& b : doc.brackets) {  // the brackets and their label
        QPolygonF pts;
        for (int i : b.atoms) pts << doc.atoms[i].pos;
        grow(pts.boundingRect().adjusted(-0.7 * kBondLength, -0.7 * kBondLength, 1.2 * kBondLength, 0.9 * kBondLength));
    }
    for (const auto& t : doc.texts) grow(textPath(t, st).boundingRect().adjusted(-2, -2, 2, 2));
    return QRectF(lo, hi);
}

QRectF outputBounds(const Document& doc) {
    // Atom numbers, stereo labels and electron marks go where the painter finds
    // room: measure what it paints (#325).
    QPicture painted;
    {
        QPainter p(&painted);
        paintDocument(p, doc);
    }
    const QRect r = painted.boundingRect();
    return r.isEmpty() ? documentBounds(doc) : QRectF(r).adjusted(-1, -1, 1, 1);
}

const std::vector<PageSize>& pageSizes() {
    static const std::vector<PageSize> p{
        {"A4", {595.3, 841.9}, 72},
        {"US Letter", {612, 792}, 72},
        {"ACS single column", {240, 684}},  // 3.33 in × 9.5 in
        {"ACS double column", {504, 684}},  // 7 in
        {"RSC single column", {235.3, 660.5}},  // 8.3 cm × 23.3 cm
        {"RSC double column", {484.7, 660.5}},  // 17.1 cm
    };
    return p;
}

QRectF pageRect(const Document& doc) {
    for (const auto& p : pageSizes())
        if (p.name == doc.page) return QRectF(doc.pageOrigin, p.size / exportScale(doc));
    return {};
}

double exportScale(const Document& doc) { return documentStyle(doc).bondLength / kBondLength; }

// The exported area (model units) and the points per model unit.
static std::pair<QRectF, double> exportFrame(const Document& doc, const ExportOptions& o) {
    const double s = exportScale(doc) * o.scale, m = o.margin / s;
    if (const QRectF page = pageRect(doc); !page.isEmpty()) return {page, s};  // the whole page, as laid out
    return {outputBounds(doc).adjusted(-m, -m, m, m), s};
}

// Paints the frame at `s` output units per point, background first.
static void paintFrame(QPainter& p, const Document& doc, const ExportOptions& o, double perPoint) {
    const auto [r, s] = exportFrame(doc, o);
    p.scale(s * perPoint, s * perPoint);
    p.translate(-r.topLeft());
    if (o.background.alpha()) p.fillRect(r, o.background);
    RenderStyle style;
    style.markValenceErrors = o.markValenceErrors;
    paintDocument(p, doc, style);
}

Legend placeLegend(const QRectF& plot, QSizeF size, const std::vector<QPointF>& sticks, double clear) {
    Legend best;
    for (bool left : {true, false}) {  // the corner that shrinks the sticks least; left on a tie
        const QRectF r(left ? plot.left() : plot.right() - size.width(), plot.top(), size.width(), size.height());
        double scale = 1;
        for (QPointF s : sticks)
            if (s.x() > r.left() - 2 && s.x() < r.right() + 2 && s.y() > 0)
                scale = std::min(scale, std::max(plot.bottom() - r.bottom() - clear, 0.0) / (s.y() * plot.height()));
        if (left || scale > best.scale) best = {r, scale};
    }
    return best;
}

std::vector<std::vector<QPointF>> thinTrace(const std::vector<QPointF>& points) {
    std::vector<std::vector<QPointF>> runs;
    bool start = true;
    for (size_t i = 0; i < points.size();) {
        if (!std::isfinite(points[i].y())) { start = true, ++i; continue; }
        if (start) runs.emplace_back(), start = false;
        const size_t first = i;
        const double column = std::floor(points[i].x());
        size_t low = i, high = i;
        for (; i < points.size() && std::isfinite(points[i].y()) && std::floor(points[i].x()) == column; ++i) {
            if (points[i].y() < points[low].y()) low = i;
            if (points[i].y() > points[high].y()) high = i;
        }
        size_t last = first;
        runs.back().push_back(points[first]);
        for (size_t k : {std::min(low, high), std::max(low, high), i - 1})
            if (k > last) runs.back().push_back(points[last = k]);
    }
    return runs;
}

QStringList nmrshiftdbNotice() {
    return {QObject::tr("Contains information from nmrshiftdb2 (www.nmrshiftdb.org), which is made available here"),
            QObject::tr("under the nmrshiftdb2 Database License (%1).")
                .arg("https://nmrshiftdb.nmr.uni-koeln.de/nmrshiftdbhtml/nmrshiftdb2datalicense.txt")};
}

QImage renderImage(const Document& doc, const ExportOptions& o) {
    const auto [r, s] = exportFrame(doc, o);
    QImage img((r.size() * s * o.dpi / 72.0).toSize().expandedTo({1, 1}), QImage::Format_ARGB32_Premultiplied);
    img.setDotsPerMeterX(int(o.dpi / 0.0254));
    img.setDotsPerMeterY(int(o.dpi / 0.0254));
    img.fill(Qt::transparent);
    QPainter p(&img);
    paintFrame(p, doc, o, o.dpi / 72.0);
    p.end();
    img.setText("penzene", QString::fromUtf8(doc.toJson()));  // reopens as an editable drawing
    return img;
}

QByteArray renderPng(const Document& doc, const ExportOptions& o) {
    QByteArray png;
    QBuffer buf(&png);
    if (!buf.open(QIODevice::WriteOnly) || !renderImage(doc, o).save(&buf, "PNG")) return {};
    return png;
}

QByteArray renderSvg(const Document& doc, const ExportOptions& o) {
    const auto [r, s] = exportFrame(doc, o);
    QBuffer buf;
    QSvgGenerator gen;
    gen.setOutputDevice(&buf);
    gen.setSize((r.size() * s).toSize());
    gen.setViewBox(QRectF(QPointF(), r.size() * s));
    gen.setResolution(72);  // 1 unit == 1 pt
    gen.setTitle("Penzene");
    QPainter p(&gen);
    paintFrame(p, doc, o, 1);
    p.end();
    // The editable drawing rides along (base64: nothing in it can break the XML).
    QByteArray svg = buf.data();
    const qsizetype open = svg.indexOf('>', svg.indexOf("<svg"));
    if (open > 0) svg.insert(open + 1, "\n<metadata id=\"penzene\">" + doc.toJson().toBase64() + "</metadata>");
    return svg;
}

QByteArray renderPdf(const Document& doc, const ExportOptions& o) {
    const auto [r, s] = exportFrame(doc, o);
    QBuffer buf;
    buf.open(QIODevice::WriteOnly);
    {
        QPdfWriter pdf(&buf);
        pdf.setResolution(72);
        pdf.setPageSize(QPageSize(r.size() * s, QPageSize::Point, {}, QPageSize::ExactMatch));
        pdf.setPageMargins({});
        pdf.setCreator("Penzene");
        // The editable drawing rides along as attachments: ours in full, and a MOL for anything else.
        pdf.addFileAttachment("drawing.penz", doc.toJson(), "application/x-penzene");
        if (!doc.atoms.empty())
            if (const std::string mol = chem::toMolBlock(doc); !mol.empty())
                pdf.addFileAttachment("structure.mol", QByteArray::fromStdString(mol), "chemical/x-mdl-molfile");
        QPainter p(&pdf);
        paintFrame(p, doc, o, 1);
    }
    return buf.data();
}

bool exportDocument(const Document& doc, const QString& path, const ExportOptions& o) {
    if (doc.empty()) return false;
    const QString ext = QFileInfo(path).suffix().toLower();
    QByteArray data;
    if (ext == "png") {
        data = renderPng(doc, o);
    } else if (ext == "svg") {
        data = renderSvg(doc, o);
    } else if (ext == "pdf") {
        data = renderPdf(doc, o);
    }
    return !data.isEmpty() && writeWhole(path, data);
}

bool writeWhole(const QString& path, const QByteArray& data) {
    QSaveFile f(path);  // written aside and swapped in, so a failed write never truncates the old file
    f.setDirectWriteFallback(true);  // a writable file in a read-only folder (sandbox portals)
    return f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.commit();
}

static const std::vector<Theme>& builtInThemes() {
    auto cat = [](const char* name, bool dark, const char* base, const char* mantle, const char* surface,
                  const char* text, const char* red, const char* blue, const char* green) {
        return Theme{name, dark, QColor(base), QColor(text), QColor(red), QColor(blue), QColor(green),
                     QColor(mantle), QColor(surface), QColor(text)};
    };
    static const std::vector<Theme> t{
        {"System"},
        // White and teal: a white page in a cool grey window.
        {"Light", false, QColor("#FFFFFF"), QColor("#1D2125"), QColor(220, 40, 40),
         QColor("#0F6E56"), QColor("#0F6E56"), QColor("#F3F5F6"), QColor("#FFFFFF"), QColor("#1D2125")},
        {"Dark", true, QColor("#15171A"), QColor("#E8EAED"), QColor(255, 105, 97),
         QColor("#4CC9A0"), QColor("#4CC9A0"), QColor("#1C1F23"), QColor("#24282D"), QColor("#E8EAED")},
        // https://catppuccin.com/palette: base, mantle, surface0, text, red, blue, green (hotspot)
        // Latte's teal, not its green, for the hotspot: the green is under 3:1 on its base.
        cat("Catppuccin Latte", false, "#eff1f5", "#e6e9ef", "#ccd0da", "#4c4f69", "#d20f39", "#1e66f5", "#179299"),
        cat("Catppuccin Frappé", true, "#303446", "#292c3c", "#414559", "#c6d0f5", "#e78284", "#8caaee", "#a6d189"),
        cat("Catppuccin Macchiato", true, "#24273a", "#1e2030", "#363a4f", "#cad3f5", "#ed8796", "#8aadf4", "#a6da95"),
        cat("Catppuccin Mocha", true, "#1e1e2e", "#181825", "#313244", "#cdd6f4", "#f38ba8", "#89b4fa", "#a6e3a1"),
    };
    return t;
}

static QString themeFolder() {
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/themes";
}

bool Theme::isBuiltIn() const {
    return std::any_of(builtInThemes().begin(), builtInThemes().end(), [&](const Theme& t) { return name == t.name; });
}

std::vector<Theme> themes() {
    auto all = builtInThemes();
    const QDir dir(themeFolder());
    for (const QString& name : dir.entryList({"*.json"}, QDir::Files, QDir::Name)) {
        QFile file(dir.filePath(name));
        if (!file.open(QIODevice::ReadOnly)) continue;
        if (auto t = Theme::fromJson(file.readAll()); t &&
            std::none_of(all.begin(), all.end(), [&](const Theme& other) { return t->name == other.name; }))
            all.push_back(std::move(*t));
    }
    return all;
}

Theme theme(const QString& name) {
    for (const auto& t : themes())
        if (t.name == name) return t;
    return builtInThemes()[0];
}

Chrome chrome(const Theme& t) {
    if (t.chromeColors.border.isValid()) return t.chromeColors;
    if (t.name == "Light") return {QColor("#DDE1E4"), QColor("#5E6770"), QColor("#E1F5EE")};
    if (t.name == "Dark") return {QColor("#353A40"), QColor("#A3AAB2"), QColor("#0B3B30")};
    // The Catppuccin themes keep their own colours.
    return {t.surface.lighter(125), t.text, t.dark ? t.surface.lighter(145) : t.surface.darker(110)};
}

QByteArray Theme::toJson() const {
    QJsonObject colors;
    const Chrome c = chrome(*this);
    for (auto [key, value] : {std::pair{"paper", paper}, {"ink", ink}, {"error", error}, {"accent", accent},
                              {"hotspot", hotspot}, {"window", window}, {"surface", surface}, {"text", text},
                              {"border", c.border}, {"secondary", c.secondary}, {"accentBackground", c.accentBg}})
        colors[key] = value.isValid() ? QJsonValue(value.name(QColor::HexArgb)) : QJsonValue(QJsonValue::Null);
    return QJsonDocument(QJsonObject{{"format", "penzene-theme"}, {"version", 1}, {"name", name},
                                    {"dark", dark}, {"colors", colors}}).toJson();
}

std::optional<Theme> Theme::fromJson(const QByteArray& data) {
    const QJsonObject o = QJsonDocument::fromJson(data).object();
    if (o["format"] != "penzene-theme" || o["version"].toDouble() != 1 || !o["dark"].isBool() ||
        !o["name"].isString() || o["name"].toString().trimmed().isEmpty() || !o["colors"].isObject()) return std::nullopt;
    Theme t;
    t.name = o["name"].toString().trimmed();
    t.dark = o["dark"].toBool();
    const QJsonObject colors = o["colors"].toObject();
    const bool system = t.name == "System";
    static const QRegularExpression hex("^#(?:[0-9a-fA-F]{6}|[0-9a-fA-F]{8})$");
    for (auto [key, value] : {std::pair{"paper", &t.paper}, {"ink", &t.ink}, {"error", &t.error}, {"accent", &t.accent},
                              {"hotspot", &t.hotspot}, {"window", &t.window}, {"surface", &t.surface}, {"text", &t.text},
                              {"border", &t.chromeColors.border}, {"secondary", &t.chromeColors.secondary},
                              {"accentBackground", &t.chromeColors.accentBg}}) {
        const QJsonValue color = colors[key];
        if (system && color.isNull() && QString(key) != "paper" && QString(key) != "ink" &&
            QString(key) != "error" && QString(key) != "accent" && QString(key) != "hotspot") {
            *value = QColor();
            continue;
        }
        if (!color.isString() || !hex.match(color.toString()).hasMatch()) return std::nullopt;
        *value = QColor(color.toString());
        if (!value->isValid()) return std::nullopt;
    }
    return t;
}

bool saveUserTheme(const Theme& t) {
    const QByteArray data = t.toJson();
    if (!Theme::fromJson(data)) return false;
    for (const auto& builtIn : builtInThemes())
        if (t.name == builtIn.name) return data == builtIn.toJson();  // presets stay read-only
    const QDir dir(themeFolder());
    if (!QDir().mkpath(dir.path())) return false;
    const QString file = QString::fromLatin1(QCryptographicHash::hash(t.name.toUtf8(), QCryptographicHash::Sha256).toHex()) + ".json";
    return writeWhole(dir.filePath(file), data);
}

#ifdef Q_OS_WIN
// Enhanced Metafile, for Office on Windows (#394). Qt has no EMF paint device, so this engine
// replays the export as GDI paths into a metafile DC: vector throughout, text as glyph outlines.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace {
constexpr double kTwipsPerPoint = 20;  // MM_TWIPS: 1/1440 inch, y up

// GDI has no alpha: a translucent colour is mixed with white, as it shows on a page.
COLORREF gdiColor(const QColor& c) {
    const double a = c.alphaF();
    auto mixed = [a](int v) { return BYTE(std::lround(v * a + 255 * (1 - a))); };
    return RGB(mixed(c.red()), mixed(c.green()), mixed(c.blue()));
}

class EmfEngine : public QPaintEngine {
public:
    explicit EmfEngine(HDC dc) : QPaintEngine(AllFeatures), dc_(dc) {}
    bool begin(QPaintDevice*) override { return true; }
    bool end() override { return true; }
    Type type() const override { return kEmfEngine; }
    void updateState(const QPaintEngineState& s) override {
        if (s.state() & DirtyPen) pen_ = s.pen();
        if (s.state() & DirtyBrush) brush_ = s.brush();
        if (s.state() & DirtyTransform) transform_ = s.transform();
    }
    void drawPixmap(const QRectF&, const QPixmap&, const QRectF&) override {}  // the renderer draws none
    using QPaintEngine::drawPolygon;
    void drawPolygon(const QPointF* points, int count, PolygonDrawMode mode) override {
        QPainterPath path;
        path.setFillRule(mode == WindingMode ? Qt::WindingFill : Qt::OddEvenFill);
        path.addPolygon(QPolygonF(QList<QPointF>(points, points + count)));
        if (mode != PolylineMode) {
            path.closeSubpath();
            return drawPath(path);
        }
        const QBrush brush = std::exchange(brush_, QBrush());
        drawPath(path);
        brush_ = brush;
    }
    void drawPath(const QPainterPath& path) override {
        const bool fill = brush_.style() != Qt::NoBrush && brush_.color().alpha() > 0;
        const bool stroke = pen_.style() != Qt::NoPen && pen_.color().alpha() > 0;
        if (!fill && !stroke) return;
        const QPainterPath mapped = transform_.map(path);
        auto at = [&](int i) {
            const QPainterPath::Element e = mapped.elementAt(i);
            return POINT{LONG(std::lround(e.x)), LONG(-std::lround(e.y))};
        };
        BeginPath(dc_);
        POINT start{}, last{};
        auto closeIfClosed = [&] {
            if (start.x == last.x && start.y == last.y) CloseFigure(dc_);
        };
        for (int i = 0; i < mapped.elementCount(); ++i) {
            const QPainterPath::Element e = mapped.elementAt(i);
            if (e.isMoveTo()) {
                if (i > 0) closeIfClosed();
                start = last = at(i);
                MoveToEx(dc_, start.x, start.y, nullptr);
            } else if (e.isLineTo()) {
                last = at(i);
                LineTo(dc_, last.x, last.y);
            } else if (e.isCurveTo() && i + 2 < mapped.elementCount()) {
                const POINT curve[3] = {at(i), at(i + 1), at(i + 2)};
                PolyBezierTo(dc_, curve, 3);
                last = curve[2];
                i += 2;
            }
        }
        closeIfClosed();
        EndPath(dc_);
        SetPolyFillMode(dc_, path.fillRule() == Qt::WindingFill ? WINDING : ALTERNATE);
        HGDIOBJ brush = fill ? HGDIOBJ(CreateSolidBrush(gdiColor(brush_.color()))) : GetStockObject(NULL_BRUSH);
        HGDIOBJ pen = stroke ? HGDIOBJ(gdiPen()) : GetStockObject(NULL_PEN);
        HGDIOBJ oldBrush = SelectObject(dc_, brush), oldPen = SelectObject(dc_, pen);
        if (fill && stroke) StrokeAndFillPath(dc_);
        else if (fill) FillPath(dc_);
        else StrokePath(dc_);
        SelectObject(dc_, oldBrush);
        SelectObject(dc_, oldPen);
        if (fill) DeleteObject(brush);
        if (stroke) DeleteObject(pen);
    }

private:
    HPEN gdiPen() {
        const double scale = pen_.isCosmetic() ? 1 : std::sqrt(std::abs(transform_.determinant()));
        const double width = std::max(1.0, pen_.widthF() * scale);
        DWORD style = PS_GEOMETRIC | PS_SOLID;
        std::vector<DWORD> dashes;
        if (pen_.style() != Qt::SolidLine) {  // Qt's dashes are in pen widths
            style = PS_GEOMETRIC | PS_USERSTYLE;
            for (qreal d : pen_.dashPattern()) dashes.push_back(DWORD(std::max(1.0, std::round(d * width))));
        }
        style |= pen_.capStyle() == Qt::RoundCap ? PS_ENDCAP_ROUND : pen_.capStyle() == Qt::SquareCap ? PS_ENDCAP_SQUARE : PS_ENDCAP_FLAT;
        style |= pen_.joinStyle() == Qt::RoundJoin ? PS_JOIN_ROUND : pen_.joinStyle() == Qt::BevelJoin ? PS_JOIN_BEVEL : PS_JOIN_MITER;
        SetMiterLimit(dc_, FLOAT(pen_.miterLimit()), nullptr);
        const LOGBRUSH brush{BS_SOLID, gdiColor(pen_.color()), 0};
        return ExtCreatePen(style, DWORD(std::lround(width)), &brush, DWORD(dashes.size()), dashes.empty() ? nullptr : dashes.data());
    }
    HDC dc_;
    QPen pen_;
    QBrush brush_;
    QTransform transform_;
};

class EmfDevice : public QPaintDevice {
public:
    EmfDevice(HDC dc, QSize size) : engine_(dc), size_(size) {}
    QPaintEngine* paintEngine() const override { return &engine_; }

protected:
    int metric(PaintDeviceMetric m) const override {
        switch (m) {
        case PdmWidth: return size_.width();
        case PdmHeight: return size_.height();
        case PdmWidthMM: return qRound(size_.width() * 25.4 / 1440);
        case PdmHeightMM: return qRound(size_.height() * 25.4 / 1440);
        case PdmDpiX: case PdmDpiY: case PdmPhysicalDpiX: case PdmPhysicalDpiY: return 1440;
        case PdmDepth: return 32;
        case PdmNumColors: return std::numeric_limits<int>::max();
        default: return QPaintDevice::metric(m);
        }
    }

private:
    mutable EmfEngine engine_;
    QSize size_;
};
}  // namespace

QByteArray renderEmf(const Document& doc, const ExportOptions& o) {
    const auto [r, s] = exportFrame(doc, o);
    const QSizeF points = r.size() * s;
    const RECT frame{0, 0, LONG(std::lround(points.width() * 2540 / 72)), LONG(std::lround(points.height() * 2540 / 72))};  // 0.01 mm
    HDC dc = CreateEnhMetaFileW(nullptr, nullptr, &frame, L"Penzene\0Structure\0");
    if (!dc) return {};
    SetMapMode(dc, MM_TWIPS);
    SetBkMode(dc, TRANSPARENT);  // dash gaps stay clear
    {
        EmfDevice device(dc, (points * kTwipsPerPoint).toSize().expandedTo({1, 1}));
        QPainter p(&device);
        paintFrame(p, doc, o, kTwipsPerPoint);
    }
    HENHMETAFILE emf = CloseEnhMetaFile(dc);
    if (!emf) return {};
    QByteArray bytes(qsizetype(GetEnhMetaFileBits(emf, 0, nullptr)), Qt::Uninitialized);
    GetEnhMetaFileBits(emf, UINT(bytes.size()), reinterpret_cast<BYTE*>(bytes.data()));
    DeleteEnhMetaFile(emf);
    return bytes;
}
#endif
