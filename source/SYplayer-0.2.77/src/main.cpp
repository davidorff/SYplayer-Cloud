#include "playerwindow.h"
#include <QApplication>
#include <QCoreApplication>
#include <QStyleFactory>
#include <QStandardPaths>
#include <QDir>
#include <QJsonDocument>
#include <QJsonArray>
#include <QStringList>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSettings>
#include <QCryptographicHash>
#include <QUuid>
#include <QLockFile>
#include <QLocalServer>
#include <QLocalSocket>
#include <QElapsedTimer>
#include <QThread>
#include <QTimer>
#include <QTextStream>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <cstdio>
#ifdef Q_OS_WIN
#include <windows.h>
#include <shobjidl.h>
#endif

namespace {
const QString kServerName = QStringLiteral("SYplayer.Desktop.Player.v1");
const QString kExplorerServerName = QStringLiteral("SYplayer.Desktop.ExplorerPlay.v2");
QMutex gIpcLogMutex;

void resetIpcLog() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (dir.isEmpty() || (!QDir().exists(dir) && !QDir().mkpath(dir))) return;
    QMutexLocker locker(&gIpcLogMutex);
    QFile file(dir + QStringLiteral("/external-ipc.log"));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) file.close();
}

void logIpc(const QString& event, const QJsonObject& details = {}) {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (dir.isEmpty() || (!QDir().exists(dir) && !QDir().mkpath(dir))) return;
    const QString logPath = dir + QStringLiteral("/external-ipc.log");
    QMutexLocker locker(&gIpcLogMutex);
    QJsonObject record = details;
    record.insert(QStringLiteral("timestamp"), QDateTime::currentDateTime().toString(Qt::ISODateWithMs));
    record.insert(QStringLiteral("event"), event);
    QFile file(logPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append)) return;
    file.write(QJsonDocument(record).toJson(QJsonDocument::Compact));
    file.write("\n", 1);
}

QString requestCachePath() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(dir);
    return dir + QStringLiteral("/external-request-cache.ini");
}

QString requestCacheKey(const QString& requestId, const QStringList& paths) {
    QStringList identityPaths = paths;
    identityPaths.sort(Qt::CaseInsensitive);
    QByteArray identity = requestId.toUtf8();
    identity.append('\n');
    for (const QString& path : identityPaths) {
        identity.append(path.toUtf8());
        identity.append('\n');
    }
    return QString::fromLatin1(QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex());
}

bool forwardToPrimary(const QString& serverName, const QJsonObject& request, QJsonObject* response) {
    const QString requestId = request.value(QStringLiteral("request_id")).toString();
    logIpc(QStringLiteral("ipc_forward_begin"), {{QStringLiteral("request_id"), requestId}, {QStringLiteral("server"), serverName}});
    QLocalSocket socket;
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 10000) {
        socket.abort();
        socket.connectToServer(serverName);
        if (socket.waitForConnected(250)) break;
        QThread::msleep(50);
    }
    if (socket.state() != QLocalSocket::ConnectedState) {
        logIpc(QStringLiteral("ipc_forward_connect_failed"), {
            {QStringLiteral("request_id"), requestId},
            {QStringLiteral("elapsed_ms"), timer.elapsed()},
            {QStringLiteral("error"), socket.errorString()}
        });
        return false;
    }
    logIpc(QStringLiteral("ipc_forward_connected"), {
        {QStringLiteral("request_id"), requestId},
        {QStringLiteral("elapsed_ms"), timer.elapsed()}
    });

    QByteArray payload = QJsonDocument(request).toJson(QJsonDocument::Compact);
    payload.append('\n');
    if (socket.write(payload) != payload.size() || !socket.waitForBytesWritten(3000)) {
        logIpc(QStringLiteral("ipc_forward_write_failed"), {
            {QStringLiteral("request_id"), requestId},
            {QStringLiteral("error"), socket.errorString()}
        });
        return false;
    }

    QByteArray received;
    QElapsedTimer responseTimer;
    responseTimer.start();
    // Allow a slow first-run album/settings restore to finish while the local-server
    // connection remains queued during PlayerWindow construction.
    while (responseTimer.elapsed() < 60000) {
        if (socket.bytesAvailable() > 0) received += socket.readAll();
        const int newline = received.indexOf('\n');
        if (newline >= 0) {
            QJsonParseError error{};
            const auto doc = QJsonDocument::fromJson(received.left(newline), &error);
            if (error.error != QJsonParseError::NoError || !doc.isObject()) {
                logIpc(QStringLiteral("ipc_forward_invalid_response"), {
                    {QStringLiteral("request_id"), requestId},
                    {QStringLiteral("parse_error"), error.errorString()}
                });
                return false;
            }
            *response = doc.object();
            const QString responseId = response->value(QStringLiteral("request_id")).toString();
            const QString responseResult = response->value(QStringLiteral("result")).toString();
            if ((!requestId.isEmpty() && responseId != requestId) || responseResult.isEmpty()) {
                logIpc(QStringLiteral("ipc_forward_response_mismatch"), {
                    {QStringLiteral("request_id"), requestId},
                    {QStringLiteral("response_request_id"), responseId},
                    {QStringLiteral("result"), responseResult}
                });
                return false;
            }
            logIpc(QStringLiteral("ipc_forward_complete"), {
                {QStringLiteral("request_id"), requestId},
                {QStringLiteral("result"), responseResult}
            });
            return true;
        }
        if (!socket.waitForReadyRead(250) && socket.state() != QLocalSocket::ConnectedState) break;
    }
    logIpc(QStringLiteral("ipc_forward_timeout"), {
        {QStringLiteral("request_id"), requestId},
        {QStringLiteral("elapsed_ms"), responseTimer.elapsed()},
        {QStringLiteral("error"), socket.errorString()}
    });
    return false;
}

QJsonObject makeResponse(const QString& requestId, const QString& result,
                         const QString& path, const QString& albumId,
                         const QString& albumName) {
    return QJsonObject{
        {QStringLiteral("request_id"), requestId},
        {QStringLiteral("result"), result},
        {QStringLiteral("path"), path},
        {QStringLiteral("album_id"), albumId},
        {QStringLiteral("album_name"), albumName}
    };
}
}

int main(int argc, char* argv[]) {
#ifdef Q_OS_WIN
    SetCurrentProcessExplicitAppUserModelID(L"SYplayer.Desktop.Player");
#endif
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName("SYplayer");
    QCoreApplication::setOrganizationName("SYplayer");
    QCoreApplication::setApplicationVersion("0.2.89");
    QApplication::setStyle(QStyleFactory::create("Fusion"));
    QStringList addPaths;
    QString requestId;
    QStringList startupPlayPaths;
    QStringList explorerPlayPaths;
    bool hasExternalAdd = false;
    bool hasExplorerPlay = false;
    const QStringList args = QCoreApplication::arguments();
    for (int i = 1; i < args.size(); ++i) {
        if (args[i] == QStringLiteral("--explorer-play")) {
            hasExplorerPlay = true;
            while (i + 1 < args.size() && !args[i + 1].startsWith(QStringLiteral("--"))) {
                const QString suppliedPath = args[++i];
                const QFileInfo candidate(suppliedPath);
                if (candidate.exists() && candidate.isFile() && candidate.isReadable()) {
                    const QString normalized = QDir::cleanPath(candidate.absoluteFilePath());
                    if (!explorerPlayPaths.contains(normalized, Qt::CaseInsensitive))
                        explorerPlayPaths.push_back(normalized);
                }
            }
        } else if (args[i] == QStringLiteral("--lsr-add")) {
            if (i + 1 >= args.size() || args[i + 1].startsWith(QStringLiteral("--"))) {
                logIpc(QStringLiteral("command_line_invalid"), {{QStringLiteral("reason"), QStringLiteral("missing_path")}});
                QTextStream(stderr) << "INVALID_PATH\n";
                return 2;
            }
            hasExternalAdd = true;
            addPaths << args[++i];
            while (i + 1 < args.size() && !args[i + 1].startsWith(QStringLiteral("--")))
                addPaths << args[++i];
        } else if (args[i] == QStringLiteral("--request-id") && i + 1 < args.size()) {
            requestId = args[++i];
        } else if (!args[i].startsWith(QStringLiteral("--"))) {
            const QFileInfo candidate(args[i]);
            if (candidate.exists() && candidate.isFile() && candidate.isReadable()) {
                const QString normalized = QDir::cleanPath(candidate.absoluteFilePath());
                if (!startupPlayPaths.contains(normalized, Qt::CaseInsensitive))
                    startupPlayPaths.push_back(normalized);
            }
        }
    }
    if (hasExternalAdd && hasExplorerPlay) {
        logIpc(QStringLiteral("command_line_invalid"), {{QStringLiteral("reason"), QStringLiteral("conflicting_launch_modes")}});
        QTextStream(stderr) << "INVALID_PATH\n";
        return 2;
    }
    if (hasExternalAdd && addPaths.isEmpty()) {
        logIpc(QStringLiteral("command_line_invalid"), {{QStringLiteral("reason"), QStringLiteral("empty_path_list")}});
        QTextStream(stderr) << "INVALID_PATH\n";
        return 2;
    }
    if (hasExplorerPlay && explorerPlayPaths.isEmpty()) {
        logIpc(QStringLiteral("command_line_invalid"), {{QStringLiteral("reason"), QStringLiteral("empty_explorer_selection")}});
        QTextStream(stderr) << "INVALID_PATH\n";
        return 2;
    }
    if ((hasExternalAdd || hasExplorerPlay) && requestId.isEmpty())
        requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QJsonArray commandLinePaths;
    for (const QString& path : addPaths) commandLinePaths.append(path);
    QJsonArray startupPlayArray;
    for (const QString& path : startupPlayPaths) startupPlayArray.append(path);
    QJsonArray explorerPlayArray;
    for (const QString& path : explorerPlayPaths) explorerPlayArray.append(path);
    logIpc(QStringLiteral("command_line_parsed"), {
        {QStringLiteral("external_add"), hasExternalAdd},
        {QStringLiteral("explorer_play"), hasExplorerPlay},
        {QStringLiteral("request_id"), requestId},
        {QStringLiteral("path"), addPaths.value(0)},
        {QStringLiteral("paths"), commandLinePaths},
        {QStringLiteral("path_count"), addPaths.size()},
        {QStringLiteral("startup_play_path"), startupPlayPaths.value(0)},
        {QStringLiteral("startup_play_paths"), startupPlayArray},
        {QStringLiteral("startup_play_count"), startupPlayPaths.size()},
        {QStringLiteral("explorer_play_paths"), explorerPlayArray},
        {QStringLiteral("explorer_play_count"), explorerPlayPaths.size()}
    });

    const QString appLocalDir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (appLocalDir.isEmpty() || !QDir().mkpath(appLocalDir)) {
        logIpc(QStringLiteral("startup_failed"), {{QStringLiteral("reason"), QStringLiteral("app_data_directory_unavailable")}});
        return 3;
    }

    // A distinct profile file per launched process prevents independent player
    // windows from racing to overwrite one shared settings.json. The first
    // normal player keeps the historical settings.json path; later instances
    // start from a copy and save their own state separately.
    const QString configDir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                              + QStringLiteral("/SYplayer");
    if (!QDir().mkpath(configDir)) {
        logIpc(QStringLiteral("startup_failed"), {{QStringLiteral("reason"), QStringLiteral("config_directory_unavailable")}});
        return 3;
    }
    // Explorer playback uses a versioned, dedicated broker endpoint.
    // This deliberately bypasses the legacy LSR/player endpoint so an older
    // already-running SYplayer cannot consume an Explorer request as a playlist-only add.
    QLockFile explorerIpcLock(appLocalDir + QStringLiteral("/explorer-ipc-server-v2.lock"));
    bool explorerIpcLockOwned = explorerIpcLock.tryLock(0);
    if (hasExplorerPlay && !explorerIpcLockOwned) {
        QJsonArray requestPaths;
        for (const QString& path : explorerPlayPaths) requestPaths.append(path);
        QJsonObject request{
            {QStringLiteral("type"), QStringLiteral("explorer_play")},
            {QStringLiteral("request_id"), requestId},
            {QStringLiteral("path"), explorerPlayPaths.value(0)},
            {QStringLiteral("paths"), requestPaths}
        };
        QJsonObject response;
        if (forwardToPrimary(kExplorerServerName, request, &response)) {
            QTextStream(stdout) << QJsonDocument(response).toJson(QJsonDocument::Compact) << '\n';
            const QString result = response.value(QStringLiteral("result")).toString();
            logIpc(QStringLiteral("explorer_play_forwarded_exit"), {
                {QStringLiteral("request_id"), requestId},
                {QStringLiteral("path_count"), explorerPlayPaths.size()},
                {QStringLiteral("result"), result}
            });
            return result == QStringLiteral("QUEUED") ? 0 : 5;
        }
        explorerIpcLockOwned = explorerIpcLock.tryLock(0);
        if (!explorerIpcLockOwned) {
            logIpc(QStringLiteral("explorer_play_broker_unavailable"), {
                {QStringLiteral("request_id"), requestId},
                {QStringLiteral("path_count"), explorerPlayPaths.size()},
                {QStringLiteral("server"), kExplorerServerName}
            });
            QTextStream(stderr) << "EXPLORER_IPC_UNAVAILABLE\n";
            return 4;
        }
    }

    // Keep the original IPC endpoint and request shape unchanged for LSR.
    QLockFile ipcLock(appLocalDir + QStringLiteral("/ipc-server.lock"));
    bool ipcLockOwned = false;
    if (hasExternalAdd) {
        ipcLockOwned = ipcLock.tryLock(0);
        if (!ipcLockOwned) {
            QJsonArray requestPaths;
            for (const QString& path : addPaths) requestPaths.append(path);
            QJsonObject request{
                {QStringLiteral("type"), QStringLiteral("add")},
                {QStringLiteral("request_id"), requestId},
                {QStringLiteral("path"), addPaths.value(0)},
                {QStringLiteral("paths"), requestPaths}
            };
            QJsonObject response;
            if (forwardToPrimary(kServerName, request, &response)) {
                QTextStream(stdout) << QJsonDocument(response).toJson(QJsonDocument::Compact) << '\n';
                const QString result = response.value(QStringLiteral("result")).toString();
                logIpc(QStringLiteral("external_add_forwarded_exit"), {
                    {QStringLiteral("request_id"), requestId},
                    {QStringLiteral("path_count"), addPaths.size()},
                    {QStringLiteral("result"), result}
                });
                return (result == QStringLiteral("SUCCESS")
                        || result == QStringLiteral("PARTIAL_SUCCESS")
                        || result == QStringLiteral("DUPLICATE_REQUEST")) ? 0 : 5;
            }
            ipcLockOwned = ipcLock.tryLock(0);
            if (!ipcLockOwned) {
                logIpc(QStringLiteral("external_add_broker_unavailable"), {
                    {QStringLiteral("request_id"), requestId},
                    {QStringLiteral("path"), addPaths.value(0)},
                    {QStringLiteral("path_count"), addPaths.size()}
                });
                QTextStream(stderr) << "IPC_UNAVAILABLE\\n";
                return 4;
            }
        }
    } else {
        ipcLockOwned = ipcLock.tryLock(0);
    }

    // Acquire a settings profile only after an external request has been
    // forwarded. A normal --lsr-add client should not leave an unused profile.
    QLockFile primaryProfileLock(configDir + QStringLiteral("/primary-profile.lock"));
    const bool isPrimaryProfile = primaryProfileLock.tryLock(0);
    if (isPrimaryProfile) {
        resetIpcLog();
        const QString playbackCachePath = QDir(appLocalDir).filePath(QStringLiteral("PlaybackCache"));
        if (QFileInfo::exists(playbackCachePath))
            QDir(playbackCachePath).removeRecursively();
    }
    logIpc(QStringLiteral("process_start"), {
        {QStringLiteral("version"), QCoreApplication::applicationVersion()},
        {QStringLiteral("pid"), static_cast<qint64>(QCoreApplication::applicationPid())}
    });
    if (isPrimaryProfile) {
        logIpc(QStringLiteral("command_line_parsed"), {
            {QStringLiteral("external_add"), hasExternalAdd},
            {QStringLiteral("explorer_play"), hasExplorerPlay},
            {QStringLiteral("request_id"), requestId},
            {QStringLiteral("path"), addPaths.value(0)},
            {QStringLiteral("paths"), commandLinePaths},
            {QStringLiteral("path_count"), addPaths.size()},
            {QStringLiteral("startup_play_path"), startupPlayPaths.value(0)},
            {QStringLiteral("startup_play_paths"), startupPlayArray},
            {QStringLiteral("startup_play_count"), startupPlayPaths.size()},
            {QStringLiteral("explorer_play_paths"), explorerPlayArray},
            {QStringLiteral("explorer_play_count"), explorerPlayPaths.size()}
        });
    }
    const QString primarySettingsPath = configDir + QStringLiteral("/settings.json");
    QString settingsFilePath = primarySettingsPath;
    if (!isPrimaryProfile) {
        const QString instancesDir = configDir + QStringLiteral("/instances");
        if (!QDir().mkpath(instancesDir)) {
            logIpc(QStringLiteral("startup_failed"), {{QStringLiteral("reason"), QStringLiteral("instance_profile_directory_unavailable")}});
            return 3;
        }
        settingsFilePath = instancesDir + QStringLiteral("/settings-")
                           + QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".json");
        if (QFileInfo::exists(primarySettingsPath)) QFile::copy(primarySettingsPath, settingsFilePath);
    }
    logIpc(QStringLiteral("settings_profile_selected"), {
        {QStringLiteral("primary_profile"), isPrimaryProfile},
        {QStringLiteral("settings_file"), settingsFilePath}
    });

    PlayerWindow player(nullptr, settingsFilePath);
    player.show();

    // Explorer may invoke a legacy context-menu command once per selected file.
    // Collect those per-file launches through the IPC broker and dispatch one
    // playlist operation after the short burst of shell activations has settled.
    QStringList pendingExplorerPlayPaths;
    QTimer explorerPlayBatchTimer;
    explorerPlayBatchTimer.setSingleShot(true);
    QObject::connect(&explorerPlayBatchTimer, &QTimer::timeout, &app,
                     [&player, &pendingExplorerPlayPaths]() {
        const QStringList batch = pendingExplorerPlayPaths;
        pendingExplorerPlayPaths.clear();
        if (batch.isEmpty()) return;
        const QString result = player.playExternalFilesNow(batch);
        QJsonArray batchPaths;
        for (const QString& path : batch) batchPaths.append(path);
        logIpc(QStringLiteral("explorer_play_batch_dispatched"), {
            {QStringLiteral("paths"), batchPaths},
            {QStringLiteral("path_count"), batch.size()},
            {QStringLiteral("result"), result},
            {QStringLiteral("pid"), static_cast<qint64>(QCoreApplication::applicationPid())}
        });
    });
    auto enqueueExplorerPaths = [&](const QStringList& paths) -> int {
        int acceptedCount = 0;
        for (const QString& supplied : paths) {
            const QString trimmed = supplied.trimmed();
            if (trimmed.isEmpty()) continue;
            const QFileInfo candidate(trimmed);
            if (!candidate.exists() || !candidate.isFile() || !candidate.isReadable()) continue;
            const QString normalized = QDir::cleanPath(candidate.absoluteFilePath());
            if (!pendingExplorerPlayPaths.contains(normalized, Qt::CaseInsensitive))
                pendingExplorerPlayPaths.push_back(normalized);
            ++acceptedCount;
        }
        if (acceptedCount > 0) explorerPlayBatchTimer.start(1200);
        logIpc(QStringLiteral("explorer_play_paths_enqueued"), {
            {QStringLiteral("incoming_count"), paths.size()},
            {QStringLiteral("accepted_count"), acceptedCount},
            {QStringLiteral("pending_count"), pendingExplorerPlayPaths.size()},
            {QStringLiteral("pid"), static_cast<qint64>(QCoreApplication::applicationPid())}
        });
        return acceptedCount;
    };

    // A normal desktop launch starts idle. Only an explicit media argument
    // starts playback; LSR --lsr-add remains a playlist-only operation.
    if (!startupPlayPaths.isEmpty()) {
        QTimer::singleShot(0, &player, [&player, startupPlayPaths]() {
            const bool isBatch = startupPlayPaths.size() > 1;
            const QString result = isBatch
                ? player.playExternalFilesNow(startupPlayPaths)
                : player.playExternalFileNow(startupPlayPaths.first());
            QJsonArray paths;
            for (const QString& path : startupPlayPaths) paths.append(path);
            logIpc(isBatch ? QStringLiteral("explorer_multi_file_play")
                           : QStringLiteral("explorer_file_play"), {
                {QStringLiteral("path"), startupPlayPaths.first()},
                {QStringLiteral("paths"), paths},
                {QStringLiteral("path_count"), startupPlayPaths.size()},
                {QStringLiteral("result"), result}
            });
        });
    }
    logIpc(QStringLiteral("player_window_ready"), {
        {QStringLiteral("pid"), static_cast<qint64>(QCoreApplication::applicationPid())},
        {QStringLiteral("primary_profile"), isPrimaryProfile}
    });

    auto handleRequest = [&player, &enqueueExplorerPaths, &pendingExplorerPlayPaths](const QJsonObject& request) -> QJsonObject {
        const QString type = request.value(QStringLiteral("type")).toString(QStringLiteral("add"));
        QString requestId = request.value(QStringLiteral("request_id")).toString();
        if (requestId.isEmpty()) requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QStringList paths;
        const QJsonArray suppliedPaths = request.value(QStringLiteral("paths")).toArray();
        if (!suppliedPaths.isEmpty()) {
            for (const QJsonValue& value : suppliedPaths) {
                const QString supplied = value.toString().trimmed();
                paths << (supplied.isEmpty() ? QString() : QDir::cleanPath(QFileInfo(supplied).absoluteFilePath()));
            }
        } else {
            const QString suppliedPath = request.value(QStringLiteral("path")).toString().trimmed();
            if (!suppliedPath.isEmpty())
                paths << QDir::cleanPath(QFileInfo(suppliedPath).absoluteFilePath());
        }
        const QString path = paths.value(0);
        logIpc(QStringLiteral("request_received"), {
            {QStringLiteral("type"), type},
            {QStringLiteral("request_id"), requestId},
            {QStringLiteral("path"), path},
            {QStringLiteral("paths"), QJsonArray::fromStringList(paths)},
            {QStringLiteral("path_count"), paths.size()},
            {QStringLiteral("pid"), static_cast<qint64>(QCoreApplication::applicationPid())}
        });

        if (type == QStringLiteral("activate")) {
            player.showNormal();
            player.raise();
            player.activateWindow();
            logIpc(QStringLiteral("request_completed"), {{QStringLiteral("type"), type}, {QStringLiteral("request_id"), requestId}, {QStringLiteral("result"), QStringLiteral("SUCCESS")} });
            return makeResponse(requestId, QStringLiteral("SUCCESS"), QString(), QString(), QString());
        }

        if (type == QStringLiteral("explorer_play")) {
            const int acceptedCount = enqueueExplorerPaths(paths);
            if (acceptedCount <= 0) {
                logIpc(QStringLiteral("explorer_play_request_rejected"), {
                    {QStringLiteral("request_id"), requestId},
                    {QStringLiteral("requested_count"), paths.size()},
                    {QStringLiteral("reason"), QStringLiteral("no_readable_media_paths")}
                });
                return makeResponse(requestId, QStringLiteral("INVALID_PATH"), path, QString(), QString());
            }
            player.showNormal();
            player.raise();
            player.activateWindow();
            QJsonObject response = makeResponse(requestId, QStringLiteral("QUEUED"), path, QString(), QString());
            response.insert(QStringLiteral("queued_count"), acceptedCount);
            response.insert(QStringLiteral("pending_count"), pendingExplorerPlayPaths.size());
            response.insert(QStringLiteral("paths"), QJsonArray::fromStringList(paths));
            logIpc(QStringLiteral("explorer_play_request_queued"), {
                {QStringLiteral("request_id"), requestId},
                {QStringLiteral("requested_count"), paths.size()},
                {QStringLiteral("queued_count"), acceptedCount},
                {QStringLiteral("pending_count"), pendingExplorerPlayPaths.size()}
            });
            return response;
        }

        QSettings cache(requestCachePath(), QSettings::IniFormat);
        const QString cacheKey = requestCacheKey(requestId, paths);
        if (cache.contains(QStringLiteral("processed/") + cacheKey)) {
            logIpc(QStringLiteral("request_duplicate"), {{QStringLiteral("request_id"), requestId}, {QStringLiteral("path"), path}, {QStringLiteral("path_count"), paths.size()}});
            const QByteArray previous = cache.value(QStringLiteral("processed/") + cacheKey).toByteArray();
            QJsonParseError error{};
            const auto doc = QJsonDocument::fromJson(previous, &error);
            if (error.error == QJsonParseError::NoError && doc.isObject()) {
                QJsonObject duplicate = doc.object();
                duplicate.insert(QStringLiteral("result"), QStringLiteral("DUPLICATE_REQUEST"));
                return duplicate;
            }
            return makeResponse(requestId, QStringLiteral("DUPLICATE_REQUEST"), path,
                                QStringLiteral("syplayer.default.album.v1"), QString());
        }

        QString albumId, albumName;
        QStringList acceptedPaths, rejectedPaths;
        QString result = player.addExternalFilesToDefaultAlbum(paths, &acceptedPaths, &rejectedPaths, &albumId, &albumName);
        QJsonObject response = makeResponse(requestId, result, path, albumId, albumName);
        response.insert(QStringLiteral("paths"), QJsonArray::fromStringList(paths));
        response.insert(QStringLiteral("accepted_paths"), QJsonArray::fromStringList(acceptedPaths));
        response.insert(QStringLiteral("rejected_paths"), QJsonArray::fromStringList(rejectedPaths));
        response.insert(QStringLiteral("accepted_count"), acceptedPaths.size());
        response.insert(QStringLiteral("rejected_count"), rejectedPaths.size());
        logIpc(QStringLiteral("request_path_validation"), {
            {QStringLiteral("request_id"), requestId},
            {QStringLiteral("requested_count"), paths.size()},
            {QStringLiteral("accepted_count"), acceptedPaths.size()},
            {QStringLiteral("rejected_count"), rejectedPaths.size()}
        });
        if (result == QStringLiteral("SUCCESS") || result == QStringLiteral("PARTIAL_SUCCESS")) {
            cache.setValue(QStringLiteral("processed/") + cacheKey,
                           QJsonDocument(response).toJson(QJsonDocument::Compact));
            cache.sync();
            const QSettings::Status cacheStatus = cache.status();
            logIpc(QStringLiteral("request_cache_sync"), {{QStringLiteral("request_id"), requestId}, {QStringLiteral("status"), static_cast<int>(cacheStatus)}});
            if (cacheStatus != QSettings::NoError) {
                logIpc(QStringLiteral("request_cache_sync_failed"), {{QStringLiteral("request_id"), requestId}, {QStringLiteral("path"), path}, {QStringLiteral("path_count"), paths.size()}});
                response.insert(QStringLiteral("result"), QStringLiteral("INTERNAL_ERROR"));
                result = QStringLiteral("INTERNAL_ERROR");
            }
        }
        logIpc(QStringLiteral("request_completed"), {
            {QStringLiteral("type"), type},
            {QStringLiteral("request_id"), requestId},
            {QStringLiteral("path"), path},
            {QStringLiteral("path_count"), paths.size()},
            {QStringLiteral("accepted_count"), acceptedPaths.size()},
            {QStringLiteral("rejected_count"), rejectedPaths.size()},
            {QStringLiteral("album_id"), albumId},
            {QStringLiteral("album_name"), albumName},
            {QStringLiteral("result"), result}
        });
        return response;
    };

    QLocalServer server;
    QLocalServer explorerServer;
    auto attachRequestHandler = [&](QLocalServer* endpoint) {
        QObject::connect(endpoint, &QLocalServer::newConnection, &app, [endpoint, &handleRequest]() {
            while (endpoint->hasPendingConnections()) {
                QLocalSocket* socket = endpoint->nextPendingConnection();
                QObject::connect(socket, &QLocalSocket::readyRead, socket, [socket, &handleRequest]() {
                    QByteArray buffer = socket->property("requestBuffer").toByteArray();
                    buffer += socket->readAll();
                    const int newline = buffer.indexOf('\n');
                    if ((newline < 0 && buffer.size() > 1024 * 1024) || newline > 1024 * 1024) {
                        logIpc(QStringLiteral("request_rejected"), {{QStringLiteral("reason"), QStringLiteral("request_too_large")}, {QStringLiteral("bytes"), buffer.size()}});
                        const QByteArray payload = QJsonDocument(makeResponse(QString(), QStringLiteral("INVALID_PATH"), QString(), QString(), QString())).toJson(QJsonDocument::Compact) + '\n';
                        socket->write(payload);
                        socket->flush();
                        socket->disconnectFromServer();
                        return;
                    }
                    socket->setProperty("requestBuffer", buffer);
                    if (newline < 0) return;
                    QJsonParseError error{};
                    const auto doc = QJsonDocument::fromJson(buffer.left(newline), &error);
                    QJsonObject response;
                    if (error.error == QJsonParseError::NoError && doc.isObject())
                        response = handleRequest(doc.object());
                    else {
                        logIpc(QStringLiteral("request_rejected"), {{QStringLiteral("reason"), error.errorString()}, {QStringLiteral("bytes"), newline >= 0 ? newline : buffer.size()}});
                        response = makeResponse(QString(), QStringLiteral("INVALID_PATH"), QString(), QString(), QString());
                    }
                    QByteArray payload = QJsonDocument(response).toJson(QJsonDocument::Compact);
                    payload.append('\n');
                    socket->write(payload);
                    socket->flush();
                    socket->disconnectFromServer();
                });
                QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
    };
    attachRequestHandler(&server);
    attachRequestHandler(&explorerServer);

    auto startIpcServer = [&]() -> bool {
        if (server.isListening()) return true;
        if (!ipcLockOwned) {
            if (!ipcLock.tryLock(0)) return false;
            ipcLockOwned = true;
        }
        // Only the current lock owner is allowed to remove a stale endpoint.
        QLocalServer::removeServer(kServerName);
        if (!server.listen(kServerName)) {
            logIpc(QStringLiteral("ipc_server_listen_failed"), {{QStringLiteral("server"), kServerName}, {QStringLiteral("error"), server.errorString()}});
            ipcLock.unlock();
            ipcLockOwned = false;
            return false;
        }
        logIpc(QStringLiteral("ipc_server_listening"), {
            {QStringLiteral("server"), kServerName},
            {QStringLiteral("pid"), static_cast<qint64>(QCoreApplication::applicationPid())}
        });
        return true;
    };

    auto startExplorerIpcServer = [&]() -> bool {
        if (explorerServer.isListening()) return true;
        if (!explorerIpcLockOwned) {
            if (!explorerIpcLock.tryLock(0)) return false;
            explorerIpcLockOwned = true;
        }
        QLocalServer::removeServer(kExplorerServerName);
        if (!explorerServer.listen(kExplorerServerName)) {
            logIpc(QStringLiteral("explorer_ipc_server_listen_failed"), {
                {QStringLiteral("server"), kExplorerServerName},
                {QStringLiteral("error"), explorerServer.errorString()}
            });
            explorerIpcLock.unlock();
            explorerIpcLockOwned = false;
            return false;
        }
        logIpc(QStringLiteral("explorer_ipc_server_listening"), {
            {QStringLiteral("server"), kExplorerServerName},
            {QStringLiteral("pid"), static_cast<qint64>(QCoreApplication::applicationPid())}
        });
        return true;
    };

    if (!startIpcServer()) {
        logIpc(QStringLiteral("ipc_server_role_deferred"), {{QStringLiteral("pid"), static_cast<qint64>(QCoreApplication::applicationPid())}});
    }
    if (!startExplorerIpcServer()) {
        logIpc(QStringLiteral("explorer_ipc_server_role_deferred"), {{QStringLiteral("pid"), static_cast<qint64>(QCoreApplication::applicationPid())}});
    }
    QTimer serverPromotionTimer;
    serverPromotionTimer.setInterval(1200);
    QObject::connect(&serverPromotionTimer, &QTimer::timeout, &app, [&]() {
        startIpcServer();
        startExplorerIpcServer();
    });
    serverPromotionTimer.start();

    if (hasExplorerPlay) {
        if (!explorerServer.isListening()) {
            logIpc(QStringLiteral("explorer_play_startup_failed"), {
                {QStringLiteral("request_id"), requestId},
                {QStringLiteral("server"), kExplorerServerName},
                {QStringLiteral("error"), explorerServer.errorString()}
            });
            QTextStream(stderr) << "EXPLORER_IPC_LISTEN_FAILED\\n";
            return 7;
        }
        const int queuedCount = enqueueExplorerPaths(explorerPlayPaths);
        if (queuedCount <= 0) {
            logIpc(QStringLiteral("explorer_play_primary_queue_failed"), {
                {QStringLiteral("request_id"), requestId},
                {QStringLiteral("requested_count"), explorerPlayPaths.size()}
            });
            return 2;
        }
        logIpc(QStringLiteral("explorer_play_primary_queued"), {
            {QStringLiteral("request_id"), requestId},
            {QStringLiteral("queued_count"), queuedCount}
        });
    }

    if (hasExternalAdd) {
        if (!server.isListening()) {
            logIpc(QStringLiteral("startup_failed"), {{QStringLiteral("reason"), QStringLiteral("ipc_server_not_started_before_external_add")}});
            QTextStream(stderr) << "IPC_LISTEN_FAILED\n";
            return 6;
        }
        logIpc(QStringLiteral("primary_startup_add"), {{QStringLiteral("request_id"), requestId}, {QStringLiteral("path"), addPaths.value(0)}, {QStringLiteral("path_count"), addPaths.size()}});
        QJsonArray requestPaths;
        for (const QString& path : addPaths) requestPaths.append(path);
        const QJsonObject response = handleRequest({
            {QStringLiteral("type"), QStringLiteral("add")},
            {QStringLiteral("request_id"), requestId},
            {QStringLiteral("path"), addPaths.value(0)},
            {QStringLiteral("paths"), requestPaths}
        });
        QTextStream(stdout) << QJsonDocument(response).toJson(QJsonDocument::Compact) << '\n';
        logIpc(QStringLiteral("primary_startup_add_result"), {{QStringLiteral("request_id"), requestId}, {QStringLiteral("result"), response.value(QStringLiteral("result"))}});
    }

    const int exitCode = app.exec();
    logIpc(QStringLiteral("process_exit"), {{QStringLiteral("exit_code"), exitCode}});
    return exitCode;
}
