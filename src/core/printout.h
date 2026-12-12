// SPDX-License-Identifier: GPL-3.0-or-later
// File printouts: a PDF's pages as pictures (plus each page's text, for search), like OneNote's "File Printout".
// Rendering uses Qt PDF; built without it, available() is false and nothing renders.
#pragma once
#include <QByteArray>
#include <QList>
#include <QSize>
#include <QString>
#include <functional>

namespace Printout {
struct Page {
    QByteArray png;
    QSize size;   // pixels
    QString text; // the page's text layer (empty for scans)
};
bool available();
// Renders every page (up to maxPages) `widthPx` wide. `progress(done, total)` may be called from this thread;
// returning false from it cancels. Error text goes to *error.
QList<Page> render(const QString &pdfPath, int widthPx, int maxPages,
                   const std::function<bool(int, int)> &progress = {}, QString *error = nullptr);
int pageCount(const QString &pdfPath);
}
