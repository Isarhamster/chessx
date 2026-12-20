#ifndef VIDEOWIDGET_H
#define VIDEOWIDGET_H

#include <QWidget>

namespace Ui {
class VideoWidget;
}

class VideoWidget : public QWidget
{
    Q_OBJECT

public:
    explicit VideoWidget(QWidget *parent = nullptr);
    ~VideoWidget();

signals:
    void playbackRequested(const QString& path);

private slots:
    void on_videoList_activated(const QModelIndex &index);
    void on_videoList_customContextMenuRequested(const QPoint &pos);

private:
    Ui::VideoWidget *ui;
    virtual void keyPressEvent(QKeyEvent *event) override;
};

#endif // VIDEOWIDGET_H
