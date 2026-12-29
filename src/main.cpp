#include "Canvas.h"
#include "Chem.h"
#include "MainWindow.h"
#include "Styles.h"
#include "Version.h"
#ifdef Q_OS_WIN
#include "OleServer.h"
#endif

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

using chem::Record;

// A folder isn't one: it may share its name with a SMILES (CCO).
bool isFile(const QString& in) { return QFileInfo::exists(in) && !QFileInfo(in).isDir(); }

// A mistyped path (it names a structure file that isn't there), not a SMILES string.
bool missingFile(const QString& in) {
    static const QRegularExpression file("\\.(smi|sdf|inchi|mol|penz|rxn|rdf|cdxml|cdx|svg|png|pdf)$", QRegularExpression::CaseInsensitiveOption);
    return !QFileInfo::exists(in) && file.match(in).hasMatch();
}

// One input: a SMILES string (a peptide sequence with --peptide), a multi-record file (SDF, .smi,
// .inchi) or any single file Penzene opens.
std::vector<Record> records(const QString& in, bool peptide) {
    const QFileInfo info(in);
    if (!isFile(in)) {
        const std::string text = in.toStdString();
        return {{"structure", peptide ? chem::fromSequence(in) : chem::isReactionSmiles(text) ? chem::fromReactionSmiles(text) : chem::fromSmiles(text)}};
    }
    const QString ext = info.suffix().toLower();
    if (ext == "smi" || ext == "sdf" || ext == "inchi") return chem::readRecords(in);
    QStringList pages;
    std::vector<Record> one{{info.completeBaseName(), chem::readFile(in, &pages)}};
    if (!pages.isEmpty())
        std::fprintf(stderr, "penzene: read only the first page of %s, not %s\n", qPrintable(in), qPrintable(pages.join(", ")));
    return one;
}

// penzene --render IN [IN...] (OUT | --out DIR) [--format svg|png|pdf] [--drawing-style NAME] [--clean]
int render(const QStringList& args) {
    QCommandLineParser p;
    p.addOption({"render", "Render structures without opening a window."});
    p.addOption({{"o", "out"}, "Directory for the rendered files.", "dir"});
    p.addOption({"format", "svg, png or pdf (default svg) when writing to --out.", "ext", "svg"});
    // Not --style: QApplication claims that for widget styles.
    p.addOption({"drawing-style", "Built-in or saved user drawing style name.", "name"});
    p.addOption({"clean", "Lay out each structure afresh with RDKit."});
    p.addOption({"peptide", "Read inputs that aren't files as peptide sequences (GFLS or Gly-Phe-Leu-Ser)."});
    p.addPositionalArgument("inputs", "SMILES, .smi, .sdf, .inchi, .mol, .penz or .cdxml");
    if (!p.parse(args)) {
        std::fprintf(stderr, "penzene: %s\n", qPrintable(p.errorText()));
        return 2;
    }
    QStringList inputs = p.positionalArguments();
    QString single;  // legacy form: penzene --render IN OUT.ext
    if (!p.isSet("out") && inputs.size() == 2) single = inputs.takeLast();
    if (inputs.isEmpty() || (!p.isSet("out") && single.isEmpty())) {
        std::fprintf(stderr, "usage: penzene --render IN... (OUT.svg|png|pdf | --out DIR) "
                             "[--format svg|png|pdf] [--drawing-style NAME] [--clean] [--peptide]\n");
        return 2;
    }
    if (p.isSet("drawing-style")) {
        const auto& styles = drawingStyles();
        if (std::none_of(styles.begin(), styles.end(), [&](const DrawingStyle& d) { return d.name == p.value("drawing-style"); })) {
            QStringList names;
            for (const auto& d : styles) names << d.name;
            std::fprintf(stderr, "penzene: no drawing style \"%s\"; choose from %s\n", qPrintable(p.value("drawing-style")),
                         qPrintable(names.join(", ")));
            return 2;
        }
    }
    const QString format = p.value("format").toLower();
    if (p.isSet("out") && !QSet<QString>{"svg", "png", "pdf"}.contains(format)) {
        std::fprintf(stderr, "penzene: no format \"%s\"; choose svg, png or pdf\n", qPrintable(p.value("format")));
        return 2;
    }
    if (p.isSet("out")) QDir().mkpath(p.value("out"));
    int failed = 0;
    QSet<QString> used;
    for (const QString& in : inputs) {
        if (missingFile(in)) {
            std::fprintf(stderr, "penzene: no such file %s\n", qPrintable(in));
            ++failed;
            continue;
        }
        std::vector<Record> list = records(in, p.isSet("peptide"));
        if (!single.isEmpty() && isFile(in)) {  // one output file: every record in a grid, as Open lays it out (#320)
            const int before = failed;
            for (const auto& r : list)
                if (!r.doc) std::fprintf(stderr, "penzene: could not read %s\n", qPrintable(r.name)), ++failed;  // #363
            list = {{QFileInfo(in).completeBaseName(), chem::readFile(in)}};
            if (!list[0].doc && failed > before) continue;  // said already
        }
        for (auto& [name, doc] : list) {
            QString path = single;
            if (path.isEmpty()) {
                const QString safe = QString(name).replace(QRegularExpression("[^A-Za-z0-9._-]+"), "_");
                QString stem = safe;
                for (int k = 2; used.contains(stem.toLower()); ++k) stem = safe + QString("-%1").arg(k);
                used.insert(stem.toLower());  // Sample and SAMPLE are one file on macOS and Windows (#493)
                path = QDir(p.value("out")).filePath(stem + "." + format);
            }
            if (doc && p.isSet("clean")) doc = chem::clean2D(*doc);
            if (doc && p.isSet("drawing-style")) applyDrawingStyle(*doc, p.value("drawing-style"));
            if (!doc || !exportDocument(*doc, path)) {
                if (doc)  // readable: the output is what failed (a missing folder, an extension that isn't svg, png or pdf)
                    std::fprintf(stderr, "penzene: could not write %s\n", qPrintable(path));
                else
                    std::fprintf(stderr, "penzene: could not read %s\n", qPrintable(name));
                ++failed;
            } else {
                std::printf("%s\n", qPrintable(path));  // one line per file, for scripts
            }
        }
    }
    return failed ? 1 : 0;
}

// penzene --descriptors IN... [--columns a,b,...] [--out FILE.csv]
int descriptors(const QStringList& args) {
    QCommandLineParser p;
    p.addOption({"descriptors", "Write descriptors as CSV, one row per structure."});
    p.addOption({{"o", "out"}, "CSV file to write (default: standard output).", "file"});
    p.addOption({"columns", "Columns to write, comma-separated, in order (default: all).", "list"});
    p.addOption({"peptide", "Read inputs that aren't files as peptide sequences (GFLS or Gly-Phe-Leu-Ser)."});
    p.addPositionalArgument("inputs", "SMILES, .smi, .sdf, .inchi, .mol, .penz or .cdxml");
    if (!p.parse(args) || p.positionalArguments().isEmpty()) {
        std::fprintf(stderr, "usage: penzene --descriptors IN... [--columns a,b,...] [--out FILE.csv] [--peptide]\n");
        return 2;
    }
    const QStringList columns = p.value("columns").split(',', Qt::SkipEmptyParts);
    for (const QString& c : columns)
        if (!chem::descriptorColumns().contains(c)) {
            std::fprintf(stderr, "penzene: no column \"%s\"; choose from %s\n", qPrintable(c),
                         qPrintable(chem::descriptorColumns().join(',')));
            return 2;
        }
    std::vector<Record> all;
    int missing = 0;
    for (const QString& in : p.positionalArguments()) {
        if (missingFile(in)) {
            std::fprintf(stderr, "penzene: no such file %s\n", qPrintable(in));
            ++missing;
            continue;
        }
        for (auto& r : records(in, p.isSet("peptide"))) all.push_back(std::move(r));
    }
    const std::string csv = chem::descriptorsCsv(all, columns);
    if (!p.isSet("out")) return std::fwrite(csv.data(), 1, csv.size(), stdout) == csv.size() && !missing ? 0 : 1;
    if (!writeWhole(p.value("out"), QByteArray::fromStdString(csv))) {
        std::fprintf(stderr, "penzene: could not write %s\n", qPrintable(p.value("out")));
        return 1;
    }
    return missing ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i)
        if (!std::strcmp(argv[i], "--version")) {
            std::printf("penzene %s\n", penzeneBuild);
            return 0;
        } else if (!std::strcmp(argv[i], "--help") || !std::strcmp(argv[i], "-h")) {
            std::printf("usage: penzene [FILE]\n"
                        "       penzene --render IN... (OUT.svg|png|pdf | --out DIR) "
                        "[--format svg|png|pdf] [--drawing-style NAME] [--clean] [--peptide]\n"
                        "       penzene --descriptors IN... [--columns a,b,...] [--out FILE.csv] [--peptide]\n"
                        "       penzene --version\n");
            return 0;
        }
    // In an AppImage, conda's Qt doesn't find the bundled plugins on its own.
    if (const char* appdir = std::getenv("APPDIR"); appdir && !std::getenv("QT_PLUGIN_PATH"))
        qputenv("QT_PLUGIN_PATH", QByteArray(appdir) + "/usr/plugins");
    QApplication app(argc, argv);
    if (argc > 1 && !std::strcmp(argv[1], "--render")) return render(app.arguments());
    if (argc > 1 && !std::strcmp(argv[1], "--descriptors")) return descriptors(app.arguments());
    QApplication::setApplicationName("Penzene");
    QApplication::setOrganizationName("Penzene");
    QApplication::setWindowIcon(QIcon(":/logo.svg"));
    QApplication::setStyle(themedStyle());
    MainWindow::installTranslations(QSettings().value("language").toString());  // Preferences → Language
#ifdef Q_OS_WIN
    // Started by OLE to edit a drawing embedded in Word or PowerPoint (#229): shown when asked.
    if (const QString arg = app.arguments().value(1);
        !arg.compare("-Embedding", Qt::CaseInsensitive) || !arg.compare("/Embedding", Qt::CaseInsensitive)) {
        MainWindow w;
        return ole::serve(w);
    }
#endif
    MainWindow w;
    if (argc == 2) w.openFile(app.arguments().value(1));
    w.show();
    w.offerRecovery();  // after a crash, the last unsaved drawing
    w.maybeCheckForUpdates();  // only if turned on in Preferences
    return app.exec();
}
