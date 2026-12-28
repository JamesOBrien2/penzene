#include "Canvas.h"
#include "Chem.h"
#include "Edit.h"
#include "Geometry.h"

#include <QAccessible>
#include <QAccessibleWidget>
#include <QImage>
#include <QNativeGestureEvent>
#include <QInputDialog>
#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QCursor>
#include <QKeyEvent>
#include <QMenu>
#include <QLineEdit>
#include <QComboBox>
#include <QSpinBox>
#include <QFormLayout>
#include <QDialogButtonBox>
#include <QDialog>
#include <array>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPicture>
#include <QPlainTextEdit>
#include <QTextDocument>
#include <QPointer>
#include <QRegularExpression>
#include <QScrollBar>
#include <QUndoStack>
#include <QtMath>
#include <algorithm>
#include <functional>
#include <limits>

using namespace edit;

namespace {

// The selection (everything if nothing is selected) as separate objects: each molecule, arrow and
// text is one (a group is one too), so they align, distribute and show as wholes.
struct Piece {
    QSet<int> atoms, arrows, texts;
};
std::vector<Piece> pieces(const Document& doc, QSet<int> atoms, QSet<int> arrows, QSet<int> texts);

// The overlaps of these paths (at least one) merged. Halves first: a union costs more the bigger its sides are.
QPainterPath merged(const QPainterPath* first, const QPainterPath* last) {
    if (last - first == 1) return first->simplified();
    const QPainterPath* middle = first + (last - first) / 2;
    return merged(first, middle).united(merged(middle, last));
}

// What these atoms, bonds between them, arrows and texts cover, as smooth outlines clear of each other:
// overlaps merged, so they fill with one even tint. A ring whose atoms are all in it is filled inside too.
std::vector<QPainterPath> shapeOf(const Document& doc, const std::vector<QRectF>& labels, const QSet<int>& atoms,
                                  const QSet<int>& arrows, const QSet<int>& texts) {
    QPainterPathStroker thick;
    thick.setWidth(10), thick.setCapStyle(Qt::RoundCap), thick.setJoinStyle(Qt::RoundJoin);
    std::vector<QPainterPath> parts;
    auto rounded = [&](const QRectF& box, double radius) { parts.emplace_back().addRoundedRect(box, radius, radius); };
    for (const Bond& b : doc.bonds)
        if (atoms.contains(b.a) && atoms.contains(b.b)) {
            QPainterPath line(doc.atoms[b.a].pos);
            line.lineTo(doc.atoms[b.b].pos);
            parts.push_back(thick.createStroke(line));
        }
    for (int i : atoms) {
        parts.emplace_back().addEllipse(doc.atoms[i].pos, 6, 6);
        if (i < int(labels.size()) && !labels[i].isEmpty()) rounded(labels[i].adjusted(-2, -2, 2, 2), 4);  // all of OH, NH₂
    }
    for (const auto& r : chem::rings(doc))
        if (std::all_of(r.begin(), r.end(), [&](int i) { return atoms.contains(i); })) {
            QPolygonF ring;
            for (int i : r) ring << doc.atoms[i].pos;
            parts.emplace_back().addPolygon(ring);
        }
    for (int i : arrows) parts.push_back(thick.createStroke(arrowPath(doc.arrows[i])));
    for (int i : texts) rounded(textPath(doc.texts[i], documentStyle(doc)).boundingRect().adjusted(-3, -3, 3, 3), 3);

    // Merge only what can overlap: parts linked by touching boxes. Molecules apart stay apart.
    std::vector<std::pair<QRectF, int>> boxes;  // left to right, each with its part
    for (const QPainterPath& part : parts) boxes.push_back({part.boundingRect(), int(boxes.size())});
    std::sort(boxes.begin(), boxes.end(), [](const auto& x, const auto& y) { return x.first.left() < y.first.left(); });
    std::vector<QPainterPath> shapes;
    std::vector<bool> taken(boxes.size());
    for (size_t k = 0; k < boxes.size(); ++k) {
        if (taken[k]) continue;
        std::vector<size_t> linked{k};
        taken[k] = true;
        for (size_t at = 0; at < linked.size(); ++at)
            for (size_t j = k; j < boxes.size() && boxes[j].first.left() <= boxes[linked[at]].first.right(); ++j)
                if (!taken[j] && boxes[j].first.intersects(boxes[linked[at]].first)) taken[j] = true, linked.push_back(j);
        std::sort(linked.begin(), linked.end());  // neighbours stay together in the halves
        std::vector<QPainterPath> cluster;
        for (size_t j : linked) cluster.push_back(parts[boxes[j].second]);
        shapes.push_back(merged(cluster.data(), cluster.data() + cluster.size()));
    }
    return shapes;
}

// Around these atoms, arrows and texts, clear of the atoms' labels' centres; empty without extent.
QRectF boxAround(const Document& doc, const QSet<int>& atoms, const QSet<int>& arrows, const QSet<int>& texts) {
    QPolygonF pts;
    for (int i : atoms) pts << doc.atoms[i].pos;
    for (int i : arrows) pts << doc.arrows[i].from << doc.arrows[i].to;
    for (int i : texts) pts << doc.texts[i].pos;
    const QRectF r = pts.boundingRect();
    if (pts.size() < 2 || (r.width() < 1e-6 && r.height() < 1e-6)) return {};
    return r.adjusted(-6, -6, 6, 6);
}

class Snapshot : public QUndoCommand {
public:
    Snapshot(Canvas* c, KeptDocument before, KeptDocument after, const QString& text)
        : QUndoCommand(text), c_(c), before_(std::move(before)), after_(std::move(after)) {}
    void undo() override { c_->setDocumentSilently(before_.document()); }
    void redo() override { c_->setDocumentSilently(after_.document()); }

private:
    Canvas* c_;
    KeptDocument before_, after_;
};

QPointF arrowDirection(int key) {
    switch (key) {
    case Qt::Key_Left: return {-1, 0};
    case Qt::Key_Right: return {1, 0};
    case Qt::Key_Up: return {0, -1};
    default: return {0, 1};
    }
}

// Candidate (score, index) with the best direction match above `minDot`.
template <class F>
int bestToward(int count, QPointF dir, double minDot, F vectorOf) {
    int best = -1;
    for (int i = 0; i < count; ++i) {
        QPointF v = vectorOf(i);
        if (len(v) < 1e-6) continue;
        if (double d = QPointF::dotProduct(unit(v), dir); d > minDot) minDot = d, best = i;
    }
    return best;
}

}  // namespace

// ---------------------------------------------------------------- canvas

// How screen readers hear the drawing's parts: "O3", "atom O3, 2 bonds", "double bond, C1 to O3".
static QString atomName(const Document& doc, int i) {
    const Atom& a = doc.atoms[i];
    return (a.label.isEmpty() ? QString::fromStdString(chem::symbol(a.z)) : a.label) + QString::number(i + 1);
}

static QString describeAtom(const Document& doc, int i) {
    const int n = int(doc.neighbors(i).size());
    return n == 1 ? Canvas::tr("atom %1, 1 bond").arg(atomName(doc, i))
                  : Canvas::tr("atom %1, %2 bonds").arg(atomName(doc, i)).arg(n);
}

static QString describeBond(const Document& doc, int i) {
    const Bond& b = doc.bonds[i];
    const QString order = b.order == 4 ? Canvas::tr("quadruple")
                          : b.order == 3 ? Canvas::tr("triple")
                          : b.order == 2 ? Canvas::tr("double")
                                         : Canvas::tr("single");
    return Canvas::tr("%1 bond, %2 to %3").arg(order, atomName(doc, b.a), atomName(doc, b.b));
}

static QString describeArrow(const Document& doc, int i) {
    const Arrow& a = doc.arrows[i];
    QString what;
    switch (a.kind) {
    case ArrowKind::Reaction: what = a.bend ? Canvas::tr("curved arrow") : Canvas::tr("reaction arrow"); break;
    case ArrowKind::Equilibrium: what = Canvas::tr("equilibrium arrow"); break;
    case ArrowKind::Resonance: what = Canvas::tr("resonance arrow"); break;
    case ArrowKind::Retro: what = Canvas::tr("retrosynthesis arrow"); break;
    case ArrowKind::Fishhook: what = Canvas::tr("fishhook arrow"); break;
    case ArrowKind::Line: what = Canvas::tr("line"); break;
    case ArrowKind::Box: case ArrowKind::RoundedBox: what = Canvas::tr("box"); break;
    case ArrowKind::Ellipse: what = Canvas::tr("ellipse"); break;
    default: what = Canvas::tr("orbital"); break;
    }
    auto end = [&](std::array<int, 2> at) {
        return at[1] >= 0 ? Canvas::tr("the %1–%2 bond").arg(atomName(doc, at[0]), atomName(doc, at[1])) : atomName(doc, at[0]);
    };
    if (a.fromAt[0] >= 0 && a.toAt[0] >= 0) return Canvas::tr("%1, from %2 to %3").arg(what, end(a.fromAt), end(a.toAt));
    if (a.fromAt[0] >= 0) return Canvas::tr("%1, from %2").arg(what, end(a.fromAt));
    if (a.toAt[0] >= 0) return Canvas::tr("%1, to %2").arg(what, end(a.toAt));
    return what;
}

// The drawing's atoms, bonds, arrows and text as the canvas's accessible children (#536), after its
// own widgets, so screen readers and automation tools can find, read and select them without a mouse.
namespace {
enum class Part { Atom, Bond, Arrow, Text };

// Text typed over the canvas: Return or leaving it keeps the text, Escape drops it.
class InlineTextEditor : public QPlainTextEdit {
public:
    std::function<void()> commit, cancel;

    explicit InlineTextEditor(QWidget* parent) : QPlainTextEdit(parent) {}

protected:
    void keyPressEvent(QKeyEvent* e) override {
        if (e->key() == Qt::Key_Escape) return finish(cancel);
        if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && !(e->modifiers() & Qt::ShiftModifier))
            return finish(commit);
        QPlainTextEdit::keyPressEvent(e);
    }
    void focusOutEvent(QFocusEvent* e) override {
        QPlainTextEdit::focusOutEvent(e);
        finish(commit);
    }

private:
    void finish(const std::function<void()>& action) {
        if (done_) return;
        done_ = true;
        if (action) action();
    }
    bool done_ = false;
};

class CanvasPart : public QAccessibleInterface, public QAccessibleActionInterface {
public:
    CanvasPart(Canvas* c, Part part, int index) : canvas_(c), part_(part), index_(index), revision_(c->revision()) {}
    // A part lasts until the document changes: the canvas then drops it and makes new ones.
    bool isValid() const override { return canvas_ && canvas_->revision() == revision_; }
    QObject* object() const override { return nullptr; }
    QWindow* window() const override { return canvas_ ? canvas_->window()->windowHandle() : nullptr; }
    QAccessibleInterface* parent() const override { return QAccessible::queryAccessibleInterface(canvas_.data()); }
    QAccessibleInterface* child(int) const override { return nullptr; }
    int childCount() const override { return 0; }
    int indexOfChild(const QAccessibleInterface*) const override { return -1; }
    QAccessibleInterface* childAt(int, int) const override { return nullptr; }
    QAccessible::Role role() const override { return part_ == Part::Text ? QAccessible::StaticText : QAccessible::Graphic; }
    void setText(QAccessible::Text, const QString&) override {}
    QString text(QAccessible::Text t) const override {
        if (t != QAccessible::Name || !isValid()) return {};
        const Document& doc = canvas_->document();
        switch (part_) {
        case Part::Atom: return describeAtom(doc, index_);
        case Part::Bond: return describeBond(doc, index_);
        case Part::Arrow: return describeArrow(doc, index_);
        case Part::Text: return Canvas::tr("text: %1").arg(doc.texts[index_].text);
        }
        return {};
    }
    QRect rect() const override {
        if (!isValid()) return {};
        const Document& doc = canvas_->document();
        QRectF r;
        switch (part_) {
        case Part::Atom: {
            const QPointF c = doc.atoms[index_].pos, half(0.3 * kBondLength, 0.3 * kBondLength);
            r = QRectF(c - half, c + half);
            break;
        }
        case Part::Bond: r = QRectF(doc.atoms[doc.bonds[index_].a].pos, doc.atoms[doc.bonds[index_].b].pos).normalized().adjusted(-1, -1, 1, 1); break;
        case Part::Arrow: r = arrowPath(doc.arrows[index_]).boundingRect().adjusted(-1, -1, 1, 1); break;
        case Part::Text: r = textPath(doc.texts[index_], documentStyle(doc)).boundingRect(); break;
        }
        const QRect onView = canvas_->mapFromScene(r).boundingRect();
        return QRect(canvas_->viewport()->mapToGlobal(onView.topLeft()), onView.size());
    }
    QAccessible::State state() const override {
        QAccessible::State s;
        if (!isValid()) {
            s.invalid = true;
            return s;
        }
        s.selectable = true;
        s.focusable = part_ == Part::Atom || part_ == Part::Bond;
        const Document& doc = canvas_->document();
        switch (part_) {
        case Part::Atom:
            s.selected = canvas_->selection().contains(index_);
            s.focused = canvas_->hotspotAtom() == index_;
            break;
        case Part::Bond:
            s.selected = canvas_->selection().contains(doc.bonds[index_].a) && canvas_->selection().contains(doc.bonds[index_].b);
            s.focused = canvas_->hotspotBond() == index_;
            break;
        case Part::Arrow: s.selected = canvas_->selectedArrows().contains(index_); break;
        case Part::Text: s.selected = canvas_->selectedTexts().contains(index_); break;
        }
        return s;
    }
    void* interface_cast(QAccessible::InterfaceType t) override {
        return t == QAccessible::ActionInterface ? static_cast<QAccessibleActionInterface*>(this) : nullptr;
    }
    // Press selects just this part; SetFocus puts the hotspot on an atom or bond, for the hotkeys.
    QStringList actionNames() const override {
        return part_ == Part::Atom || part_ == Part::Bond ? QStringList{pressAction(), setFocusAction()} : QStringList{pressAction()};
    }
    QStringList keyBindingsForAction(const QString&) const override { return {}; }
    void doAction(const QString& name) override {
        if (!isValid()) return;
        const Document& doc = canvas_->document();
        if (name == setFocusAction() || name == pressAction()) {
            if (part_ == Part::Atom) canvas_->setHotspot(index_);
            if (part_ == Part::Bond) canvas_->setHotspot(-1, index_);
        }
        if (name != pressAction()) return;
        switch (part_) {
        case Part::Atom: canvas_->setSelection({index_}); break;
        case Part::Bond: canvas_->setSelection({doc.bonds[index_].a, doc.bonds[index_].b}); break;
        case Part::Arrow: canvas_->setSelection({}, {index_}); break;
        case Part::Text: canvas_->setSelection({}, {}, {index_}); break;
        }
    }

private:
    QPointer<Canvas> canvas_;
    Part part_;
    int index_;
    quint64 revision_;
};

class CanvasAccessible : public QAccessibleWidget {
public:
    explicit CanvasAccessible(Canvas* c) : QAccessibleWidget(c, QAccessible::Canvas) {}
    ~CanvasAccessible() override { clear(); }
    int childCount() const override {
        sync();
        return QAccessibleWidget::childCount() + int(ids_.size());
    }
    QAccessibleInterface* child(int i) const override {
        const int widgets = QAccessibleWidget::childCount();
        if (i < widgets) return QAccessibleWidget::child(i);
        sync();
        i -= widgets;
        if (i >= int(ids_.size())) return nullptr;
        if (!ids_[i]) {
            const Document& doc = canvas()->document();
            int k = i;
            Part part = Part::Atom;
            for (int n : {int(doc.atoms.size()), int(doc.bonds.size()), int(doc.arrows.size())}) {
                if (k < n) break;
                k -= n, part = Part(int(part) + 1);
            }
            ids_[i] = QAccessible::registerAccessibleInterface(new CanvasPart(canvas(), part, k));
        }
        return QAccessible::accessibleInterface(ids_[i]);
    }
    int indexOfChild(const QAccessibleInterface* c) const override {
        if (const int i = QAccessibleWidget::indexOfChild(c); i >= 0) return i;
        sync();
        for (size_t i = 0; i < ids_.size(); ++i)
            if (ids_[i] && QAccessible::accessibleInterface(ids_[i]) == c) return QAccessibleWidget::childCount() + int(i);
        return -1;
    }
    QAccessibleInterface* childAt(int x, int y) const override {  // the smallest part there: an atom over its bonds and arrows
        QAccessibleInterface* best = nullptr;
        for (int i = QAccessibleWidget::childCount(); i < childCount(); ++i)
            if (auto* c = child(i); c && c->rect().contains(x, y) && (!best || area(c) < area(best))) best = c;
        return best ? best : QAccessibleWidget::childAt(x, y);
    }

private:
    Canvas* canvas() const { return static_cast<Canvas*>(widget()); }
    static qint64 area(QAccessibleInterface* c) { return qint64(c->rect().width()) * c->rect().height(); }
    int parts() const {
        const Document& doc = canvas()->document();
        return int(doc.atoms.size() + doc.bonds.size() + doc.arrows.size() + doc.texts.size());
    }
    void sync() const {  // after a document change, the old parts go and new ones are made as asked for
        if (revision_ == canvas()->revision()) return;
        clear();
        revision_ = canvas()->revision();
        ids_.assign(parts(), 0);
    }
    void clear() const {
        for (QAccessible::Id id : ids_)
            if (id) QAccessible::deleteAccessibleInterface(id);
        ids_.clear();
    }
    mutable std::vector<QAccessible::Id> ids_;
    mutable quint64 revision_ = ~quint64(0);
};
}  // namespace

Canvas::Canvas(QUndoStack* undo, QWidget* parent) : QGraphicsView(parent), undo_(undo) {
    static const bool accessible = (QAccessible::installFactory([](const QString&, QObject* o) -> QAccessibleInterface* {
        auto* c = qobject_cast<Canvas*>(o);
        return c ? new CanvasAccessible(c) : nullptr;
    }), true);
    Q_UNUSED(accessible);
    setScene(new QGraphicsScene(-5000, -5000, 10000, 10000, this));
    setMouseTracking(true);
    setAccessibleName(tr("Drawing"));
    setRenderHint(QPainter::Antialiasing);
    setViewportUpdateMode(FullViewportUpdate);
    setCacheMode(CacheBackground);  // a hover or a selection repaints only the foreground over the kept drawing
    setTransformationAnchor(AnchorUnderMouse);
    scale(2.5, 2.5);
    centerOn(0, 0);
}

void Canvas::commit(const Document& next, const QString& text) {
    Document after = next;
    followAnchors(doc_, after);  // whatever moved the atoms, curved arrows on them come along (#498)
    followNumbers(doc_, after);  // and compound numbers, which stay in scheme order (#504)
    joinGroups(after);
    syncPlates(after);
    renumberCompounds(after, compoundStart_);
    for (int k : syncLegends(after)) {  // centred under the molecule
        Text& t = after.texts[k];
        t.pos.rx() -= textPath(t, documentStyle(after)).boundingRect().center().x() - t.pos.x();
    }
    if (after == doc_ && !(shown_ == doc_)) refresh();  // a live drag that changes nothing: an Rf's label goes back (#783)
    if (after == doc_) return;  // nothing changed: no undo step, and the file stays clean
    const KeptDocument before(doc_, kept_);
    kept_ = KeptDocument(after, before);
    // Text still being typed isn't in next: kept aside from the replacement, it then follows as its own step.
    auto* typing = std::exchange(textEditor_, nullptr);
    const QString edited = typing && editingText_ >= 0 ? doc_.texts[editingText_].text : QString();
    undo_->push(new Snapshot(this, before, kept_, text));
    if (!typing) return;
    textEditor_ = typing;
    if (editingText_ >= int(doc_.texts.size()) || (editingText_ >= 0 && doc_.texts[editingText_].text != edited)) {
        if (typing->toPlainText() == edited) return cancelTextEditor();  // deleted, and nothing new was typed
        editingText_ = -1;  // the text it edited went or was renumbered: what was typed becomes a new one
    }
    commitTextEditor();
}

void Canvas::setDocumentSilently(const Document& doc) {
    cancelTextEditor();  // the text it was over may be gone
    // What a held mouse button would change is gone or renumbered: its release does nothing.
    pressed_ = false;
    if (drag_ != Drag::Pan) drag_ = Drag::None;
    preview_.clear(), pose_.reset();
    // Items added or removed (an erase, an undo) renumber the rest, so indices from
    // before would point at other atoms: drop them. Callers that know the new
    // numbering (insert, duplicate) set the selection afterwards.
    if (doc.atoms.size() != doc_.atoms.size()) selectedAtoms_.clear(), hoverAtom_ = -1;
    if (doc.bonds.size() != doc_.bonds.size()) hoverBond_ = -1;
    if (doc.arrows.size() != doc_.arrows.size()) selectedArrows_.clear();
    if (doc.texts.size() != doc_.texts.size()) selectedTexts_.clear();
    doc_ = doc;
    refresh();
    announceHotspot();
    emit documentChanged();
}

void Canvas::setSelection(QSet<int> atoms, QSet<int> arrows, QSet<int> texts) {
    selectedAtoms_ = std::move(atoms), selectedArrows_ = std::move(arrows), selectedTexts_ = std::move(texts);
    viewport()->update();
    emit selectionChanged();
}

static QSet<int> range(int from, int to) {
    QSet<int> out;
    for (int i = from; i < to; ++i) out.insert(i);
    return out;
}

// Positions only: labels, text and line widths keep their size. Arrows keep
// their curve's shape (its bend scales with the drawing, and flips with a mirror).
static void applyTransform(Document& d, const QSet<int>& atoms, const QSet<int>& arrows, const QSet<int>& texts,
                           const QTransform& t) {
    edit::transformAtoms(d, {atoms.begin(), atoms.end()}, t);
    for (int i : arrows) {
        Arrow& a = d.arrows[i];
        const double oldLen = len(a.to - a.from);
        a.from = t.map(a.from), a.to = t.map(a.to);
        if (oldLen > 1e-9) a.bend *= len(a.to - a.from) / oldLen * (t.determinant() < 0 ? -1 : 1);
    }
    for (int i : texts) d.texts[i].pos = t.map(d.texts[i].pos);
}

// How far a structure is turned from the way it's drawn (bonds on the 30° grid), in degrees,
// -15 to 15: the circular mean of its bond (and arrow) angles, modulo 30°. 0 if it has none.
static double orientation(const Document& d, const QSet<int>& atoms, const QSet<int>& arrows) {
    double s = 0, c = 0;
    auto add = [&](QPointF v) {
        const double a = 12 * std::atan2(v.y(), v.x());  // 30° is a whole turn here
        s += std::sin(a), c += std::cos(a);
    };
    for (const Bond& b : d.bonds)
        if (atoms.contains(b.a) && atoms.contains(b.b)) add(d.atoms[b.b].pos - d.atoms[b.a].pos);
    for (int i : arrows) add(d.arrows[i].to - d.arrows[i].from);
    return std::hypot(s, c) < 1e-9 ? 0 : qRadiansToDegrees(std::atan2(s, c)) / 12;
}

static std::array<QPointF, 8> handlePoints(const QRectF& r) {
    const QPointF c = r.center();
    return {r.topLeft(), {c.x(), r.top()}, r.topRight(), {r.right(), c.y()},
            r.bottomRight(), {c.x(), r.bottom()}, r.bottomLeft(), {r.left(), c.y()}};
}

// A reshaped arrow's handles: its ends, and the top of its curve (Render's arrowPoints).
static std::array<QPointF, 3> reshapeHandles(const Arrow& a) {
    return {a.from, a.to, (a.from + a.to) / 2 - perp(unit(a.to - a.from)) * a.bend};
}


void Canvas::selectAll() {
    setSelection(range(0, int(doc_.atoms.size())), range(0, int(doc_.arrows.size())), range(0, int(doc_.texts.size())));
}

void Canvas::joinSelection() {
    std::vector<int> atoms(selectedAtoms_.begin(), selectedAtoms_.end());
    if (atoms.size() > 2) {  // a metal and contiguous atoms of one ligand: an η bond
        const auto rest = std::partition(atoms.begin(), atoms.end(), [&](int i) { return chem::isMetal(doc_.atoms[i].z); });
        const std::vector<int> ligand(rest, atoms.end());
        const auto complex = moleculeOf(doc_, atoms[0]);
        if (rest - atoms.begin() != 1 || !contiguous(doc_, ligand) ||
            std::find(complex.begin(), complex.end(), ligand[0]) != complex.end()) return;
        Document next = doc_;
        addEtaBond(next, atoms[0], ligand);
        return commit(next, tr("Join"));
    }
    if (atoms.size() != 2) return;
    if (doc_.bondBetween(atoms[0], atoms[1]) >= 0) return;
    const std::vector<int> fragment = moleculeOf(doc_, atoms[0]);
    if (std::find(fragment.begin(), fragment.end(), atoms[1]) != fragment.end()) return;
    Document next = doc_;
    link(next, atoms[0], atoms[1]);
    commit(next, tr("Join"));
}

// Drops every item not in the given sets.
static Document keepOnly(const Document& doc, const QSet<int>& atoms, const QSet<int>& arrows, const QSet<int>& texts) {
    Document out = doc;
    std::vector<int> drop;
    for (int i = 0; i < int(doc.atoms.size()); ++i)
        if (!atoms.contains(i)) drop.push_back(i);
    out.removeAtoms(drop);  // arrows' atoms renumbered to match
    std::vector<Arrow> all = std::move(out.arrows);
    out.arrows.clear();
    for (int i = 0; i < int(all.size()); ++i)
        if (arrows.contains(i)) out.arrows.push_back(all[i]);
    std::vector<Text> allTexts = std::move(out.texts);  // anchors renumbered too
    for (int i = 0; i < int(allTexts.size()); ++i)
        if (texts.contains(i)) out.texts.push_back(allTexts[i]);
    return out;
}

Document Canvas::selectedSubset() const {
    if (selectedAtoms_.isEmpty() && selectedArrows_.isEmpty() && selectedTexts_.isEmpty()) return doc_;
    Document out = keepOnly(doc_, selectedAtoms_, selectedArrows_, selectedTexts_);
    out.page.clear();  // a selection exports as just the drawing; Delete keeps the page (#492)
    return out;
}

void Canvas::setHighlight(QSet<int> atoms) {
    highlight_ = std::move(atoms);
    viewport()->update();
}

void Canvas::deleteSelection() {
    if (selectedAtoms_.isEmpty() && selectedArrows_.isEmpty() && selectedTexts_.isEmpty()) return;
    auto others = [](const QSet<int>& sel, size_t n) { return range(0, int(n)).subtract(sel); };
    Document next = keepOnly(doc_, others(selectedAtoms_, doc_.atoms.size()), others(selectedArrows_, doc_.arrows.size()),
                             others(selectedTexts_, doc_.texts.size()));
    hoverAtom_ = hoverBond_ = -1;
    setSelection({});
    commit(next, tr("Delete"));
}

// The part was added at the end, but commit() may drop or add texts (a variable atom's legend).
void Canvas::commitAppended(const Document& next, const Document& part, const QString& text) {
    const size_t atoms = doc_.atoms.size(), arrows = doc_.arrows.size(), texts = doc_.texts.size();
    commit(next, text);
    auto added = [](size_t from, size_t count, size_t size) { return range(int(from), int(std::min(from + count, size))); };
    setSelection(added(atoms, part.atoms.size(), doc_.atoms.size()), added(arrows, part.arrows.size(), doc_.arrows.size()),
                 added(texts, part.texts.size(), doc_.texts.size()));
}

void Canvas::insert(Document frag, const QString& text) {
    if (frag.empty()) return;
    commitTextEditor();
    Document next = doc_;
    // Over an arrow: a selected one, or the one under the pointer, takes the paste.
    int arrow = selectedArrows_.size() == 1 ? *selectedArrows_.begin() : -1;
    if (arrow < 0) {
        const QPoint pointer = viewport()->mapFromGlobal(QCursor::pos());
        if (viewport()->rect().contains(pointer)) arrow = arrowAt(mapToScene(pointer));
    }
    const QPointF centre = arrow >= 0 ? arrowPath(doc_.arrows[arrow]).pointAtPercent(0.5) : viewCenter();
    next.append(frag, centre - documentBounds(frag).center());
    commitAppended(next, frag, text);
}

QPointF Canvas::viewCenter() const { return mapToScene(viewport()->rect().center()); }

void Canvas::zoomBy(double factor) {
    double s = transform().m11() / styleScale_ * factor;
    if (s > 0.2 && s < 40) scale(factor, factor);
}

void Canvas::fitToDocument() {
    if (!isVisible()) fitOnShow_ = true;  // no size yet (a file opened at launch, #545): fit when shown
    else fit(doc_);
}
void Canvas::fitToSelection() { fit(selectedSubset()); }

void Canvas::showEvent(QShowEvent* e) {
    QGraphicsView::showEvent(e);
    if (std::exchange(fitOnShow_, false)) fit(doc_);
}

void Canvas::fit(const Document& part) {
    if (part.empty()) return;
    fitInView(documentBounds(part).adjusted(-20, -20, 20, 20), Qt::KeepAspectRatio);
    if (const double s = transform().m11() / styleScale_; s > 10) scale(10 / s, 10 / s);  // one atom: close up, not window-filling
}

// Cache the drawing as a QPicture; hover/selection repaints just replay it.
void Canvas::refresh() {
    if (const double physical = exportScale(doc_); physical != styleScale_) {
        const QPointF centre = viewCenter();
        scale(physical / styleScale_, physical / styleScale_);
        styleScale_ = physical;
        centerOn(centre);
    }
    if (!(doc_ == shown_)) {  // not for a hover or a theme: accessibility tools keep the parts they hold
        shown_ = doc_, ++revision_;
        keyHotspot_ = false, arrowMark_ = {};  // indices may have gone stale
        if (QAccessible::isActive()) {
            QAccessibleEvent reorder(this, QAccessible::ObjectReorder);
            QAccessible::updateAccessibility(&reorder);
        }
    }
    picture_ = QPicture();
    QPainter p(&picture_);
    labels_.assign(doc_.atoms.size(), {});
    shiftText_.clear();
    Document painted = doc_;
    if (editingText_ >= 0 && editingText_ < int(painted.texts.size()))
        painted.texts.erase(painted.texts.begin() + editingText_);  // the editor shows it instead
    paintDocument(p, painted, {theme_.ink, theme_.error, 0, &labels_, markValenceErrors_, &shiftText_});
    p.end();
    selectionShape_.reset();
    // The scene grows to hold the drawing and its page with room to spare, never shrinking under the view (#326).
    const QRectF drawn = documentBounds(doc_).united(pageRect(doc_)).adjusted(-2000, -2000, 2000, 2000);
    if (!scene()->sceneRect().contains(drawn)) scene()->setSceneRect(scene()->sceneRect().united(drawn));
    resetCachedContent();
}

// Qt drops the kept background itself when the zoom, the scene or the view's size changes. On a scroll it would shift
// it and fill in the edges, which leaves seams in the grid, and drifts at a fractional pixel ratio: draw it afresh.
void Canvas::scrollContentsBy(int dx, int dy) {
    QGraphicsView::scrollContentsBy(dx, dy);
    resetCachedContent();
}

// Guides are measured at the drawing's final size: 5 mm grid squares, rulers in centimetres,
// from the page's corner (or the origin without a page).
static double modelPerMm(const Document& doc) { return 72 / 25.4 / exportScale(doc); }

// Kept between repaints, so whatever this reads must call resetCachedContent() when it changes.
void Canvas::drawBackground(QPainter* p, const QRectF& rect) {
    p->setRenderHint(QPainter::Antialiasing);  // Qt leaves the view's own hints off the kept background's painter
    p->fillRect(rect, theme_.paper);
    if (const double step = 5 * modelPerMm(doc_); grid_ && step * transform().m11() >= 6) {
        const QRectF page = pageRect(doc_);
        const QPointF zero = page.isEmpty() ? QPointF() : page.topLeft();
        QColor line = theme_.ink;
        line.setAlphaF(0.08);
        p->setPen(QPen(line, 0));
        for (double x = zero.x() + std::ceil((rect.left() - zero.x()) / step) * step; x <= rect.right(); x += step)
            p->drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
        for (double y = zero.y() + std::ceil((rect.top() - zero.y()) / step) * step; y <= rect.bottom(); y += step)
            p->drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
    }
    if (const QRectF page = pageRect(doc_); !page.isEmpty()) {  // the page's edge, and its margins dashed
        QColor edge = theme_.ink;
        edge.setAlphaF(0.35);
        p->setPen(QPen(edge, 0));
        p->setBrush(Qt::NoBrush);
        p->drawRect(page);
        for (const auto& s : pageSizes())
            if (s.name == doc_.page && s.margin > 0) {
                const double m = s.margin / exportScale(doc_);
                p->setPen(QPen(edge, 0, Qt::DashLine));
                p->drawRect(page.adjusted(m, m, -m, -m));
            }
    }
    picture_.play(p);
    p->setRenderHint(QPainter::Antialiasing);
    for (const QPainterPath& text : shiftText_)
        if (rect.intersects(text.controlPointRect())) p->fillPath(text, theme_.ink);
}

// Screen readers hear the hotspot as the canvas's description, updated after every key and
// mouse event (the only things that move it) and document change.
bool Canvas::event(QEvent* e) {
    if (e->type() == QEvent::DevicePixelRatioChange) resetCachedContent();  // moved to another screen
    const bool done = QGraphicsView::event(e);
    announceHotspot();
    return done;
}

bool Canvas::viewportEvent(QEvent* e) {
    if (e->type() == QEvent::NativeGesture) {  // trackpad pinch: spread to zoom in, centred under the fingers
        auto* g = static_cast<QNativeGestureEvent*>(e);
        if (g->gestureType() == Qt::ZoomNativeGesture) {
            zoomBy(1 + g->value());
            return true;
        }
    }
    const bool done = QGraphicsView::viewportEvent(e);
    announceHotspot();
    return done;
}

void Canvas::setHotspot(int atom, int bond) {
    hoverAtom_ = atom, hoverBond_ = atom >= 0 ? -1 : bond;
    announceHotspot();
    viewport()->update();
}

void Canvas::announceHotspot() {
    if (hoverAtom_ != announcedAtom_) emit hotspotAtomChanged(announcedAtom_ = hoverAtom_);
    QString text;
    if (hoverAtom_ >= 0 && hoverAtom_ < int(doc_.atoms.size()))
        text = tr("Hotspot: %1").arg(describeAtom(doc_, hoverAtom_));
    else if (hoverBond_ >= 0 && hoverBond_ < int(doc_.bonds.size()))
        text = tr("Hotspot: %1").arg(describeBond(doc_, hoverBond_));
    if (arrowMark_.valid() && !text.isEmpty())
        text += tr("; curved arrow from %1").arg(arrowMark_.atom >= 0 ? describeAtom(doc_, arrowMark_.atom) : describeBond(doc_, arrowMark_.bond));
    if (text != accessibleDescription()) setAccessibleDescription(text);  // also after an edit in place
}

void Canvas::drawRulers(QPainter* p) {
    const double perMm = modelPerMm(doc_) * transform().m11();  // screen pixels per millimetre
    const QRectF page = pageRect(doc_);
    const QPointF zero = mapFromScene(page.isEmpty() ? QPointF() : page.topLeft());
    const int w = viewport()->width(), h = viewport()->height(), band = 18;
    int every = 1, labelled = 10;  // millimetres between ticks and between numbers
    for (int n : {5, 10, 50, 100, 500}) if (every * perMm < 5) every = n;
    for (int n : {50, 100, 500, 1000}) if (labelled * perMm < 30) labelled = n;
    QColor ink = theme_.ink;
    ink.setAlphaF(0.6);
    p->save();
    p->resetTransform();
    p->setRenderHint(QPainter::Antialiasing, false);
    const QColor band_ = theme_.window.isValid() ? theme_.window : theme_.paper;
    p->fillRect(0, 0, w, band, band_);
    p->fillRect(0, 0, band, h, band_);
    QFont f = font();
    f.setPixelSize(9);
    p->setFont(f);
    p->setPen(ink);
    for (bool across : {true, false}) {
        const double origin = across ? zero.x() : zero.y();
        const int length = across ? w : h;
        for (long mm = long(std::floor((band - origin) / perMm / every)) * every;; mm += every) {
            const int at = int(std::lround(origin + mm * perMm));
            if (at > length) break;
            if (at < band) continue;
            const int tick = mm % labelled == 0 ? band : mm % (5 * every) == 0 ? band / 2 : band / 4;
            across ? p->drawLine(at, band - tick, at, band) : p->drawLine(band - tick, at, band, at);
            if (mm % labelled == 0) {
                const QString cm = QString::number(mm / 10.0);
                across ? p->drawText(at + 2, 9, cm) : p->drawText(2, at + 10, cm);
            }
        }
    }
    p->drawLine(0, band, w, band);
    p->drawLine(band, 0, band, h);
    p->restore();
}

std::vector<QPainterPath> Canvas::groupShape(int group) const {
    QSet<int> atoms, arrows, texts;
    for (int i = 0; i < int(doc_.atoms.size()); ++i)
        if (doc_.atoms[i].group == group) atoms.insert(i);
    for (int i = 0; i < int(doc_.arrows.size()); ++i)
        if (doc_.arrows[i].group == group) arrows.insert(i);
    for (int i = 0; i < int(doc_.texts.size()); ++i)
        if (doc_.texts[i].group == group) texts.insert(i);
    return shapeOf(doc_, labels_, atoms, arrows, texts);
}

// Kept until refresh(), which clears it for a change to the drawing or its labels, or another selection.
// A drag that ends where it began can put doc_ back without a refresh, so that is compared too.
const std::vector<QPainterPath>& Canvas::selectionShape() {
    const std::array selection{selectedAtoms_, selectedArrows_, selectedTexts_};
    if (!selectionShape_ || selection != shapedSelection_ || !(doc_ == shown_)) {
        selectionShape_ = shapeOf(doc_, labels_, selectedAtoms_, selectedArrows_, selectedTexts_);
        shapedSelection_ = selection;
    }
    return *selectionShape_;
}

void Canvas::drawForeground(QPainter* p, const QRectF&) {
    QColor sel = theme_.accent, hover = theme_.accent, line = theme_.accent;
    sel.setAlpha(90), hover.setAlpha(60);
    p->setRenderHint(QPainter::Antialiasing);
    if (drag_ == Drag::Erase) {
        QColor pending = theme_.error;
        pending.setAlpha(90);
        for (const QPainterPath& shape : shapeOf(doc_, labels_, eraseAtoms_, eraseArrows_, eraseTexts_)) p->fillPath(shape, pending);
        QPen pen(pending, 6, Qt::SolidLine, Qt::RoundCap);
        pen.setCosmetic(true);
        p->setPen(pen);
        for (int i : eraseBonds_)
            p->drawLine(doc_.atoms[doc_.bonds[i].a].pos, doc_.atoms[doc_.bonds[i].b].pos);
    }
    // The selection is smooth tinted shapes, however its atoms, bonds, arrows and text overlap.
    if (!selectedAtoms_.isEmpty() || !selectedArrows_.isEmpty() || !selectedTexts_.isEmpty()) {
        const std::vector<QPainterPath>& shapes = selectionShape();
        for (const QPainterPath& shape : shapes) p->fillPath(shape, sel);
        QPen edge(line, 1.5);
        edge.setCosmetic(true);  // a hairline at any zoom
        for (const QPainterPath& shape : shapes) p->strokePath(shape, edge);
    }
    const int hovered = hoverAtom_ >= 0 ? doc_.atoms[hoverAtom_].group
                        : hoverBond_ >= 0 ? doc_.atoms[doc_.bonds[hoverBond_].a].group : -1;
    if (hovered >= 0 && tool_ == Tool::Select && !(hoverAtom_ >= 0 && selectedAtoms_.contains(hoverAtom_))) {
        QPen dashed(line, 1.5, Qt::DashLine);  // pointing at a grouped thing shows its group (#410)
        dashed.setCosmetic(true);
        for (const QPainterPath& shape : groupShape(hovered)) p->strokePath(shape, dashed);
    }
    p->setPen(QPen(theme_.hotspot, 1.5));
    p->setBrush(Qt::NoBrush);
    for (int i : highlight_) p->drawEllipse(doc_.atoms[i].pos, 7, 7);

    // Drawing or reshaping a curved arrow lights what each end will stay on instead of the hotspot.
    std::vector<std::array<int, 2>> anchors;
    const bool curving = tool_ == Tool::Arrow && arrowCurved_ && !isShape(arrowKind_);
    if (curving && drag_ == Drag::Arrow) anchors = {anchorAt(doc_, pressPos_), anchorAt(doc_, curPos_)};
    else if (curving && drag_ == Drag::None && underMouse()) anchors = {anchorAt(doc_, curPos_)};
    else if (drag_ == Drag::Reshape && reshape_ < 2 && doc_.arrows[reshaping_].bend) anchors = {anchorAt(doc_, curPos_)};
    else anchors = {{hoverAtom_, -1}, {hoverBond_ >= 0 ? doc_.bonds[hoverBond_].a : -1, hoverBond_ >= 0 ? doc_.bonds[hoverBond_].b : -1}};
    for (auto [a, b] : anchors) {
        p->setPen(Qt::NoPen);
        p->setBrush(hover);
        if (a >= 0 && b < 0) {
            p->drawEllipse(doc_.atoms[a].pos, 5, 5);
            p->setBrush(theme_.hotspot);
            p->drawEllipse(doc_.atoms[a].pos, 1.2, 1.2);
        } else if (a >= 0) {
            p->setPen(QPen(hover, 5, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(doc_.atoms[a].pos, doc_.atoms[b].pos);
        }
    }

    if ((tool_ == Tool::Select || tool_ == Tool::Rotate3D) && (drag_ == Drag::None || drag_ == Drag::Scale)) {
        if (const QRectF box = selectionBox(); !box.isNull() && reshapedArrow() < 0) {
            p->setBrush(Qt::NoBrush);
            p->setPen(QPen(line, 0, Qt::DotLine));
            for (const Piece& piece : pieces(doc_, selectedAtoms_, selectedArrows_, selectedTexts_))  // a box each; a group is one
                if (const QRectF b = boxAround(doc_, piece.atoms, piece.arrows, piece.texts); !b.isNull()) p->drawRect(b);
            if (tool_ == Tool::Select) {
                p->setPen(QPen(line, 0));
                p->setBrush(theme_.paper);
                const double s = 2.5 / transform().m11();
                for (QPointF h : handlePoints(box)) p->drawRect(QRectF(h - QPointF(s, s), h + QPointF(s, s)));
                const QPointF knob = *rotateHandle();
                p->drawLine(QPointF(box.center().x(), box.top()), knob + QPointF(0, 1.4 * s));
                p->drawEllipse(knob, 1.4 * s, 1.4 * s);
            }
        }
    }
    if (const int i = reshapedArrow(); i >= 0 && (drag_ == Drag::None || drag_ == Drag::Reshape)) {
        const Arrow& a = doc_.arrows[i];
        const auto h = reshapeHandles(a);
        const double s = 3.5 / transform().m11();
        p->setPen(QPen(line, 0));
        p->setBrush(theme_.paper);
        p->drawRect(QRectF(h[0] - QPointF(s, s), h[0] + QPointF(s, s)));
        p->drawRect(QRectF(h[1] - QPointF(s, s), h[1] + QPointF(s, s)));
        if (a.bend) p->drawEllipse(h[2], 1.4 * s, 1.4 * s);
    }
    p->setBrush(Qt::NoBrush);
    if (drag_ == Drag::Rubber) {
        p->setPen(QPen(line, 0, Qt::DashLine));
        if (lasso_.isEmpty()) p->drawRect(QRectF(pressPos_, curPos_).normalized());
        else p->drawPolygon(lasso_);
    } else if (drag_ == Drag::Bond || drag_ == Drag::Chain) {
        p->setPen(QPen(line, 0.8));
        for (size_t k = 1; k < preview_.size(); ++k) p->drawLine(preview_[k - 1], preview_[k]);
    } else if (drag_ == Drag::Arrow) {
        Document preview;
        preview.arrows.push_back(draggedArrow());
        paintDocument(*p, preview, {line});
    } else if (drag_ == Drag::Ring && len(curPos_ - pressPos_) >= 3 / transform().m11()) {
        Document ring = doc_;
        addDraggedRing(ring);
        p->setPen(QPen(line, 0.8));
        for (const auto& b : ring.bonds)
            if (doc_.bondBetween(b.a, b.b) < 0 || b.a >= int(doc_.atoms.size()) || b.b >= int(doc_.atoms.size()))
                p->drawLine(ring.atoms[b.a].pos, ring.atoms[b.b].pos);
        if (expand_ && !(shift_ || ringAromatic_)) {  // sizing: the number by the cursor
            QFont f = font();
            f.setPixelSize(8);
            p->setFont(f);
            p->drawText(curPos_ + QPointF(6, -6), QString::number(draggedRingSize()));
        }
    }
    if (rulers_) drawRulers(p);
}

int Canvas::arrowAt(QPointF p) const {
    double tol = 5 / transform().m11() + 1;
    QPainterPathStroker stroker;
    stroker.setWidth(2 * tol);
    for (int i = int(doc_.arrows.size()) - 1; i >= 0; --i)
        if (stroker.createStroke(arrowPath(doc_.arrows[i])).contains(p)) return i;
    return -1;
}

int Canvas::textAt(QPointF p) const {
    for (int i = int(doc_.texts.size()) - 1; i >= 0; --i)
        if (textPath(doc_.texts[i], documentStyle(doc_)).boundingRect().adjusted(-2, -2, 2, 2).contains(p)) return i;
    return -1;
}

// A dragged ring grows by one atom per half bond length of drag, from 3 to 12.
int Canvas::draggedRingSize() const {
    return std::clamp(3 + int(len(curPos_ - pressPos_) / (0.5 * kBondLength)), 3, 12);
}

// Fused onto the bond or attached to the atom where the drag began; on empty
// space the ring hangs off the press point in the 15°-snapped drag direction.
// Shift: aromatic. Ctrl: size the ring, except an aromatic one.
void Canvas::addDraggedRing(Document& doc) const {
    const bool aromatic = shift_ || ringAromatic_;
    const int n = expand_ && !aromatic ? draggedRingSize() : ringSize_;
    if (pressAtom_ >= 0) ringOnAtom(doc, pressAtom_, n, aromatic);
    else if (int bond = bondAt(pressPos_); bond >= 0) ringOnBond(doc, bond, n, aromatic);
    else addRing(doc, polygon(pressPos_ + snapped(pressPos_, curPos_, 15) * circumradius(n), pressPos_, n), aromatic);
}

// The arrow being dragged out: straight ones snap to 15°, curved ones bow left.
Arrow Canvas::draggedArrow() const {
    Arrow a{pressPos_, curPos_, arrowKind_};
    a.dashed = arrowDashed_, a.crossed = arrowCrossed_;
    a.look = arrowLook_;
    if (isShape(arrowKind_) && !isOrbital(arrowKind_) && arrowKind_ != ArrowKind::Line) {  // boxes and ellipses: any corner, no snapping
        if (shift_) {  // Shift: a square or circle
            const QPointF v = curPos_ - pressPos_;
            const double side = std::max(std::abs(v.x()), std::abs(v.y()));
            a.to = pressPos_ + QPointF(v.x() < 0 ? -side : side, v.y() < 0 ? -side : side);
        }
    } else if (arrowCurved_) {
        a = curvedArrow(pressPos_, curPos_, arrowKind_);
        a.dashed = arrowDashed_, a.crossed = arrowCrossed_, a.look = arrowLook_;
    } else {
        QPointF v = curPos_ - pressPos_;
        double deg = std::round(qRadiansToDegrees(std::atan2(v.y(), v.x())) / 15) * 15;
        a.to = pressPos_ + dirAt(deg) * len(v);
    }
    a.color = colour_;
    a.fill = shapeFilled_ ? fillColor_ : QColor();
    a.filled = shapeFilled_ && (a.kind == ArrowKind::Box || a.kind == ArrowKind::RoundedBox || a.kind == ArrowKind::Ellipse);
    return a;
}

// Its ends settle on the atoms and bonds under them, and stay there (#498).
Arrow Canvas::curvedArrow(QPointF from, QPointF to, ArrowKind kind) const {
    Arrow a{from, to, kind};
    a.fromAt = anchorAt(doc_, from), a.toAt = anchorAt(doc_, to);
    a.from = snapToAnchor(doc_, a.fromAt, from, to);
    a.to = snapToAnchor(doc_, a.toAt, to, a.from);
    a.bend = std::max(0.3 * len(a.to - a.from), 0.35 * kBondLength);  // a short hop still arcs clear of the bond
    auto room = [&](double bend) {  // from the top of the curve to the nearest atom
        const QPointF top = (a.from + a.to) / 2 - perp(unit(a.to - a.from)) * bend;
        double r = 1e9;
        for (const Atom& atom : doc_.atoms) r = std::min(r, len(atom.pos - top));
        return r;
    };
    if ((a.fromAt[0] >= 0 || a.toAt[0] >= 0) && room(-a.bend) > room(a.bend)) a.bend = -a.bend;  // bow away from the structure
    return a;
}

int Canvas::atomAt(QPointF p) const {
    return atomNear(doc_, p, 8 / transform().m11() + 2);
}

int Canvas::bondAt(QPointF p) const {
    double tol = 6 / transform().m11() + 1;
    for (size_t i = 0; i < doc_.bonds.size(); ++i) {
        QPointF a = doc_.atoms[doc_.bonds[i].a].pos, b = doc_.atoms[doc_.bonds[i].b].pos;
        QPointF ab = b - a;
        double t = std::clamp(QPointF::dotProduct(p - a, ab) / QPointF::dotProduct(ab, ab), 0.0, 1.0);
        if (len(a + ab * t - p) < tol) return int(i);
    }
    return -1;
}

void Canvas::collectErase(QPointF from, QPointF to) {
    QPainterPath trace;
    trace.moveTo(from);
    trace.lineTo(to);
    auto sweep = [&](double radius) {
        if (from == to) {
            QPainterPath area;
            area.addEllipse(from, radius, radius);
            return area;
        }
        QPainterPathStroker brush;
        brush.setCapStyle(Qt::RoundCap);
        brush.setWidth(2 * radius);
        return brush.createStroke(trace);
    };
    const double zoom = transform().m11();
    const auto atoms = sweep(8 / zoom + 2), bonds = sweep(6 / zoom + 1);
    for (int i = 0; i < int(doc_.atoms.size()); ++i)
        if (atoms.contains(doc_.atoms[i].pos)) eraseAtoms_.insert(i);
    for (int i = 0; i < int(doc_.bonds.size()); ++i) {
        QPainterPath line;
        line.moveTo(doc_.atoms[doc_.bonds[i].a].pos);
        line.lineTo(doc_.atoms[doc_.bonds[i].b].pos);
        if (bonds.intersects(line)) eraseBonds_.insert(i);
    }
    QPainterPathStroker arrowStroke;
    arrowStroke.setWidth(2 * (5 / zoom + 1));
    for (int i = 0; i < int(doc_.arrows.size()); ++i) {
        const auto hit = arrowStroke.createStroke(arrowPath(doc_.arrows[i]));
        if (hit.intersects(trace) || hit.contains(from) || hit.contains(to)) eraseArrows_.insert(i);
    }
    for (int i = 0; i < int(doc_.texts.size()); ++i)
        if (trace.intersects(textPath(doc_.texts[i], documentStyle(doc_)).boundingRect().adjusted(-2, -2, 2, 2))) eraseTexts_.insert(i);
    // As with a click erase, remove neighbours left without any bonds, but keep untouched isolated atoms.
    std::vector<int> before(doc_.atoms.size()), after(doc_.atoms.size());
    for (int i = 0; i < int(doc_.bonds.size()); ++i) {
        const Bond& b = doc_.bonds[i];
        ++before[b.a], ++before[b.b];
        if (!eraseBonds_.contains(i) && !eraseAtoms_.contains(b.a) && !eraseAtoms_.contains(b.b)) ++after[b.a], ++after[b.b];
    }
    for (int i = 0; i < int(doc_.atoms.size()); ++i)
        if (before[i] && !after[i]) eraseAtoms_.insert(i);
}

// Points of the bond or chain the user is dragging out.
std::vector<QPointF> Canvas::dragPath() const {
    QPointF start = pressAtom_ >= 0 ? doc_.atoms[pressAtom_].pos : pressPos_;
    int target = atomNear(doc_, curPos_, kMergeRadius, pressAtom_);
    if (drag_ == Drag::Bond) {
        if (target >= 0) return {start, doc_.atoms[target].pos};
        const QPointF dir = shift_ ? unit(curPos_ - start) : snapped(start, curPos_, documentStyle(doc_).snapAngle);  // Shift: any angle
        return {start, start + dir * kBondLength};
    }
    // Chain angles follow the drawing style; ring and sp geometry stay chemical.
    QPointF dir = snapped(start, curPos_, documentStyle(doc_).snapAngle), side = perp(dir);
    const double angle = qDegreesToRadians((180 - documentStyle(doc_).chainAngle) / 2);
    double step = kBondLength * std::cos(angle), rise = kBondLength * std::sin(angle);
    int n = std::max(1, int(std::round(QPointF::dotProduct(curPos_ - start, dir) / step)));
    double sign = cross(dir, curPos_ - start) >= 0 ? 1 : -1;
    std::vector<QPointF> pts{start};
    for (int k = 1; k <= n; ++k) pts.push_back(start + dir * (step * k) + side * (k % 2 ? rise * sign : 0));
    return pts;
}

void Canvas::mousePressEvent(QMouseEvent* e) {
    commitTextEditor();  // typing here finishes the text it was over
    if (e->button() == Qt::MiddleButton) {
        drag_ = Drag::Pan;
        panLast_ = e->pos();
        return;
    }
    if (e->button() != Qt::LeftButton) return;
    pressed_ = true;
    keyHotspot_ = false, arrowMark_ = {};
    pressPos_ = curPos_ = pressRaw_ = mapToScene(e->pos());
    pressAtom_ = atomAt(pressPos_);
    int bond = pressAtom_ < 0 ? bondAt(pressPos_) : -1;
    beforeDrag_ = doc_;

    switch (tool_) {
    case Tool::Erase:
        drag_ = Drag::Erase;
        eraseAtoms_.clear(), eraseBonds_.clear(), eraseArrows_.clear(), eraseTexts_.clear();
        eraseMoved_ = false;
        if (pressAtom_ >= 0) eraseAtoms_.insert(pressAtom_);
        else if (bond >= 0) eraseBonds_.insert(bond);
        else if (int a = arrowAt(pressPos_); a >= 0) eraseArrows_.insert(a);
        else if (int t = textAt(pressPos_); t >= 0) eraseTexts_.insert(t);
        break;
    case Tool::Select: case Tool::Rotate3D: {
        const bool threeD = tool_ == Tool::Rotate3D;
        if (const int k = threeD ? -1 : reshapeHandleAt(pressPos_); k >= 0) {
            drag_ = Drag::Reshape, reshaping_ = reshapedArrow(), reshape_ = k;
            break;
        }
        if (const auto knob = threeD ? std::nullopt : rotateHandle(); knob && len(*knob - pressPos_) < 5 / transform().m11()) {
            drag_ = Drag::Rotate;
            break;
        }
        if (int h = threeD ? -1 : handleAt(pressPos_); h >= 0) {  // a scale handle wins over what's under it
            drag_ = Drag::Scale, scaleHandle_ = h, scaleBox_ = selectionBox();
            break;
        }
        const int arrow = pressAtom_ < 0 && bond < 0 ? arrowAt(pressPos_) : -1;
        const int text = pressAtom_ < 0 && bond < 0 && arrow < 0 ? textAt(pressPos_) : -1;
        const bool shift = e->modifiers() & Qt::ShiftModifier;
        if (pressAtom_ >= 0 || bond >= 0 || arrow >= 0 || text >= 0) {
            QSet<int> atoms = pressAtom_ >= 0 ? QSet<int>{pressAtom_}
                              : bond >= 0     ? QSet<int>{doc_.bonds[bond].a, doc_.bonds[bond].b}
                                              : QSet<int>{};
            QSet<int> arrows = arrow >= 0 ? QSet<int>{arrow} : QSet<int>{};
            QSet<int> texts = text >= 0 ? QSet<int>{text} : QSet<int>{};
            if (threeD && atoms.isEmpty()) { drag_ = Drag::None; break; }
            bool already = selectedAtoms_.contains(atoms) && selectedArrows_.contains(arrows) &&
                           selectedTexts_.contains(texts);
            const bool one = e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier) &&
                             !(e->modifiers() & Qt::AltModifier);  // into a group: just this (#410); Ctrl+Alt snaps a rotation
            if (shift) selectedAtoms_ |= atoms, selectedArrows_ |= arrows, selectedTexts_ |= texts;
            else if (!already || one) selectedAtoms_ = atoms, selectedArrows_ = arrows, selectedTexts_ = texts;
            if (!one) selectGroups();
            drag_ = threeD ? Drag::Rotate3D
                           : !(e->modifiers() & Qt::AltModifier) ? Drag::Move : shift ? Drag::Rotate3D : Drag::Rotate;
            if (drag_ == Drag::Rotate3D && !(pose_ = chem::pose3D(doc_, atomsOfSelection())))
                drag_ = threeD ? Drag::None : Drag::Rotate;
        } else if (threeD && !selectedAtoms_.isEmpty() && selectionBox().contains(pressPos_)) {
            drag_ = (pose_ = chem::pose3D(doc_, atomsOfSelection())) ? Drag::Rotate3D : Drag::None;
        } else if (!shift && inSelectedBox(pressPos_)) {
            drag_ = e->modifiers() & Qt::AltModifier ? Drag::Rotate : Drag::Move;  // anywhere in a selected thing's box
        } else {
            if (!shift) selectedAtoms_.clear(), selectedArrows_.clear(), selectedTexts_.clear();
            drag_ = Drag::Rubber;
            lasso_ = e->modifiers() & Qt::AltModifier ? QPolygonF{pressPos_} : QPolygonF();  // Alt: a freehand loop
        }
        break;
    }
    case Tool::Bond: case Tool::Wedge: case Tool::Hash:
        drag_ = Drag::Bond;
        break;
    case Tool::Chain:
        drag_ = Drag::Chain;
        break;
    case Tool::Arrow:
        drag_ = Drag::Arrow;
        if (isOrbital(arrowKind_) && pressAtom_ >= 0) pressPos_ = curPos_ = doc_.atoms[pressAtom_].pos;  // centred on the atom
        break;
    case Tool::Ring:  // a click adds the chosen ring; a drag sizes one
        drag_ = Drag::Ring;
        break;
    default:
        drag_ = Drag::None;  // click tools act on release
    }
    viewport()->update();
    emit selectionChanged();
}

void Canvas::mouseMoveEvent(QMouseEvent* e) {
    if (drag_ == Drag::Pan) {
        QPoint d = e->pos() - panLast_;
        panLast_ = e->pos();
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - d.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - d.y());
        return;
    }
    const QPointF previous = curPos_;
    curPos_ = mapToScene(e->pos());
    if (drag_ == Drag::Erase) {
        const bool moved = eraseMoved_;
        eraseMoved_ |= len(curPos_ - pressRaw_) >= 3 / transform().m11();
        if (eraseMoved_) collectErase(moved ? previous : pressRaw_, curPos_);
    }
    shift_ = e->modifiers() & Qt::ShiftModifier;
    expand_ = e->modifiers() & Qt::ControlModifier;
    if (drag_ == Drag::Move && shift_) {  // Shift: along whichever axis the drag mostly follows
        QPointF d = curPos_ - pressPos_;
        curPos_ = pressPos_ + (std::abs(d.x()) >= std::abs(d.y()) ? QPointF(d.x(), 0) : QPointF(0, d.y()));
    }
    if (drag_ == Drag::Move || drag_ == Drag::Rotate) {
        Document next = beforeDrag_;
        std::vector<QPointF*> pts;
        for (int i : selectedAtoms_) pts.push_back(&next.atoms[i].pos);
        for (int i : selectedArrows_) pts.push_back(&next.arrows[i].from), pts.push_back(&next.arrows[i].to);
        for (int i : selectedTexts_) pts.push_back(&next.texts[i].pos);
        QPointF c;
        for (QPointF* p : pts) c += *p;
        c /= std::max<double>(1, pts.size());
        double ang = std::atan2(curPos_.y() - c.y(), curPos_.x() - c.x()) -
                     std::atan2(pressPos_.y() - c.y(), pressPos_.x() - c.x());
        if (drag_ == Drag::Rotate && e->modifiers() & Qt::ControlModifier) {
            // Ctrl: the structure lands square to the page or at a multiple of 45° from it, whatever
            // angle it started at (one drawn 1° off turns to 45°, not 46°).
            const double from = orientation(beforeDrag_, selectedAtoms_, selectedArrows_);
            ang = qDegreesToRadians(45 * std::round((from + qRadiansToDegrees(ang)) / 45) - from);
        } else if (drag_ == Drag::Rotate && shift_) {  // Shift: 15° steps from where it started
            ang = qDegreesToRadians(15 * std::round(qRadiansToDegrees(ang) / 15));
        }
        for (QPointF* p : pts) {
            if (drag_ == Drag::Move) {
                *p += curPos_ - pressPos_;
            } else {
                QPointF r = *p - c;
                *p = c + QPointF(r.x() * std::cos(ang) - r.y() * std::sin(ang),
                                 r.x() * std::sin(ang) + r.y() * std::cos(ang));
            }
        }
        followAnchors(beforeDrag_, next);
        followNumbers(beforeDrag_, next);
        doc_ = next;
        refresh();
        return;
    }
    if (drag_ == Drag::Rotate3D) {  // four bond lengths of drag turn it half over
        const double perUnit = 180.0 / (4 * kBondLength);
        doc_ = chem::project3D(beforeDrag_, *pose_, (curPos_.y() - pressPos_.y()) * perUnit, (curPos_.x() - pressPos_.x()) * perUnit);
        followAnchors(beforeDrag_, doc_);
        refresh();
        return;
    }
    if (drag_ == Drag::Scale) {
        const auto h = handlePoints(scaleBox_);
        const QPointF anchor = h[(scaleHandle_ + 4) % 8], from = h[scaleHandle_] - anchor, to = curPos_ - anchor;
        auto factor = [](double want, double had) { return std::abs(had) < 1e-9 ? 1.0 : std::max(0.05, want / had); };
        double sx = 1, sy = 1;
        if (scaleHandle_ % 2 == 0) {  // corner: uniform, along the diagonal
            sx = sy = std::max(0.05, QPointF::dotProduct(to, from) / QPointF::dotProduct(from, from));
        } else if (scaleHandle_ == 1 || scaleHandle_ == 5) {
            sy = factor(to.y(), from.y());
        } else {
            sx = factor(to.x(), from.x());
        }
        Document next = beforeDrag_;
        applyTransform(next, selectedAtoms_, selectedArrows_, selectedTexts_,
                       QTransform::fromTranslate(-anchor.x(), -anchor.y()) * QTransform::fromScale(sx, sy) *
                           QTransform::fromTranslate(anchor.x(), anchor.y()));
        followAnchors(beforeDrag_, next);
        followNumbers(beforeDrag_, next);
        doc_ = next;
        refresh();
        return;
    }
    if (drag_ == Drag::Rubber && !lasso_.isEmpty()) lasso_ << curPos_;
    if (drag_ == Drag::Reshape) {
        Document next = beforeDrag_;
        Arrow& a = next.arrows[reshaping_];
        const Arrow& was = beforeDrag_.arrows[reshaping_];
        if (reshape_ == 2) {  // the top of the curve follows the cursor, either side of the chord
            a.bend = QPointF::dotProduct(curPos_ - (a.from + a.to) / 2, -perp(unit(a.to - a.from)));
            if (std::abs(a.bend) < 1) a.bend = a.bend < 0 ? -1 : 1;  // stays a curve
        } else {
            QPointF& end = reshape_ == 0 ? a.from : a.to;
            const QPointF other = reshape_ == 0 ? a.to : a.from;
            if (a.bend) {  // onto whatever it's dropped on; the curve keeps its shape
                auto& at = reshape_ == 0 ? a.fromAt : a.toAt;
                at = anchorAt(next, curPos_);
                end = snapToAnchor(next, at, curPos_, other);
                if (const double chord = len(was.to - was.from); chord > 1e-9) a.bend *= len(a.to - a.from) / chord;
            } else {
                end = curPos_;
            }
        }
        doc_ = next;
        refresh();
        return;
    }
    if (drag_ == Drag::Bond || drag_ == Drag::Chain) preview_ = dragPath();
    if (drag_ == Drag::None) {
        // The hotspot sticks until the cursor reaches another atom or bond, so
        // hotkeys and arrow keys keep working after the mouse drifts off.
        if (int a = atomAt(curPos_); a >= 0) hoverAtom_ = a, hoverBond_ = -1, keyHotspot_ = false;  // the pointer has it now
        else if (int b = bondAt(curPos_); b >= 0) hoverBond_ = b, hoverAtom_ = -1, keyHotspot_ = false;
    }
    viewport()->update();
}

void Canvas::mouseReleaseEvent(QMouseEvent* e) {
    if (drag_ == Drag::Pan) {
        drag_ = Drag::None;
        return;
    }
    if (e->button() != Qt::LeftButton) return;
    if (!std::exchange(pressed_, false)) return;  // a cancelled gesture does nothing on release
    if (tool_ == Tool::Erase && drag_ != Drag::Erase) return;
    const QPointF previous = curPos_;
    curPos_ = mapToScene(e->pos());
    shift_ = e->modifiers() & Qt::ShiftModifier;
    expand_ = e->modifiers() & Qt::ControlModifier;
    const bool click = len(curPos_ - pressRaw_) < 3 / transform().m11();
    const int bond = pressAtom_ < 0 ? bondAt(pressPos_) : -1;
    const Drag drag = std::exchange(drag_, Drag::None);
    preview_.clear();
    Document next = beforeDrag_;
    QString what;
    if (drag == Drag::Erase) {
        eraseMoved_ |= !click;
        if (eraseMoved_) {
            collectErase(previous, curPos_);
            for (int i = int(next.bonds.size()) - 1; i >= 0; --i)
                if (eraseBonds_.contains(i)) next.bonds.erase(next.bonds.begin() + i);
            for (int i = int(next.arrows.size()) - 1; i >= 0; --i)
                if (eraseArrows_.contains(i)) next.arrows.erase(next.arrows.begin() + i);
            for (int i = int(next.texts.size()) - 1; i >= 0; --i)
                if (eraseTexts_.contains(i)) next.texts.erase(next.texts.begin() + i);
            next.removeAtoms({eraseAtoms_.begin(), eraseAtoms_.end()});
            if (!(next == beforeDrag_)) commit(next, tr("Erase"));
            viewport()->update();
            emit selectionChanged();
            return;
        }
    }

    const BondStereo stereo = tool_ == Tool::Wedge ? BondStereo::Wedge
                              : tool_ == Tool::Hash ? BondStereo::Hash
                                                    : bondStyle_;
    const bool wedge = stereo == BondStereo::Wedge || stereo == BondStereo::Hash;
    const int order = wedge ? 1 : bondOrder_;

    // A click that wobbled under the drag threshold moved things live; put them back.
    if (click && (drag == Drag::Move || drag == Drag::Rotate || drag == Drag::Rotate3D || drag == Drag::Scale))
        doc_ = beforeDrag_, refresh();
    if (drag == Drag::Rotate3D) {
        pose_.reset();
        if (!click) {
            Document turned = doc_;
            doc_ = beforeDrag_;
            commit(turned, tr("Rotate in 3D"));
        }
        return;
    }
    if (drag == Drag::Reshape) {
        if (click) doc_ = beforeDrag_, refresh();
        else {
            Document reshaped = doc_;
            doc_ = beforeDrag_;
            commit(reshaped, tr("Reshape arrow"));
        }
        return;
    }
    if (drag == Drag::Scale) {
        if (!click) {
            Document scaled = doc_;
            doc_ = beforeDrag_;
            commit(scaled, scaleHandle_ % 2 == 0 ? tr("Scale") : tr("Stretch"));
        }
        return;
    }
    if (drag == Drag::Move || drag == Drag::Rotate) {
        if (!click) {
            Document moved = doc_;
            doc_ = beforeDrag_;
            // A moved atom dropped onto another one fuses with it, as in ChemDraw.
            std::vector<std::pair<int, int>> fuse;
            for (int i : selectedAtoms_)
                if (int j = atomNear(moved, moved.atoms[i].pos, kMergeRadius, i); j >= 0 && !selectedAtoms_.contains(j) &&
                    !isEtaPoint(moved.atoms[i]) && !isEtaPoint(moved.atoms[j]))
                    fuse.push_back({j, i});
            if (!fuse.empty()) selectedAtoms_.clear(), hoverAtom_ = hoverBond_ = -1;
            mergeAtoms(moved, fuse);
            commit(moved, !fuse.empty() ? tr("Merge") : drag == Drag::Move ? tr("Move") : tr("Rotate"));
        }
        return;
    } else if (drag == Drag::Rubber) {
        QPainterPath r;
        r.setFillRule(Qt::WindingFill);  // a loop that crosses itself takes in both lobes
        if (lasso_.isEmpty()) r.addRect(QRectF(pressPos_, curPos_).normalized());
        else r.addPolygon(lasso_), r.closeSubpath();
        for (int i = 0; i < int(doc_.atoms.size()); ++i)
            if (r.contains(doc_.atoms[i].pos)) selectedAtoms_.insert(i);
        for (int i = 0; i < int(doc_.arrows.size()); ++i)
            if (r.contains(doc_.arrows[i].from) && r.contains(doc_.arrows[i].to)) selectedArrows_.insert(i);
        for (int i = 0; i < int(doc_.texts.size()); ++i)
            if (r.intersects(textPath(doc_.texts[i], documentStyle(doc_)).boundingRect())) selectedTexts_.insert(i);
        selectGroups();
    } else if (drag == Drag::Arrow) {
        const int hit = arrowAt(pressPos_);
        if (click && hit >= 0 && isOrbital(next.arrows[hit].kind) == isOrbital(arrowKind_)) {
            // click an arrow: restyle, or flip a curve; click an orbital: its kind and look, same place
            Arrow& a = next.arrows[hit];
            if (isOrbital(a.kind)) a.kind = arrowKind_, a.look = arrowLook_;
            else if (arrowCurved_ && a.bend && a.kind == arrowKind_) a.bend = -a.bend;
            else a.kind = arrowKind_, a.bend = arrowCurved_ ? 0.3 * len(a.to - a.from) : 0, a.dashed = arrowDashed_,
                   a.crossed = arrowCrossed_;
            if (a.bend && a.fromAt[0] < 0) a.fromAt = anchorAt(next, a.from);  // a flip keeps what it rests on
            if (a.bend && a.toAt[0] < 0) a.toAt = anchorAt(next, a.to);
        } else {
            // default size: an arrow's length, a box 3 × 2 bonds, or an upright orbital
            if (click && isOrbital(arrowKind_))
                curPos_ = pressPos_ + QPointF(0, -(arrowKind_ == ArrowKind::SOrbital ? 0.35 : 1.0) * kBondLength);
            else if (click)
                curPos_ = pressPos_ + QPointF(3 * kBondLength, isShape(arrowKind_) && arrowKind_ != ArrowKind::Line ? 2 * kBondLength : 0);
            next.arrows.push_back(draggedArrow());
        }
        what = tr("Arrow");
    } else if ((drag == Drag::Bond || drag == Drag::Chain) && click) {
        if (bond >= 0) {  // click on a bond: change it in place
            Bond& b = next.bonds[bond];
            if (wedge) {
                if (b.stereo == stereo) std::swap(b.a, b.b);  // flip direction
                b.stereo = stereo, b.order = 1;
            } else if (stereo != BondStereo::None) {  // interaction / partial: restyle
                b.stereo = stereo, b.order = order, b.position = BondPosition::Auto;
            } else {
                b.stereo = BondStereo::None;
                b.order = (b.order != order && order > 1) ? order : b.order == 4 ? 1 : b.order % 3 + 1;
                straightenSp(next, bond);
            }
            what = tr("Change bond");
        } else {
            int from = pressAtom_ >= 0 ? pressAtom_ : next.addAtom(pressPos_);
            QPointF to = next.atoms[from].pos + freeDirection(next, from, order) * kBondLength;
            link(next, from, atomAtOrNew(next, to), order, stereo);
            what = tr("Add bond");
        }
    } else if (drag == Drag::Bond || drag == Drag::Chain) {
        drag_ = drag;  // dragPath reads it
        auto pts = dragPath();
        drag_ = Drag::None;
        int prev = pressAtom_ >= 0 ? pressAtom_ : next.addAtom(pts[0]);
        for (size_t k = 1; k < pts.size(); ++k) {
            int cur = atomAtOrNew(next, pts[k]);
            link(next, prev, cur, drag == Drag::Bond ? order : 1, drag == Drag::Bond ? stereo : BondStereo::None);
            prev = cur;
        }
        what = drag == Drag::Bond ? tr("Add bond") : tr("Add chain");
    } else if (drag == Drag::Ring && !click) {
        addDraggedRing(next);
        what = tr("Add ring");
    } else if (click) {
        switch (tool_) {
        case Tool::Atom:
            if (pressAtom_ >= 0) next.atoms[pressAtom_].z = element_, next.atoms[pressAtom_].label.clear(), next.atoms[pressAtom_].hydrogens = -1;  // "Ph" -> N
            else if (bond < 0) next.addAtom(pressPos_, element_);
            what = tr("Set atom");
            break;
        case Tool::ChargePlus: case Tool::ChargeMinus:
            if (pressAtom_ >= 0) next.atoms[pressAtom_].charge += tool_ == Tool::ChargePlus ? 1 : -1;
            what = tr("Charge");
            break;
        case Tool::Erase:
            if (pressAtom_ >= 0) next.removeAtom(pressAtom_);
            else if (bond >= 0) next.removeBond(bond);
            else if (int a = arrowAt(pressPos_); a >= 0) next.arrows.erase(next.arrows.begin() + a);
            else if (int t = textAt(pressPos_); t >= 0) next.texts.erase(next.texts.begin() + t);
            what = tr("Erase");
            break;
        case Tool::Text:
            if (pressAtom_ >= 0) return editLabel(pressAtom_);
            return editText(textAt(pressPos_), pressPos_);
        case Tool::Colour: {
            // Paint what was clicked; clicking it again in the same colour clears it.
            auto paint = [&](QColor& c) { c = c == colour_ ? QColor() : colour_; };
            if (pressAtom_ >= 0) paint(next.atoms[pressAtom_].color);
            else if (bond >= 0) paint(next.bonds[bond].color);
            else if (int a = arrowAt(pressPos_); a >= 0) paint(next.arrows[a].color);
            else if (int t = textAt(pressPos_); t >= 0) paint(next.texts[t].color);
            what = tr("Colour");
            break;
        }
        case Tool::Fill: {
            // Smallest ring around the click; clicking a ring in the same colour clears it.
            std::vector<int> best;
            double bestArea = std::numeric_limits<double>::infinity();
            for (const auto& ring : chem::rings(next)) {
                QPolygonF poly;
                for (int i : ring) poly << next.atoms[i].pos;
                QRectF r = poly.boundingRect();
                if (poly.containsPoint(pressPos_, Qt::OddEvenFill) && r.width() * r.height() < bestArea)
                    bestArea = r.width() * r.height(), best = ring;
            }
            if (best.empty()) break;
            auto same = [&](const ::Fill& f) {
                return QSet<int>(f.atoms.begin(), f.atoms.end()) == QSet<int>(best.begin(), best.end());
            };
            auto it = std::find_if(next.fills.begin(), next.fills.end(), same);
            if (it == next.fills.end() && fillColor_.isValid()) next.fills.push_back({best, fillColor_});
            else if (it != next.fills.end()) {
                if (!fillColor_.isValid() || it->color == fillColor_) next.fills.erase(it);
                else it->color = fillColor_;
            }
            what = tr("Ring fill");
            break;
        }
        case Tool::Ring:
            if (bond >= 0) ringOnBond(next, bond, ringSize_, ringAromatic_);
            else if (pressAtom_ >= 0) ringOnAtom(next, pressAtom_, ringSize_, ringAromatic_);
            else ringAt(next, pressPos_, ringSize_, ringAromatic_);
            what = tr("Add ring");
            break;
        default:
            break;
        }
    }
    styleNewObjects(next);
    if (!what.isEmpty() && !(next == beforeDrag_)) commit(next, what);
    viewport()->update();
    emit selectionChanged();
}

void Canvas::mouseDoubleClickEvent(QMouseEvent* e) {
    if (tool_ != Tool::Select && tool_ != Tool::Rotate3D) return QGraphicsView::mouseDoubleClickEvent(e);
    int start = atomAt(mapToScene(e->pos()));
    if (int t = textAt(mapToScene(e->pos())); start < 0 && t >= 0) return editText(t);
    if (start < 0) return;
    // Select the whole connected fragment.
    QSet<int> seen{start};
    std::vector<int> stack{start};
    while (!stack.empty()) {
        int i = stack.back();
        stack.pop_back();
        for (int nb : doc_.neighbors(i))
            if (!seen.contains(nb)) seen.insert(nb), stack.push_back(nb);
    }
    setSelection(seen);
    selectGroups();
}

namespace {

std::vector<Piece> pieces(const Document& doc, QSet<int> atoms, QSet<int> arrows, QSet<int> texts) {
    if (atoms.isEmpty() && arrows.isEmpty() && texts.isEmpty())
        for (int i = 0; i < int(doc.atoms.size()); ++i) atoms.insert(i);
    if (atoms.size() == int(doc.atoms.size()) && arrows.isEmpty() && texts.isEmpty()) {
        for (int i = 0; i < int(doc.arrows.size()); ++i) arrows.insert(i);
        for (int i = 0; i < int(doc.texts.size()); ++i) texts.insert(i);
    }
    std::vector<Piece> out;
    QSet<int> seen;
    const auto joined = doc.joined();
    for (int s : atoms) {
        if (seen.contains(s)) continue;
        Piece p;
        std::vector<int> stack{s};
        seen.insert(s);
        while (!stack.empty()) {
            int i = stack.back();
            stack.pop_back();
            p.atoms.insert(i);
            for (int nb : joined[i])
                if (atoms.contains(nb) && !seen.contains(nb)) seen.insert(nb), stack.push_back(nb);
        }
        out.push_back(p);
    }
    for (int a : arrows) {
        // An orbital drawn on an atom, or a curved arrow on one, belongs to that atom's piece, and moves with it.
        // One between two molecules goes with the second; its other end follows the first (followAnchors).
        Piece* home = nullptr;
        const Arrow& arrow = doc.arrows[a];
        for (Piece& p : out) {
            if (p.atoms.contains(arrow.fromAt[0]) || p.atoms.contains(arrow.toAt[0])) home = &p;
            if (isOrbital(arrow.kind))
                for (int i : p.atoms)
                    if (len(doc.atoms[i].pos - arrow.from) < kMergeRadius) home = &p;
        }
        if (home) home->arrows.insert(a);
        else out.push_back({{}, {a}, {}});
    }
    for (int t : texts) {
        Piece* home = nullptr;  // a compound number goes with its molecule (#504)
        for (Piece& p : out)
            if (p.atoms.contains(doc.texts[t].anchor)) home = &p;
        if (home) home->texts.insert(t);
        else out.push_back({{}, {}, {t}});
    }
    auto groups = [&](const Piece& p) {  // grouped objects are one piece, whatever joins them (#410)
        QSet<int> g;
        for (int i : p.atoms) g.insert(doc.atoms[i].group);
        for (int i : p.arrows) g.insert(doc.arrows[i].group);
        for (int i : p.texts) g.insert(doc.texts[i].group);
        g.remove(-1);
        return g;
    };
    for (size_t i = 0; i < out.size(); ++i)  // quadratic in pieces; fine for a page's worth
        for (size_t j = i + 1; j < out.size();)
            if (groups(out[i]).intersects(groups(out[j]))) {
                out[i].atoms |= out[j].atoms, out[i].arrows |= out[j].arrows, out[i].texts |= out[j].texts;
                out.erase(out.begin() + j), j = i + 1;
            } else {
                ++j;
            }
    return out;
}

QRectF bounds(const Document& doc, const Piece& p) {
    Document part;
    for (int i : p.atoms) part.atoms.push_back(doc.atoms[i]);
    for (int i : p.arrows) part.arrows.push_back(doc.arrows[i]);
    for (int i : p.texts) part.texts.push_back(doc.texts[i]);
    part.style = doc.style;
    part.styleSettings = doc.styleSettings;
    part.labelRatio = doc.labelRatio;
    part.circledCharges = doc.circledCharges;
    return documentBounds(part);
}

void shiftPiece(Document& doc, const Piece& p, QPointF by) {
    for (int i : p.atoms) doc.atoms[i].pos += by;
    for (int i : p.arrows) doc.arrows[i].from += by, doc.arrows[i].to += by;
    for (int i : p.texts) doc.texts[i].pos += by;
}

}  // namespace

void Canvas::flipSelection(bool horizontal) {
    Piece all;
    for (const Piece& p : pieces(doc_, selectedAtoms_, selectedArrows_, selectedTexts_))
        all.atoms |= p.atoms, all.arrows |= p.arrows, all.texts |= p.texts;
    if (all.atoms.isEmpty() && all.arrows.isEmpty() && all.texts.isEmpty()) return;
    const QPointF c = bounds(doc_, all).center();
    auto mirror = [&](QPointF q) {
        return horizontal ? QPointF(2 * c.x() - q.x(), q.y()) : QPointF(q.x(), 2 * c.y() - q.y());
    };
    Document next = doc_;
    edit::transformAtoms(next, {all.atoms.begin(), all.atoms.end()},
                         QTransform::fromTranslate(-c.x(), -c.y())
                         * QTransform::fromScale(horizontal ? -1 : 1, horizontal ? 1 : -1)
                         * QTransform::fromTranslate(c.x(), c.y()));
    for (int i : all.arrows) {
        Arrow& a = next.arrows[i];
        a.from = mirror(a.from), a.to = mirror(a.to), a.bend = -a.bend;
    }
    for (int i : all.texts) {  // text moves but reads the right way round
        const QRectF box = textPath(doc_.texts[i], documentStyle(doc_)).boundingRect();
        next.texts[i].pos += mirror(box.center()) - box.center();
    }
    commit(next, horizontal ? tr("Flip Horizontal") : tr("Flip Vertical"));
}

void Canvas::invertStereo() {
    QSet<int> atoms;
    for (const Piece& p : pieces(doc_, selectedAtoms_, selectedArrows_, selectedTexts_)) atoms |= p.atoms;
    Document next = doc_;
    for (auto& b : next.bonds)
        if (atoms.contains(b.a) && atoms.contains(b.b))
            b.stereo = b.stereo == BondStereo::Wedge  ? BondStereo::Hash
                       : b.stereo == BondStereo::Hash ? BondStereo::Wedge
                                                      : b.stereo;
    commit(next, tr("Invert Stereochemistry"));
}

void Canvas::alignSelection(Align edge) {
    const auto ps = pieces(doc_, selectedAtoms_, selectedArrows_, selectedTexts_);
    if (ps.size() < 2) return;
    QRectF all;
    for (const Piece& p : ps) all |= bounds(doc_, p);
    Document next = doc_;
    for (const Piece& p : ps) {
        const QRectF r = bounds(doc_, p);
        QPointF by;
        switch (edge) {
        case Align::Left: by.setX(all.left() - r.left()); break;
        case Align::HCentre: by.setX(all.center().x() - r.center().x()); break;
        case Align::Right: by.setX(all.right() - r.right()); break;
        case Align::Top: by.setY(all.top() - r.top()); break;
        case Align::VCentre: by.setY(all.center().y() - r.center().y()); break;
        case Align::Bottom: by.setY(all.bottom() - r.bottom()); break;
        }
        shiftPiece(next, p, by);
    }
    commit(next, tr("Align"));
}

void Canvas::centerOnPage() {
    const QRectF page = pageRect(doc_);
    QSet<int> atoms = selectedAtoms_, arrows = selectedArrows_, texts = selectedTexts_;
    if (atoms.isEmpty() && arrows.isEmpty() && texts.isEmpty())
        atoms = range(0, int(doc_.atoms.size())), arrows = range(0, int(doc_.arrows.size())),
        texts = range(0, int(doc_.texts.size()));
    const QRectF box = documentBounds(selectedSubset());
    if (page.isEmpty() || box.isEmpty()) return;
    Document next = doc_;
    applyTransform(next, atoms, arrows, texts, QTransform::fromTranslate(page.center().x() - box.center().x(), page.center().y() - box.center().y()));
    commit(next, tr("Center on Page"));
}

// Equal gaps between neighbouring objects; the outermost two stay put.
void Canvas::distributeSelection(bool horizontal) {
    auto ps = pieces(doc_, selectedAtoms_, selectedArrows_, selectedTexts_);
    if (ps.size() < 3) return;
    auto lo = [&](const Piece& p) { QRectF r = bounds(doc_, p); return horizontal ? r.left() : r.top(); };
    auto size = [&](const Piece& p) { QRectF r = bounds(doc_, p); return horizontal ? r.width() : r.height(); };
    std::sort(ps.begin(), ps.end(), [&](const Piece& a, const Piece& b) { return lo(a) < lo(b); });
    double used = 0;
    for (const Piece& p : ps) used += size(p);
    const double span = lo(ps.back()) + size(ps.back()) - lo(ps.front());
    const double gap = (span - used) / double(ps.size() - 1);
    Document next = doc_;
    double at = lo(ps.front());
    for (const Piece& p : ps) {
        const double d = at - lo(p);
        shiftPiece(next, p, horizontal ? QPointF(d, 0) : QPointF(0, d));
        at += size(p) + gap;
    }
    commit(next, tr("Distribute"));
}

// A reaction scheme on one baseline: molecules, "+" and straight arrows left to
// right, evenly spaced; whatever sits over or under an arrow (agents, conditions)
// is centred on it, and the arrow grows to fit.
void Canvas::arrangeScheme() {
    const auto ps = pieces(doc_, selectedAtoms_, selectedArrows_, selectedTexts_);
    auto arrowOf = [&](const Piece& p) -> const Arrow* {
        if (!p.atoms.isEmpty() || !p.texts.isEmpty() || p.arrows.size() != 1) return nullptr;
        const Arrow& a = doc_.arrows[*p.arrows.begin()];
        return isShape(a.kind) || a.bend ? nullptr : &a;
    };
    std::vector<int> owner(ps.size(), -1);  // the arrow piece an agent belongs to
    for (size_t i = 0; i < ps.size(); ++i) {
        if (arrowOf(ps[i])) continue;
        const QPointF c = bounds(doc_, ps[i]).center();
        double best = 3 * kBondLength;
        for (size_t j = 0; j < ps.size(); ++j)
            if (const Arrow* a = arrowOf(ps[j])) {
                const double y = (a->from.y() + a->to.y()) / 2, off = std::abs(c.y() - y);
                const bool over = c.x() > std::min(a->from.x(), a->to.x()) && c.x() < std::max(a->from.x(), a->to.x());
                if (over && off > 0.2 * kBondLength && off < best) best = off, owner[i] = int(j);
            }
    }
    std::vector<int> row;
    for (size_t i = 0; i < ps.size(); ++i)
        if (owner[i] < 0) row.push_back(int(i));
    if (row.size() < 2) return;
    std::sort(row.begin(), row.end(), [&](int a, int b) { return bounds(doc_, ps[a]).center().x() < bounds(doc_, ps[b]).center().x(); });
    double baseline = 0;
    int molecules = 0;
    for (int i : row)
        if (!ps[i].atoms.isEmpty()) baseline += bounds(doc_, ps[i]).center().y(), ++molecules;
    baseline = molecules ? baseline / molecules : bounds(doc_, ps[row[0]]).center().y();
    const double gap = kBondLength;
    Document next = doc_;
    double x = bounds(doc_, ps[row[0]]).left();
    for (int i : row) {
        if (const Arrow* a = arrowOf(ps[i])) {
            std::vector<int> above, below;
            for (size_t j = 0; j < ps.size(); ++j)
                if (owner[j] == i) (bounds(doc_, ps[j]).center().y() < (a->from.y() + a->to.y()) / 2 ? above : below).push_back(int(j));
            auto width = [&](const std::vector<int>& items) {
                double w = 0;
                for (int j : items) w += bounds(doc_, ps[j]).width() + (w ? gap / 2 : 0);
                return w;
            };
            const double len = std::max({3 * kBondLength, width(above) + gap, width(below) + gap});
            Arrow& out = next.arrows[*ps[i].arrows.begin()];
            const bool leftward = a->to.x() < a->from.x();
            out.from = {leftward ? x + len : x, baseline}, out.to = {leftward ? x : x + len, baseline};
            for (const auto* items : {&above, &below}) {  // side by side, centred on the arrow
                double at = x + (len - width(*items)) / 2;
                for (int j : *items) {
                    const QRectF r = bounds(doc_, ps[j]);
                    const double y = items == &above ? baseline - 0.3 * kBondLength - r.height() / 2
                                                     : baseline + 0.3 * kBondLength + r.height() / 2;
                    shiftPiece(next, ps[j], QPointF(at - r.left(), y - r.center().y()));
                    at += r.width() + gap / 2;
                }
            }
            x += len + gap;
        } else {
            const QRectF r = bounds(doc_, ps[i]);
            shiftPiece(next, ps[i], QPointF(x - r.left(), baseline - r.center().y()));
            x += r.width() + gap;
        }
    }
    commit(next, tr("Arrange scheme"));
}

void Canvas::bracketSelection(bool square, const QString& label, const QString& superscript) {
    if (selectedAtoms_.isEmpty()) return;
    std::vector<int> atoms(selectedAtoms_.begin(), selectedAtoms_.end());
    std::sort(atoms.begin(), atoms.end());
    Document next = doc_;
    next.brackets.push_back({atoms, square, label, superscript});
    commit(next, tr("Brackets"));
}

void Canvas::variableAttachment() {
    if (selectedAtoms_.size() < 2) return;
    std::vector<int> atoms(selectedAtoms_.begin(), selectedAtoms_.end());
    std::sort(atoms.begin(), atoms.end());
    QPointF mid, centre;
    for (int a : atoms) mid += doc_.atoms[a].pos / atoms.size();
    // The ring holding most of them (the smaller on a tie), or else their molecule.
    const auto rings = chem::rings(doc_);
    auto count = [&](const std::vector<int>& r) {
        return std::count_if(r.begin(), r.end(), [&](int i) { return selectedAtoms_.contains(i); });
    };
    auto around = edit::moleculeOf(doc_, atoms[0]);
    for (const auto& r : rings)
        if (count(r) >= 2 && (count(r) > count(around) || (count(r) == count(around) && r.size() < around.size()))) around = r;
    for (int a : around) centre += doc_.atoms[a].pos / around.size();
    // In across the middle of a selected bond of it, nearest their centre and not shared with another ring.
    auto in = [](const std::vector<int>& r, int i) { return std::find(r.begin(), r.end(), i) != r.end(); };
    QPointF cross = mid;
    double best = 1e9;
    for (const Bond& b : doc_.bonds) {
        if (!selectedAtoms_.contains(b.a) || !selectedAtoms_.contains(b.b) || !in(around, b.a) || !in(around, b.b)) continue;
        const bool fused = std::count_if(rings.begin(), rings.end(), [&](const auto& r) { return in(r, b.a) && in(r, b.b); }) > 1;
        const QPointF m = (doc_.atoms[b.a].pos + doc_.atoms[b.b].pos) / 2;
        if (const double score = QLineF(m, mid).length() + (fused ? 1e6 : 0); score < best) cross = m, best = score;
    }
    mid = cross;
    const double length = QLineF(centre, mid).length();
    const QPointF out = length > 1e-6 ? (mid - centre) / length : QPointF(0, -1);
    // The point sits inside, so the bond crosses the ring's edge, as a variable attachment is drawn.
    Document next = doc_;
    const int p = next.addAtom(mid - out * (0.4 * kBondLength), 0);
    next.atoms[p].attachments = atoms;
    next.bonds.push_back({p, next.addAtom(mid + out * (0.6 * kBondLength))});
    commit(next, tr("Variable attachment"));
}

void Canvas::removeBrackets() {
    Document next = doc_;
    std::erase_if(next.brackets, [&](const Bracket& b) {  // those around any selected atom (all, with none selected)
        return selectedAtoms_.isEmpty() ||
               std::any_of(b.atoms.begin(), b.atoms.end(), [&](int i) { return selectedAtoms_.contains(i); });
    });
    if (!(next == doc_)) commit(next, tr("Remove brackets"));
}

std::vector<int> Canvas::atomsOfSelection() const {
    std::vector<int> out;
    for (int i = 0; i < int(doc_.atoms.size()); ++i)
        if (selectedAtoms_.isEmpty() || selectedAtoms_.contains(i)) out.push_back(i);
    return out;
}

std::vector<int> Canvas::moleculesOfSelection() const {
    std::vector<int> out;
    std::vector<bool> seen(doc_.atoms.size());
    std::vector<int> stack;
    for (int i = 0; i < int(doc_.atoms.size()); ++i)
        if (selectedAtoms_.isEmpty() || selectedAtoms_.contains(i)) stack.push_back(i), seen[i] = true;
    while (!stack.empty()) {
        const int i = stack.back();
        stack.pop_back();
        out.push_back(i);
        for (int nb : doc_.neighbors(i))
            if (!seen[nb]) seen[nb] = true, stack.push_back(nb);
    }
    std::sort(out.begin(), out.end());
    return out;
}

void Canvas::rotate3D(double aboutX, double aboutY) {
    if (auto pose = chem::pose3D(doc_, atomsOfSelection()))
        commit(chem::project3D(doc_, *pose, aboutX, aboutY), tr("Rotate in 3D"));
}

void Canvas::rotateSelection(double degrees) {
    if (selectedAtoms_.isEmpty() && selectedArrows_.isEmpty() && selectedTexts_.isEmpty()) return;
    transformSelection(QTransform().rotate(degrees), tr("Rotate"));
}

void Canvas::transformSelection(const QTransform& t, const QString& what) {
    QSet<int> atoms = selectedAtoms_, arrows = selectedArrows_, texts = selectedTexts_;
    if (atoms.isEmpty() && arrows.isEmpty() && texts.isEmpty()) {
        atoms = range(0, int(doc_.atoms.size())), arrows = range(0, int(doc_.arrows.size()));
        texts = range(0, int(doc_.texts.size()));
    }
    std::vector<QPointF> pts;
    for (int i : atoms) pts.push_back(doc_.atoms[i].pos);
    for (int i : arrows) pts.push_back(doc_.arrows[i].from), pts.push_back(doc_.arrows[i].to);
    for (int i : texts) pts.push_back(doc_.texts[i].pos);
    if (pts.empty()) return;
    QPointF c;
    for (QPointF p : pts) c += p / double(pts.size());
    Document next = doc_;
    applyTransform(next, atoms, arrows, texts, QTransform::fromTranslate(-c.x(), -c.y()) * t * QTransform::fromTranslate(c.x(), c.y()));
    commit(next, what);
}

QRectF Canvas::selectionBox() const { return boxAround(doc_, selectedAtoms_, selectedArrows_, selectedTexts_); }

bool Canvas::inSelectedBox(QPointF p) const {
    if (selectedAtoms_.isEmpty() && selectedArrows_.isEmpty() && selectedTexts_.isEmpty()) return false;
    for (const Piece& piece : pieces(doc_, selectedAtoms_, selectedArrows_, selectedTexts_))
        if (boxAround(doc_, piece.atoms, piece.arrows, piece.texts).contains(p)) return true;
    return false;
}

std::optional<QPointF> Canvas::rotateHandle() const {
    const QRectF box = selectionBox();
    if (box.isNull() || reshapedArrow() >= 0) return std::nullopt;
    return QPointF(box.center().x(), box.top() - 16 / transform().m11());
}

int Canvas::handleAt(QPointF p) const {
    const QRectF r = selectionBox();
    if (r.isNull() || reshapedArrow() >= 0) return -1;
    const auto h = handlePoints(r);
    for (int k = 0; k < 8; ++k)
        if (len(h[k] - p) < 5 / transform().m11()) return k;
    return -1;
}

int Canvas::reshapedArrow() const {
    if (tool_ != Tool::Select || selectedArrows_.size() != 1 || !selectedAtoms_.isEmpty() || !selectedTexts_.isEmpty()) return -1;
    const int i = *selectedArrows_.begin();
    return i < int(doc_.arrows.size()) && (!isShape(doc_.arrows[i].kind) || doc_.arrows[i].kind == ArrowKind::Line) ? i : -1;
}

int Canvas::reshapeHandleAt(QPointF p) const {
    const int i = reshapedArrow();
    if (i < 0) return -1;
    const auto h = reshapeHandles(doc_.arrows[i]);
    for (int k : {2, 1, 0})  // the curve's handle first: on a short arrow it can sit near an end
        if ((k < 2 || doc_.arrows[i].bend) && len(h[k] - p) < 8 / transform().m11()) return k;
    return -1;
}

// Arrow keys walk atom -> bond -> atom; with Shift, atom -> atom or bond -> bond.
void Canvas::moveHotspot(QPointF dir, bool jump) {
    const auto& d = doc_;
    auto mid = [&](int b) { return (d.atoms[d.bonds[b].a].pos + d.atoms[d.bonds[b].b].pos) / 2; };
    auto bondsOf = [&](int atom) {
        std::vector<int> out;
        for (int i = 0; i < int(d.bonds.size()); ++i)
            if (d.bonds[i].a == atom || d.bonds[i].b == atom) out.push_back(i);
        return out;
    };
    if (hoverAtom_ >= 0) {
        QPointF p = d.atoms[hoverAtom_].pos;
        if (jump) {
            auto nbs = d.neighbors(hoverAtom_);
            int k = bestToward(int(nbs.size()), dir, 0.3, [&](int i) { return d.atoms[nbs[i]].pos - p; });
            if (k >= 0) hoverAtom_ = nbs[k];
        } else {
            auto bs = bondsOf(hoverAtom_);
            int k = bestToward(int(bs.size()), dir, 0.3, [&](int i) { return mid(bs[i]) - p; });
            if (k >= 0) hoverBond_ = bs[k], hoverAtom_ = -1;
        }
    } else if (hoverBond_ >= 0) {
        const Bond& b = d.bonds[hoverBond_];
        QPointF m = mid(hoverBond_);
        if (jump) {
            std::vector<int> adj;
            for (int end : {b.a, b.b})
                for (int bi : bondsOf(end))
                    if (bi != hoverBond_) adj.push_back(bi);
            int k = bestToward(int(adj.size()), dir, 0.3, [&](int i) { return mid(adj[i]) - m; });
            if (k >= 0) hoverBond_ = adj[k];
        } else {
            int ends[] = {b.a, b.b};
            int k = bestToward(2, dir, 0.1, [&](int i) { return d.atoms[ends[i]].pos - m; });
            if (k >= 0) hoverAtom_ = ends[k], hoverBond_ = -1;
        }
    }
    viewport()->update();
}

void Canvas::editLabel(int at) {
    bool ok = false;
    QString label = QInputDialog::getText(this, tr("Atom label"),
                                          tr("Element, group (OMe, CF3, Ph, Boc…), SMILES or any text (R, X, MgEt):"), QLineEdit::Normal,
                                          atomText(doc_.atoms[at]),
                                          &ok)
                        .trimmed();
    Document next = doc_;
    if (ok && !label.isEmpty() && applyLabel(next, at, label, true)) commit(next, tr("Edit label"));
}

void Canvas::editAtomProperties(int at) {
    const Atom& a = doc_.atoms[at];
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Atom Properties"));
    auto* form = new QFormLayout(&dialog);
    auto* label = new QLineEdit(atomText(a));  // 13C, D: the isotope is part of the label
    auto spin = [&](int lo, int hi, int value) {
        auto* s = new QSpinBox;
        s->setRange(lo, hi), s->setValue(value);
        return s;
    };
    auto* charge = spin(-8, 8, a.charge);
    auto* map = spin(0, 999, a.map);
    auto* pairs = spin(0, 3, a.lonePairs);
    auto* radicals = spin(0, 2, a.radicals);
    auto* partial = new QComboBox;
    partial->addItems({tr("none"), "δ+", "δ−"});
    partial->setCurrentIndex(a.partial > 0 ? 1 : a.partial < 0 ? 2 : 0);
    auto* standsFor = new QLineEdit(a.standsFor);
    standsFor->setPlaceholderText(tr("e.g. N, O, S or H, Me, OMe"));
    standsFor->setToolTip(tr("What a variable label (X, R1) stands for, written under the molecule as X = N, O, S. "
                             "Elements only make it a query atom in MOL and SMARTS files."));
    form->addRow(tr("Element or label:"), label);
    form->addRow(tr("Stands for:"), standsFor);
    form->addRow(tr("Charge:"), charge);
    form->addRow(tr("Atom-map number (0 = none):"), map);
    form->addRow(tr("Lone pairs:"), pairs);
    form->addRow(tr("Radical electrons:"), radicals);
    form->addRow(tr("Partial charge:"), partial);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;
    Document next = doc_;
    const QString was = atomText(a);
    if (label->text().trimmed() != was && !applyLabel(next, at, label->text().trimmed(), true)) return;
    Atom& out = next.atoms[at];
    out.charge = charge->value(), out.map = map->value(), out.lonePairs = pairs->value(), out.radicals = radicals->value();
    out.partial = partial->currentIndex() == 1 ? 1 : partial->currentIndex() == 2 ? -1 : 0;
    out.standsFor = out.label.isEmpty() ? QString() : standsFor->text().trimmed();  // only a label can stand for something
    if (!(next == doc_)) commit(next, tr("Atom properties"));
}

void Canvas::expandAbbreviations() {
    Document next = doc_;
    for (int i = 0; i < int(doc_.atoms.size()); ++i) {
        bool wanted = selectedAtoms_.isEmpty() ? (hoverAtom_ < 0 || hoverAtom_ == i) : selectedAtoms_.contains(i);
        if (wanted && !doc_.atoms[i].label.isEmpty()) chem::expandLabel(next, i);
    }
    if (!(next == doc_)) commit(next, tr("Expand"));
}

// Copies the selection to the far side of the next arrow in `dir` (ChemDraw's
// Ctrl+arrow), or just past the selection when there is no arrow that way.
void Canvas::duplicateSelection(QPointF dir) {
    Document copy = selectedSubset();
    if (selectedAtoms_.isEmpty() && selectedArrows_.isEmpty() && selectedTexts_.isEmpty()) return;
    const QRectF box = documentBounds(copy);
    const QPointF c = box.center();
    const double half = std::abs(QPointF::dotProduct(QPointF(box.width(), box.height()) / 2, dir));
    double shift = 2 * half + 2 * kBondLength;
    double nearest = std::numeric_limits<double>::infinity();
    for (const auto& a : doc_.arrows) {
        double from = QPointF::dotProduct(a.from - c, dir), to = QPointF::dotProduct(a.to - c, dir);
        double lo = std::min(from, to), hi = std::max(from, to);
        if (lo > half - 1 && lo < nearest) nearest = lo, shift = hi + (lo - half) + half;
    }
    Document next = doc_;
    next.append(copy, dir * shift);
    commitAppended(next, copy, tr("Duplicate"));
}

Text Canvas::textFormat() const {
    Text t = textFormat_;
    if (textSize_ > 0) t.scale = textSize_ / (captionStyle(documentStyle(doc_)).fontSize * exportScale(doc_));
    return t;
}

void Canvas::formatTexts(const std::function<void(Text&)>& change) {
    Document next = doc_;
    for (int i : selectedTexts_) change(next.texts[i]);
    if (!(next == doc_)) commit(next, tr("Text format"));
    emit formattingChanged();
}

void Canvas::setTextFont(const QString& font) {
    textFormat_.font = font;
    formatTexts([&](Text& t) { t.font = font; });
}

void Canvas::setTextSize(double points) {
    if (!std::isfinite(points) || points <= 0) return;
    textSize_ = points;
    formatTexts([&](Text& t) { t.scale = textFormat().scale; });
}

void Canvas::setTextBold(bool bold) {
    textFormat_.bold = bold;
    formatTexts([&](Text& t) { t.bold = bold; });
}

void Canvas::setTextItalic(bool italic) {
    textFormat_.italic = italic;
    formatTexts([&](Text& t) { t.italic = italic; });
}

void Canvas::styleNewObjects(Document& next) const {
    for (size_t i = doc_.atoms.size(); i < next.atoms.size(); ++i) next.atoms[i].color = colour_;
    for (size_t i = doc_.bonds.size(); i < next.bonds.size(); ++i) next.bonds[i].color = colour_;
    for (size_t i = doc_.arrows.size(); i < next.arrows.size(); ++i) {
        Arrow& a = next.arrows[i];
        a.color = colour_;
        if (a.kind == ArrowKind::Box || a.kind == ArrowKind::RoundedBox || a.kind == ArrowKind::Ellipse)
            a.filled = shapeFilled_, a.fill = shapeFilled_ ? fillColor_ : QColor();
    }
    for (size_t i = doc_.texts.size(); i < next.texts.size(); ++i) {
        Text& t = next.texts[i];
        const Text style = textFormat();
        t.color = colour_, t.font = style.font, t.scale = style.scale, t.bold = style.bold, t.italic = style.italic;
    }
}

void Canvas::fillSelection() {
    Document next = doc_;
    for (int i : selectedArrows_) {
        Arrow& a = next.arrows[i];
        if (a.kind == ArrowKind::Box || a.kind == ArrowKind::RoundedBox || a.kind == ArrowKind::Ellipse)
            a.filled = fillColor_.isValid(), a.fill = fillColor_;
    }
    for (const auto& ring : chem::rings(doc_)) {
        if (!std::all_of(ring.begin(), ring.end(), [&](int i) { return selectedAtoms_.contains(i); })) continue;
        const QSet<int> atoms(ring.begin(), ring.end());
        auto it = std::find_if(next.fills.begin(), next.fills.end(), [&](const ::Fill& f) {
            return QSet<int>(f.atoms.begin(), f.atoms.end()) == atoms;
        });
        if (!fillColor_.isValid()) { if (it != next.fills.end()) next.fills.erase(it); }
        else if (it == next.fills.end()) next.fills.push_back({ring, fillColor_});
        else it->color = fillColor_;
    }
    if (!(next == doc_)) commit(next, tr("Fill"));
}

void Canvas::colourSelection() {
    Document next = doc_;
    for (int i : selectedAtoms_) next.atoms[i].color = colour_;
    for (auto& b : next.bonds)
        if (selectedAtoms_.contains(b.a) && selectedAtoms_.contains(b.b)) b.color = colour_;
    for (int i : selectedArrows_) next.arrows[i].color = colour_;
    for (int i : selectedTexts_) next.texts[i].color = colour_;
    if (!(next == doc_)) commit(next, tr("Colour"));
}

void Canvas::bendArrow(double factor) {
    if (selectedArrows_.size() != 1 || !selectedAtoms_.isEmpty() || !selectedTexts_.isEmpty()) return;  // whatever the tool (#561)
    const int i = *selectedArrows_.begin();
    if (!doc_.arrows[i].bend) return;
    Document next = doc_;
    double& bend = next.arrows[i].bend;
    bend = std::copysign(std::max(std::abs(bend * factor), 0.2 * kBondLength), bend * factor);  // never straight
    commit(next, factor < 0 ? tr("Flip arrow") : tr("Bend arrow"));
}

std::optional<QPointF> Canvas::nextPlace() const {
    if (const QRectF box = selectionBox(); !box.isNull()) return QPointF(box.right() + kBondLength, box.center().y());
    const QPointF clear(kBondLength, 0);  // beside the hotspot, not on it
    if (hoverAtom_ >= 0) return doc_.atoms[hoverAtom_].pos + clear;
    if (hoverBond_ >= 0) return (doc_.atoms[doc_.bonds[hoverBond_].a].pos + doc_.atoms[doc_.bonds[hoverBond_].b].pos) / 2 + clear;
    return std::nullopt;
}

void Canvas::addArrowAfter() {
    const auto p = nextPlace();
    if (!p) return;
    Document next = doc_;
    Arrow a{*p, *p + QPointF(3 * kBondLength, 0), !arrowCurved_ && !isShape(arrowKind_) ? arrowKind_ : ArrowKind::Reaction};
    next.arrows.push_back(a);
    styleNewObjects(next);
    commit(next, tr("Arrow"));
    emit toolKey(" ");
    setSelection({}, {int(doc_.arrows.size()) - 1});
}

void Canvas::addTextAfter() {
    if (const auto p = nextPlace()) editText(-1, *p);
}

void Canvas::numberCompounds() {
    Document next = doc_;
    const auto joined = doc_.joined();
    std::vector<bool> numbered(doc_.atoms.size());
    for (const Text& t : doc_.texts)
        if (t.compound && t.anchor >= 0)
            for (int a : moleculeOf(joined, t.anchor)) numbered[a] = true;
    for (int i = 0; i < int(doc_.atoms.size()); ++i) {
        if (numbered[i] || (!selectedAtoms_.isEmpty() && !selectedAtoms_.contains(i))) continue;
        QRectF box(doc_.atoms[i].pos, QSizeF());
        for (int a : moleculeOf(joined, i)) numbered[a] = true, box |= QRectF(doc_.atoms[a].pos, QSizeF(1e-9, 1e-9));
        next.texts.push_back({{box.center().x(), box.bottom() + 1.3 * kBondLength}, "", 1, {}, true, i});
    }
    if (next.texts.size() == doc_.texts.size()) return;
    renumberCompounds(next, compoundStart_);
    for (size_t k = doc_.texts.size(); k < next.texts.size(); ++k) {  // centred under the molecule
        Text& t = next.texts[k];
        t.pos.rx() -= textPath(t, documentStyle(next)).boundingRect().center().x() - t.pos.x();
    }
    commit(next, tr("Number Compounds"));
}

void Canvas::selectGroups() {
    QSet<int> groups;
    for (int i : selectedAtoms_) groups.insert(doc_.atoms[i].group);
    for (int i : selectedArrows_) groups.insert(doc_.arrows[i].group);
    for (int i : selectedTexts_) groups.insert(doc_.texts[i].group);
    groups.remove(-1);
    if (groups.isEmpty()) return;
    for (int i = 0; i < int(doc_.atoms.size()); ++i)
        if (groups.contains(doc_.atoms[i].group)) selectedAtoms_.insert(i);
    for (int i = 0; i < int(doc_.arrows.size()); ++i)
        if (groups.contains(doc_.arrows[i].group)) selectedArrows_.insert(i);
    for (int i = 0; i < int(doc_.texts.size()); ++i)
        if (groups.contains(doc_.texts[i].group)) selectedTexts_.insert(i);
    viewport()->update();
    emit selectionChanged();
}

void Canvas::groupSelection() {
    const auto ps = pieces(doc_, selectedAtoms_, selectedArrows_, selectedTexts_);
    if (ps.size() < 2 || (selectedAtoms_.isEmpty() && selectedArrows_.isEmpty() && selectedTexts_.isEmpty())) return;
    Document next = doc_;
    int id = 0;
    for (const auto& a : doc_.atoms) id = std::max(id, a.group + 1);
    for (const auto& a : doc_.arrows) id = std::max(id, a.group + 1);
    for (const auto& t : doc_.texts) id = std::max(id, t.group + 1);
    const auto joined = doc_.joined();
    for (int i : selectedAtoms_)
        if (next.atoms[i].group != id)
            for (int a : moleculeOf(joined, i)) next.atoms[a].group = id;  // whole molecules, so none is torn apart
    for (int i : selectedArrows_) next.arrows[i].group = id;
    for (int i : selectedTexts_) next.texts[i].group = id;
    commit(next, tr("Group"));
    selectGroups();
}

void Canvas::ungroupSelection() {
    selectGroups();
    Document next = doc_;
    for (int i : selectedAtoms_) next.atoms[i].group = -1;
    for (int i : selectedArrows_) next.arrows[i].group = -1;
    for (int i : selectedTexts_) next.texts[i].group = -1;
    commit(next, tr("Ungroup"));
}

void Canvas::setArrowHead(double size) {
    Document next = doc_;
    for (int i : selectedArrows_) next.arrows[i].head = size;
    if (!(next == doc_)) commit(next, tr("Arrowhead size"));
}

void Canvas::editText(int i, QPointF pos) {
    commitTextEditor();
    const bool existing = i >= 0 && i < int(doc_.texts.size());
    editingText_ = existing ? i : -1;
    editTextPos_ = existing ? doc_.texts[i].pos : pos;
    const double scale = existing ? doc_.texts[i].scale : textFormat().scale;
    QFont f = labelFont(documentStyle(doc_), scale);
    const double px = f.pointSizeF() * QFontMetricsF(f).fontDpi() / 72.0 * transform().m11();
    f.setPixelSize(std::max(6, int(std::round(px))));
    // The editor uses the canvas font and tab stops, so spacing looks the same on both.
    auto* editor = new InlineTextEditor(viewport());
    textEditor_ = editor;
    editor->setObjectName("textEditor");
    editor->setAccessibleName(tr("Text"));
    editor->setAccessibleDescription(tr("Text (H2O becomes H₂O, Cu2+ Cu²⁺; ^ marks a charge: SO4^2-). Return or clicking away keeps it, shift+Return starts a new line, Escape drops it."));
    editor->setToolTip(editor->accessibleDescription());
    editor->setFont(f);
    editor->document()->setDocumentMargin(2);
    editor->setTabStopDistance(kTabSpaces * QFontMetricsF(f).horizontalAdvance(' '));
    editor->setPlainText(existing ? doc_.texts[i].text : QString());
    editor->setLineWrapMode(QPlainTextEdit::NoWrap);
    editor->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    editor->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    editor->setStyleSheet(QString("QPlainTextEdit { background: %1; color: %2; border: 1px solid %3; }")
                              .arg(theme_.paper.name(), theme_.ink.name(), theme_.accent.name()));
    const QPoint origin = mapFromScene(editTextPos_);
    const auto fit = [this, editor, origin] {
        const QFontMetricsF fm(editor->font());
        double w = 0;
        for (const QString& line : editor->toPlainText().split('\n')) w = std::max(w, fm.horizontalAdvance(line));
        const int lines = std::max(1, int(editor->toPlainText().count('\n')) + 1);
        const int maxWidth = std::max(140, viewport()->width() - origin.x() - 8);
        const int width = std::clamp(int(std::ceil(w)) + 18, 140, maxWidth);
        const int height = int(std::ceil(fm.lineSpacing() * lines)) + 14;
        editor->setGeometry(QRect(origin - QPoint(6, int(std::ceil(fm.ascent())) + 5), QSize(width, height)));
    };
    QObject::connect(editor, &QPlainTextEdit::textChanged, editor, fit);
    QObject::connect(editor, &QPlainTextEdit::textChanged, this, &Canvas::textEditingChanged);
    editor->commit = [this, editor] { if (textEditor_ == editor) commitTextEditor(); };
    editor->cancel = [this, editor] { if (textEditor_ == editor) cancelTextEditor(); };
    fit();
    editor->show();
    editor->raise();
    editor->setFocus();
    if (existing) editor->selectAll();
    refresh();  // hide the text it is over
}

Document Canvas::documentWithTextEdit() const {
    Document next = doc_;
    if (!textEditor_) return next;
    QString s = textEditor_->toPlainText();
    s.remove(QRegularExpression("\\s+$"));  // keep deliberate leading spaces and tabs
    const int i = editingText_;
    if (i < 0 && !s.isEmpty()) next.texts.push_back({editTextPos_, s});
    else if (i >= 0 && s.isEmpty()) next.texts.erase(next.texts.begin() + i);
    else if (i >= 0 && s != doc_.texts[i].text) next.texts[i].text = s, next.texts[i].series = 0;
    styleNewObjects(next);
    return next;
}

void Canvas::commitTextEditor() {
    auto* editor = static_cast<InlineTextEditor*>(textEditor_);
    if (!editor) return;
    const Document next = documentWithTextEdit();
    textEditor_ = nullptr, editingText_ = -1;
    editor->hide();
    editor->deleteLater();
    if (!(next == doc_)) commit(next, tr("Text"));
    else refresh();
    emit textEditingChanged();
    if (QApplication::focusWidget() == editor || !QApplication::focusWidget()) setFocus(Qt::OtherFocusReason);
}

void Canvas::cancelTextEditor() {
    auto* editor = static_cast<InlineTextEditor*>(textEditor_);
    if (!editor) return;
    textEditor_ = nullptr, editingText_ = -1;
    editor->hide();
    editor->deleteLater();
    refresh();
    emit textEditingChanged();
    if (QApplication::focusWidget() == editor || !QApplication::focusWidget()) setFocus(Qt::OtherFocusReason);
}

void Canvas::keyPressEvent(QKeyEvent* e) {
    const int key = e->key();
    const bool arrow = key == Qt::Key_Left || key == Qt::Key_Right || key == Qt::Key_Up || key == Qt::Key_Down;
    const bool plainArrow = arrow && !(e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier));
    const bool modifier = key == Qt::Key_Shift || key == Qt::Key_Control || key == Qt::Key_Meta || key == Qt::Key_Alt;
    const bool pickingKey = (arrow && !(e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) || e->text() == "G" || e->text() == ">";
    if (!pickingKey && !modifier && key != Qt::Key_Escape)
        keyHotspot_ = false, arrowMark_ = {};
    // Picking by key (G, >): the arrows go on moving the hotspot rather than nudging what's picked.
    if (plainArrow && keyHotspot_ && (hoverAtom_ >= 0 || hoverBond_ >= 0))
        return moveHotspot(arrowDirection(key), e->modifiers() & Qt::ShiftModifier);
    if (arrow && (e->modifiers() & Qt::AltModifier) && (e->modifiers() & Qt::ShiftModifier)) {  // out of the page
        if (key == Qt::Key_Left || key == Qt::Key_Right) rotate3D(0, key == Qt::Key_Left ? -15 : 15);
        else rotate3D(key == Qt::Key_Up ? -15 : 15, 0);
        return;
    }
    if (arrow && (e->modifiers() & Qt::AltModifier)) {
        if (key == Qt::Key_Left || key == Qt::Key_Right) rotateSelection(key == Qt::Key_Left ? -15 : 15);
        else bendArrow(key == Qt::Key_Up ? 1.25 : 0.8);
        return;
    }
    const bool selection = !selectedAtoms_.isEmpty() || !selectedArrows_.isEmpty() || !selectedTexts_.isEmpty();
    if (arrow && selection && !(e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) {  // nudge: 1 pt, Shift 10
        const QPointF by = arrowDirection(key) * ((e->modifiers() & Qt::ShiftModifier) ? 10 : 1);
        return transformSelection(QTransform::fromTranslate(by.x(), by.y()), tr("Nudge"));
    }
    if (arrow && !(e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier)))
        return moveHotspot(arrowDirection(key), e->modifiers() & Qt::ShiftModifier);
    if (arrow && (e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier)))
        return duplicateSelection(arrowDirection(key));
    if (key == Qt::Key_Escape) {
        if (drag_ == Drag::Erase) {
            drag_ = Drag::None;
            return viewport()->update();
        }
        hoverAtom_ = hoverBond_ = -1, arrowMark_ = {};
        if (std::exchange(keyHotspot_, false)) return viewport()->update();  // what was picked stays selected
        return setSelection({});
    }
    if (key == Qt::Key_Delete || key == Qt::Key_Backspace) {
        if (!selectedAtoms_.isEmpty() || !selectedArrows_.isEmpty() || !selectedTexts_.isEmpty())
            return deleteSelection();
        Document next = doc_;
        std::vector<int> back, now;  // the atoms the cursor may return to, the best first, and every atom's new index
        if (hoverAtom_ >= 0) {
            Atom& a = next.atoms[hoverAtom_];
            // ChemDraw: removes a label first; a plain carbon (or a bare attachment point) is deleted.
            const bool bare = a.z == 0 && a.label.isEmpty();
            if (!bare && (a.z != 6 || a.charge || !a.label.isEmpty() || a.isotope))
                a.z = 6, a.charge = 0, a.label.clear(), a.isotope = 0, a.hydrogens = -1;
            else {
                back = next.neighbors(hoverAtom_);
                now = next.removeAtom(hoverAtom_);
            }
        } else if (hoverBond_ >= 0) {
            const Bond b = next.bonds[hoverBond_];
            back = {b.a, b.b};
            if (len(next.atoms[b.a].pos - curPos_) > len(next.atoms[b.b].pos - curPos_)) std::swap(back[0], back[1]);
            now = next.removeBond(hoverBond_);
        } else {
            return;
        }
        commit(next, tr("Delete"));
        const auto left = std::find_if(back.begin(), back.end(), [&](int i) { return now[i] >= 0; });
        if (left != back.end()) setHotspot(now[*left]);  // carry on at the previous atom without moving the mouse
        return;
    }
    if (e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier)) return QGraphicsView::keyPressEvent(e);

    const QString t = e->text();
    Document next = doc_;

    // ChemDraw: Enter takes a selected molecule to a hotspot, Space takes a hotspot to its molecule.
    if (selection && (key == Qt::Key_Return || key == Qt::Key_Enter) && !selectedAtoms_.isEmpty()) {
        hoverAtom_ = *std::min_element(selectedAtoms_.begin(), selectedAtoms_.end()), hoverBond_ = -1;
        return setSelection({});
    }
    if ((hoverAtom_ >= 0 || hoverBond_ >= 0) && t == " ") {
        const int from = hoverAtom_ >= 0 ? hoverAtom_ : doc_.bonds[hoverBond_].a;
        QSet<int> molecule{from};
        std::vector<int> stack{from};
        while (!stack.empty()) {
            const int i = stack.back();
            stack.pop_back();
            for (int nb : doc_.neighbors(i))
                if (!molecule.contains(nb)) molecule.insert(nb), stack.push_back(nb);
        }
        hoverAtom_ = hoverBond_ = -1;
        emit toolKey(" ");  // the Select tool, as ChemDraw's marquee
        return setSelection(molecule);
    }
    if (t == "G" && (hoverAtom_ >= 0 || hoverBond_ >= 0)) {  // the hotspot's atom or bond added to the selection
        QSet<int> atoms = selectedAtoms_;
        if (hoverAtom_ >= 0) atoms.insert(hoverAtom_);
        else atoms << doc_.bonds[hoverBond_].a << doc_.bonds[hoverBond_].b;
        keyHotspot_ = true;
        emit toolKey(" ");
        return setSelection(atoms, selectedArrows_, selectedTexts_);
    }
    if (t == ">" && (hoverAtom_ >= 0 || hoverBond_ >= 0)) {  // a curved arrow: > at its start, > again at its end
        const Hotspot here{hoverAtom_, hoverBond_};
        if (!arrowMark_.valid()) {
            arrowMark_ = here, keyHotspot_ = true;
            return announceHotspot();
        }
        if (here.atom == arrowMark_.atom && here.bond == arrowMark_.bond) return;
        auto at = [&](Hotspot h) {
            return h.atom >= 0 ? doc_.atoms[h.atom].pos : (doc_.atoms[doc_.bonds[h.bond].a].pos + doc_.atoms[doc_.bonds[h.bond].b].pos) / 2;
        };
        next.arrows.push_back(curvedArrow(at(arrowMark_), at(here), arrowCurved_ && !isShape(arrowKind_) ? arrowKind_ : ArrowKind::Reaction));
        styleNewObjects(next);
        commit(next, tr("Arrow"));
        emit toolKey(" ");  // selected, so Alt+Up/Down can bend it
        setSelection({}, {int(doc_.arrows.size()) - 1});
        keyHotspot_ = true;  // the commit ended the picking; the arrows go on moving the hotspot for the next one
        return;
    }
    if (t == "g" && (hoverAtom_ >= 0 || hoverBond_ >= 0)) {  // grab: the hotspot's atom or bond, selected
        const QSet<int> atoms = hoverAtom_ >= 0 ? QSet<int>{hoverAtom_} : QSet<int>{doc_.bonds[hoverBond_].a, doc_.bonds[hoverBond_].b};
        hoverAtom_ = hoverBond_ = -1;
        emit toolKey(" ");
        return setSelection(atoms);
    }
    if (hoverAtom_ >= 0 && (t == "/" || t == "?")) return editAtomProperties(hoverAtom_);
    if (hoverAtom_ >= 0 && (key == Qt::Key_Return || key == Qt::Key_Enter || t == "=" || t == "t"))
        return editLabel(hoverAtom_);
    if (hoverAtom_ < 0 && hoverBond_ < 0) {  // no hotspot: tool keys
        static const QStringList tools{"x", "X", "j", "t", "e", " "};
        if (tools.contains(t)) return emit toolKey(t);
    }
    if (const Hotspot h = hotkey(next, {hoverAtom_, hoverBond_}, t); h.valid()) {
        styleNewObjects(next);
        commit(next, tr("Hotkey %1").arg(t));
        hoverAtom_ = h.atom, hoverBond_ = h.bond;
        viewport()->update();
        return;
    }
    QGraphicsView::keyPressEvent(e);
}

// Every entry reuses an existing edit: hotkeys for bonds and charges,
// applyLabel for atoms, the selection commands for selections.
QMenu* Canvas::contextMenuAt(QPointF at) {
    auto* menu = new QMenu(this);
    auto keyOn = [this](Hotspot h, const QString& key, const QString& what) {
        return [this, h, key, what] {
            Document next = doc_;
            if (hotkey(next, h, key).valid()) { styleNewObjects(next); commit(next, what); }
        };
    };
    auto label = [this](int atom, const QString& text) {
        return [this, atom, text] {
            Document next = doc_;
            if (applyLabel(next, atom, text)) commit(next, tr("Set atom"));
        };
    };
    // Stereo Group, for the stereocentres (a wedge or hash starts there) or tagged atoms among `atoms`.
    auto stereoGroups = [this, menu](std::vector<int> atoms) {
        std::erase_if(atoms, [this](int i) {
            if (doc_.atoms[i].stereoGroup != StereoGroup::None) return false;
            for (const Bond& b : doc_.bonds)
                if (b.a == i && (b.stereo == BondStereo::Wedge || b.stereo == BondStereo::Hash)) return false;
            return true;
        });
        if (atoms.empty()) return;
        auto* sub = menu->addMenu(tr("Stereo Group"));
        auto set = [this, atoms](StereoGroup g, int n) {
            return [this, atoms, g, n] {
                Document next = doc_;
                for (int i : atoms) next.atoms[i].stereoGroup = g, next.atoms[i].stereoGroupNumber = n;
                commit(next, tr("Stereo group"));
            };
        };
        sub->addAction(tr("Absolute"), this, set(StereoGroup::Abs, 0));
        for (StereoGroup g : {StereoGroup::And, StereoGroup::Or}) {  // each group in use, then the next free number
            int last = 0;
            for (const Atom& a : doc_.atoms)
                if (a.stereoGroup == g) last = std::max(last, a.stereoGroupNumber);
            for (int n = 1; n <= last + 1; ++n)
                sub->addAction((g == StereoGroup::And ? tr("And %1") : tr("Or %1")).arg(n), this, set(g, n));
        }
        sub->addAction(tr("None"), this, set(StereoGroup::None, 0));
    };
    const int atom = atomAt(at), bond = atom < 0 ? bondAt(at) : -1;
    const bool onSelection = (atom >= 0 && selectedAtoms_.contains(atom)) ||
                             (bond >= 0 && selectedAtoms_.contains(doc_.bonds[bond].a) &&
                              selectedAtoms_.contains(doc_.bonds[bond].b));
    if (onSelection || (atom < 0 && bond < 0 && !selectedAtoms_.isEmpty())) {
        menu->addAction(tr("Clean"), this, [this] {
            commit(chem::clean2D(doc_, {selectedAtoms_.begin(), selectedAtoms_.end()}), tr("Clean"));
        });
        menu->addAction(tr("Flip Horizontal"), this, [this] { flipSelection(true); });
        menu->addAction(tr("Flip Vertical"), this, [this] { flipSelection(false); });
        menu->addAction(tr("Rotate 90°"), this, [this] { rotateSelection(90); });
        stereoGroups({selectedAtoms_.begin(), selectedAtoms_.end()});
        menu->addSeparator();
        menu->addAction(tr("Copy as SMILES"), this, [this] {
            QApplication::clipboard()->setText(QString::fromStdString(chem::toSmiles(selectedSubset())));
        });
        menu->addAction(tr("Copy as InChI"), this, [this] {
            QApplication::clipboard()->setText(QString::fromStdString(chem::toInchi(selectedSubset())));
        });
        menu->addSeparator();
        menu->addAction(tr("Delete"), this, &Canvas::deleteSelection);
    } else if (atom >= 0) {
        auto* elements = menu->addMenu(tr("Element"));
        for (auto sym : {"C", "N", "O", "S", "P", "F", "Cl", "Br", "I", "H", "B", "Si"})
            elements->addAction(sym, this, label(atom, sym));
        auto* groups = menu->addMenu(tr("Abbreviation"));
        for (auto g : {"Me", "Et", "iPr", "tBu", "Ph", "Bn", "OMe", "OAc", "Ac", "CO2Me", "CF3", "NO2", "CN",
                       "Boc", "Cbz", "Fmoc", "Ts", "TBS", "Bpin"})
            groups->addAction(g, this, label(atom, g));
        menu->addAction(tr("Edit Label…"), this, [this, atom] { editLabel(atom); });
        menu->addAction(tr("Atom Properties… — /"), this, [this, atom] { editAtomProperties(atom); });
        if (!doc_.atoms[atom].label.isEmpty())
            menu->addAction(tr("Expand Abbreviation"), this, [this, atom] {
                Document next = doc_;
                chem::expandLabel(next, atom);
                commit(next, tr("Expand"));
            });
        menu->addSeparator();
        menu->addAction(tr("Increase Charge"), this, keyOn({atom, -1}, "+", tr("Charge")));
        menu->addAction(tr("Decrease Charge"), this, keyOn({atom, -1}, "-", tr("Charge")));
        auto* marks = menu->addMenu(tr("Electrons and δ"));
        marks->addAction(tr("Add Lone Pair — :"), this, keyOn({atom, -1}, ":", tr("Lone pairs")));
        marks->addAction(tr("Radical — *"), this, keyOn({atom, -1}, "*", tr("Radical")));
        for (int d : {1, -1, 0})
            marks->addAction(d > 0 ? tr("δ+") : d < 0 ? tr("δ−") : tr("No δ"), this, [this, atom, d] {
                Document next = doc_;
                next.atoms[atom].partial = d;
                commit(next, tr("Partial charge"));
            });
        stereoGroups({atom});
        menu->addSeparator();
        menu->addAction(tr("Delete Atom"), this, [this, atom] {
            Document next = doc_;
            next.removeAtom(atom);
            hoverAtom_ = hoverBond_ = -1;
            commit(next, tr("Delete"));
        });
    } else if (bond >= 0) {
        const Hotspot h{-1, bond};
        for (auto [text, key] : {std::pair{tr("Single"), "1"}, {tr("Double"), "2"}, {tr("Triple"), "3"},
                                 {tr("Quadruple"), "Q"}})
            menu->addAction(text, this, keyOn(h, key, tr("Change bond")));
        auto* style = menu->addMenu(tr("Style"));
        for (auto [text, key] : {std::pair{tr("Wedge"), "w"}, {tr("Hash"), "h"}, {tr("Wavy"), "y"},
                                 {tr("Bold"), "b"}, {tr("Dashed"), "d"},
                                 {tr("Dashed Double"), "D"}, {tr("Bold Double"), "B"},
                                 {tr("Double Dashed"), "e"}})
            style->addAction(text, this, keyOn(h, key, tr("Bond style")));
        if (doc_.bonds[bond].order == 2) {
            auto* side = menu->addMenu(tr("Double Bond Position"));
            for (auto [text, key] : {std::pair{tr("Left"), "l"}, {tr("Centre"), "c"}, {tr("Right"), "r"}})
                side->addAction(text, this, keyOn(h, key, tr("Bond position")));
        }
        auto* fuse = menu->addMenu(tr("Fuse Ring"));
        for (auto [text, key] : {std::pair{tr("Benzene"), "a"}, {tr("Cyclopropane"), "v"}, {tr("Cyclobutane"), "4"},
                                 {tr("Cyclopentane"), "5"}, {tr("Cyclohexane"), "6"}, {tr("Chair"), "9"}})
            fuse->addAction(text, this, keyOn(h, key, tr("Fuse ring")));
        menu->addSeparator();
        menu->addAction(tr("Delete Bond"), this, [this, bond] {
            Document next = doc_;
            next.removeBond(bond);
            hoverAtom_ = hoverBond_ = -1;
            commit(next, tr("Delete"));
        });
    } else {
        menu->addAction(tr("Select All"), this, &Canvas::selectAll);
        menu->addAction(tr("Zoom In"), this, [this] { zoomBy(1.25); });
        menu->addAction(tr("Zoom Out"), this, [this] { zoomBy(0.8); });
        menu->addAction(tr("Fit to Window"), this, &Canvas::fitToDocument);
    }
    // Layers: the arrow, shape or orbital under the cursor, else the selected ones.
    const int arrow = atom < 0 && bond < 0 ? arrowAt(at) : -1;
    std::vector<int> layered;
    if (arrow >= 0 && !selectedArrows_.contains(arrow)) layered = {arrow};
    else if (arrow >= 0 || onSelection || (atom < 0 && bond < 0)) layered.assign(selectedArrows_.begin(), selectedArrows_.end());
    if (!layered.empty()) {
        menu->addSeparator();
        const std::pair<QString, Restack> moves[] = {{tr("Bring to Front"), Restack::Front},
                                                     {tr("Bring Forward"), Restack::Forward},
                                                     {tr("Send Backward"), Restack::Backward},
                                                     {tr("Send to Back"), Restack::Back}};
        for (const auto& [text, how] : moves)
            menu->addAction(text, this, [this, layered, how] {
                Document next = doc_;
                const auto moved = restack(next, layered, how);
                commit(next, tr("Arrange"));
                selectedArrows_ = QSet<int>(moved.begin(), moved.end());
                viewport()->update();
            });
        // Boxes and ellipses (TLC spots, #506) filled with their colour, or just outlined.
        const bool area = std::all_of(layered.begin(), layered.end(), [&](int i) {
            const ArrowKind k = doc_.arrows[i].kind;
            return isShape(k) && !isOrbital(k) && k != ArrowKind::Line && !doc_.arrows[i].plate;
        });
        if (area) {
            const bool filled = std::all_of(layered.begin(), layered.end(), [&](int i) { return doc_.arrows[i].filled; });
            QAction* fill = menu->addAction(tr("Filled"), this, [this, layered, filled] {
                Document next = doc_;
                for (int i : layered) next.arrows[i].filled = !filled;
                commit(next, tr("Fill"));
            });
            fill->setCheckable(true);
            fill->setChecked(filled);
        }
    }
    return menu;
}

void Canvas::contextMenuEvent(QContextMenuEvent* e) {
    QMenu* menu = contextMenuAt(mapToScene(e->pos()));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->popup(e->globalPos());
}

void Canvas::wheelEvent(QWheelEvent* e) {
    if (e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier)) {
        setTransformationAnchor(AnchorViewCenter);
        zoomBy(std::pow(1.0015, e->angleDelta().y()));
        setTransformationAnchor(AnchorUnderMouse);
        return;
    }
    if (e->modifiers() & Qt::ShiftModifier) {
        QApplication::sendEvent(horizontalScrollBar(), e);
        return;
    }
    QGraphicsView::wheelEvent(e);
}
