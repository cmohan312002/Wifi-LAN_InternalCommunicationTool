#include "MainWindow.h"
#include <QApplication>
#include <QFile>

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);
    QApplication::setApplicationName("MarknStamp Share");
    QApplication::setOrganizationName("MarknStamp");
a.setWindowIcon(QIcon("app_icon.ico"));
    // Load and apply the stylesheet
    QFile styleFile(":/styles.qss");
    if (styleFile.open(QFile::ReadOnly)) {
        QString style = QLatin1String(styleFile.readAll());
        a.setStyleSheet(style);
    }

    MainWindow w;
    w.show();

    return a.exec();
}
