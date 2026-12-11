// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#pragma once

#include <QHash>
#include <QPixmap>
#include <QStyledItemDelegate>

class LauncherItemDelegate : public QStyledItemDelegate
{
    Q_OBJECT
public:
    explicit LauncherItemDelegate(QObject* parent = nullptr);

    void paint(QPainter* painter,
               const QStyleOptionViewItem& option,
               const QModelIndex& index) const override;

    QSize sizeHint(const QStyleOptionViewItem& option,
                   const QModelIndex& index) const override;

private:
    // Smoothly-scaled icon pixmaps keyed by "iconCacheKey:physWxphysH".
    // mutable because paint() is const but populating the cache is its job.
    mutable QHash<QString, QPixmap> m_iconCache;
};
