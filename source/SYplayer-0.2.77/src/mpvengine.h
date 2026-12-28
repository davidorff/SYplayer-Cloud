#pragma once
#include <QObject>
#include <QTimer>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QLibrary>
#include <QJsonObject>
#include <cstdint>

struct MpvAudioDevice { QString name; QString description; bool isDefault = false; };

class MpvEngine final : public QObject {
    Q_OBJECT
public:
    explicit MpvEngine(QObject* parent = nullptr);
    ~MpvEngine() override;
    bool initialize(quintptr videoWindowId, const QString& libraryPath, QString* error);
    bool isReady() const { return handle_ != nullptr; }
    void loadFile(const QString& path, double audioDelay = 0.0);
    void togglePause();
    void play();
    void pause();
    void stop();
    void seekRelative(double seconds);
    void seekAbsolute(double seconds);
    void seekAbsoluteKeyframes(double seconds);
    void keyDown(const QString& keyName);
    void keyUp(const QString& keyName);
    void keyUpAll();
    void setVolume(double volume);
    double audioDelay() const;
    bool setFileAudioSync(double seconds, QString* error = nullptr);
    bool resyncAudioSyncAtCurrentPosition(QString* error = nullptr);
    void toggleMute();
    bool setVideoAspectRatio(const QString& ratio, QString* error = nullptr);
    double volume() const;
    double timePosition() const;
    bool tryTimePosition(double* seconds) const;
    double rawTimePosition() const;
    bool tryRawTimePosition(double* seconds) const;
    double demuxerStartTime() const;
    void setTimelineTimestampOffset(double seconds, bool timestampsRebased, bool modeResolved);
    double duration() const;
    bool paused() const;
    bool eofReached() const;
    bool hasAudio() const;
    QString mediaTitle() const;
    QString currentFilePath() const { return getString("path"); }
    QVector<MpvAudioDevice> audioDevices(QString* diagnostic = nullptr) const;
    bool setAudioDevice(const QString& deviceName, QString* error = nullptr);
    QString currentAudioDevice() const;
    QJsonObject syncDiagnosticSnapshot() const;
    QString playbackInfo(const QString& filePath) const;
    void pollEvents();

signals:
    void playbackEnded();
    void fileLoaded();
    void playbackRestarted();
    void seekStarted();
private:
    using CreateFn = void* (*)();
    using InitializeFn = int (*)(void*);
    using TerminateFn = void (*)(void*);
    using SetOptionFn = int (*)(void*, const char*, const char*);
    using SetPropertyStringFn = int (*)(void*, const char*, const char*);
    using GetPropertyFn = int (*)(void*, const char*, int, void*);
    using GetPropertyStringFn = char* (*)(void*, const char*);
    using SetPropertyFn = int (*)(void*, const char*, int, void*);
    using CommandFn = int (*)(void*, const char**);
    using CommandAsyncFn = int (*)(void*, std::uint64_t, const char**);
    using FreeFn = void (*)(void*);
    struct Node;
    using FreeNodeFn = void (*)(Node*);
    struct Event;
    using WaitEventFn = Event* (*)(void*, double);
    using ObservePropertyFn = int (*)(void*, std::uint64_t, const char*, int);

    struct NodeList;
    struct Node {
        union Value { char* string; int flag; std::int64_t int64; double real; NodeList* list; void* byteArray; } u;
        int format;
    };
    struct NodeList { int num; Node* values; char** keys; };

    bool resolve(QString* error);
    bool setOption(const char* name, const QString& value, QString* error = nullptr);
    int command(const QStringList& args);
    void issueLoadFile(const QString& path, double audioDelay);
    void commandAsync(const QStringList& args);
    bool registerKeyboardSeekBindings(QString* error);
    double getDouble(const char* property, double fallback = 0) const;
    std::int64_t getInt64(const char* property, std::int64_t fallback = 0) const;
    int getFlag(const char* property, int fallback = 0) const;
    QString getString(const char* property) const;
    void registerSyncDiagnosticObservers();
    void updateSyncDiagnosticProperty(const char* propertyName, int format, void* data);

    void* handle_ = nullptr;
    mutable QLibrary library_;
    CreateFn create_ = nullptr;
    InitializeFn initialize_ = nullptr;
    TerminateFn terminate_ = nullptr;
    SetOptionFn setOption_ = nullptr;
    SetPropertyStringFn setPropertyString_ = nullptr;
    GetPropertyFn getProperty_ = nullptr;
    GetPropertyStringFn getPropertyString_ = nullptr;
    SetPropertyFn setProperty_ = nullptr;
    CommandFn command_ = nullptr;
    CommandAsyncFn commandAsync_ = nullptr;
    FreeFn free_ = nullptr;
    FreeNodeFn freeNode_ = nullptr;
    WaitEventFn waitEvent_ = nullptr;
    ObservePropertyFn observeProperty_ = nullptr;
    QJsonObject syncDiagnosticSnapshotCache_;
    QTimer pendingLoadTimer_;
    QString pendingLoadFile_;
    double pendingLoadAudioDelay_ = 0.0;
    quint64 pendingStopGeneration_ = 0;
    bool fileActive_ = false;
    bool stopBeforePendingLoad_ = false;
    double timestampOffsetSeconds_ = 0.0;
    bool timestampsRebased_ = true;
    bool timestampModeResolved_ = true;
};
