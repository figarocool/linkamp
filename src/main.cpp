// Copyright (C) 2017 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR BSD-3-Clause
// Copyright (C) 2023 Rodrigo Mendez.
// Copyright (C) 2026 Stefano Basile <stefanobasile@usa.com>.

#include "mainwindow.h"
#include "scale.h"
#include "updatemanager.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDir>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QProcess>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QStandardPaths>
#include <QSettings>
#include <QIcon>
#include <string>

#include <cerrno>
#ifndef Q_OS_WIN
#include <signal.h>
#endif

#ifdef Q_OS_WIN
#include <windows.h>
#include <QFontDatabase>
#include <QPalette>
#include <QStyleFactory>
#include <iterator>
#endif

#include "util.h"

#ifndef LINKAMP_VERSION
#define LINKAMP_VERSION "0.0.0"
#endif

static QString appServerName()
{
    QString runtimeDirectory = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtimeDirectory.isEmpty())
        runtimeDirectory = QDir::tempPath();
    return QDir(runtimeDirectory).filePath(
        QStringLiteral("linkamp-youtube-%1.sock")
            .arg(qEnvironmentVariable("USER", QStringLiteral("user"))));
}

static bool processIsRunning(qint64 pid)
{
    if (pid <= 0)
        return false;
#ifdef Q_OS_WIN
    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(pid));
    if (!process)
        return GetLastError() == ERROR_ACCESS_DENIED;
    const bool running = WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
    CloseHandle(process);
    return running;
#else
    if (::kill(static_cast<pid_t>(pid), 0) == 0)
        return true;
    return errno == EPERM;
#endif
}

#ifdef Q_OS_WIN
static void registerLinkampUrlProtocol()
{
    wchar_t executablePath[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(nullptr, executablePath, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
        return;

    const QString command = QStringLiteral("\"%1\" \"%2\"")
        .arg(QString::fromWCharArray(executablePath), QStringLiteral("%1"));
    HKEY protocolKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\linkamp", 0, nullptr,
                        REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr, &protocolKey, nullptr) != ERROR_SUCCESS)
        return;

    const wchar_t protocolDescription[] = L"URL:Linkamp Protocol";
    RegSetValueExW(protocolKey, nullptr, 0, REG_SZ,
                   reinterpret_cast<const BYTE *>(protocolDescription), sizeof(protocolDescription));
    const wchar_t urlProtocol[] = L"";
    RegSetValueExW(protocolKey, L"URL Protocol", 0, REG_SZ,
                   reinterpret_cast<const BYTE *>(urlProtocol), sizeof(urlProtocol));
    RegCloseKey(protocolKey);

    HKEY commandKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER,
                        L"Software\\Classes\\linkamp\\shell\\open\\command", 0, nullptr,
                        REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr, &commandKey, nullptr) != ERROR_SUCCESS)
        return;
    const std::wstring commandWide = command.toStdWString();
    RegSetValueExW(commandKey, nullptr, 0, REG_SZ,
                   reinterpret_cast<const BYTE *>(commandWide.c_str()),
                   static_cast<DWORD>((commandWide.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(commandKey);
}

// Render text with FreeType, as on Linux, instead of DirectWrite/GDI so the
// small skin fonts get the same glyph shapes and hinting. Must run before the
// QApplication is created; an explicit QT_QPA_PLATFORM from the user wins.
static void useLinuxFontEngine()
{
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "windows:fontengine=freetype");
}

// Give the Windows build the same look Linkamp has on the reference Linux
// desktop: Fusion style, the dark "darker" palette and Noto Sans/DejaVu fonts
// (bundled, since Windows does not ship them) instead of the native
// windowsvista style, light system palette and Segoe UI.
static void applyLinuxLook(QApplication &app)
{
    const QStringList fonts = {
        QStringLiteral(":/assets/fonts/NotoSans-Regular.ttf"),
        QStringLiteral(":/assets/fonts/NotoSans-Bold.ttf"),
        QStringLiteral(":/assets/fonts/DejaVuSans.ttf"),
        QStringLiteral(":/assets/fonts/DejaVuSans-Bold.ttf"),
        QStringLiteral(":/assets/fonts/DejaVuSansMono.ttf"),
        QStringLiteral(":/assets/fonts/DejaVuSansMono-Bold.ttf"),
    };
    for (const QString &font : fonts)
        QFontDatabase::addApplicationFont(font);
    // fontconfig aliases Bitstream Vera to DejaVu on Linux (EQ presets view).
    QFont::insertSubstitution(QStringLiteral("Bitstream Vera Sans Mono"),
                              QStringLiteral("DejaVu Sans Mono"));
    QFont::insertSubstitution(QStringLiteral("Bitstream Vera Sans"),
                              QStringLiteral("DejaVu Sans"));

    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    // QPalette roles in enum order (WindowText ... PlaceholderText).
    const char *const active[] = {
        "#ffffff", "#424245", "#979797", "#5e5c5b", "#302f2e", "#4a4947", "#ffffff",
        "#ffffff", "#ffffff", "#3d3d3d", "#222020", "#e7e4e0", "#12608a", "#f9f9f9",
        "#0986d3", "#a70b06", "#5c5b5a", "#ffffff", "#3f3f36", "#ffffff", "#80ffffff"};
    const char *const disabled[] = {
        "#808080", "#424245", "#979797", "#5e5c5b", "#302f2e", "#4a4947", "#808080",
        "#ffffff", "#808080", "#3d3d3d", "#222020", "#e7e4e0", "#12608a", "#808080",
        "#0986d3", "#a70b06", "#5c5b5a", "#ffffff", "#3f3f36", "#ffffff", "#80ffffff"};
    QPalette palette;
    for (int role = 0; role < int(std::size(active)); ++role) {
        const auto colorRole = static_cast<QPalette::ColorRole>(role);
        palette.setColor(QPalette::Active, colorRole, QColor(QLatin1String(active[role])));
        palette.setColor(QPalette::Inactive, colorRole, QColor(QLatin1String(active[role])));
        palette.setColor(QPalette::Disabled, colorRole, QColor(QLatin1String(disabled[role])));
    }
    app.setPalette(palette);

    QFont uiFont(QStringLiteral("Noto Sans"));
    uiFont.setPointSize(12);
    // Match fontconfig's "hintslight": vertical-only hinting keeps the natural
    // glyph advances, so text widths (playlist rows, tickers) match Linux.
    // Fonts built elsewhere without an explicit preference inherit this.
    uiFont.setHintingPreference(QFont::PreferVerticalHinting);
    app.setFont(uiFont);
}
#endif

static QString youtubeUrlArgument(const QString &argument)
{
    QUrl url(argument);
    const QString scheme = url.scheme().toLower();
    if (scheme == QLatin1String("linkamp") || scheme == QLatin1String("linamp")) {
        const QUrlQuery query(url);
        url = QUrl::fromUserInput(query.queryItemValue(QLatin1String("url"), QUrl::FullyDecoded));
    } else {
        url = QUrl::fromUserInput(argument);
    }
    return isYouTubeUrl(url) ? url.toString(QUrl::FullyEncoded) : QString();
}

static QJsonObject skinInstallArgument(const QString &argument)
{
    const QUrl requestUrl(argument);
    if (requestUrl.scheme().compare(QStringLiteral("linkamp"), Qt::CaseInsensitive) != 0
        || requestUrl.host().compare(QStringLiteral("install-skin"), Qt::CaseInsensitive) != 0)
        return {};

    const QUrlQuery query(requestUrl);
    const QUrl skinUrl(query.queryItemValue(QStringLiteral("url"), QUrl::FullyDecoded));
    const QString fileName = query.queryItemValue(QStringLiteral("name"), QUrl::FullyDecoded);
    if (skinUrl.isEmpty() || fileName.isEmpty())
        return {};
    return {{QStringLiteral("url"), skinUrl.toString(QUrl::FullyEncoded)},
            {QStringLiteral("name"), fileName}};
}

static bool sendUrlsToRunningInstance(const QString &serverName, const QStringList &urls,
                                     const QJsonArray &skins, int timeoutMs)
{
    QLocalSocket existingInstance;
    existingInstance.connectToServer(serverName);
    if (!existingInstance.waitForConnected(timeoutMs))
        return false;

    QJsonArray jsonUrls;
    for (const QString &url : urls)
        jsonUrls.append(url);
    const QByteArray message = QJsonDocument(QJsonObject{
        {QStringLiteral("urls"), jsonUrls}, {QStringLiteral("skins"), skins}})
                                   .toJson(QJsonDocument::Compact) + '\n';
    const bool sent = existingInstance.write(message) == message.size()
                      && existingInstance.waitForBytesWritten(1000);
    existingInstance.disconnectFromServer();
    return sent;
}

int main(int argc, char *argv[])
{
#ifdef Q_OS_WIN
    registerLinkampUrlProtocol();
    useLinuxFontEngine();
#endif
    QApplication app(argc, argv);
#ifdef Q_OS_WIN
    applyLinuxLook(app);
#endif
    const QIcon linkampIcon(QStringLiteral(":/assets/linkamp-mark.png"));
    app.setWindowIcon(linkampIcon);

    QCoreApplication::setApplicationName("Linkamp");
    QCoreApplication::setOrganizationName("Linkamp");
    QCoreApplication::setApplicationVersion(QStringLiteral(LINKAMP_VERSION));
    const QStringList startupArguments = app.arguments();
    const int restartArgument = startupArguments.indexOf(
        QStringLiteral("--linkamp-restart-after"));
    if (restartArgument >= 0) {
        if (restartArgument + 2 >= startupArguments.size())
            return 2;
        bool installerPidOk = false;
        bool appPidOk = false;
        const qint64 installerPid = startupArguments.at(restartArgument + 1)
                                        .toLongLong(&installerPidOk);
        const qint64 appPid = startupArguments.at(restartArgument + 2)
                                  .toLongLong(&appPidOk);
        if (!installerPidOk || !appPidOk || installerPid <= 0 || appPid <= 0)
            return 2;
        auto *waitTimer = new QTimer(&app);
        waitTimer->setInterval(500);
        QObject::connect(waitTimer, &QTimer::timeout, &app,
                         [&app, waitTimer, installerPid, appPid] {
            if (processIsRunning(installerPid) || processIsRunning(appPid))
                return;
            waitTimer->stop();
            QProcess::startDetached(QCoreApplication::applicationFilePath(), {});
            app.quit();
        });
        waitTimer->start();
        return app.exec();
    }

    QSettings oldSettings(QStringLiteral("Rod"), QStringLiteral("Linamp"));
    QSettings linkampSettings;
    if (linkampSettings.allKeys().isEmpty() && !oldSettings.allKeys().isEmpty()) {
        for (const QString &key : oldSettings.allKeys())
            linkampSettings.setValue(key, oldSettings.value(key));
        linkampSettings.sync();
    }
    QCommandLineParser parser;
    parser.setApplicationDescription("Linkamp");
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument("url", "The URL(s) to open.");
    parser.process(app);

    QStringList requestedUrls;
    QJsonArray requestedSkins;
    for (const QString &argument : parser.positionalArguments()) {
        const QString url = youtubeUrlArgument(argument);
        if (!url.isEmpty())
            requestedUrls.append(url);
        const QJsonObject skin = skinInstallArgument(argument);
        if (!skin.isEmpty())
            requestedSkins.append(skin);
    }

    const QString serverName = appServerName();
    if (sendUrlsToRunningInstance(serverName, requestedUrls, requestedSkins, 350))
        return 0;

    QLockFile instanceLock(serverName + QStringLiteral(".lock"));
    // This lock is intentionally held for the whole application lifetime. Do
    // not let an age-based timeout let a second copy remove a live instance's
    // lock while its window is hidden in the tray.
    instanceLock.setStaleLockTime(0);
    if (!instanceLock.tryLock(2000)) {
        if (sendUrlsToRunningInstance(serverName, requestedUrls, requestedSkins, 1500))
            return 0;
        // QLockFile already detects a dead same-host PID. For a live process,
        // never force-remove its lock just because its IPC socket is busy.
        qWarning() << "Another Linkamp instance is running; request could not be forwarded";
        return 1;
    }

    // Only remove an orphaned socket after taking the per-user startup lock.
    QLocalServer::removeServer(serverName);
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    if (!server.listen(serverName)) {
        qWarning() << "Linkamp URL bridge could not listen:" << server.errorString();
        return 1;
    }
    qInfo() << "Linkamp URL bridge listening at" << server.fullServerName();

    MainWindow window;
    auto *updateManager = new UpdateManager(&app);
    QTimer::singleShot(45000, updateManager, &UpdateManager::checkForUpdates);
    QHash<QLocalSocket *, QByteArray> pendingMessages;
    QObject::connect(&server, &QLocalServer::newConnection, &app, [&]() {
        while (server.hasPendingConnections()) {
            QLocalSocket *client = server.nextPendingConnection();
            pendingMessages.insert(client, QByteArray());
            QObject::connect(client, &QLocalSocket::readyRead, &app, [&, client]() {
                QByteArray &buffer = pendingMessages[client];
                buffer.append(client->readAll());
                qsizetype newline = -1;
                while ((newline = buffer.indexOf('\n')) >= 0) {
                    const QByteArray line = buffer.left(newline);
                    buffer.remove(0, newline + 1);
                    const QJsonDocument message = QJsonDocument::fromJson(line);
                    if (!message.isObject())
                        continue;

                    const QJsonArray urls = message.object().value(QStringLiteral("urls")).toArray();
                    const QJsonArray skins = message.object().value(QStringLiteral("skins")).toArray();
                    window.showPlayer();
                    for (const QJsonValue &value : urls)
                        window.addYouTubeUrl(value.toString());
                    for (const QJsonValue &value : skins) {
                        const QJsonObject skin = value.toObject();
                        window.installSkinFromUrl(QUrl(skin.value(QStringLiteral("url")).toString()),
                                                  skin.value(QStringLiteral("name")).toString());
                    }
                }
            });
            QObject::connect(client, &QLocalSocket::disconnected, &app, [&, client]() {
                pendingMessages.remove(client);
                client->deleteLater();
            });
        }
    });

    #ifdef IS_EMBEDDED
    window.setWindowState(Qt::WindowFullScreen);
    #endif
    window.showPlayer();
    for (const QString &url : requestedUrls)
        QTimer::singleShot(0, &window, [&window, url]() { window.addYouTubeUrl(url); });
    for (const QJsonValue &value : requestedSkins) {
        const QJsonObject skin = value.toObject();
        const QUrl url(skin.value(QStringLiteral("url")).toString());
        const QString name = skin.value(QStringLiteral("name")).toString();
        QTimer::singleShot(0, &window, [&window, url, name] {
            window.installSkinFromUrl(url, name);
        });
    }

    return app.exec();
}
