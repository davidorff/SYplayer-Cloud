#include "mpvengine.h"
#include <mpv/client.h>
static_assert(MPV_CLIENT_API_VERSION == MPV_MAKE_VERSION(2, 6), "SYplayer requires libmpv 0.42.0 client API headers");
#include <QStringList>
#include <QFileInfo>
#include <QCoreApplication>
#include <QTimer>
#include <QDebug>
#include <QJsonArray>
#include <algorithm>
#include <vector>
#include <cstddef>
#include <string>
#include <cmath>
#include <limits>
#include <cstring>
#include <functional>
#ifdef Q_OS_WIN
#include <windows.h>
#include <dxgi1_2.h>
#endif

namespace {
#ifdef Q_OS_WIN
DLL_DIRECTORY_COOKIE g_mpvDllDirectoryCookie = nullptr;

bool isPrimaryDisplayAmdAdapter() {
    IDXGIFactory1* factory = nullptr;
    const HRESULT factoryResult = CreateDXGIFactory1(
        __uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory));
    if (FAILED(factoryResult) || !factory) return false;

    bool primaryDisplayIsAmd = false;
    for (UINT adapterIndex = 0; ; ++adapterIndex) {
        IDXGIAdapter1* adapter = nullptr;
        const HRESULT adapterResult = factory->EnumAdapters1(adapterIndex, &adapter);
        if (adapterResult == DXGI_ERROR_NOT_FOUND) break;
        if (FAILED(adapterResult) || !adapter) break;

        DXGI_ADAPTER_DESC1 adapterDescription{};
        const bool isAmdHardware = SUCCEEDED(adapter->GetDesc1(&adapterDescription)) &&
            adapterDescription.VendorId == 0x1002 &&
            (adapterDescription.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0;
        if (isAmdHardware) {
            for (UINT outputIndex = 0; ; ++outputIndex) {
                IDXGIOutput* output = nullptr;
                const HRESULT outputResult = adapter->EnumOutputs(outputIndex, &output);
                if (outputResult == DXGI_ERROR_NOT_FOUND) break;
                if (FAILED(outputResult) || !output) break;

                DXGI_OUTPUT_DESC outputDescription{};
                if (SUCCEEDED(output->GetDesc(&outputDescription)) &&
                    outputDescription.AttachedToDesktop && outputDescription.Monitor) {
                    MONITORINFO monitorInfo{};
                    monitorInfo.cbSize = sizeof(monitorInfo);
                    if (GetMonitorInfoW(outputDescription.Monitor, &monitorInfo) &&
                        (monitorInfo.dwFlags & MONITORINFOF_PRIMARY) != 0) {
                        primaryDisplayIsAmd = true;
                    }
                }
                output->Release();
                if (primaryDisplayIsAmd) break;
            }
        }
        adapter->Release();
        if (primaryDisplayIsAmd) break;
    }
    factory->Release();
    return primaryDisplayIsAmd;
}
#endif
// Use the official mpv 0.42.0 enum values from <mpv/client.h> directly.
struct MpvEvent { int eventId; int error; std::uint64_t replyUserdata; void* data; };
struct MpvEventEndFile { int reason; int error; std::uint64_t playlistEntryId; std::uint64_t playlistInsertId; };

struct SyncDiagnosticProperty { const char* property; const char* key; int format; };
const SyncDiagnosticProperty kSyncDiagnosticProperties[] = {
    {"time-pos", "time_pos_sec", MPV_FORMAT_DOUBLE},
    {"audio-pts", "audio_pts_sec", MPV_FORMAT_DOUBLE},
    {"avsync", "avsync_sec", MPV_FORMAT_DOUBLE},
    {"total-avsync-change", "total_avsync_change_sec", MPV_FORMAT_DOUBLE},
    {"vo-presentation-delay", "vo_presentation_delay_sec", MPV_FORMAT_DOUBLE},
    {"audio-delay", "audio_delay_sec", MPV_FORMAT_DOUBLE},
    {"demuxer-cache-duration", "demuxer_cache_duration_sec", MPV_FORMAT_DOUBLE},
    {"demuxer-cache-time", "demuxer_cache_time_sec", MPV_FORMAT_DOUBLE},
    {"estimated-vf-fps", "estimated_video_fps", MPV_FORMAT_DOUBLE},
    {"estimated-frame-number", "estimated_frame_number", MPV_FORMAT_INT64},
    {"current-demuxer", "demuxer_name", MPV_FORMAT_STRING},
    {"current-tracks/video/demux-fps", "video_track_demux_fps", MPV_FORMAT_DOUBLE},
    {"decoder-frame-drop-count", "decoder_frame_drop_count", MPV_FORMAT_INT64},
    {"frame-drop-count", "vo_frame_drop_count", MPV_FORMAT_INT64},
    {"vo-delayed-frame-count", "vo_delayed_frame_count", MPV_FORMAT_INT64},
    {"stream-pos", "stream_pos_bytes", MPV_FORMAT_INT64},
    {"stream-end", "stream_end_bytes", MPV_FORMAT_INT64},
    {"demuxer-cache-state", "demuxer_cache_state", MPV_FORMAT_NODE},
    {"hwdec-current", "hwdec_current", MPV_FORMAT_STRING},
    {"hwdec-interop", "hwdec_interop", MPV_FORMAT_STRING},
    {"current-vo", "video_output_driver", MPV_FORMAT_STRING},
    {"current-tracks/video/codec", "video_codec", MPV_FORMAT_STRING},
    {"current-tracks/video/codec-profile", "video_codec_profile", MPV_FORMAT_STRING},
    {"current-tracks/video/decoder", "video_decoder", MPV_FORMAT_STRING},
    {"current-tracks/video/decoder-desc", "video_decoder_desc", MPV_FORMAT_STRING},
    {"current-tracks/video/format-name", "video_format", MPV_FORMAT_STRING},
    {"video-frame-info/picture-type", "video_frame_picture_type", MPV_FORMAT_STRING},
    {"current-tracks/audio/codec", "audio_codec", MPV_FORMAT_STRING},
    {"current-ao", "audio_output_driver", MPV_FORMAT_STRING},
    {"video-sync", "video_sync_mode", MPV_FORMAT_STRING},
    {"seeking", "seeking", MPV_FORMAT_FLAG},
    {"paused-for-cache", "paused_for_cache", MPV_FORMAT_FLAG},
    {"demuxer-cache-idle", "demuxer_cache_idle", MPV_FORMAT_FLAG},
    {"vo-configured", "vo_configured", MPV_FORMAT_FLAG},
    {"pause", "paused", MPV_FORMAT_FLAG}
};
}

MpvEngine::MpvEngine(QObject* parent) : QObject(parent), library_() {
    pendingLoadTimer_.setSingleShot(true);
    connect(&pendingLoadTimer_, &QTimer::timeout, this, [this] {
        if (!handle_ || stopBeforePendingLoad_ || pendingLoadFile_.isEmpty()) return;
        const QString path = pendingLoadFile_;
        const double audioDelay = pendingLoadAudioDelay_;
        pendingLoadFile_.clear();
        pendingLoadAudioDelay_ = 0.0;
        qInfo() << "MPV previous file unloaded; opening queued next file";
        issueLoadFile(path, audioDelay);
    });
}
MpvEngine::~MpvEngine() {
    if (handle_ && terminate_) terminate_(handle_);
    handle_ = nullptr;
    if (library_.isLoaded()) library_.unload();
}

bool MpvEngine::resolve(QString* error) {
    const QStringList names = {"mpv_create", "mpv_initialize", "mpv_terminate_destroy", "mpv_set_option_string",
        "mpv_set_property_string", "mpv_get_property", "mpv_get_property_string", "mpv_set_property",
        "mpv_command", "mpv_command_async", "mpv_free", "mpv_free_node_contents", "mpv_wait_event", "mpv_observe_property"};
    for (const auto& n : names) if (!library_.resolve(n.toLatin1().constData())) {
        if (error) *error = QStringLiteral("libmpv API를 찾을 수 없습니다: %1").arg(n);
        return false;
    }
    create_ = reinterpret_cast<CreateFn>(library_.resolve("mpv_create"));
    initialize_ = reinterpret_cast<InitializeFn>(library_.resolve("mpv_initialize"));
    terminate_ = reinterpret_cast<TerminateFn>(library_.resolve("mpv_terminate_destroy"));
    setOption_ = reinterpret_cast<SetOptionFn>(library_.resolve("mpv_set_option_string"));
    setPropertyString_ = reinterpret_cast<SetPropertyStringFn>(library_.resolve("mpv_set_property_string"));
    getProperty_ = reinterpret_cast<GetPropertyFn>(library_.resolve("mpv_get_property"));
    getPropertyString_ = reinterpret_cast<GetPropertyStringFn>(library_.resolve("mpv_get_property_string"));
    setProperty_ = reinterpret_cast<SetPropertyFn>(library_.resolve("mpv_set_property"));
    command_ = reinterpret_cast<CommandFn>(library_.resolve("mpv_command"));
    commandAsync_ = reinterpret_cast<CommandAsyncFn>(library_.resolve("mpv_command_async"));
    free_ = reinterpret_cast<FreeFn>(library_.resolve("mpv_free"));
    freeNode_ = reinterpret_cast<FreeNodeFn>(library_.resolve("mpv_free_node_contents"));
    waitEvent_ = reinterpret_cast<WaitEventFn>(library_.resolve("mpv_wait_event"));
    observeProperty_ = reinterpret_cast<ObservePropertyFn>(library_.resolve("mpv_observe_property"));
    return true;
}

bool MpvEngine::setOption(const char* name, const QString& value, QString* error) {
    const QByteArray utf8 = value.toUtf8();
    const int rc = setOption_(handle_, name, utf8.constData());
    if (rc < 0 && error) *error = QStringLiteral("mpv 옵션 설정 실패: %1 (%2)").arg(QString::fromLatin1(name)).arg(rc);
    return rc >= 0;
}

bool MpvEngine::initialize(quintptr videoWindowId, const QString& libraryPath, QString* error) {
    if (handle_) return true;
    library_.setFileName(libraryPath);
#ifdef Q_OS_WIN
    const std::wstring mpvDirectory = QFileInfo(libraryPath).absolutePath().toStdWString();
    const DWORD searchFlags = LOAD_LIBRARY_SEARCH_DEFAULT_DIRS | LOAD_LIBRARY_SEARCH_USER_DIRS;
    if (SetDefaultDllDirectories(searchFlags)) {
        if (!g_mpvDllDirectoryCookie) g_mpvDllDirectoryCookie = AddDllDirectory(mpvDirectory.c_str());
    }
    if (!g_mpvDllDirectoryCookie) SetDllDirectoryW(mpvDirectory.c_str());
#endif
    if (!library_.load()) {
        if (error) *error = QStringLiteral("libmpv-2.dll을 불러오지 못했습니다: %1").arg(library_.errorString());
        return false;
    }
    if (!resolve(error)) return false;
    const bool amdPrimaryDisplay = isPrimaryDisplayAmdAdapter();
    const auto initializeProfile = [this, videoWindowId](
        bool forceSoftwareDecode, QString* attemptError) {
        handle_ = create_();
        if (!handle_) {
            if (attemptError) *attemptError = QStringLiteral("libmpv 인스턴스를 생성하지 못했습니다.");
            return false;
        }

        const bool commonOptionsOk =
            setOption("terminal", "no", attemptError) &&
            setOption("config", "no", attemptError) &&
            setOption("input-default-bindings", "no", attemptError) &&
            // Match mpv's normal input engine defaults. Repeat generation is owned
            // by libmpv; Windows auto-repeat messages are not forwarded as seeks.
            setOption("input-ar-delay", "200", attemptError) &&
            setOption("input-ar-rate", "40", attemptError) &&
            setOption("input-vo-keyboard", "no", attemptError) &&
            setOption("osc", "no", attemptError) &&
            setOption("osd-level", "0", attemptError) &&
            setOption("keep-open", "yes", attemptError) &&
            // Keep the MPV playback clock relative to the first media timestamp.
            // Fragmented MP4 files may start at a non-zero tfdt timestamp.
            setOption("rebase-start-time", "yes", attemptError) &&
            // Prefer a valid trailing fragmented-MP4 mfra/tfra random-access index
            // when FFmpeg's MOV demuxer encounters one. If absent/inconsistent,
            // libavformat keeps its normal index construction fallback.
            setOption("demuxer-lavf-o", "use_mfra_for=pts", attemptError) &&
            setOption("force-window", "no", attemptError);

        // 0.2.85 confirmed that software decoding alone did not resolve the
        // user's frozen-picture / delayed-audio seek symptom while gpu-next
        // remained the active Vulkan video output. For 0.2.86, use the already
        // supported D3D11 video-output path directly, keeping software decode
        // on AMD so the renderer is the only changed variable from 0.2.85.
        // Non-AMD displays retain their existing D3D11VA/DXVA2 decode policy.
        const bool videoOptionsOk = commonOptionsOk &&
            setOption("vo", "gpu", attemptError) &&
            setOption("gpu-context", "d3d11", attemptError) &&
            setOption("hwdec", forceSoftwareDecode
                ? QStringLiteral("no") : QStringLiteral("d3d11va,dxva2,auto-safe"),
                attemptError);

        const bool optionsOk = videoOptionsOk &&
            setOption("d3d11va-zero-copy", "no", attemptError) &&
            setOption("hwdec-extra-frames", "auto", attemptError) &&
            // Keep the separate decoder queue disabled: it is unnecessary for the
            // current hardware-decoding path and can add queued frame memory.
            setOption("vd-queue-enable", "no", attemptError) &&
            // Bound software-decoder worker fan-out on fallback codecs.
            setOption("vd-lavc-threads", "6", attemptError) &&
            setOption("audio-client-name", "SYplayer", attemptError) &&
            setOption("ao", "wasapi", attemptError) &&
            setOption("volume", "100", attemptError) &&
            setOption("volume-max", "130", attemptError) &&
            setOption("wid", QString::number(videoWindowId), attemptError) &&
            setOption("cache", "yes", attemptError) &&
            setOption("demuxer-max-bytes", "24MiB", attemptError) &&
            setOption("demuxer-max-back-bytes", "8MiB", attemptError);

        if (!optionsOk) {
            terminate_(handle_);
            handle_ = nullptr;
            return false;
        }
        const int rc = initialize_(handle_);
        if (rc < 0) {
            if (attemptError)
                *attemptError = QStringLiteral("libmpv 초기화 실패 (%1)").arg(rc);
            terminate_(handle_);
            handle_ = nullptr;
            return false;
        }
        return true;
    };

    if (amdPrimaryDisplay) {
        QString amdError;
        if (!initializeProfile(true, &amdError)) {
            if (error) {
                *error = QStringLiteral("AMD D3D11 rendering + software decode initialization failed: %1")
                    .arg(amdError);
            }
            return false;
        }
        qInfo() << "SYplayer video route: AMD primary display / D3D11 renderer + software decode (hwdec=no)";
    } else {
        QString standardError;
        if (!initializeProfile(false, &standardError)) {
            if (error) *error = standardError;
            return false;
        }
        qInfo() << "SYplayer video route: existing D3D11 rendering + D3D11VA/DXVA2 decode";
    }

    registerSyncDiagnosticObservers();
    if (!registerKeyboardSeekBindings(error)) {
        terminate_(handle_); handle_ = nullptr; return false;
    }
    return true;
}

int MpvEngine::command(const QStringList& args) {
    if (!handle_ || !command_) return -1;
    std::vector<QByteArray> storage; storage.reserve(size_t(args.size()));
    std::vector<const char*> argv; argv.reserve(size_t(args.size()) + 1);
    for (const auto& a : args) storage.push_back(a.toUtf8());
    for (const auto& a : storage) argv.push_back(a.constData());
    argv.push_back(nullptr);
    const int rc = command_(handle_, argv.data());
    if (rc < 0) qWarning() << "libmpv command failed" << args << rc;
    return rc;
}
void MpvEngine::issueLoadFile(const QString& path, double audioDelay) {
    if (!handle_ || path.isEmpty()) return;
    const double safeDelay = std::isfinite(audioDelay) ? audioDelay : 0.0;
    const bool hasAudioOffset = std::abs(safeDelay) >= 0.000001;
    const QString videoSyncMode = hasAudioOffset ? QStringLiteral("desync")
                                                  : QStringLiteral("audio");
    // For positive audio delay, the required audio samples precede the video
    // seek target. Start the demuxer earlier by that amount, then use HR-seek
    // so video frames before the requested timestamp are decoded and discarded.
    // This avoids mpv waiting for audio samples that were skipped by the seek.
    const double demuxerPreroll = std::max(0.0, safeDelay);
    const QString localOptions = QStringLiteral(
        "audio-delay=%1,initial-audio-sync=yes,video-sync=%2,hr-seek-demuxer-offset=%3")
        .arg(QString::number(safeDelay, 'f', 3), videoSyncMode,
             QString::number(demuxerPreroll, 'f', 3));
    // mpv 0.42's loadfile options argument marks these options as file-local
    // before the new file begins decoding or starting audio output.
    command({"loadfile", path, "replace", "-1", localOptions});
    fileActive_ = true;
}
void MpvEngine::commandAsync(const QStringList& args) {
    if (!handle_ || !commandAsync_) return;
    std::vector<QByteArray> storage;
    storage.reserve(size_t(args.size()));
    std::vector<const char*> argv;
    argv.reserve(size_t(args.size()) + 1);
    for (const auto& value : args) storage.push_back(value.toUtf8());
    for (const auto& value : storage) argv.push_back(value.constData());
    argv.push_back(nullptr);
    const int rc = commandAsync_(handle_, 0, argv.data());
    if (rc < 0) qWarning() << "libmpv async command failed" << args << rc;
}
bool MpvEngine::registerKeyboardSeekBindings(QString* error) {
    const auto bind = [this, error](const QString& key, const QString& commandText) {
        const int rc = command({QStringLiteral("keybind"), key, commandText});
        if (rc < 0 && error) {
            *error = QStringLiteral("libmpv 키 반복 바인딩 등록 실패: %1 (%2)").arg(key).arg(rc);
        }
        return rc >= 0;
    };
    // Positive audio delay needs demuxer pre-roll. Use HR-seek in that mode;
    // otherwise retain the established fast keyframe seek behavior.
    const QString seekMode = audioDelay() > 0.000001
        ? QStringLiteral("relative+exact")
        : QStringLiteral("relative+keyframes");
    // libmpv's own input engine performs held-key repeat scheduling.
    return bind(QStringLiteral("LEFT"), QStringLiteral("repeatable seek -5 %1").arg(seekMode)) &&
           bind(QStringLiteral("RIGHT"), QStringLiteral("repeatable seek 5 %1").arg(seekMode)) &&
           bind(QStringLiteral("Shift+LEFT"), QStringLiteral("repeatable seek -10 %1").arg(seekMode)) &&
           bind(QStringLiteral("Shift+RIGHT"), QStringLiteral("repeatable seek 10 %1").arg(seekMode));
}
void MpvEngine::keyDown(const QString& keyName) {
    if (!keyName.isEmpty()) commandAsync({QStringLiteral("keydown"), keyName});
}
void MpvEngine::keyUp(const QString& keyName) {
    if (!keyName.isEmpty()) commandAsync({QStringLiteral("keyup"), keyName});
}
void MpvEngine::keyUpAll() {
    if (handle_) commandAsync({QStringLiteral("keyup")});
}
void MpvEngine::loadFile(const QString& path, double audioDelay) {
    if (!handle_ || path.isEmpty()) return;
    const double safeDelay = std::isfinite(audioDelay) ? audioDelay : 0.0;
    if (stopBeforePendingLoad_) {
        // Keep the most recently selected item and its file-local sync while
        // the previous media is being unloaded.
        pendingLoadFile_ = path;
        pendingLoadAudioDelay_ = safeDelay;
        return;
    }
    if (pendingLoadTimer_.isActive()) {
        pendingLoadFile_ = path;
        pendingLoadAudioDelay_ = safeDelay;
        pendingLoadTimer_.start(0);
        return;
    }
    if (fileActive_) {
        pendingLoadFile_ = path;
        pendingLoadAudioDelay_ = safeDelay;
        stopBeforePendingLoad_ = true;
        const quint64 generation = ++pendingStopGeneration_;
        qInfo() << "MPV file switch: stopping previous file before next load";
        command({"stop"});
        // A defensive fallback prevents a stuck playlist if an unusual demuxer
        // fails to deliver END_FILE after STOP. Normal path is event-driven.
        QTimer::singleShot(2000, this, [this, generation] {
            if (stopBeforePendingLoad_ && pendingStopGeneration_ == generation) {
                stopBeforePendingLoad_ = false;
                pendingLoadTimer_.start(250);
            }
        });
        return;
    }
    issueLoadFile(path, safeDelay);
}
void MpvEngine::togglePause() { if (!handle_) return; const int p = getFlag("pause", 0); int v = p ? 0 : 1; setProperty_(handle_, "pause", MPV_FORMAT_FLAG, &v); }
void MpvEngine::play() { int v = 0; if (handle_) setProperty_(handle_, "pause", MPV_FORMAT_FLAG, &v); }
void MpvEngine::pause() { int v = 1; if (handle_) setProperty_(handle_, "pause", MPV_FORMAT_FLAG, &v); }
void MpvEngine::stop() {
    pendingLoadTimer_.stop();
    pendingLoadFile_.clear();
    pendingLoadAudioDelay_ = 0.0;
    if (!handle_) {
        stopBeforePendingLoad_ = false;
        ++pendingStopGeneration_;
        return;
    }
    if (!fileActive_) {
        stopBeforePendingLoad_ = false;
        ++pendingStopGeneration_;
        command({"stop"});
        return;
    }
    // Keep the engine in an unloading state so an immediate user reopen is
    // queued until MPV confirms that the old file has actually been unloaded.
    stopBeforePendingLoad_ = true;
    const quint64 generation = ++pendingStopGeneration_;
    command({"stop"});
    QTimer::singleShot(2000, this, [this, generation] {
        if (stopBeforePendingLoad_ && pendingStopGeneration_ == generation) {
            stopBeforePendingLoad_ = false;
            fileActive_ = false;
            if (!pendingLoadFile_.isEmpty()) pendingLoadTimer_.start(250);
        }
    });
}
void MpvEngine::seekRelative(double seconds) {
    const char* mode = audioDelay() > 0.000001 ? "relative+exact" : "relative+keyframes";
    command({"seek", QString::number(seconds, 'f', 3), mode});
}
void MpvEngine::seekAbsolute(double seconds) {
    if (!timestampModeResolved_) return;
    const double target = std::max(0.0, seconds) +
        ((!timestampsRebased_ && timestampOffsetSeconds_ > 0.0) ? timestampOffsetSeconds_ : 0.0);
    command({"seek", QString::number(target, 'f', 3), "absolute", "exact"});
}
void MpvEngine::seekAbsoluteKeyframes(double seconds) {
    if (!timestampModeResolved_) return;
    const double target = std::max(0.0, seconds) +
        ((!timestampsRebased_ && timestampOffsetSeconds_ > 0.0) ? timestampOffsetSeconds_ : 0.0);
    const char* mode = audioDelay() > 0.000001 ? "absolute+exact" : "absolute+keyframes";
    command({"seek", QString::number(target, 'f', 3), mode});
}
void MpvEngine::setVolume(double volume) {
    if (!handle_) return;
    // mpv's soft-volume mixer uses a cubic response: gain = (volume/100)^3.
    // Convert the UI's linear 0-200% amplitude scale to that control curve.
    // This keeps 200% equal to 2x amplitude (+6.02 dB), not 8x.
    const double linearPercent = std::clamp(volume, 0.0, 200.0);
    const double mpvVolume = linearPercent <= 0.0
        ? 0.0 : 100.0 * std::cbrt(linearPercent / 100.0);
    double bounded = std::clamp(mpvVolume, 0.0, 130.0);
    setProperty_(handle_, "volume", MPV_FORMAT_DOUBLE, &bounded);
}
double MpvEngine::audioDelay() const {
    const double value = getDouble("audio-delay", 0.0);
    return std::isfinite(value) ? value : 0.0;
}
bool MpvEngine::setFileAudioSync(double seconds, QString* error) {
    if (!handle_ || !setProperty_ || !setPropertyString_) {
        if (error) *error = QStringLiteral("재생 엔진이 초기화되지 않았습니다.");
        return false;
    }
    if (!std::isfinite(seconds)) {
        if (error) *error = QStringLiteral("음성 싱크 값이 올바르지 않습니다.");
        return false;
    }

    const double previousDelay = audioDelay();
    const int previousInitialAudioSync = getFlag("initial-audio-sync", 1);
    const double previousPreroll = getDouble("hr-seek-demuxer-offset", 0.0);
    const QString previousVideoSync = getString("video-sync");
    const bool hasAudioOffset = std::abs(seconds) >= 0.000001;
    const QByteArray videoSyncMode = hasAudioOffset ? QByteArrayLiteral("desync")
                                                     : QByteArrayLiteral("audio");
    const double demuxerPreroll = std::max(0.0, seconds);

    // A positive audio delay means that the samples needed at the target video
    // timestamp are located earlier in the demuxer timeline. Preserve
    // initial-audio-sync, but pre-roll the demuxer so HR-seeks have those samples.
    auto restorePreviousOptions = [this, previousDelay, previousInitialAudioSync,
                                   previousPreroll, previousVideoSync] {
        double oldDelay = previousDelay;
        int oldInitialAudioSync = previousInitialAudioSync;
        double oldPreroll = previousPreroll;
        setProperty_(handle_, "file-local-options/audio-delay", MPV_FORMAT_DOUBLE, &oldDelay);
        setProperty_(handle_, "file-local-options/initial-audio-sync",
                     MPV_FORMAT_FLAG, &oldInitialAudioSync);
        setProperty_(handle_, "file-local-options/hr-seek-demuxer-offset",
                     MPV_FORMAT_DOUBLE, &oldPreroll);
        const QByteArray oldVideoSync = previousVideoSync.isEmpty()
            ? QByteArrayLiteral("audio") : previousVideoSync.toUtf8();
        setPropertyString_(handle_, "file-local-options/video-sync", oldVideoSync.constData());
        registerKeyboardSeekBindings(nullptr);
    };

    const int videoRc = setPropertyString_(handle_, "file-local-options/video-sync",
                                            videoSyncMode.constData());
    if (videoRc < 0) {
        if (error) *error = QStringLiteral("영상 재생 시계 분리 옵션 설정 실패 (%1)").arg(videoRc);
        return false;
    }

    int enabled = 1;
    const int syncRc = setProperty_(handle_, "file-local-options/initial-audio-sync",
                                    MPV_FORMAT_FLAG, &enabled);
    if (syncRc < 0) {
        restorePreviousOptions();
        if (error) *error = QStringLiteral("음성 초기 동기화 옵션 설정 실패 (%1)").arg(syncRc);
        return false;
    }

    double prerollValue = demuxerPreroll;
    const int prerollRc = setProperty_(handle_, "file-local-options/hr-seek-demuxer-offset",
                                       MPV_FORMAT_DOUBLE, &prerollValue);
    if (prerollRc < 0) {
        restorePreviousOptions();
        if (error) *error = QStringLiteral("탐색 사전 읽기 옵션 설정 실패 (%1)").arg(prerollRc);
        return false;
    }

    double value = seconds;
    const int delayRc = setProperty_(handle_, "file-local-options/audio-delay",
                                     MPV_FORMAT_DOUBLE, &value);
    if (delayRc < 0) {
        restorePreviousOptions();
        if (error) *error = QStringLiteral("현재 파일의 음성 싱크 변경 실패 (%1)").arg(delayRc);
        return false;
    }

    const double appliedDelay = getDouble("audio-delay", 1.0e99);
    const int appliedInitialAudioSync = getFlag("initial-audio-sync", 0);
    const double appliedPreroll = getDouble("hr-seek-demuxer-offset", 1.0e99);
    const QString appliedVideoSync = getString("video-sync");
    if (!std::isfinite(appliedDelay) || std::abs(appliedDelay - seconds) > 0.0005 ||
        !std::isfinite(appliedPreroll) || std::abs(appliedPreroll - demuxerPreroll) > 0.0005 ||
        appliedInitialAudioSync == 0 || appliedVideoSync != QString::fromUtf8(videoSyncMode)) {
        restorePreviousOptions();
        if (error) *error = QStringLiteral("음성 싱크 및 탐색 사전 읽기 옵션 적용값 검증 실패");
        return false;
    }
    if (!registerKeyboardSeekBindings(error)) {
        restorePreviousOptions();
        if (error && error->isEmpty())
            *error = QStringLiteral("음성 싱크에 맞는 탐색 키 설정 실패");
        return false;
    }
    return true;
}
bool MpvEngine::resyncAudioSyncAtCurrentPosition(QString* error) {
    if (!handle_ || !fileActive_) {
        if (error) *error = QStringLiteral("현재 재생 파일이 없습니다.");
        return false;
    }
    double currentPosition = 0.0;
    if (!tryTimePosition(&currentPosition)) {
        if (error) *error = QStringLiteral("현재 재생 위치가 아직 확정되지 않았습니다.");
        return false;
    }

    // Repeat an exact seek to the same video timestamp. mpv then rebuilds its
    // audio start PTS using the new audio-delay while preserving the video time.
    const double target = std::max(0.0, currentPosition) +
        ((!timestampsRebased_ && timestampOffsetSeconds_ > 0.0) ? timestampOffsetSeconds_ : 0.0);
    const int rc = command({"seek", QString::number(target, 'f', 3), "absolute", "exact"});
    if (rc < 0) {
        if (error) *error = QStringLiteral("현재 위치에서 음성 싱크 재적용 실패 (%1)").arg(rc);
        return false;
    }
    qInfo() << "MPV audio sync reapplied at unchanged video position:"
            << currentPosition << "audio-delay:" << audioDelay();
    return true;
}
void MpvEngine::toggleMute() { if (!handle_) return; int muted = getFlag("mute", 0) ? 0 : 1; setProperty_(handle_, "mute", MPV_FORMAT_FLAG, &muted); }
bool MpvEngine::setVideoAspectRatio(const QString& ratio, QString* error) {
    if (!handle_) { if (error) *error = QStringLiteral("재생 엔진이 초기화되지 않았습니다."); return false; }
    const QByteArray value = (ratio.isEmpty() || ratio == QStringLiteral("auto") ? QStringLiteral("no") : ratio).toUtf8();
    const int rc = setPropertyString_(handle_, "video-aspect-override", value.constData());
    if (rc < 0 && error) *error = QStringLiteral("화면 비율 변경 실패 (%1)").arg(rc);
    return rc >= 0;
}
double MpvEngine::volume() const { return getDouble("volume", 100); }
double MpvEngine::rawTimePosition() const {
    double value = 0.0;
    return tryRawTimePosition(&value) ? value : 0.0;
}
bool MpvEngine::tryRawTimePosition(double* seconds) const {
    if (!handle_ || !getProperty_ || !seconds) return false;
    double value = -1.0;
    if (getProperty_(handle_, "time-pos", MPV_FORMAT_DOUBLE, &value) < 0 ||
        !std::isfinite(value) || value < 0.0) return false;
    *seconds = value;
    return true;
}
double MpvEngine::demuxerStartTime() const {
    const double value = getDouble("demuxer-start-time", 0.0);
    return std::isfinite(value) && value > 0.0 ? value : 0.0;
}
void MpvEngine::setTimelineTimestampOffset(double seconds, bool timestampsRebased, bool modeResolved) {
    timestampOffsetSeconds_ = std::isfinite(seconds) && seconds > 0.0 ? seconds : 0.0;
    timestampsRebased_ = timestampsRebased;
    timestampModeResolved_ = modeResolved;
}
double MpvEngine::timePosition() const {
    if (!timestampModeResolved_) return 0.0;
    double value = rawTimePosition();
    if (!timestampsRebased_ && timestampOffsetSeconds_ > 0.0)
        value = std::max(0.0, value - timestampOffsetSeconds_);
    return value;
}
bool MpvEngine::tryTimePosition(double* seconds) const {
    if (!timestampModeResolved_) return false;
    double value = -1.0;
    if (!tryRawTimePosition(&value)) return false;
    if (!timestampsRebased_ && timestampOffsetSeconds_ > 0.0)
        value = std::max(0.0, value - timestampOffsetSeconds_);
    if (!std::isfinite(value) || value < 0.0) return false;
    *seconds = value;
    return true;
}
double MpvEngine::duration() const { return getDouble("duration", 0); }
bool MpvEngine::paused() const { return getFlag("pause", 0) != 0; }
bool MpvEngine::eofReached() const { return getFlag("eof-reached", 0) != 0; }
bool MpvEngine::hasAudio() const { return !getString("audio-codec-name").isEmpty(); }
QString MpvEngine::mediaTitle() const { return getString("media-title"); }

double MpvEngine::getDouble(const char* property, double fallback) const {
    if (!handle_) return fallback; double v = fallback;
    return getProperty_(handle_, property, MPV_FORMAT_DOUBLE, &v) < 0 ? fallback : v;
}
int MpvEngine::getFlag(const char* property, int fallback) const {
    if (!handle_) return fallback; int v = fallback;
    return getProperty_(handle_, property, MPV_FORMAT_FLAG, &v) < 0 ? fallback : v;
}
QString MpvEngine::getString(const char* property) const {
    if (!handle_) return {}; char* p = getPropertyString_(handle_, property); if (!p) return {};
    QString value = QString::fromUtf8(p); free_(p); return value;
}
QVector<MpvAudioDevice> MpvEngine::audioDevices(QString* diagnostic) const {
    static_assert(sizeof(Node)==16, "mpv_node ABI size mismatch on x64");
    static_assert(offsetof(Node,format)==8, "mpv_node format offset mismatch on x64");
    static_assert(sizeof(NodeList)==24, "mpv_node_list ABI size mismatch on x64");
    QVector<MpvAudioDevice> out;
    if (!handle_) { if (diagnostic) *diagnostic = "재생 엔진이 초기화되지 않았습니다."; return out; }
    Node node{};
    const int rc = getProperty_(handle_, "audio-device-list", MPV_FORMAT_NODE, &node);
    if (rc < 0) { if (diagnostic) *diagnostic = QStringLiteral("audio-device-list 조회 실패 (%1)").arg(rc); return out; }
    if (node.format == MPV_FORMAT_NODE_ARRAY && node.u.list) {
        NodeList* list = node.u.list;
        for (int i = 0; i < list->num; ++i) {
            Node& item = list->values[i];
            if (item.format != MPV_FORMAT_NODE_MAP || !item.u.list) continue;
            NodeList* map = item.u.list; QString name, desc; bool isDefault = false;
            for (int j = 0; j < map->num; ++j) {
                const QString key = map->keys && map->keys[j] ? QString::fromUtf8(map->keys[j]) : QString();
                const Node& val = map->values[j];
                if (val.format == 1 && val.u.string) {
                    if (key == "name") name = QString::fromUtf8(val.u.string);
                    else if (key == "description") desc = QString::fromUtf8(val.u.string);
                } else if (key == "is-default" && val.format == MPV_FORMAT_FLAG) {
                    isDefault = val.u.flag != 0;
                }
            }
            if (!name.isEmpty()) out.push_back({name, desc.isEmpty() ? name : desc, isDefault});
        }
    }
    freeNode_(&node);
    if (out.isEmpty() && diagnostic) *diagnostic = "MPV가 오디오 장치 목록을 반환하지 않았습니다. WASAPI 초기화 및 libmpv 로그를 확인해야 합니다.";
    return out;
}
bool MpvEngine::setAudioDevice(const QString& deviceName, QString* error) {
    if (!handle_) { if (error) *error = "재생 엔진이 초기화되지 않았습니다."; return false; }
    const QByteArray id = (deviceName.isEmpty() ? QStringLiteral("auto") : deviceName).toUtf8();
    const int rc = setPropertyString_(handle_, "audio-device", id.constData());
    if (rc < 0) { if (error) *error = QStringLiteral("오디오 출력 장치 변경 실패 (%1)").arg(rc); return false; }
    return true;
}
QString MpvEngine::currentAudioDevice() const { return getString("audio-device"); }

std::int64_t MpvEngine::getInt64(const char* property, std::int64_t fallback) const {
    if (!handle_) return fallback;
    std::int64_t value = fallback;
    return getProperty_(handle_, property, MPV_FORMAT_INT64, &value) < 0 ? fallback : value;
}

void MpvEngine::registerSyncDiagnosticObservers() {
    syncDiagnosticSnapshotCache_ = QJsonObject{};
    int registered = 0;
    const int total = static_cast<int>(sizeof(kSyncDiagnosticProperties) / sizeof(kSyncDiagnosticProperties[0]));
    for (const auto& property : kSyncDiagnosticProperties) {
        syncDiagnosticSnapshotCache_.insert(QString::fromLatin1(property.key), QJsonValue(QJsonValue::Null));
        const int rc = observeProperty_(handle_, 0, property.property, property.format);
        if (rc >= 0) {
            ++registered;
        } else {
            qWarning() << "MPV diagnostic property observer unavailable:"
                       << property.property << "error:" << rc;
        }
    }
    syncDiagnosticSnapshotCache_.insert(QStringLiteral("observer_registered_count"), registered);
    syncDiagnosticSnapshotCache_.insert(QStringLiteral("observer_total_count"), total);
    qInfo() << "MPV non-blocking diagnostic observers:" << registered << "/" << total;
}

void MpvEngine::updateSyncDiagnosticProperty(const char* propertyName, int format, void* data) {
    if (!propertyName) return;
    for (const auto& property : kSyncDiagnosticProperties) {
        if (std::strcmp(propertyName, property.property) != 0) continue;

        QJsonValue value(QJsonValue::Null);
        if (data && format == property.format) {
            switch (format) {
            case MPV_FORMAT_DOUBLE:
                value = QJsonValue(*static_cast<double*>(data));
                break;
            case MPV_FORMAT_INT64:
                value = QJsonValue(static_cast<double>(*static_cast<std::int64_t*>(data)));
                break;
            case MPV_FORMAT_FLAG:
                value = QJsonValue(*static_cast<int*>(data) != 0);
                break;
            case MPV_FORMAT_STRING:
            case MPV_FORMAT_OSD_STRING: {
                const char* text = *static_cast<char**>(data);
                if (text) value = QJsonValue(QString::fromUtf8(text));
                break;
            }
            case MPV_FORMAT_NODE: {
                // Copy the small demuxer-cache-state node tree while the MPV event
                // data is valid. This exposes real seekable ranges without querying
                // libmpv synchronously from the GUI thread.
                std::function<QJsonValue(const Node&, int)> convertNode;
                convertNode = [&convertNode](const Node& node, int depth) -> QJsonValue {
                    if (depth > 8) return QJsonValue(QJsonValue::Null);
                    switch (node.format) {
                    case MPV_FORMAT_STRING:
                    case MPV_FORMAT_OSD_STRING:
                        return node.u.string
                            ? QJsonValue(QString::fromUtf8(node.u.string))
                            : QJsonValue(QJsonValue::Null);
                    case MPV_FORMAT_FLAG:
                        return QJsonValue(node.u.flag != 0);
                    case MPV_FORMAT_INT64:
                        return QJsonValue(static_cast<double>(node.u.int64));
                    case MPV_FORMAT_DOUBLE:
                        return std::isfinite(node.u.real)
                            ? QJsonValue(node.u.real)
                            : QJsonValue(QJsonValue::Null);
                    case MPV_FORMAT_NODE_ARRAY: {
                        if (!node.u.list || node.u.list->num < 0 || node.u.list->num > 512)
                            return QJsonValue(QJsonValue::Null);
                        QJsonArray array;
                        for (int i = 0; i < node.u.list->num; ++i)
                            array.append(convertNode(node.u.list->values[i], depth + 1));
                        return array;
                    }
                    case MPV_FORMAT_NODE_MAP: {
                        if (!node.u.list || node.u.list->num < 0 || node.u.list->num > 512 ||
                            !node.u.list->keys || !node.u.list->values)
                            return QJsonValue(QJsonValue::Null);
                        QJsonObject object;
                        for (int i = 0; i < node.u.list->num; ++i) {
                            const char* key = node.u.list->keys[i];
                            if (key && *key)
                                object.insert(QString::fromUtf8(key),
                                              convertNode(node.u.list->values[i], depth + 1));
                        }
                        return object;
                    }
                    default:
                        return QJsonValue(QJsonValue::Null);
                    }
                };
                value = data
                    ? convertNode(*static_cast<const Node*>(data), 0)
                    : QJsonValue(QJsonValue::Null);
                break;
            }
            default:
                break;
            }
        }
        syncDiagnosticSnapshotCache_.insert(QString::fromLatin1(property.key), value);
        return;
    }
}

QJsonObject MpvEngine::syncDiagnosticSnapshot() const {
    // All values are copied from MPV_EVENT_PROPERTY_CHANGE notifications.
    // This accessor must never call mpv_get_property* on the GUI thread.
    // Keep the MPV PTS and the user-facing timeline position separately:
    // fragmented MP4 streams can start at a non-zero presentation timestamp.
    QJsonObject snapshot = syncDiagnosticSnapshotCache_;
    const QJsonValue rawPositionValue = snapshot.value(QStringLiteral("time_pos_sec"));
    snapshot.insert(QStringLiteral("raw_time_pos_sec"), rawPositionValue);
    snapshot.insert(QStringLiteral("timestamp_offset_sec"), timestampOffsetSeconds_);
    snapshot.insert(QStringLiteral("timestamps_rebased"), timestampsRebased_);
    snapshot.insert(QStringLiteral("timestamp_mode_resolved"), timestampModeResolved_);

    const double rawPosition = rawPositionValue.toDouble(-1.0);
    const bool rawPositionValid = rawPositionValue.isDouble() &&
        std::isfinite(rawPosition) && rawPosition >= 0.0;
    if (!timestampModeResolved_ || !rawPositionValid) {
        snapshot.insert(QStringLiteral("time_pos_sec"), QJsonValue(QJsonValue::Null));
        snapshot.insert(QStringLiteral("timeline_position_valid"), false);
        snapshot.insert(QStringLiteral("timestamp_offset_applied"), false);
        return snapshot;
    }

    const bool applyTimestampOffset = !timestampsRebased_ && timestampOffsetSeconds_ > 0.0;
    const double timelinePosition = applyTimestampOffset
        ? std::max(0.0, rawPosition - timestampOffsetSeconds_)
        : rawPosition;
    snapshot.insert(QStringLiteral("time_pos_sec"), timelinePosition);
    snapshot.insert(QStringLiteral("timeline_position_valid"), true);
    snapshot.insert(QStringLiteral("timestamp_offset_applied"), applyTimestampOffset);
    return snapshot;
}

QString MpvEngine::playbackInfo(const QString& filePath) const {
    const auto str = [this](const char* property) {
        const QString value = getString(property).trimmed();
        return value.isEmpty() || value == QStringLiteral("(unavailable)")
            ? QStringLiteral("정보 없음") : value;
    };
    const auto integer = [this](const char* property) {
        const auto value = getInt64(property, -1);
        return value < 0 ? QStringLiteral("정보 없음") : QString::number(value);
    };
    const auto decimal = [this](const char* property) {
        const double value = getDouble(property, -1.0);
        return !std::isfinite(value) || value <= 0.0
            ? QStringLiteral("정보 없음") : QString::number(value, 'f', 2);
    };

    const QString path = filePath.isEmpty() ? str("path") : filePath;
    const QString videoCodec = str("video-codec-name");
    const QString videoProfile = str("video-profile");
    const QString hwdec = str("hwdec-current");
    const bool hwdecKnown = hwdec != QStringLiteral("정보 없음");
    const bool hardware = hwdecKnown && hwdec.compare(QStringLiteral("no"), Qt::CaseInsensitive) != 0;
    const bool software = hwdecKnown && !hardware;
    const QString decoder = videoCodec == QStringLiteral("정보 없음")
        ? QStringLiteral("정보 없음")
        : (hardware ? videoCodec + QStringLiteral(" / ") + hwdec
                    : software ? videoCodec + QStringLiteral(" / 소프트웨어") : QStringLiteral("정보 없음"));
    const QString acceleration = hardware ? QStringLiteral("사용 (%1)").arg(hwdec)
        : software ? QStringLiteral("미사용 (소프트웨어 디코딩)") : QStringLiteral("정보 없음");

    QString fps = decimal("estimated-vf-fps");
    if (fps == QStringLiteral("정보 없음")) fps = decimal("container-fps");

    const QString audioCodec = str("audio-codec-name");
    const QString audioDevice = str("audio-device");
    const QString currentAo = str("current-ao");
    QString audioDeviceDescription = QStringLiteral("정보 없음");
    const auto availableDevices = audioDevices();
    if (audioDevice != QStringLiteral("정보 없음") && audioDevice != QStringLiteral("auto")) {
        for (const auto& device : availableDevices) {
            if (device.name == audioDevice) { audioDeviceDescription = device.description; break; }
        }
        if (audioDeviceDescription == QStringLiteral("정보 없음")) audioDeviceDescription = audioDevice;
    } else if (audioDevice == QStringLiteral("auto")) {
        for (const auto& device : availableDevices) {
            if (device.isDefault) { audioDeviceDescription = device.description; break; }
        }
    }

    QStringList lines;
    lines << QStringLiteral("[파일]")
          << QStringLiteral("파일명: %1").arg(filePath.isEmpty() ? str("media-title") : QFileInfo(filePath).fileName())
          << QStringLiteral("입력 경로: %1").arg(path)
          << QStringLiteral("입력 형식 / 컨테이너: %1").arg(str("file-format"))
          << QStringLiteral("")
          << QStringLiteral("[영상]")
          << QStringLiteral("비디오 코덱: %1").arg(videoCodec)
          << QStringLiteral("프로파일: %1").arg(videoProfile)
          << QStringLiteral("픽셀 포맷: %1").arg(str("video-params/pixelformat"))
          << QStringLiteral("해상도: %1 × %2").arg(integer("width"), integer("height"))
          << QStringLiteral("FPS: %1").arg(fps)
          << QStringLiteral("실제 디코더: %1").arg(decoder)
          << QStringLiteral("하드웨어 가속: %1").arg(acceleration)
          << QStringLiteral("렌더러 / 출력: %1 / %2").arg(str("current-vo"), str("gpu-context"))
          << QStringLiteral("")
          << QStringLiteral("[오디오]")
          << QStringLiteral("오디오 코덱: %1").arg(audioCodec)
          << QStringLiteral("샘플레이트: %1 Hz").arg(integer("audio-params/samplerate"))
          << QStringLiteral("채널 수 / 레이아웃: %1 / %2").arg(integer("audio-params/channel-count"), str("audio-params/channel-layout"))
          << QStringLiteral("실제 출력 방식: %1").arg(currentAo)
          << QStringLiteral("실제 출력 장치: %1").arg(audioDeviceDescription);
    return lines.join(QChar('\n'));
}

void MpvEngine::pollEvents() {
    if (!handle_ || !waitEvent_) return;
    // A zero timeout keeps the GUI thread non-blocking. Drain all currently queued events.
    for (int i = 0; i < 64; ++i) {
        auto* event = reinterpret_cast<MpvEvent*>(waitEvent_(handle_, 0.0));
        if (!event || event->eventId == MPV_EVENT_NONE) break;
        if (event->eventId == MPV_EVENT_FILE_LOADED) {
            fileActive_ = true;
            emit fileLoaded();
        } else if (event->eventId == MPV_EVENT_PROPERTY_CHANGE && event->data) {
            const auto* property = static_cast<const mpv_event_property*>(event->data);
            updateSyncDiagnosticProperty(property->name, static_cast<int>(property->format), property->data);
        } else if (event->eventId == MPV_EVENT_SEEK) {
            emit seekStarted();
        } else if (event->eventId == MPV_EVENT_PLAYBACK_RESTART) {
            emit playbackRestarted();
        } else if (event->eventId == MPV_EVENT_END_FILE && event->data) {
            const auto* end = static_cast<const MpvEventEndFile*>(event->data);
            const bool wasRequestedUnload = stopBeforePendingLoad_;
            fileActive_ = false;
            if (wasRequestedUnload) {
                stopBeforePendingLoad_ = false;
                ++pendingStopGeneration_; // invalidate the 2-second fallback
            }
            // MPV documents END_FILE as occurring after the previous file is
            // unloaded. Defer only to the next Qt event-loop turn so the old
            // resource teardown is complete without adding a fixed 150 ms wait.
            pendingLoadTimer_.start(0);
            // A naturally completed old file must not trigger playlist auto-next
            // over a newer item that the user selected while STOP was pending.
            if (!wasRequestedUnload &&
                (end->reason == MPV_END_FILE_REASON_EOF || end->reason == MPV_END_FILE_REASON_ERROR))
                emit playbackEnded();
        }
    }
}
