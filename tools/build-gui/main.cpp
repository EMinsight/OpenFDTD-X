#include "BuildWindow.h"
#include "I18n.h"
#include <QApplication>
#include <QDir>
#include <QStyleFactory>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setOrganizationName("OpenFDTD");
    app.setApplicationName("BuildGui");
    app.setStyle(QStyleFactory::create("Fusion"));
    ofd::I18n::instance().setLanguage(app.arguments().contains("--english") ? "en" : "ja");
    ofd::I18n::instance().installQtTranslation();
    BuildWindow window(QDir::cleanPath(app.applicationDirPath() + "/.."));
    window.show();
    return app.exec();
}
