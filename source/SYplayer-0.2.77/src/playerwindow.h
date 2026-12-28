#pragma once
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QHash>
#include <QMainWindow>
#include <QTimer>
#include <QPoint>
#include <QRect>
#include <QVector>
#include <QMap>
#include <QStringList>
#include "mpvengine.h"
#include "mp4timelineprobe.h"
#include "playlistwindow.h"

struct PlaybackPreparationResult {
    QString sourcePath;
    QString playbackPath;
    QString sampleDescriptionDiagnostic;
    QString timestampRepairDiagnostic;
    QString editListDiagnostic;
    QString error;
    FragmentedMp4TimelineInfo timeline;
    qint64 sourceSize = 0;
    qint64 sourceModifiedMs = 0;
    qint64 preparationMs = 0;
    int timestampRepairedFragments = 0;
    bool sampleDescriptionCopyCreated = false;
    bool timestampRepairCopyCreated = false;
    bool editListCopyCreated = false;
    bool prefetchSizeSkipped = false;
    bool valid = false;
};
class PlayerNativeMouseFilter;
class SeekOsdWindow;
class QMenu;
class QVBoxLayout; class QEvent; class QRect; class QDragEnterEvent; class QDropEvent; class QWidget; class QLabel; class QSlider; class QPushButton; class QToolButton; class QMoveEvent; class QKeyEvent; class QMouseEvent; class QContextMenuEvent; class QShortcut; class QAction; class QMimeData; class QShowEvent; class QDragMoveEvent; class QHideEvent; class QCloseEvent;

class PlayerWindow final : public QMainWindow {
    Q_OBJECT
public:
    explicit PlayerWindow(QWidget* parent = nullptr, const QString& settingsFilePath = QString());
    ~PlayerWindow() override;
    QString addExternalFileToDefaultAlbum(const QString& path, QString* albumId = nullptr, QString* albumName = nullptr);
    QString addExternalFilesToDefaultAlbum(const QStringList& paths, QStringList* acceptedPaths = nullptr, QStringList* rejectedPaths = nullptr, QString* albumId = nullptr, QString* albumName = nullptr);
    QString playExternalFileNow(const QString& path);
    QString playExternalFilesNow(const QStringList& paths);
protected:
    void moveEvent(QMoveEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void changeEvent(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;
    bool eventFilter(QObject* watched,QEvent* event) override;
private slots:
    void openFiles();
    void openFolder();
    void togglePlayPause();
    void updatePlayback();
    void seekReleased();
    void seekPreviewMoved(int value);
    void setVolumeFromSlider(int value);
    void showSeekOsd(const QString& direction,double target);
    void seekByOffset(double seconds);
    void adjustAudioSync(double deltaSeconds);
    void resetAudioSync();
    void toggleFullscreen();
    void toggleWindowMaximize();
    void showShortcutDialog();
    void cycleVideoAspect();
    bool playbackShortcutAllowed() const;
    void togglePlaybackInfo();
    void enforcePlaylistBehindPlayer();
    void raisePlaylistForActivation();
    void closeCurrentMedia();
    void playAdjacentFile(bool next);
    void captureLastPlaybackPosition();
    QString playbackPositionKey(const QString& path) const;
    void applyPendingResumePosition();
    void handlePlaybackEnded();
    bool handleNativeKey(quintptr virtualKey);
    bool handleNativeKeyRelease(quintptr virtualKey);
    void releaseNativeSeekKeys();
    void updateFullscreenControlsForCursor();
    void rememberMinimizeState();
    void restoreAfterMinimize();
    void handlePlayerPointerActivity();
    void hideCursorWhenIdle();
    void restoreApplicationCursor();
    void syncCursorIdleTracking();
    void watchMenuCursor(QMenu* menu);
    void bringPlayerAbovePlaylist(bool activatePlayer);
private:
    void initializeMpv();
    bool applyCurrentFileAudioSync(QString* error = nullptr);
    void restoreSettings();
    bool saveSettings();
    void refreshAudioDevices();
    void loadPath(const QString& path);
    void requestPlaybackPath(const QString& path);
    void processPendingPlaybackRequest();
    void startPlaybackPreparation(const QString& path, quint64 requestSerial);
    void handlePlaybackPreparationFinished();
    void startAdjacentPrefetch();
    void handleAdjacentPrefetchFinished();
    void applyPreparedPlayback(const PlaybackPreparationResult& result, quint64 requestSerial);
    void cachePreparedPlayback(const PlaybackPreparationResult& result);
    void startWebmDurationProbe(const QString& normalizedPath);
    void configurePlaybackTimeline();
    void resolvePlaybackTimelineMode();
    double playbackDuration() const;
    void updateTitle();
    void updatePlaceholder();
    void snapToScreenEdges();
    void createShortcutActions();
    void handleDrop(const QMimeData* mime, bool playFirst);
    void updateOsdGeometry();
    void updateSeekOsdActual(double seconds);
    void applyTaskbarStyle();
    void scheduleMinimizeStateSync();
    bool isActuallyMaximized() const;
    void setFullscreenControlOverlay(bool enabled);
    QString formatTime(double seconds) const;
    QString settingsPath() const;
    QString mpvPath() const;
    QWidget* rootWidget_ = nullptr;
    QVBoxLayout* outerLayout_ = nullptr;
    QWidget* videoHost_ = nullptr;
    QLabel* placeholder_ = nullptr;
    SeekOsdWindow* osd_ = nullptr;
    QLabel* infoOverlay_ = nullptr;
    QLabel* titleLabel_ = nullptr;
    QLabel* timeLabel_ = nullptr;
    QSlider* seekSlider_ = nullptr;
    QSlider* volumeSlider_ = nullptr;
    QLabel* volumeValueLabel_ = nullptr;
    QPushButton* playButton_ = nullptr;
    QPushButton* stopButton_ = nullptr;
    QToolButton* playlistButton_ = nullptr;
    PlaylistWindow* playlist_ = nullptr;
    MpvEngine mpv_;
    QString settingsFilePathOverride_;
    PlayerNativeMouseFilter* nativeMouseFilter_ = nullptr;
    QTimer refreshTimer_;
    QTimer mpvEventTimer_;
    QTimer osdTimer_;
    QTimer seekCoalesceTimer_;
    QTimer controlsTimer_;
    QTimer cursorIdleTimer_;
    QTimer settingsSaveTimer_;
    QString currentPath_;
    QString currentPlaybackEnginePath_;
    QString pendingPlaybackPath_;
    QString pendingNavigationPath_;
    QString playbackPreparationActivePath_;
    QString adjacentPrefetchActivePath_;
    QFutureWatcher<PlaybackPreparationResult> playbackPreparationWatcher_;
    QFutureWatcher<PlaybackPreparationResult> adjacentPrefetchWatcher_;
    QHash<QString, PlaybackPreparationResult> preparedPlaybackCache_;
    quint64 playbackRequestSerial_ = 0;
    quint64 pendingPlaybackSerial_ = 0;
    quint64 playbackPreparationActiveSerial_ = 0;
    bool playbackPreparationCacheValidation_ = false;
    QElapsedTimer playbackPreparationRequestClock_;
    QElapsedTimer mpvLoadCommandClock_;
    bool lastNavigationWasNext_ = true;
    bool firstPlaybackRestartLogged_ = false;
    QString webmDurationProbePath_;
    bool fragmentedMp4Current_ = false;
    bool fragmentedMp4OriginKnown_ = false;
    bool playbackStartDiagnosticLogged_ = false;
    bool playbackDurationDiagnosticLogged_ = false;
    double fragmentedMp4DurationSeconds_ = 0.0;
    double playbackTimestampOffset_ = 0.0;
    bool playbackTimestampsRebased_ = true;
    bool playbackTimestampModeResolved_ = true;
    QElapsedTimer playbackTimelineProbeClock_;
    double playbackTimelineProbeFirstRawPosition_ = -1.0;
    qint64 playbackTimelineProbeFirstElapsedMs_ = -1;
    double playbackTimelineProbeLastRawPosition_ = -1.0;
    int playbackTimelineProbeAdvancingSamples_ = 0;
    double webmDurationProbeDuration_ = 0.0;
    quint64 webmDurationProbeGeneration_ = 0;
    QString lastClosedPlaybackPath_;
    QPoint lastPlayerPointerGlobal_;
    bool hasLastPlayerPointerGlobal_ = false;
    QString leftSeekKeyName_;
    QString rightSeekKeyName_;
    QString pendingDeletedPlaybackPath_;
    bool playbackEndHandled_ = false;
    bool seeking_ = false;
    bool seekSliderMoved_ = false;
    bool loaded_ = false;
    bool fullscreen_ = false;
    bool controlsHidden_ = false;
    bool cursorHidden_ = false;
    int visibleMenuCount_ = 0;
    bool snapping_ = false;
    bool playlistWasVisible_ = true;
    bool playlistVisibleBeforeMinimize_ = true;
    bool wasMinimized_ = false;
    quint64 minimizeTransitionSerial_ = 0;
    bool nativeShortcutDispatch_ = false;
    bool playlistVisibleOnStartup_ = true;
    bool startupPlaylistRestored_ = false;
    bool resumePositionReady_ = false;
    bool mpvFileReady_ = false;
    bool wasMaximizedBeforeMinimize_ = false;
    bool wasFullscreenBeforeMinimize_ = false;
    bool suppressPlaylistVisibilityPersistence_ = false;
    bool closing_ = false;
    bool customResizeActive_ = false;
    Qt::Edges customResizeEdges_;
    QPoint customResizeStartGlobal_;
    QRect customResizeStartGeometry_;
    QRect fullscreenReturnGeometry_;
    QRect lastNormalGeometry_;
    QRect customWindowGeometry_;
    bool lastNormalWasMaximized_ = false;
    bool changingWindowMode_ = false;
    QRect minimizeRestoreGeometry_;
    bool rememberLastPlaybackPosition_ = true;
    double pendingResumePosition_ = -1.0;
    double resumeSeekGuardTarget_ = -1.0;
    double lastPlaybackPosition_ = 0.0;
    QMap<QString, double> playbackPositions_;
    // Per-media audio offsets are retained in memory for this player session only.
    QHash<QString, double> audioSyncOffsets_;
    QString lastPlayedPath_;
    QAction* rememberPositionAction_ = nullptr;
    double pendingSeekTarget_ = -1.0;
    bool seekOsdAwaitingActual_ = false;
    QString seekOsdDirection_;
    bool alwaysOnTop_ = false;
    QStringList aspectRatios_ = {"auto", "16:9", "4:3", "1:1", "2.35:1"};
    int aspectIndex_ = 0;
    QMap<QString, QAction*> shortcutActions_;
    QRect restoreGeometry_;
    QWidget* controlsWidget_ = nullptr;
    QWidget* titleBar_ = nullptr;
};
