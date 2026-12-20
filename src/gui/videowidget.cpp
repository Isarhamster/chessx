#include "videowidget.h"
#include "ui_videowidget.h"
#include <QEvent>
#include <QModelIndex>
#include <QModelIndexList>
#include <QtGui/qevent.h>

VideoWidget::VideoWidget(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::VideoWidget)
{
    ui->setupUi(this);
}

VideoWidget::~VideoWidget()
{
    delete ui;
}

void VideoWidget::on_videoList_activated(const QModelIndex &index)
{
    if (index.isValid())
    {
        emit playbackRequested(ui->videoList->model()->data(index, Qt::DisplayRole).toString());
    }
}


void VideoWidget::on_videoList_customContextMenuRequested(const QPoint &pos)
{
    // TODO: Allow deletion of items
}

void VideoWidget::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Delete) {
        QModelIndexList selectedIndexes = ui->videoList->selectionModel()->selectedIndexes();

        if (!selectedIndexes.isEmpty()) {
            // Collect unique rows
            QList<int> rows;
            for (const QModelIndex &index : selectedIndexes) {
                if (!rows.contains(index.row())) {
                    rows.append(index.row());
                }
            }

            // Sort rows in descending order to avoid index shifting bugs
            std::sort(rows.begin(), rows.end(), std::greater<int>());

            QAbstractItemModel *model = ui->videoList->model();
            for (int row : rows) {
                model->removeRow(row);
            }

            event->accept();
            return;
        }
    }
    QWidget::keyPressEvent(event);
}