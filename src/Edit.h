#pragma once
// Structure editing without a UI: the geometry behind the drawing tools and
// every atom/bond hotkey. The canvas and (later) the Python API both use it.
#include "Document.h"

#include <QString>
#include <QTransform>
#include <map>
#include <vector>

namespace edit {
// Move atom positions; a reflection also swaps explicit double-bond sides.
void transformAtoms(Document& doc, const std::vector<int>& atoms, const QTransform& transform);
constexpr double kMergeRadius = 0.3 * kBondLength;  // closer than this is the same atom

// Direction for a new bond from `atom` that avoids existing bonds; `newOrder`
// makes it straight on at an sp centre.
QPointF freeDirection(const Document& doc, int atom, int newOrder = 1);
QPointF snapped(QPointF from, QPointF to, double increment = 30);  // unit vector rounded to the angle increment
int atomNear(const Document& doc, QPointF p, double r, int skip = -1);
// What a curved arrow's end at p rests on (Arrow::fromAt): an atom or its electron pair, else a bond.
std::array<int, 2> anchorAt(const Document& doc, QPointF p);
// Where that end settles: a bond's middle, or just off an atom on the side it was drawn (toward
// `other` when drawn on the atom itself).
QPointF snapToAnchor(const Document& doc, std::array<int, 2> at, QPointF p, QPointF other);
// Arrow ends in `after` follow the atoms they rest on as they moved from `before`; an arrow
// moved off its atoms takes whatever it now rests on.
void followAnchors(const Document& before, Document& after);
std::vector<int> moleculeOf(const Document& doc, int atom);  // the atoms bonded to it, directly or not, itself included
// The same from doc.joined(), so a loop over molecules works that out once.
std::vector<int> moleculeOf(const std::vector<std::vector<int>>& joined, int atom);
// Compound numbers (#504) in scheme order: rows top to bottom, left to right along each. A number's
// suffix is kept, and suffixed numbers of one series (2a, 2b) still share one; a suffixed number
// without a series joins the one its number reads as, or starts one. `from`: the numbers taken on
// the pages before (#569); returns them with this page's added.
struct CompoundCount {
    int last = 0;
    std::map<int, int> numbers;     // a series' new number
    std::map<QString, int> series;  // the series a number reads as (on any page, before renumbering)
    int lastSeries = 0;             // the highest series in use, on any page
};
// Each lettered compound number's series and number as it reads now, so numbers typed (or files from
// before series) can join them; for the pages besides the one being renumbered.
void noteSeries(const Document& doc, CompoundCount& count);
CompoundCount renumberCompounds(Document& doc, CompoundCount from = {});
// A compound number in `after` that wasn't moved itself follows the foot of its molecule from `before`.
void followNumbers(const Document& before, Document& after);
void joinGroups(Document& doc);
// Each spot (a box or ellipse centred on a TLC plate) gets its Rf as a Text just right of it,
// rewritten from where it sits between the plate's baseline and solvent front; stale ones go (#506).
void syncPlates(Document& doc);
double rf(double spot, double baseline, double front);  // y positions; NaN when the front isn't above the baseline  // atoms added to a grouped molecule join its group (#590)
// Each molecule's variable definitions (X = N, O, S) as one legend Text under it, rewritten from
// its atoms' standsFor; placed once (it may then be moved), dropped with the last definition.
// Returns the legends it placed, for the caller to centre.
std::vector<int> syncLegends(Document& doc);
int atomAtOrNew(Document& doc, QPointF p, int z = 6);
void link(Document& doc, int a, int b, int order = 1, BondStereo stereo = BondStereo::None);
bool contiguous(const Document& doc, const std::vector<int>& atoms);  // joined by bonds among themselves
// Bonds a metal to two or more contiguous atoms together (η², η³…), drawn to their centre. The bond's index.
int addEtaBond(Document& doc, int metal, std::vector<int> atoms, BondStereo stereo = BondStereo::None);
std::vector<int> addRing(Document& doc, const std::vector<QPointF>& verts, bool aromatic);
std::vector<QPointF> polygon(QPointF centre, QPointF firstVertex, int n);
double circumradius(int n);  // of a ring with standard bonds
std::vector<int> ringAt(Document& doc, QPointF centre, int n, bool aromatic);
std::vector<int> ringOnAtom(Document& doc, int atom, int n, bool aromatic);
void ringOnBond(Document& doc, int bond, int n, bool aromatic);
void chairOnBond(Document& doc, int bond, int edge);
void straightenSp(Document& doc, int bond);
// Fuses each (keep, drop) pair: drop's bonds and ring fills move to keep, then
// drop is removed. Duplicate and self bonds are dropped (the higher order wins).
void mergeAtoms(Document& doc, const std::vector<std::pair<int, int>>& keepDrop);

// Element symbol, abbreviation (drawn as its label) or SMILES (drawn out).
bool applyLabel(Document& doc, int atom, const QString& label, bool anyText = false);
// What applyLabel reads back to the same atom: "C", "13C", "D", "Boc".
QString atomText(const Atom& a);

// ChemDraw's hotkeys, typed with `h` as the hotspot. Returns the new hotspot,
// or an empty one ({-1, -1}) if the key means nothing there.
struct Hotspot {
    int atom = -1, bond = -1;
    bool valid() const { return atom >= 0 || bond >= 0; }
};
Hotspot hotkey(Document& doc, Hotspot h, const QString& key);

// Layers, as in ChemDraw: arrows, shapes and orbitals stack behind or in front of the
// molecule, which counts as one layer. Returns where the moved arrows ended up.
enum class Restack { Front, Forward, Backward, Back };
std::vector<int> restack(Document& doc, const std::vector<int>& arrows, Restack how);
}  // namespace edit
