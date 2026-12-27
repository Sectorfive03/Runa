/*
 * SPDX-FileCopyrightText: 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <QApplication>
#include <QCommandLineParser>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QIcon>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QPalette>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QStyleHints>
#include <QSurfaceFormat>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <objbase.h>
#include <shobjidl.h>
#include <windows.h>

#include <QProcess>
#include <QProcessEnvironment>
#endif

#include <KColorScheme>
#include <KLocalizedQmlContext>
#include <KLocalizedString>
#include <KSharedConfig>

#include <KDSingleApplication>

#include "application.h"
#include "commandlineoptions.h"
#include "generalsettings.h"
#include "thumbnailimageprovider.h"

#ifdef QT_DEBUG
#include <QElapsedTimer>
#endif

using namespace Qt::StringLiterals;

static const auto INITIAL_STYLE = QQuickStyle::name();

namespace
{
// RunaPlayer ships a light and a dark Breeze-based color scheme, both using
// the VLC safety-orange accent. The one matching the current desktop
// appearance is copied out of the resource bundle and used for this process,
// so the player follows the system light/dark preference without touching the
// user's desktop settings or leaving any blue accents behind.
QString runaplayerSchemePath(bool dark)
{
    const QString name = dark ? u"RunaPlayerDark"_s : u"RunaPlayerLight"_s;
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    QDir().mkpath(dir);
    const QString path = dir + u'/' + name + u".colors"_s;

    QFile source(u":/color-schemes/%1.colors"_s.arg(name));
    if (source.open(QIODevice::ReadOnly)) {
        QFile target(path);
        if (target.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            target.write(source.readAll());
        }
    }
    return path;
}

void applyRunaplayerScheme(QApplication &app)
{
    const Qt::ColorScheme scheme = QGuiApplication::styleHints()->colorScheme();
    const bool dark = scheme == Qt::ColorScheme::Dark
        || (scheme == Qt::ColorScheme::Unknown
            && app.palette().color(QPalette::Window).lightness() < 128);

    const QString path = runaplayerSchemePath(dark);
    app.setProperty("KDE_COLOR_SCHEME_PATH", path);
    app.setPalette(KColorScheme::createApplicationPalette(KSharedConfig::openConfig(path)));
}

// The platform theme can deliver palette changes after startup. Re-apply the
// RunaPlayer scheme so the application never falls back to the desktop accent.
class RunaplayerPaletteGuard : public QObject
{
public:
    explicit RunaplayerPaletteGuard(QApplication *app)
        : QObject(app)
        , m_app(app)
    {
    }

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() == QEvent::ApplicationPaletteChange && !m_applying) {
            m_applying = true;
            applyRunaplayerScheme(*m_app);
            m_applying = false;
        }
        return QObject::eventFilter(object, event);
    }

private:
    QApplication *m_app;
    bool m_applying{false};
};

#ifdef Q_OS_WIN
// Without a graphics driver Windows only offers a 1.1 software rasterizer,
// which is what a virtual machine without 3D acceleration looks like. The
// scene graph needs OpenGL 2.0, so check for that before Qt Quick tries and
// fails with "Failed to initialize graphics backend".
bool hasUsableOpenGL()
{
    QOpenGLContext context;
    if (!context.create()) {
        return false;
    }

    QOffscreenSurface surface;
    surface.setFormat(context.format());
    surface.create();
    if (!surface.isValid() || !context.makeCurrent(&surface)) {
        return false;
    }

    const bool usable = context.format().majorVersion() >= 2;
    context.doneCurrent();
    return usable;
}

// Start the player again with the software OpenGL implementation (Mesa's
// llvmpipe) that ships next to the executable, instead of refusing to start.
bool restartWithSoftwareOpenGL()
{
    QProcess process;
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(u"QT_OPENGL"_s, u"software"_s);
    process.setProcessEnvironment(environment);
    process.setProgram(QCoreApplication::applicationFilePath());
    process.setArguments(QCoreApplication::arguments().mid(1));
    process.setWorkingDirectory(QCoreApplication::applicationDirPath());
    return process.startDetached();
}
#endif
} // namespace


int main(int argc, char *argv[])
{
#ifdef QT_DEBUG
    QElapsedTimer timer;
    timer.start();
#endif
    qSetMessagePattern(u"%{function}() : %{message}\n"_s);

    QApplication::setOrganizationName(u"Sectorfive"_s);
    QApplication::setApplicationName(u"runaplayer"_s);
    QApplication::setOrganizationDomain(u"sectorfive.win"_s);
    QApplication::setApplicationDisplayName(u"RunaPlayer"_s);
    QApplication::setDesktopFileName(u"win.sectorfive.runaplayer"_s);
    QApplication::setApplicationVersion(Application::version());

    // required by the libvlc video renderer (QQuickFramebufferObject)
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);

    QIcon::setThemeName(u"breeze"_s);
    QIcon::setFallbackThemeName(u"hicolor"_s);

    // On platforms without a system Breeze icon theme (e.g. Windows), fall back
    // to hicolor so the player still resolves its symbolic and app icons. If
    // neither theme provides an icon, the multi-resolution window icon loaded
    // from resources below is used instead.

    QApplication qApplication(argc, argv);

#ifdef Q_OS_WIN
    // Give the process a stable AppUserModelID so Windows groups all Runa
    // windows under one taskbar button with Runa's icon and jump list.
    SetCurrentProcessExplicitAppUserModelID(L"win.sectorfive.runaplayer");

    // Make bundled tools (yt-dlp) and libraries discoverable when the
    // application is started from Explorer or another working directory.
    const QString appDir = QCoreApplication::applicationDirPath();
    const QByteArray pathVariable = QFile::encodeName(appDir) + ';' + qgetenv("PATH");
    qputenv("PATH", pathVariable);

    // libvlc searches for its modules in <app>/lib/vlc/plugins.
    const QString vlcPlugins = appDir + u"/lib/vlc/plugins"_s;
    if (qEnvironmentVariableIsEmpty("VLC_PLUGIN_PATH") && QDir(vlcPlugins).exists()) {
        qputenv("VLC_PLUGIN_PATH", QFile::encodeName(vlcPlugins));
    }

    // Virtual machines and machines without a graphics driver only expose an
    // OpenGL 1.1 rasterizer. Restart with the bundled Mesa build in that case;
    // Qt loads <app>/opengl32sw.dll when QT_OPENGL is set to "software".
    if (qEnvironmentVariableIsEmpty("QT_OPENGL") && QFile::exists(appDir + u"/opengl32sw.dll"_s) && !hasUsableOpenGL() && restartWithSoftwareOpenGL()) {
        return 0;
    }
#endif

    // Build a multi-resolution icon so the title bar and task manager always
    // pick a crisp square pixmap instead of scaling a single large one.
    QIcon appIcon;
    const int iconSizes[] = {16, 22, 32, 44, 48, 64, 96, 128, 150, 256, 310, 512};
    for (int size : iconSizes) {
        appIcon.addFile(u":/icons/%1-apps-runa.png"_s.arg(size));
    }
    QApplication::setWindowIcon(appIcon);

    bool handledByQPT = INITIAL_STYLE != QQuickStyle::name();
    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE") && !handledByQPT) {
        QQuickStyle::setStyle(u"org.kde.desktop"_s);
        QQuickStyle::setFallbackStyle(u"Fusion"_s);
    }

    auto *application = Application::instance();

    applyRunaplayerScheme(qApplication);
    auto *paletteGuard = new RunaplayerPaletteGuard(&qApplication);
    qApplication.installEventFilter(paletteGuard);
    QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, &qApplication, [&qApplication]() {
        applyRunaplayerScheme(qApplication);
    });

    KDSingleApplication kdsApp;
    if (kdsApp.isPrimaryInstance()) {
        QObject::connect(&kdsApp, &KDSingleApplication::messageReceived, &qApplication, [=](const QByteArray &message) {
            QByteArray byteArray{message};
            QDataStream dataStream(&byteArray, QIODevice::ReadOnly);
            QStringList urls;
            dataStream >> urls;
            application->handleSecondayInstanceMessage(urls);
        });
    } else if (GeneralSettings::useSingleInstance()) {
        // Hand every file or URL from the command line to the running
        // instance and exit. Passing them as URL strings keeps remote
        // streams and files that are not on this machine's disk intact.
        QStringList urls;
        const auto startupUrls = CommandLineOptions::instance().startupUrls();
        for (const QUrl &url : startupUrls) {
            urls.append(url.toString());
        }

        QByteArray byteArray;
        QDataStream dataStream(&byteArray, QIODevice::WriteOnly);
        dataStream << urls;

#ifdef Q_OS_WIN
        // Let the running instance bring its window to the foreground.
        AllowSetForegroundWindow(ASFW_ANY);
#endif
        kdsApp.sendMessage(byteArray);
        return EXIT_SUCCESS;
    }

    QQmlApplicationEngine engine(&qApplication);

    KLocalization::setupLocalizedContext(&engine);

    QObject::connect(&engine, &QQmlApplicationEngine::warnings, [](const QList<QQmlError> &warnings) {
        for (const QQmlError &error : warnings) {
            qWarning() << "QML Warning:" << error.toString();
        }
    });

    engine.addImageProvider(u"thumbnail"_s, new ThumbnailImageProvider());
    engine.loadFromModule("win.sectorfive.runaplayer", "Main");

    application->setQmlEngine(&engine);

#ifdef QT_DEBUG
    qDebug() << timer.elapsed() << "ms elapsed";
#endif
    return QApplication::exec();
}
