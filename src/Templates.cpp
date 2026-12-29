#include "Templates.h"
#include "Chem.h"
#include "Edit.h"
#include "Render.h"

#include <QtMath>

#include <QDir>
#include <QObject>
#include <QFile>
#include <QRegularExpression>
#include <QStandardPaths>

namespace {

// A drawing in bond lengths: x right, y down.
struct Sketch {
    Document d;
    int atom(double x, double y, const QString& label = "C") {
        const int i = d.addAtom(QPointF(x, y) * kBondLength);
        if (label != "C") edit::applyLabel(d, i, label);
        return i;
    }
    void bond(int a, int b, BondStereo s = BondStereo::None, int order = 1) { d.bonds.push_back({a, b, order, s}); }
};

// Haworth: the flattened ring, front edge bold; `up[k]` is ring atom k's substituent
// straight up (true) or down, "" for none. Ring atom 0 is the ring O at the back.
Document haworth(const std::vector<QPointF>& ring, const std::vector<std::pair<QString, bool>>& subs) {
    Sketch s;
    std::vector<int> ids;
    for (size_t k = 0; k < ring.size(); ++k) ids.push_back(s.atom(ring[k].x(), ring[k].y(), k == 0 ? "O" : "C"));
    for (size_t k = 0; k < ids.size(); ++k) {
        const QPointF a = ring[k], b = ring[(k + 1) % ring.size()];
        const bool front = a.y() + b.y() > 0;  // the half nearer the viewer
        s.bond(ids[k], ids[(k + 1) % ids.size()], front ? BondStereo::Bold : BondStereo::None);
    }
    for (size_t k = 0; k < subs.size(); ++k) {
        const auto& [label, up] = subs[k];
        if (label.isEmpty()) continue;
        // Up from the front edge stays short, so its label sits inside the ring.
        const double y = ring[k].y() + (up ? (ring[k].y() > 0.1 ? -0.5 : -0.75) : 0.75);
        if (label == "CH2OH") {  // drawn out, so its C sits on the vertical
            const int c = s.atom(ring[k].x(), y);
            s.bond(ids[k], c);
            s.bond(c, s.atom(ring[k].x() - 0.65, y - 0.4, "OH"));
        } else {
            s.bond(ids[k], s.atom(ring[k].x(), y, label));
        }
    }
    return s.d;
}

const std::vector<QPointF> kPyranose{{0.65, -0.45}, {1.3, 0}, {0.65, 0.45}, {-0.65, 0.45}, {-1.3, 0}, {-0.65, -0.45}};
const std::vector<QPointF> kFuranose{{0, -0.55}, {1.0, -0.1}, {0.65, 0.45}, {-0.65, 0.45}, {-1.0, -0.1}};

// Fischer: the carbon chain straight down; `right[k]` is centre k's OH on the right (H left) or left.
Document fischer(const QString& top, const std::vector<bool>& right, const QString& bottom) {
    Sketch s;
    int prev = s.atom(0, -1.0, top);
    double y = 0;
    for (bool r : right) {
        const int c = s.atom(0, y);
        s.bond(prev, c);
        s.bond(c, s.atom(r ? 1 : -1, y, "OH"));
        s.bond(c, s.atom(r ? -1 : 1, y, "H"));
        prev = c, y += 1;
    }
    s.bond(prev, s.atom(0, y, bottom));
    return s.d;
}

// Newman projections are drawings (no chemistry: the two carbons coincide).
Document newman(double backTurn, const QStringList& front, const QStringList& back) {
    Document d;
    const double r = 0.5 * kBondLength, L = 1.15 * kBondLength;
    d.arrows.push_back({{-r, -r}, {r, r}, ArrowKind::Ellipse});
    auto spoke = [&](double deg, double from, const QString& label) {
        const QPointF u(std::cos(qDegreesToRadians(deg)), -std::sin(qDegreesToRadians(deg)));
        d.arrows.push_back({u * from, u * L, ArrowKind::Line});
        const QPointF at = u * (L + 5.5);
        d.texts.push_back({at + QPointF(-2.9 * label.size(), 3.5), label});
    };
    for (int k = 0; k < 3; ++k) spoke(90 + 120 * k, 0, front[k]);
    for (int k = 0; k < 3; ++k) spoke(90 + backTurn + 120 * k, r, back[k]);
    return d;
}

// Crown ethers (#680): n oxygens evenly round the ring, each pair joined by a CH2CH2
// bridge that turns in at the oxygens. Every bond is one bond length, as in the standard
// drawing; the small radius difference comes from the ring closing on itself.
Document crown(int n) {
    Sketch s;
    const double step = 2 * M_PI / n, half = step / 2, turn = half / 3;
    const double rC = 0.5 / std::sin(turn);  // the C-C chord is one bond length
    const double away = half - turn;        // oxygens sit on the smaller circle inside the bridges
    const double rO = rC * std::cos(away) - std::sqrt(1 - std::pow(rC * std::sin(away), 2));
    std::vector<int> ring;
    for (int k = 0; k < n; ++k) {
        const double a = k * step;
        ring.push_back(s.atom(rO * std::cos(a), rO * std::sin(a), "O"));
        for (double b : {a + 2 * turn, a + 4 * turn}) ring.push_back(s.atom(rC * std::cos(b), rC * std::sin(b)));
    }
    for (size_t i = 0; i < ring.size(); ++i) s.bond(ring[i], ring[(i + 1) % ring.size()]);
    return s.d;
}

// A TLC plate (#506): starting material, co-spot and product lanes, its parts one group so it moves
// as one (Ctrl/Cmd+click a spot or the front to move it alone, and its Rf follows).
Document tlcPlate() {
    Document d;
    const double L = kBondLength, w = 7.2 * L, h = 9 * L, base = h - 1.3 * L, front = 0.9 * L;
    Arrow plate{{0, 0}, {w, h}, ArrowKind::Box};
    plate.plate = true;
    d.arrows.push_back(plate);
    d.arrows.push_back({{0, base}, {w, base}, ArrowKind::Line});
    d.arrows.push_back({{0, front}, {w, front}, ArrowKind::Line, 0, {}, true});
    const QString lanes[] = {"SM", "Co", "P"};
    const std::vector<double> spots[] = {{0.62}, {0.62, 0.31}, {0.31}};
    for (int k = 0; k < 3; ++k) {
        const double x = (k + 0.3) * w / 3;  // left of centre, leaving room for the Rf
        for (double rf : spots[k]) {
            const QPointF c(x, base - rf * (base - front)), half(0.32 * L, 0.22 * L);
            Arrow spot{c - half, c + half, ArrowKind::Ellipse};
            spot.filled = true;
            d.arrows.push_back(spot);
        }
        d.texts.push_back({{x - 0.3 * L * lanes[k].size(), h + 1.0 * L}, lanes[k], 0.8});
    }
    for (auto& a : d.arrows) a.group = 0;
    for (auto& t : d.texts) t.group = 0;
    edit::syncPlates(d);
    return d;
}

}  // namespace

Document templateDocument(const Template& t) {
    if (t.draw) return t.draw();
    auto doc = chem::fromSmiles(t.smiles.toStdString());
    return doc ? *doc : Document{};
}

// Structures from PubChem (isomeric SMILES), laid out by RDKit when inserted;
// projections drawn out, with their stereo checked against PubChem's SMILES.
const std::vector<Template>& builtinTemplates() {
    static const std::vector<Template> t{
        {"Amino acids", "Glycine", "C(C(=O)O)N"},
        {"Amino acids", "L-Alanine", "C[C@@H](C(=O)O)N"},
        {"Amino acids", "L-Valine", "CC(C)[C@@H](C(=O)O)N"},
        {"Amino acids", "L-Leucine", "CC(C)C[C@@H](C(=O)O)N"},
        {"Amino acids", "L-Isoleucine", "CC[C@H](C)[C@@H](C(=O)O)N"},
        {"Amino acids", "L-Proline", "C1C[C@H](NC1)C(=O)O"},
        {"Amino acids", "L-Phenylalanine", "C1=CC=C(C=C1)C[C@@H](C(=O)O)N"},
        {"Amino acids", "L-Tryptophan", "C1=CC=C2C(=C1)C(=CN2)C[C@@H](C(=O)O)N"},
        {"Amino acids", "L-Methionine", "CSCC[C@@H](C(=O)O)N"},
        {"Amino acids", "L-Serine", "C([C@@H](C(=O)O)N)O"},
        {"Amino acids", "L-Threonine", "C[C@H]([C@@H](C(=O)O)N)O"},
        {"Amino acids", "L-Cysteine", "C([C@@H](C(=O)O)N)S"},
        {"Amino acids", "L-Tyrosine", "C1=CC(=CC=C1C[C@@H](C(=O)O)N)O"},
        {"Amino acids", "L-Asparagine", "C([C@@H](C(=O)O)N)C(=O)N"},
        {"Amino acids", "L-Glutamine", "C(CC(=O)N)[C@@H](C(=O)O)N"},
        {"Amino acids", "L-Aspartic acid", "C([C@@H](C(=O)O)N)C(=O)O"},
        {"Amino acids", "L-Glutamic acid", "C(CC(=O)O)[C@@H](C(=O)O)N"},
        {"Amino acids", "L-Lysine", "C(CCN)C[C@@H](C(=O)O)N"},
        {"Amino acids", "L-Arginine", "C(C[C@@H](C(=O)O)N)CN=C(N)N"},
        {"Amino acids", "L-Histidine", "C1=C(NC=N1)C[C@@H](C(=O)O)N"},
        {"Sugars", "β-D-Glucopyranose", "C([C@@H]1[C@H]([C@@H]([C@H]([C@@H](O1)O)O)O)O)O"},
        {"Sugars", "α-D-Glucopyranose", "C([C@@H]1[C@H]([C@@H]([C@H]([C@H](O1)O)O)O)O)O"},
        {"Sugars", "β-D-Galactopyranose", "C([C@@H]1[C@@H]([C@@H]([C@H]([C@@H](O1)O)O)O)O)O"},
        {"Sugars", "α-D-Mannopyranose", "C([C@@H]1[C@H]([C@@H]([C@@H]([C@H](O1)O)O)O)O)O"},
        {"Sugars", "β-D-Fructofuranose", "C([C@@H]1[C@H]([C@@H]([C@](O1)(CO)O)O)O)O"},
        {"Sugars", "β-D-Ribofuranose", "C([C@@H]1[C@H]([C@H]([C@@H](O1)O)O)O)O"},
        {"Sugars", "2-Deoxy-β-D-ribofuranose", "C1[C@@H]([C@H](O[C@H]1O)CO)O"},
        {"Sugars", "Sucrose", "C([C@@H]1[C@H]([C@@H]([C@H]([C@H](O1)O[C@]2([C@H]([C@@H]([C@H](O2)CO)O)O)CO)O)O)O)O"},
        {"Nucleobases", "Adenine", "C1=NC2=NC=NC(=C2N1)N"},
        {"Nucleobases", "Guanine", "C1=NC2=C(N1)C(=O)NC(=N2)N"},
        {"Nucleobases", "Cytosine", "C1=C(NC(=O)N=C1)N"},
        {"Nucleobases", "Thymine", "CC1=CNC(=O)NC1=O"},
        {"Nucleobases", "Uracil", "C1=CNC(=O)NC1=O"},
        {"Rings and scaffolds", "Naphthalene", "C1=CC=C2C=CC=CC2=C1"},
        {"Rings and scaffolds", "Anthracene", "C1=CC=C2C=C3C=CC=CC3=CC2=C1"},
        {"Rings and scaffolds", "Phenanthrene", "C1=CC=C2C(=C1)C=CC3=CC=CC=C32"},
        {"Rings and scaffolds", "Indole", "C1=CC=C2C(=C1)C=CN2"},
        {"Rings and scaffolds", "Quinoline", "C1=CC=C2C(=C1)C=CC=N2"},
        {"Rings and scaffolds", "Isoquinoline", "C1=CC=C2C=NC=CC2=C1"},
        {"Rings and scaffolds", "Purine", "C1=C2C(=NC=N1)N=CN2"},
        {"Rings and scaffolds", "Pyrimidine", "C1=CN=CN=C1"},
        {"Rings and scaffolds", "Pyridine", "C1=CC=NC=C1"},
        {"Rings and scaffolds", "Furan", "C1=COC=C1"},
        {"Rings and scaffolds", "Thiophene", "C1=CSC=C1"},
        {"Rings and scaffolds", "Pyrrole", "C1=CNC=C1"},
        {"Rings and scaffolds", "Imidazole", "C1=CN=CN1"},
        {"Rings and scaffolds", "Morpholine", "C1COCCN1"},
        {"Rings and scaffolds", "Piperidine", "C1CCNCC1"},
        {"Rings and scaffolds", "Piperazine", "C1CNCCN1"},
        {"Rings and scaffolds", "Adamantane", "C1C2CC3CC1CC(C2)C3"},
        {"Rings and scaffolds", "Norbornane", "C1CC2CCC1C2"},
        {"Rings and scaffolds", "Bicyclo[2.2.2]octane", "C1CC2CCC1CC2"},
        {"Rings and scaffolds", "Cubane", "C12C3C4C1C5C2C3C45"},
        {"Rings and scaffolds", "Steroid core (gonane)", "C1CCC2CC[C@H]3[C@@H]4CCC[C@H]4CC[C@@H]3[C@H]2C1"},
        {"Rings and scaffolds", "Porphine", "C1=CC2=CC3=CC=C(N3)C=C4C=CC(=N4)C=C5C=CC(=N5)C=C1N2"},
        {"Rings and scaffolds", "18-Crown-6", "C1COCCOCCOCCOCCOCCO1", [] { return crown(6); }},
        {"Rings and scaffolds", "β-Lactam (azetidin-2-one)", "C1CNC1=O"},
        {"Heterocycles", "Pyrazole", "C1=CNN=C1"},
        {"Heterocycles", "Oxazole", "C1=COC=N1"},
        {"Heterocycles", "Isoxazole", "C1=CON=C1"},
        {"Heterocycles", "Thiazole", "C1=CSC=N1"},
        {"Heterocycles", "Pyrazine", "C1=CN=CC=N1"},
        {"Heterocycles", "Pyridazine", "C1=CC=NN=C1"},
        {"Heterocycles", "1H-1,2,4-triazole", "C1=NC=NN1"},
        {"Heterocycles", "Benzofuran", "C1=CC=C2C(=C1)C=CO2"},
        {"Heterocycles", "Benzothiazole", "C1=CC=C2C(=C1)N=CS2"},
        {"Heterocycles", "Pyrrolidine", "C1CCNC1"},
        {"Macrocycles", "12-Crown-4", "C1COCCOCCOCCO1", [] { return crown(4); }},
        {"Macrocycles", "15-Crown-5", "C1COCCOCCOCCOCCO1", [] { return crown(5); }},
        {"Macrocycles", "Cyclen", "C1CNCCNCCNCCN1"},
        {"Macrocycles", "Cyclam", "C1CNCCNCCCNCCNC1"},
        {"Ligands", "2,2'-Bipyridine", "C1=CC=NC(=C1)C2=CC=CC=N2"},
        {"Ligands", "1,10-Phenanthroline", "C1=CC2=C(C3=C(C=CC=N3)C=C2)N=C1"},
        {"Ligands", "Triphenylphosphine", "C1=CC=C(C=C1)P(C2=CC=CC=C2)C3=CC=CC=C3"},
        {"Ligands", "1,2-Bis(diphenylphosphino)ethane (dppe)", "C1=CC=C(C=C1)P(CCP(C2=CC=CC=C2)C3=CC=CC=C3)C4=CC=CC=C4"},
        {"Ligands", "Ethylenediamine", "C(CN)N"},
        {"Ligands", "Acetylacetone", "CC(=O)CC(=O)C"},
        {"Reagents", "4-Dimethylaminopyridine (DMAP)", "CN(C)C1=CC=NC=C1"},
        {"Reagents", "Triethylamine", "CCN(CC)CC"},
        {"Reagents", "N,N′-Dicyclohexylcarbodiimide (DCC)", "C1CCC(CC1)N=C=NC2CCCCC2"},
        {"Reagents", "1,1′-Carbonyldiimidazole (CDI)", "C1=CN(C=N1)C(=O)N2C=CN=C2"},
        {"Projections", "Haworth: β-D-glucopyranose", "C([C@@H]1[C@H]([C@@H]([C@H]([C@@H](O1)O)O)O)O)O",
         [] { return haworth(kPyranose, {{"", false}, {"OH", true}, {"OH", false}, {"OH", true}, {"OH", false}, {"CH2OH", true}}); }},
        {"Projections", "Haworth: α-D-glucopyranose", "C([C@@H]1[C@H]([C@@H]([C@H]([C@H](O1)O)O)O)O)O",
         [] { return haworth(kPyranose, {{"", false}, {"OH", false}, {"OH", false}, {"OH", true}, {"OH", false}, {"CH2OH", true}}); }},
        {"Projections", "Haworth: β-D-ribofuranose", "C([C@@H]1[C@H]([C@H]([C@@H](O1)O)O)O)O",
         [] { return haworth(kFuranose, {{"", false}, {"OH", true}, {"OH", false}, {"OH", false}, {"CH2OH", true}}); }},
        {"Projections", "Fischer: D-glucose", "C([C@H]([C@H]([C@@H]([C@H](C=O)O)O)O)O)O",
         [] { return fischer("CHO", {true, false, true, true}, "CH2OH"); }},
        {"Projections", "Fischer: D-glyceraldehyde", "C([C@H](C=O)O)O", [] { return fischer("CHO", {true}, "CH2OH"); }},
        {"Projections", "Newman: butane, anti (staggered)", "",
         [] { return newman(60, {"CH3", "H", "H"}, {"H", "CH3", "H"}); }},
        {"Projections", "Newman: ethane, eclipsed", "", [] { return newman(24, {"H", "H", "H"}, {"H", "H", "H"}); }},
        {"Lab", "TLC plate", "", tlcPlate},
    };
    return t;
}

static QString userDir() { return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/templates"; }

std::vector<std::pair<QString, Document>> userTemplates() {
    std::vector<std::pair<QString, Document>> out;
    for (const QFileInfo& f : QDir(userDir()).entryInfoList({"*.penz"}, QDir::Files | QDir::Hidden, QDir::Name)) {  // a name may start with a dot
        QFile file(f.filePath());
        if (!file.open(QIODevice::ReadOnly)) continue;
        if (auto doc = Document::fromJson(file.readAll()); doc && !doc->empty()) out.push_back({f.completeBaseName(), *doc});
    }
    return out;
}

bool saveUserTemplate(const QString& name, const Document& doc) {
    QString safe = name.trimmed();
    safe.replace(QRegularExpression(R"([/\\:*?"<>|])"), "-");
    if (safe.isEmpty() || doc.empty() || !QDir().mkpath(userDir())) return false;
    return writeWhole(userDir() + "/" + safe + ".penz", doc.toJson());
}

bool removeUserTemplate(const QString& name) { return QFile::remove(userDir() + "/" + name + ".penz"); }

// Welcome screen examples, drawn fresh so they always match the current layout code.
std::vector<std::pair<QString, Document>> exampleDocuments() {
    std::vector<std::pair<QString, Document>> out;
    if (auto aspirin = chem::fromSmiles("CC(=O)Oc1ccccc1C(=O)O")) out.push_back({QObject::tr("Aspirin"), *aspirin});
    // Aspirin from salicylic acid (acetic anhydride, acid catalyst).
    if (auto scheme = chem::fromReactionSmiles("OC(=O)c1ccccc1O>>CC(=O)Oc1ccccc1C(=O)O")) {
        for (const auto& a : scheme->arrows)
            if (a.kind == ArrowKind::Reaction)
                scheme->texts.push_back({(a.from + a.to) / 2 + QPointF(-26, -8), "Ac2O, H2SO4"});
        out.push_back({QObject::tr("Reaction scheme"), *scheme});
    }
    // Nucleophilic addition: hydroxide attacks the carbonyl carbon, the C=O π bond moves to oxygen.
    auto oh = chem::fromSmiles("[OH-]"), acetone = chem::fromSmiles("CC(C)=O");
    if (oh && acetone && acetone->atoms.size() == 4) {
        Document m = *acetone;
        const QPointF c = m.atoms[1].pos, o = m.atoms[3].pos;
        // Turn it so the C=O points straight up.
        const double turn = -M_PI / 2 - std::atan2(o.y() - c.y(), o.x() - c.x());
        for (auto& a : m.atoms) {
            const QPointF d = a.pos - c;
            a.pos = c + QPointF(d.x() * std::cos(turn) - d.y() * std::sin(turn), d.x() * std::sin(turn) + d.y() * std::cos(turn));
        }
        const QPointF top = m.atoms[3].pos, nu = c + QPointF(-2.4 * kBondLength, 0);
        Document nuc = *oh;
        m.append(nuc, nu - nuc.atoms[0].pos);
        m.arrows.push_back({nu + QPointF(4, -9), c + QPointF(-5, -2), ArrowKind::Reaction, 12});
        m.arrows.push_back({(c + top) / 2 + QPointF(4, 5), top + QPointF(10, -5), ArrowKind::Reaction, -7});
        m.arrows[0].fromAt = {4, -1}, m.arrows[0].toAt = {1, -1};  // they move with the atoms and bond they're drawn on
        m.arrows[1].fromAt = {1, 3}, m.arrows[1].toAt = {3, -1};
        out.push_back({QObject::tr("Mechanism"), m});
    }
    return out;
}
