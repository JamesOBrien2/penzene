#pragma once
#include <QByteArray>
#include <QPointF>
#include <QColor>
#include <QString>
#include <array>
#include <optional>
#include <vector>

// Scene units are points; a standard bond is 14.4 pt (ACS 1996).
constexpr double kBondLength = 14.4;

// A portable style snapshot, in physical points (bondSpacing is a fraction).
struct StyleSettings {
    QString name;
    double bondLength = 14.4, lineWidth = 0.6, boldWidth = 2, wedgeWidth = 3, hashSpacing = 2.5;
    double bondSpacing = 0.18, labelRadius = 0, labelMargin = 1.6;
    QString font = "Arial";
    int weight = 400;
    double fontSize = 10;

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
    bool operator==(const StyleSettings&) const = default;
};

// Wedge/Hash/Wavy carry stereo; Bold and Dashed are drawing styles (on a
// double bond they style one line).
// Interaction (dotted: H-bond, contact, coordination) and Partial (dashed: bonds
// forming or breaking in a transition state) are drawn, not chemistry: neither
// an interaction nor a partial single is a bond of the molecule, and a partial double
// counts as the double it was, or as single where the double would overfill an atom (a π
// bond forming, #742). When filling hydrogens a partial bond holds half a bond
// more than that (a partial single 0.5, a double 1.5), so they stay the reactants' (#655).
// Dative is a coordinate bond drawn as an arrow from its donor (a) to its acceptor (b):
// it takes none of the donor's hydrogens. A plain line to a metal is read as one too
// where the donor has no bond to spare (PPh3, NMe3, pyridine; see chem::toRDKit).
// DoubleDashed draws the bond's lines dashed on both sides (one line when single, two when
// double): a mechanism's electron pair. It keeps the bond's order, so a double bond stays
// chemically double and a single one stays single.
enum class BondStereo { None, Wedge, Hash, Bold, Dashed, Wavy, Interaction, Partial, Dative, DoubleDashed };
// Their names in .penz files and Python's set_bond_style, in enum order.
inline constexpr const char* kBondStereoNames[] = {"none", "wedge", "hash", "bold", "dashed", "wavy", "interaction", "partial", "dative", "double-dashed"};
enum class BondPosition { Auto, Left, Centre, Right };  // double bond's second line, seen from a to b
// Enhanced stereo (MDL/ChemDraw): a stereocentre as drawn (abs), or one of a group
// whose centres are all as drawn or all inverted, as a mixture (&n) or unknown which (orn).
enum class StereoGroup { None, Abs, And, Or };

struct Atom {
    QPointF pos;
    int z = 6;       // atomic number
    int charge = 0;
    QString label;  // abbreviation such as "Boc"; z/charge are then its attaching atom's
    QColor color;   // invalid: the ink (theme on screen, black in exports); also colours its label
    int map = 0;    // reaction atom-map number (SMILES :n); 0 = none
    // Mechanism marks, drawn in the atom's free space: lone pairs and δ± are for
    // show; radical electrons are chemistry (one fewer H each).
    int lonePairs = 0, radicals = 0;
    int partial = 0;  // +1 δ+, −1 δ−
    int isotope = 0;  // mass number (13 for ¹³C, 2 for D); 0 = natural abundance
    StereoGroup stereoGroup = StereoGroup::None;
    int stereoGroupNumber = 0;  // n of &n / orn
    QString standsFor;  // a variable label's meaning ("N, O, S"; "H, Me, OMe"), shown in its molecule's legend
    // A variable attachment: this bare point (z 0, no label) stands for a bond to any one of these atoms.
    // With `haptic` it is instead the centre of all of them, for a metal bound to them together (η², η³…).
    std::vector<int> attachments;
    bool haptic = false;
    int group = -1;  // Arrange → Group (#410): objects sharing an id act as one; -1 = none
    // Hydrogens as typed on a ligand ("NH3", "OH2" bonded to a metal), which can't be
    // told from an amide or hydroxide by valence alone; -1 = implicit, as everywhere else.
    int hydrogens = -1;
};

struct Bond {
    int a = 0, b = 0;  // atom indices; stereo points from a to b
    int order = 1;     // 1..4 as drawn; see chemicalOrder()
    BondStereo stereo = BondStereo::None;
    BondPosition position = BondPosition::Auto;
    QColor color;
};

// The centre a metal's η bond is drawn to: not an atom, and always at the mean of its attachments.
inline bool isEtaPoint(const Atom& a) { return a.haptic && !a.attachments.empty() && a.z == 0 && a.label.isEmpty(); }

QString stereoGroupTag(const Atom& a);  // as drawn and saved: "abs", "&1", "or2"; "" for none

// The order chemistry sees: 0 for an interaction or a partial single bond.
inline int chemicalOrder(const Bond& b) {
    const bool drawnOnly = b.stereo == BondStereo::Interaction || (b.stereo == BondStereo::Partial && b.order == 1);
    return drawnOnly ? 0 : b.order;
}

// Arrows, and the plain shapes that share their two-point geometry (so they
// select, move, recolour and save the same way): a line from `from` to `to`, or
// a box or ellipse with `from` and `to` as opposite corners. Orbitals run from
// their centre (`from`, the node) to the tip of their main lobe (`to`); an s
// orbital's `to` is on its rim.
enum class ArrowKind { Reaction, Equilibrium, Resonance, Retro, Fishhook, Line, Box, RoundedBox, Ellipse,
                       SOrbital, POrbital, Lobe, HybridOrbital };
inline bool isShape(ArrowKind k) { return k >= ArrowKind::Line; }
inline bool isOrbital(ArrowKind k) { return k >= ArrowKind::SOrbital; }
// How an orbital's phases are drawn: lines only, the main phase filled solid, or
// both phases filled with a soft gradient (ChemDraw's "shaded").
enum class OrbitalLook { Outline, Shaded, Gradient };

// Straight when bend == 0; otherwise a curve whose midpoint sits `bend` points
// to the left of from->to as seen on screen (electron pushing).
struct Arrow {
    QPointF from, to;
    ArrowKind kind = ArrowKind::Reaction;
    double bend = 0;
    QColor color;
    bool dashed = false;
    OrbitalLook look = OrbitalLook::Outline;  // orbitals only
    bool behind = false;  // under the molecule (Send to Back), not over it
    bool crossed = false;  // "no reaction": an ✕ across the middle (ChemDraw's NoGo)
    // What a curved arrow's end starts or ends on, and moves with: one atom, a bond's two, or none (-1).
    std::array<int, 2> fromAt{-1, -1}, toAt{-1, -1};
    double head = 1;  // arrowhead size, relative to the usual
    bool filled = false;  // boxes and ellipses: filled with their colour, as a TLC spot
    // A box that is a TLC plate (#506): the lines across it are its baseline (the lowest) and solvent
    // front (the highest), and each spot on it gets its Rf beside it (edit::syncPlates).
    bool plate = false;
    int group = -1;  // Arrange → Group (#410): objects sharing an id act as one; -1 = none
    QColor fill;  // invalid: use the line colour, preserving old filled shapes
    bool operator==(const Arrow&) const = default;
};

// Free text; `pos` is the left end of the first baseline. Digits after a
// letter or bracket render as subscripts (formula style).
struct Text {
    QPointF pos;
    QString text;
    double scale = 1;  // relative to the drawing style's label size
    QColor color;
    bool compound = false;  // a compound number (#504): bold, renumbered in scheme order on every edit
    int anchor = -1;        // an atom of the molecule it numbers, which it follows; -1 = free
    bool legend = false;    // its molecule's variable definitions (X = N, O, S), rewritten from them on every edit
    bool rf = false;        // a TLC spot's Rf, rewritten beside it on every edit (#506)
    int group = -1;  // Arrange → Group (#410): objects sharing an id act as one; -1 = none
    int series = 0;  // lettered compound numbers sharing one number (2a, 2b), on any page; 0 = none (#583)
    QString font;  // empty: the drawing style
    bool bold = false, italic = false;
    bool operator==(const Text&) const = default;
};

// A shaded ring interior (ChemDraw ring fill); atoms in ring order.
// Brackets around some atoms (a repeat unit, a complex), sized to them as they
// move; `label` is the subscript at the bottom right, e.g. "n", and `superscript` the text at the
// top right: ‡ for a transition state, a charge such as •+ or 3− (#658).
struct Bracket {
    std::vector<int> atoms;
    bool square = true;
    QString label;
    QString superscript;
    bool operator==(const Bracket&) const = default;
};

struct Fill {
    std::vector<int> atoms;
    QColor color;
    bool operator==(const Fill&) const = default;
};

struct Document {
    std::vector<Atom> atoms;
    std::vector<Bond> bonds;
    std::vector<Arrow> arrows;
    std::vector<Text> texts;
    std::vector<Fill> fills;
    std::vector<Bracket> brackets;
    QString style;  // drawing style preset name; empty means ACS 1996
    std::optional<StyleSettings> styleSettings;  // embedded snapshot, independent of the user's library
    enum class CarbonLabels { None, Terminal, All } carbonLabels = CarbonLabels::None;  // skeletal by default
    double labelRatio = 0;  // label size over bond length, as a ChemDraw file sets it; 0 = the style's own
    bool showStereo = false;  // draw CIP (R)/(S) and (E)/(Z) labels
    bool showAtomNumbers = false;  // draw each atom's index (from 1)
    bool showShifts = false;  // draw predicted 13C and 1H NMR shifts (#403)
    bool aromaticCircles = false;  // default for every aromatic ring
    bool circledCharges = false;
    QString page;         // a pageSizes() name: laid out at final size; "" = no page
    QPointF pageOrigin;   // the page's top-left corner
    std::vector<std::vector<int>> aromaticCircleOverrides;  // sorted ring atom IDs with the opposite display
    bool operator==(const Document&) const = default;
    bool empty() const { return atoms.empty() && arrows.empty() && texts.empty(); }
    void append(const Document& other, QPointF shift = {});  // atom indices renumbered

    // .penz: {"format":"penzene","version":1,"atoms":[...],"bonds":[...],"arrows":[...],"texts":[...]};
    // fromJson reads version 2's first page too (sheetsFromJson below).
    QByteArray toJson() const;
    static std::optional<Document> fromJson(const QByteArray& data);
    // The drawing Penzene embedded in an exported PNG (text chunk), SVG (<metadata>) or PDF (attachment).
    static std::optional<Document> fromEmbedded(const QByteArray& file);

    int addAtom(QPointF pos, int z = 6);
    int bondBetween(int a, int b) const;  // bond index or -1
    std::vector<int> neighbors(int atom) const;
    // Each atom's bond indices, for loops over every atom (neighbors() scans all the bonds).
    std::vector<std::vector<int>> bondsAt() const;
    std::vector<std::vector<int>> joined() const;  // each atom's bonded atoms, and an attachment point's
    QPointF awayDirection(int atom) const;  // bisects the widest gap between its bonds
    // These three return each old atom's new index, -1 if it went.
    std::vector<int> removeBond(int bond);  // also drops endpoints left isolated
    std::vector<int> removeAtom(int atom);  // also drops neighbours left isolated, as removeBond does
    // Also drops their bonds, and any η bond's centre left without its bond or with fewer than two atoms.
    std::vector<int> removeAtoms(const std::vector<int>& atoms);
    void centreEtaPoints();  // back onto their atoms, wherever those have moved; one given a label becomes an atom
};

// A file's pages, the tabs along the bottom of the window. Version 2 (#404):
// {"format":"penzene","version":2,"pages":[...]}, each page a document without format and
// version, with the settings every page shares ("style" and so on) at the top. Version 1 (#219)
// is the first page's document with the rest in its "pages" array. Every page has a "name".
struct Sheet {
    QString name;
    Document doc;
    bool operator==(const Sheet&) const = default;
};
QByteArray sheetsToJson(const std::vector<Sheet>& sheets);    // version 2
QByteArray sheetsToJsonV1(const std::vector<Sheet>& sheets);  // for Penzene 1.x
std::vector<Sheet> sheetsFromJson(const QByteArray& data);  // empty if it isn't a .penz file

inline bool operator==(const Atom& x, const Atom& y) {
    return x.pos == y.pos && x.z == y.z && x.charge == y.charge && x.label == y.label && x.color == y.color &&
           x.map == y.map && x.lonePairs == y.lonePairs && x.radicals == y.radicals && x.partial == y.partial &&
           x.isotope == y.isotope && x.stereoGroup == y.stereoGroup && x.stereoGroupNumber == y.stereoGroupNumber &&
           x.standsFor == y.standsFor && x.attachments == y.attachments && x.haptic == y.haptic && x.group == y.group &&
           x.hydrogens == y.hydrogens;
}
inline bool operator==(const Bond& x, const Bond& y) {
    return x.a == y.a && x.b == y.b && x.order == y.order && x.stereo == y.stereo &&
           x.position == y.position && x.color == y.color;
}
