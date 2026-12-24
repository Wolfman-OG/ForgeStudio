#include <QApplication>
#include <QTextStream>

#include <cstdio>

#include "core/app_options.hpp"
#include "ui/main_window.hpp"

int main(int argc, char* argv[]) {
    // Parse before creating the GUI so --help and --version work without a display.
    QStringList arguments;
    for (int i = 0; i < argc; ++i) {
        arguments << QString::fromLocal8Bit(argv[i]);
    }
    const auto options = forgestudio::parseOptions(arguments);

    QTextStream out(stdout);
    QTextStream err(stderr);
    if (!options.error.isEmpty()) {
        err << options.error << '\n' << forgestudio::helpText();
        return 2;
    }
    if (options.help) {
        out << forgestudio::helpText();
        return 0;
    }
    if (options.version) {
        out << "ForgeStudio " << FORGESTUDIO_VERSION << '\n';
        return 0;
    }

    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("forgestudio"));
    QApplication::setApplicationVersion(QStringLiteral(FORGESTUDIO_VERSION));
    QApplication::setDesktopFileName(QStringLiteral("forgestudio"));

    forgestudio::MainWindow window(options.workspace);
    window.show();
    return QApplication::exec();
}
