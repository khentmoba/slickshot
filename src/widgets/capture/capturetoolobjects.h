// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2021 Yurii Puchkov & Contributors

#pragma once

#include "tools/capturetool.h"

#include <QList>
#include <QPointer>

class CaptureToolObjects : public QObject
{
public:
    explicit CaptureToolObjects(QObject* parent = nullptr);
    ~CaptureToolObjects() override;
    QList<QPointer<CaptureTool>> captureToolObjects() const;
    void append(const QPointer<CaptureTool>& captureTool);
    void insert(int index, const QPointer<CaptureTool>& captureTool);
    bool move(int from, int to);
    void removeAt(int index);
    void clear();
    int size() const;
    int find(const QPoint& pos, QSize captureSize);
    // Cheap hover test: is any object near pos? Unlike find() this never
    // paints a patch, so it is safe to run on every mouse-move event.
    bool anyNear(const QPoint& pos) const;
    // Draws objects with index in [first, end) onto pixmap, in layer order.
    void composeRange(QPixmap& pixmap, int first, int end) const;
    QPointer<CaptureTool> at(int index);
    CaptureToolObjects& operator=(const CaptureToolObjects& other);

private:
    int findWithRadius(const QPoint& pos, QSize captureSize, int radius);

    // class members
    QList<QPointer<CaptureTool>> m_captureToolObjects;
};
