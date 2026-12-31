#include "pages.h"
#include <QTabWidget>
#include <QEventLoop>

// USB test and packet inspection have a finite lifetime and a return value.
int toolPage(QDialog& page, QString name)
{
    auto* tabs = qobject_cast<QTabWidget*>(page.parentWidget());
    if (!tabs)
        return page.exec();
    auto* previous = tabs->currentWidget();
    page.setWindowFlags(Qt::Widget);
    QEventLoop loop;
    int index = tabs->addTab(&page, name);
    tabs->setCurrentIndex(index);
    QObject::connect(&page, &QDialog::finished, &loop, &QEventLoop::exit);
    QObject::connect(tabs, &QTabWidget::currentChanged, &loop,
        [&](int i)
        {
            if (i != index)
                loop.quit();
        });
    QObject::connect(tabs->window(), &QObject::destroyed, &loop, &QEventLoop::quit);
    loop.exec();
    if (tabs->currentWidget() == &page)
        tabs->setCurrentWidget(previous);
    tabs->removeTab(index);
    return page.result();
}
