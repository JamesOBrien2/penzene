#pragma once
#include "Chem.h"
#include "Edit.h"
#include "Render.h"

#include <QFont>
#include <QGraphicsView>
#include <QPainterPath>
#include <QPicture>
#include <QPolygonF>
#include <QSet>
#include <algorithm>
#include <optional>
#include <functional>
#include <memory>
#include <vector>

class QPainter;
class QMenu;
class QPlainTextEdit;
class QUndoStack;

// A drawing as the undo history holds it. Its long lists are cut into blocks, and a block with the same contents as
// `like`'s is shared with it, so a step takes about the memory of what it changed.
class KeptDocument {
public:
    KeptDocument() = default;
    KeptDocument(Document doc, const KeptDocument& like)
        : atoms_(cut(doc.atoms, like.atoms_)), bonds_(cut(doc.bonds, like.bonds_)), arrows_(cut(doc.arrows, like.arrows_)),
          texts_(cut(doc.texts, like.texts_)), rest_(std::move(doc)) {}
    Document document() const {
        Document doc = rest_;
        join(atoms_, doc.atoms), join(bonds_, doc.bonds), join(arrows_, doc.arrows), join(texts_, doc.texts);
        return doc;
    }
    // How many blocks it holds that `other` doesn't, for tests.
    int blocksNotIn(const KeptDocument& other) const {
        auto own = [](const auto& mine, const auto& theirs) {
            return int(std::count_if(mine.begin(), mine.end(), [&](const auto& block) {
                return std::find(theirs.begin(), theirs.end(), block) == theirs.end();
            }));
        };
        return own(atoms_, other.atoms_) + own(bonds_, other.bonds_) + own(arrows_, other.arrows_) + own(texts_, other.texts_);
    }

private:
    template <class T> using Blocks = std::vector<std::shared_ptr<const std::vector<T>>>;
    template <class T> static Blocks<T> cut(std::vector<T>& list, const Blocks<T>& like) {
        constexpr size_t size = 32;
        Blocks<T> out;
        for (size_t at = 0; at < list.size(); at += size) {
            const auto from = list.begin() + at, to = list.begin() + std::min(at + size, list.size());
            const size_t k = out.size();
            out.push_back(k < like.size() && std::equal(from, to, like[k]->begin(), like[k]->end())
                              ? like[k] : std::make_shared<const std::vector<T>>(from, to));
        }
        std::vector<T>().swap(list);
        return out;
    }
    template <class T> static void join(const Blocks<T>& blocks, std::vector<T>& list) {
        for (const auto& block : blocks) list.insert(list.end(), block->begin(), block->end());
    }
    Blocks<Atom> atoms_;
    Blocks<Bond> bonds_;
    Blocks<Arrow> arrows_;
    Blocks<Text> texts_;
    Document rest_;  // without those lists
};

class Canvas : public QGraphicsView {
    Q_OBJECT
public:
    enum class Tool { Select, Rotate3D, Atom, Bond, Wedge, Hash, Chain, Ring, ChargePlus, ChargeMinus, Erase, Arrow, Text, Fill, Colour };

    explicit Canvas(QUndoStack* undo, QWidget* parent = nullptr);

    const Document& document() const { return doc_; }
    // Every edit goes through here so it can be undone.
    void commit(const Document& next, const QString& text);
    void setDocumentSilently(const Document& doc);  // e.g. undo/redo, file open

    const QSet<int>& selection() const { return selectedAtoms_; }
    const QSet<int>& selectedArrows() const { return selectedArrows_; }
    const QSet<int>& selectedTexts() const { return selectedTexts_; }
    void setSelection(QSet<int> atoms, QSet<int> arrows = {}, QSet<int> texts = {});
    Document selectedSubset() const;  // selection (or everything) as a standalone doc
    // Lit without selecting them, e.g. the atoms behind an NMR stick; whoever sets it clears it on documentChanged.
    void setHighlight(QSet<int> atoms);
    const QSet<int>& highlight() const { return highlight_; }
    void deleteSelection();
    void setUndoStack(QUndoStack* undo) { undo_ = undo; }  // each page has its own history
    void setCompoundStart(edit::CompoundCount from) { compoundStart_ = std::move(from); }  // the pages before's numbers (#569)
    void insert(Document fragment, const QString& text);  // centred in view, selected
    void selectAll();
    void joinSelection();  // a bond between the two selected atoms, when they are in different fragments
    void rotateSelection(double degrees);
    // The round handle above the selection box that turns it (Shift: 15° steps; Ctrl: square to
    // the page or 45° from it).
    std::optional<QPointF> rotateHandle() const;
    // Out of the page, about the page's x then y axis; stereo is kept (Shift+Alt+drag or arrows).
    void rotate3D(double aboutX, double aboutY);
    // Brackets around the selected atoms (square or round, with a subscript such as "n" and a
    // superscript such as ‡ or a charge); none removes theirs.
    void bracketSelection(bool square, const QString& label, const QString& superscript = {});
    void removeBrackets();
    void variableAttachment();  // a bond from the selected atoms to a new carbon, on any one of them
    void arrangeScheme();  // the selection (or everything) as a tidy reaction scheme
    // `t` (rotate, scale, stretch) about the selection's centre; everything if nothing is selected.
    void transformSelection(const QTransform& t, const QString& what);
    void duplicateSelection(QPointF dir);
    void flipSelection(bool horizontal);  // mirror image, as ChemDraw's flip
    void invertStereo();  // wedges become hashes and hashes wedges: the enantiomer, not redrawn
    enum class Align { Left, HCentre, Right, Top, VCentre, Bottom };
    void alignSelection(Align edge);
    void distributeSelection(bool horizontal);
    void centerOnPage();  // the selection (or everything) moved to the middle of the page, spacing kept
    // The right-click menu for whatever is at `scenePos` (public so tests can inspect it).
    QMenu* contextMenuAt(QPointF scenePos);
    void moveHotspot(QPointF dir, bool jump);
    void editLabel(int atom);
    void editAtomProperties(int atom);  // label, charge, map number, lone pairs, radicals, δ
    void expandAbbreviations();  // selection, else hotspot atom, else everything
    void editText(int text, QPointF pos = {});  // text < 0: new text at pos
    Document documentWithTextEdit() const;  // snapshot for dirty tracking and autosave while typing
    void commitTextEditor();
    int hotspotAtom() const { return hoverAtom_; }
    int hotspotBond() const { return hoverBond_; }
    void setHotspot(int atom, int bond = -1);
    const std::vector<QPainterPath>& selectionShape();  // the outlines the selection is tinted in
    const KeptDocument& lastKept() const { return kept_; }  // the last undo step's drawing, for tests
    quint64 revision() const { return revision_; }  // counts document changes, for accessibility
    QPointF viewCenter() const;
    void zoomBy(double factor);
    void fitToDocument();
    void fitToSelection();  // everything when nothing is selected

    void setTool(Tool t) { tool_ = t; emit formattingChanged(); }
    Tool tool() const { return tool_; }
    ArrowKind arrowKind() const { return arrowKind_; }
    bool hasSelection() const { return !selectedAtoms_.isEmpty() || !selectedArrows_.isEmpty() || !selectedTexts_.isEmpty(); }
    void setElement(int z) { element_ = z; }
    // The Bond tool's order and style (None, Interaction or Partial).
    void setBondOrder(int order, BondStereo style = BondStereo::None) { bondOrder_ = order, bondStyle_ = style; }
    void setRing(int size, bool aromatic) { ringSize_ = size, ringAromatic_ = aromatic; }
    void setArrow(ArrowKind kind, bool curved, bool dashed = false, OrbitalLook look = OrbitalLook::Outline,
                  bool crossed = false) {
        arrowKind_ = kind, arrowCurved_ = curved, arrowDashed_ = dashed, arrowLook_ = look, arrowCrossed_ = crossed;
        emit formattingChanged();
    }
    void setTheme(const Theme& t) { theme_ = t, refresh(); }
    void setMarkValenceErrors(bool mark) { markValenceErrors_ = mark, refresh(); }
    void setGuides(bool grid, bool rulers) { grid_ = grid, rulers_ = rulers, resetCachedContent(); }  // View menu
    void setFillColor(QColor c) { fillColor_ = c; shapeFilled_ = c.isValid(); emit formattingChanged(); }
    QColor fillColor() const { return fillColor_; }
    void setColour(QColor c) { colour_ = c; emit formattingChanged(); }
    QColor colour() const { return colour_; }
    bool shapeFilled() const { return shapeFilled_; }
    void fillSelection();
    Text textFormat() const;
    void setTextFont(const QString& font);
    void setTextSize(double points);
    void setTextBold(bool bold);
    void setTextItalic(bool italic);
    void colourSelection();  // the current colour on the selected atoms, bonds, arrows and text
    void setArrowHead(double size);  // on the selected arrows, relative to the usual
    // The lone selected curved arrow bowed more (factor > 1) or less; a negative factor flips its side.
    void bendArrow(double factor);
    // A straight arrow, or new text, just right of the selection, or at the hotspot; nothing without either.
    std::optional<QPointF> nextPlace() const;
    void addArrowAfter();
    void addTextAfter();
    void numberCompounds();
    void groupSelection();    // the selected objects, whole molecules, act as one from now on (#410)
    void ungroupSelection();  // the groups the selection touches split up  // a bold number under each selected molecule (or every one) that has none (#504)

signals:
    void textEditingChanged();
    void formattingChanged();
    void documentChanged();
    void selectionChanged();
    void hotspotAtomChanged(int atom);  // under the pointer or the keys; -1 for none
    void toolKey(const QString& key);  // x bond, X chain, j benzene, t text, e arrow, space select

protected:
    void drawBackground(QPainter* p, const QRectF& rect) override;
    void drawForeground(QPainter* p, const QRectF& rect) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void contextMenuEvent(QContextMenuEvent* e) override;
    bool event(QEvent* e) override;          // keys: then announce the hotspot
    bool viewportEvent(QEvent* e) override;  // the mouse: likewise
    void showEvent(QShowEvent* e) override;
    void scrollContentsBy(int dx, int dy) override;

private:
    int atomAt(QPointF p) const;
    int bondAt(QPointF p) const;
    int arrowAt(QPointF p) const;
    int textAt(QPointF p) const;
    Arrow draggedArrow() const;
    Arrow curvedArrow(QPointF from, QPointF to, ArrowKind kind) const;
    int draggedRingSize() const;
    void addDraggedRing(Document& doc) const;
    void refresh();
    void drawRulers(QPainter* p);
    void fit(const Document& part);
    std::vector<QPointF> dragPath() const;
    void collectErase(QPointF from, QPointF to);
    void cancelTextEditor();

    void commitAppended(const Document& next, const Document& part, const QString& text);  // and select the part
    Document doc_;
    bool fitOnShow_ = false;
    double styleScale_ = 1;  // the physical scale already applied to the view
    QPicture picture_;
    std::vector<QRectF> labels_;  // each atom's drawn label box, as painted into picture_
    std::vector<QPainterPath> shiftText_;  // drawn over picture_: recording this many outlines there is slow (#786)
    Theme theme_;
    bool markValenceErrors_ = true;
    bool grid_ = false, rulers_ = false;
    std::vector<QPointF> preview_;
    QPlainTextEdit* textEditor_ = nullptr;  // in place over the canvas while text is typed
    int editingText_ = -1;                  // the text it edits; -1 for new text
    QPointF editTextPos_;                   // where new text's baseline starts
    QUndoStack* undo_;
    edit::CompoundCount compoundStart_;
    void selectGroups();  // a click or marquee on one member takes its whole group
    std::vector<QPainterPath> groupShape(int group) const;  // smooth outlines around a group's members
    Tool tool_ = Tool::Bond;
    int element_ = 6, bondOrder_ = 1, ringSize_ = 6;
    BondStereo bondStyle_ = BondStereo::None;
    bool ringAromatic_ = true;
    ArrowKind arrowKind_ = ArrowKind::Reaction;
    bool arrowCurved_ = false, arrowDashed_ = false, arrowCrossed_ = false;
    OrbitalLook arrowLook_ = OrbitalLook::Outline;
    QColor fillColor_ = QColor(207, 227, 255);
    QColor colour_;  // Automatic
    bool shapeFilled_ = false;
    Text textFormat_;
    double textSize_ = 0;  // 0: drawing style; otherwise real points
    void formatTexts(const std::function<void(Text&)>& change);
    void styleNewObjects(Document& next) const;

    QSet<int> selectedAtoms_, selectedArrows_, selectedTexts_;
    std::optional<std::vector<QPainterPath>> selectionShape_;  // of shapedSelection_; none after a refresh
    std::array<QSet<int>, 3> shapedSelection_;
    int hoverAtom_ = -1, hoverBond_ = -1;
    QSet<int> highlight_;
    quint64 revision_ = 0;
    int announcedAtom_ = -1;
    bool keyHotspot_ = false;  // G or > is picking: the arrow keys move the hotspot, not the selection
    edit::Hotspot arrowMark_;      // where > started a curved arrow
    KeptDocument kept_;  // after the last step pushed, for the next to share with
    Document shown_;  // as last drawn: the revision counts real changes
    void announceHotspot();

    // Drag state
    enum class Drag { None, Bond, Chain, Arrow, Ring, Move, Rotate, Rubber, Pan, Scale, Rotate3D, Reshape, Erase } drag_ = Drag::None;
    bool pressed_ = false;  // a left press whose release is still to act; not once the document is replaced
    QSet<int> eraseAtoms_, eraseBonds_, eraseArrows_, eraseTexts_;
    bool eraseMoved_ = false;
    std::vector<int> moleculesOfSelection() const;  // whole molecules; all atoms if none selected
    std::vector<int> atomsOfSelection() const;      // just the selected atoms; all if none selected
    std::optional<chem::Pose3D> pose_;  // during a 3D rotation drag
    // Scale handles around the selection: corners scale, edges stretch along one axis.
    QRectF selectionBox() const;  // empty unless something with extent is selected
    bool inSelectedBox(QPointF p) const;  // inside the box of a selected molecule, group, arrow or text
    int handleAt(QPointF p) const;  // 0..7 clockwise from the top-left corner, or -1
    int scaleHandle_ = -1;
    // A lone selected arrow is reshaped instead: handles on its ends and at the top of its curve.
    int reshapedArrow() const;  // its index, or -1
    int reshapeHandleAt(QPointF p) const;  // 0 from, 1 to, 2 the curve, or -1
    int reshaping_ = -1, reshape_ = -1;  // during the drag: the arrow, and its handle
    QRectF scaleBox_;
    QPointF pressPos_, curPos_;
    QPointF pressRaw_;  // where the mouse went down, before an orbital snaps pressPos_ to its atom
    QPolygonF lasso_;   // an Alt-drag selection's loop; empty for the rectangle
    bool shift_ = false;   // held during the drag: free bond angle, or move along one axis
    bool expand_ = false;  // Ctrl during a ring drag: size the ring (non-aromatic only)
    int pressAtom_ = -1;
    Document beforeDrag_;
    QPoint panLast_;
};
