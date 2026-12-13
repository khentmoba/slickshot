#pragma once

#define HISTORYPIXMAP_MAX_PREVIEW_WIDTH 250
#define HISTORYPIXMAP_MAX_PREVIEW_HEIGHT 100

#include <QList>
#include <QPixmap>
#include <QString>

// Scales a pixmap down to the history preview box, preserving aspect.
// The int cross-products overflow for very large images, so they are
// widened to qint64 (History::save and the upload-history thumbnail both
// funnel through here so the two cannot drift apart again).
inline QPixmap scaleHistoryPreview(const QPixmap& pixmap)
{
    if (pixmap.isNull()) {
        return pixmap;
    }
    // Audit: scaledToHeight/Width scale up too, so a tiny capture becomes a
    // blurry upscaled preview (plus a wasted allocation/encode). Only scale
    // when the pixmap actually exceeds the preview box.
    const qint64 logicalW =
      qRound64(pixmap.width() / pixmap.devicePixelRatio());
    const qint64 logicalH =
      qRound64(pixmap.height() / pixmap.devicePixelRatio());
    if (logicalW <= HISTORYPIXMAP_MAX_PREVIEW_WIDTH &&
        logicalH <= HISTORYPIXMAP_MAX_PREVIEW_HEIGHT) {
        return pixmap;
    }
    if (static_cast<qint64>(pixmap.height()) *
          HISTORYPIXMAP_MAX_PREVIEW_WIDTH >=
        static_cast<qint64>(pixmap.width()) *
          HISTORYPIXMAP_MAX_PREVIEW_HEIGHT) {
        return pixmap.scaledToHeight(HISTORYPIXMAP_MAX_PREVIEW_HEIGHT,
                                     Qt::SmoothTransformation);
    }
    return pixmap.scaledToWidth(HISTORYPIXMAP_MAX_PREVIEW_WIDTH,
                                Qt::SmoothTransformation);
}

struct HistoryFileName
{
    QString file;
    QString token;
    QString type;
};

class History
{
public:
    History();

    void save(const QPixmap&, const QString&);
    const QList<QString>& history();
    const QString& path();

    const HistoryFileName& unpackFileName(const QString&);
    const QString& packFileName(const QString&, const QString&, const QString&);

private:
    QString m_historyPath;
    QList<QString> m_thumbs;

    // temporary variables
    QString m_packedFileName;
    HistoryFileName m_unpackedFileName;
};
