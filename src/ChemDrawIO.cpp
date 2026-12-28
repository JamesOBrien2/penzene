// Binary CDX ⇄ CDXML through Revvity's ChemDraw file library (third_party/chemdraw), so
// every platform reads and writes .cdx the same way: CDXML is what the rest of Penzene speaks.
#include "Chem.h"

#include "chemdraw/CDXMLParser.h"
#include "chemdraw/CDXStdObjects.h"

#include <RDGeneral/LocaleSwitcher.h>

#include <sstream>

namespace chem {

// The library reads and writes numbers with the C locale functions, which Qt sets to the system's: under a
// decimal comma "12.5 30" would read as 12 and 0.
QByteArray cdxToCdxml(const QByteArray& cdx) {
    const RDKit::Utils::LocaleSwitcher decimalPoints;
    try {
        std::istringstream in(std::string(cdx.constData(), size_t(cdx.size())), std::ios::binary);
        CDXistream input(in);
        std::unique_ptr<CDXDocument> doc(CDXReadDocFromStorage(input, true));
        if (!doc) return {};
        std::ostringstream out;
        out << kCDXML_HeaderString;
        XMLDataSink sink(out);
        doc->XMLWrite(sink);
        return QByteArray::fromStdString(out.str());
    } catch (...) {
        return {};
    }
}

QByteArray cdxmlToCdx(const QByteArray& cdxml) {
    const RDKit::Utils::LocaleSwitcher decimalPoints;
    try {
        CDXMLParser parser;
        if (parser.XML_Parse(cdxml.constData(), int(cdxml.size()), true) != XML_STATUS_OK) return {};
        std::unique_ptr<CDXDocument> doc = parser.ReleaseDocument();
        if (!doc) return {};
        std::ostringstream out(std::ios::binary);
        CDXostream sink(out);
        CDXWriteDocToStorage(doc.get(), sink);
        return QByteArray::fromStdString(out.str());
    } catch (...) {
        return {};
    }
}

}  // namespace chem
