// SPDX-License-Identifier: GPL-3.0-or-later
#include "printout.h"

#include <QBuffer>
#include <QImage>
#include <QPainter>

#ifdef HAVE_QTPDF
#include <QPdfDocument>
#include <QPdfSelection>
#endif

using namespace Qt::StringLiterals;

namespace Printout {

bool available()
{
#ifdef HAVE_QTPDF
    return true;
#else
    return false;
#endif
}

int pageCount(const QString &pdfPath)
{
#ifdef HAVE_QTPDF
    QPdfDocument doc;
    if (doc.load(pdfPath) != QPdfDocument::Error::None)
        return 0;
    return doc.pageCount();
#else
    Q_UNUSED(pdfPath)
    return 0;
#endif
}

QList<Page> render(const QString &pdfPath, int widthPx, int maxPages, const std::function<bool(int, int)> &progress,
                   QString *error)
{
    QList<Page> out;
#ifdef HAVE_QTPDF
    QPdfDocument doc;
    const auto err = doc.load(pdfPath);
    if (err != QPdfDocument::Error::None) {
        if (error)
            *error = err == QPdfDocument::Error::IncorrectPassword ? u"The PDF is password-protected"_s
                                                                   : u"Not a readable PDF"_s;
        return out;
    }
    const int total = std::min(doc.pageCount(), std::max(1, maxPages));
    for (int i = 0; i < total; ++i) {
        if (progress && !progress(i, total))
            return {};
        const QSizeF pt = doc.pagePointSize(i);
        if (pt.isEmpty())
            continue;
        const QSize px(widthPx, std::max(1, int(std::round(widthPx * pt.height() / pt.width()))));
        QImage img = doc.render(i, px);
        if (img.isNull())
            continue;
        // paper is white, also where the PDF leaves it transparent
        QImage paper(img.size(), QImage::Format_RGB32);
        paper.fill(Qt::white);
        {
            QPainter p(&paper);
            p.drawImage(0, 0, img);
        }
        Page page;
        QBuffer buf(&page.png);
        buf.open(QIODevice::WriteOnly);
        paper.save(&buf, "PNG");
        page.size = paper.size();
        page.text = doc.getAllText(i).text().trimmed();
        out << page;
    }
    if (progress)
        progress(total, total);
#else
    Q_UNUSED(pdfPath)
    Q_UNUSED(widthPx)
    Q_UNUSED(maxPages)
    Q_UNUSED(progress)
    if (error)
        *error = u"This build of Dormer can't read PDFs"_s;
#endif
    return out;
}

}
