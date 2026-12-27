#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <vector>

// The app's only network use, always on the user's say-so: PubChem lookups, and
// the check for a newer release (by hand, or weekly if they turn it on).
namespace online {
// The latest release's version tag (e.g. "v0.9.0") and page, from GitHub's API JSON.
struct Release {
    QString tag, url;
};
QUrl latestReleaseUrl();
Release parseRelease(const QByteArray& json);
bool isNewer(const QString& tag, const QString& current);  // "v0.9.0" vs "0.8.0"
// One release's section of CHANGELOG.md (its "## 0.9.0 (date)" heading to the next); empty if none.
QString releaseNotes(const QString& changelog, const QString& version);
// A section split for What's New: "- **Title**: detail <!-- icon: name -->" bullets are
// highlights; other bullets are the smaller changes, as plain text.
struct Highlight {
    QString icon, title, detail;
};
struct ReleaseNotes {
    std::vector<Highlight> highlights;
    QStringList others;
};
ReleaseNotes parseReleaseNotes(const QString& section);
}  // namespace online

// Optional online lookups against PubChem, only when the user asks for one.
// Only compounds PubChem already knows resolve; a local namer (OPSIN
// needs a JVM, STOUT an ML runtime) would lift that, at a heavy dependency cost.
namespace pubchem {

QUrl nameToSmilesUrl(const QString& name);
// POSTed with smilesToNameForm: SMILES can hold '/' and '#', which a URL path can't.
QUrl smilesToNameUrl();
QByteArray smilesToNameForm(const QString& smiles);
// The first record's `key` from a PUG REST property table; empty when absent.
QString property(const QByteArray& json, const QString& key);
// Blocking GET, or POST of `form`, of `url`'s `key`; empty with `error` set on failure, or after `timeout` ms.
QString fetch(const QUrl& url, const QString& key, QString* error, const QByteArray& form = {}, int timeout = 15000);

}  // namespace pubchem
