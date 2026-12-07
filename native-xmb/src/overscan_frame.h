#pragma once
#include "overscan.h"
#include <QPalette>
#include <QResizeEvent>
#include <QWidget>
namespace xmb {
// The window's central widget when TV overscan is in use (audit/OVERSCAN.md): a black frame that holds the View and keeps it at
// the rectangle overscan::insetRect() gives. The View renders for its own (smaller) size, so every page, the clock bar,
// dialogs, the on-screen keyboard and the in-game bar shrink together, and mouse positions reach the View already in its own
// coordinates. At 0 % the View fills the frame exactly, as before.
class OverscanFrame final:public QWidget {
public:
    explicit OverscanFrame(QWidget* parent=nullptr):QWidget(parent) {
        QPalette black=palette();black.setColor(QPalette::Window,Qt::black);setPalette(black);setAutoFillBackground(true);
    }
    void setContent(QWidget* content) { content_=content;content->setParent(this);layoutContent(); }
    void setPercent(int percent) {
        percent=overscan::clampPercent(percent);
        if(percent==percent_)return;
        percent_=percent;layoutContent();
    }
    int percent() const { return percent_; }
protected:
    void resizeEvent(QResizeEvent* event) override { QWidget::resizeEvent(event);layoutContent(); }
private:
    void layoutContent() {
        if(!content_)return;
        const auto r=overscan::insetRect(width(),height(),percent_);
        content_->setGeometry(r.x,r.y,r.w,r.h);
    }
    QWidget* content_=nullptr;
    int percent_=0;
};
}
