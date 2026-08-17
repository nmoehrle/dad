/*
 * Copyright (C) 2018, Nils Moehrle
 * All rights reserved.
 *
 * This software may be modified and distributed under the terms
 * of the BSD 3-Clause license. See the LICENSE.txt file for details.
 */

#include "backend.hpp"

#include <QApplication>
#include <QDrag>
#include <QLabel>
#include <QMimeData>
#include <QSizePolicy>
#include <QUrl>

namespace {

class Draggable : public QLabel
{
    QList<QUrl> urls;

    void mousePressEvent(QMouseEvent *event) override
    {
        Q_UNUSED(event);

        auto *drag = new QDrag(this);
        auto *mimeData = new QMimeData;

        mimeData->setUrls(urls);
        drag->setMimeData(mimeData);

        drag->exec();
    }

public:
    Draggable(QList<QUrl> urls, const QString &label, QWidget *parent = nullptr)
        : QLabel(label, parent), urls(std::move(urls))
    {
        this->setAlignment(Qt::AlignCenter);
        this->setContentsMargins(0, 0, 0, 0);
        this->setSizePolicy(QSizePolicy::MinimumExpanding, QSizePolicy::MinimumExpanding);
    }
};

} // namespace

int runBackend(int argc, char **argv, const FileSelection &selection)
{
    QApplication app(argc, argv);

    QList<QUrl> urls;
    for (const auto &path : selection.paths)
    {
        urls.append(QUrl::fromLocalFile(QString::fromStdString(path.string())));
    }

    Draggable draggable(urls, QString::fromStdString(selection.label));
    draggable.show();

    return app.exec();
}
