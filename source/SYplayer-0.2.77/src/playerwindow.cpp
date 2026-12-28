#include "playerwindow.h"
#include "webmdurationprobe.h"
#include "mp4timelineprobe.h"
#include "mp4playbacknormalizer.h"
#include <QApplication>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>
#include <QGuiApplication>
#include <QUrl>
#include <QEvent>
#include <QWidget>
#include <QLabel>
#include <QSlider>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFileDialog>
#include <QFileInfo>
#include <QDir>
#include <QDirIterator>
#include <QMenu>
#include <QAction>
#include <QActionGroup>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QKeySequenceEdit>
#include <QWheelEvent>
#include <QStyle>
#include <QCloseEvent>
#include <QMessageBox>
#include <QShortcut>
#include <QKeySequence>
#include <QLineEdit>
#include <QTextEdit>
#include <QPlainTextEdit>
#include <QAbstractSpinBox>
#include <QAbstractItemView>
#include <QAbstractSlider>
#include <QAbstractButton>
#include <QComboBox>
#include <QMouseEvent>
#include <QMoveEvent>
#include <QResizeEvent>
#include <QShowEvent>
#include <QHideEvent>
#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QSignalBlocker>
#include <QMimeData>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QStandardPaths>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QFile>
#include <QDateTime>
#include <QSaveFile>
#include <QMutex>
#include <QMutexLocker>
#include <QScreen>
#include <QWindow>
#include <QTimer>
#include <QCursor>
#include <QPixmap>
#include <QImage>
#include <QIcon>
#include <QPainter>
#include <QPaintEvent>
#include <QFontMetrics>
#include <QtMath>
#include <QPainterPath>
#include <QLinearGradient>
#include <QFont>
#include <QDebug>
#include <QAbstractNativeEventFilter>
#include <cmath>
#ifdef Q_OS_WIN
#include <windows.h>
#include <dwmapi.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <propvarutil.h>
#include <wrl/client.h>
#endif
#include <algorithm>
#include <functional>
#include <utility>

namespace {
QMutex gPlaybackDiagnosticMutex;

void logPlaybackTimelineDiagnostic(const QString& event, const QString& mediaPath,
                                   const QJsonObject& details = {}) {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (dir.isEmpty() || (!QDir().exists(dir) && !QDir().mkpath(dir))) return;
    QMutexLocker locker(&gPlaybackDiagnosticMutex);
    QFile file(QDir(dir).filePath(QStringLiteral("external-ipc.log")));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append)) return;
    QJsonObject record = details;
    record.insert(QStringLiteral("timestamp"), QDateTime::currentDateTime().toString(Qt::ISODateWithMs));
    record.insert(QStringLiteral("event"), event);
    record.insert(QStringLiteral("file"), QFileInfo(mediaPath).fileName());
    file.write(QJsonDocument(record).toJson(QJsonDocument::Compact));
    file.write("\n", 1);
}
}

class SeekOsdWindow final : public QWidget {
public:
    explicit SeekOsdWindow(QWidget* owner)
        : QWidget(owner, Qt::Tool | Qt::FramelessWindowHint |
                          Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput) {
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        setAttribute(Qt::WA_ShowWithoutActivating, true);
        setAttribute(Qt::WA_TranslucentBackground, true);
        setAttribute(Qt::WA_NoSystemBackground, true);
        setAttribute(Qt::WA_StyledBackground, false);
        setAutoFillBackground(false);
        QFont textFont(QStringLiteral("Segoe UI"));
        textFont.setPixelSize(21);
        textFont.setWeight(QFont::DemiBold);
        textFont.setStyleStrategy(QFont::PreferAntialias);
        textFont.setHintingPreference(QFont::PreferNoHinting);
        setFont(textFont);
        QPalette transparentPalette = palette();
        transparentPalette.setColor(QPalette::Window, Qt::transparent);
        transparentPalette.setColor(QPalette::WindowText, QColor(QStringLiteral("#00E5FF")));
        setPalette(transparentPalette);
        hide();
    }

    void setText(const QString& value) {
        if (text_ == value) return;
        text_ = value;
        updateGeometry();
        adjustSize();
        update();
    }

    QSize sizeHint() const override {
        const QFontMetricsF metrics(font());
        const QString displayText = text_.isEmpty() ? QStringLiteral(" ") : text_;
        // Extra room keeps the antialiased glyph edge and black contour away
        // from the transparent top-level surface boundary.
        constexpr qreal horizontalPadding = 5.0;
        constexpr qreal verticalPadding = 4.0;
        return QSize(qMax(1, qCeil(metrics.horizontalAdvance(displayText) + horizontalPadding * 2.0)),
                     qMax(1, qCeil(metrics.height() + verticalPadding * 2.0)));
    }

protected:
    void paintEvent(QPaintEvent*) override {
        // Rasterize the vector glyph path at 4x resolution before compositing it
        // onto the transparent tool window. This avoids thin, broken-looking
        // cyan strokes caused by single-resolution alpha edges over video.
        constexpr int supersample = 4;
        const QSize pixelSize(qMax(1, width() * supersample),
                              qMax(1, height() * supersample));
        QImage glyphImage(pixelSize, QImage::Format_ARGB32_Premultiplied);
        glyphImage.fill(Qt::transparent);
        {
            QPainter glyphPainter(&glyphImage);
            glyphPainter.scale(supersample, supersample);
            glyphPainter.setRenderHint(QPainter::Antialiasing, true);
            glyphPainter.setRenderHint(QPainter::TextAntialiasing, true);
            glyphPainter.setFont(font());
            const QFontMetricsF metrics(font());
            constexpr qreal horizontalPadding = 5.0;
            const qreal baseline = (height() - metrics.height()) / 2.0 + metrics.ascent();
            QPainterPath glyphs;
            glyphs.addText(horizontalPadding, baseline, font(), text_);

            // A continuous, slightly stronger dark contour preserves contrast;
            // the vivid cyan fill is painted afterward to keep the face solid.
            glyphPainter.setBrush(Qt::NoBrush);
            glyphPainter.setPen(QPen(QColor(0, 0, 0, 245), 1.80,
                                     Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            glyphPainter.drawPath(glyphs);
            glyphPainter.setPen(Qt::NoPen);
            glyphPainter.setBrush(QColor(QStringLiteral("#00E5FF")));
            glyphPainter.drawPath(glyphs);
        }

        QPainter painter(this);
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.fillRect(rect(), Qt::transparent);
        painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.drawImage(rect(), glyphImage);
    }

private:
    QString text_;
};
class SeekSlider final : public QSlider {
public:
    explicit SeekSlider(QWidget* parent = nullptr) : QSlider(Qt::Horizontal, parent) { setTracking(true); }
protected:
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            const int value = QStyle::sliderValueFromPosition(minimum(), maximum(), event->position().toPoint().x(), qMax(1, width()), invertedAppearance());
            setValue(value);
            setSliderDown(true);
            event->accept();
            return;
        }
        QSlider::mousePressEvent(event);
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if (isSliderDown() && (event->buttons() & Qt::LeftButton)) {
            const int value = QStyle::sliderValueFromPosition(minimum(), maximum(), event->position().toPoint().x(), qMax(1, width()), invertedAppearance());
            setValue(value);
            emit sliderMoved(value);
            event->accept();
            return;
        }
        QSlider::mouseMoveEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton && isSliderDown()) {
            const int value = QStyle::sliderValueFromPosition(minimum(), maximum(), event->position().toPoint().x(), qMax(1, width()), invertedAppearance());
            setValue(value);
            setSliderDown(false);
            event->accept();
            return;
        }
        QSlider::mouseReleaseEvent(event);
    }
};

#ifdef Q_OS_WIN
class PlayerNativeMouseFilter final : public QAbstractNativeEventFilter {
public:
    PlayerNativeMouseFilter(QWidget* windowRoot, QWidget* videoRoot,
                            std::function<void()> moveCallback,
                            std::function<void()> doubleClickCallback,
                            std::function<void(const QPoint&)> rightClickCallback,
                            std::function<bool(WPARAM)> keyCallback,
                            std::function<bool(WPARAM)> keyReleaseCallback)
        : windowRootWidget_(windowRoot), videoRootWidget_(videoRoot), moveCallback_(std::move(moveCallback)),
          doubleClickCallback_(std::move(doubleClickCallback)),
          rightClickCallback_(std::move(rightClickCallback)), keyCallback_(std::move(keyCallback)),
          keyReleaseCallback_(std::move(keyReleaseCallback)) {}
    bool nativeEventFilter(const QByteArray&, void* message, qintptr* result) override {
        auto* msg=static_cast<MSG*>(message);
        // QWidget::winId() may create/recreate a native window. A native event
        // filter must never trigger that work while Windows is dispatching a
        // message (notably during taskbar minimize/restore and WM_NCHITTEST).
        // internalWinId() only reads the HWND Qt has already created; it does
        // not create a handle or re-enter native window creation.
        const HWND windowRoot = windowRootWidget_ ? reinterpret_cast<HWND>(windowRootWidget_->internalWinId()) : nullptr;
        const HWND videoRoot = videoRootWidget_ ? reinterpret_cast<HWND>(videoRootWidget_->internalWinId()) : nullptr;
        if(!msg || !windowRoot || !(msg->hwnd==windowRoot || IsChild(windowRoot,msg->hwnd))) return false;

        // The player surface and MPV renderer are native child HWNDs. Windows
        // hit-tests those children instead of the frameless top-level HWND, so
        // the top-level WM_NCHITTEST handler alone cannot start edge resizing.
        // Report the parent's resize hit-test for child HWNDs, then relay the
        // corresponding non-client press to the actual resizable top-level.
        const bool isChildWindow = msg->hwnd != windowRoot;
        if (isChildWindow && !windowRootWidget_->isMaximized() &&
            !windowRootWidget_->isFullScreen() && !IsZoomed(windowRoot) &&
            msg->message == WM_NCHITTEST && result) {
            RECT bounds{};
            if (GetWindowRect(windowRoot, &bounds)) {
                UINT dpi = 96;
                using GetDpiForWindowFn = UINT (WINAPI*)(HWND);
                using GetSystemMetricsForDpiFn = int (WINAPI*)(int, UINT);
                const HMODULE user32 = GetModuleHandleW(L"user32.dll");
                const auto getDpi = user32 ? reinterpret_cast<GetDpiForWindowFn>(GetProcAddress(user32, "GetDpiForWindow")) : nullptr;
                const auto getMetrics = user32 ? reinterpret_cast<GetSystemMetricsForDpiFn>(GetProcAddress(user32, "GetSystemMetricsForDpi")) : nullptr;
                if (getDpi) dpi = qMax<UINT>(96, getDpi(windowRoot));
                const int frameX = getMetrics
                    ? getMetrics(SM_CXSIZEFRAME, dpi) + getMetrics(SM_CXPADDEDBORDER, dpi)
                    : GetSystemMetrics(SM_CXSIZEFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                const int border = qMax(MulDiv(10, int(dpi), 96), frameX);
                const int sx = static_cast<short>(LOWORD(msg->lParam));
                const int sy = static_cast<short>(HIWORD(msg->lParam));
                const bool left = sx < bounds.left + border;
                const bool right = sx >= bounds.right - border;
                const bool top = sy < bounds.top + border;
                const bool bottom = sy >= bounds.bottom - border;
                LRESULT hit = HTCLIENT;
                if (top && left) hit = HTTOPLEFT;
                else if (top && right) hit = HTTOPRIGHT;
                else if (bottom && left) hit = HTBOTTOMLEFT;
                else if (bottom && right) hit = HTBOTTOMRIGHT;
                else if (left) hit = HTLEFT;
                else if (right) hit = HTRIGHT;
                else if (top) hit = HTTOP;
                else if (bottom) hit = HTBOTTOM;
                if (hit != HTCLIENT) {
                    *result = static_cast<qintptr>(hit);
                    return true;
                }
            }
        }
        if (isChildWindow && msg->message == WM_NCLBUTTONDOWN &&
            (msg->wParam == HTLEFT || msg->wParam == HTRIGHT ||
             msg->wParam == HTTOP || msg->wParam == HTBOTTOM ||
             msg->wParam == HTTOPLEFT || msg->wParam == HTTOPRIGHT ||
             msg->wParam == HTBOTTOMLEFT || msg->wParam == HTBOTTOMRIGHT)) {
            ReleaseCapture();
            SendMessageW(windowRoot, WM_NCLBUTTONDOWN, msg->wParam, msg->lParam);
            return true;
        }
        if(msg->message==WM_MOUSEMOVE && moveCallback_) moveCallback_();

        // Playback shortcuts must work when focus is on any player child, not
        // only the video HWND (for example after clicking the seek/volume bar).
        if(msg->message==WM_KEYDOWN || msg->message==WM_SYSKEYDOWN) {
            const bool isRepeat = (static_cast<ULONG_PTR>(msg->lParam) & (1u << 30)) != 0;
            if (isRepeat && (msg->wParam == VK_PRIOR || msg->wParam == VK_NEXT)) return true;
            if (!(msg->wParam == VK_TAB && isRepeat) && keyCallback_ && keyCallback_(msg->wParam)) return true;
        }
        if ((msg->message == WM_KEYUP || msg->message == WM_SYSKEYUP) &&
            (msg->wParam == VK_LEFT || msg->wParam == VK_RIGHT) &&
            keyReleaseCallback_ && keyReleaseCallback_(msg->wParam)) return true;

        const bool inVideo = videoRoot && (msg->hwnd==videoRoot || IsChild(videoRoot,msg->hwnd));
        if(!inVideo) return false;
        if(msg->message==WM_LBUTTONDBLCLK) {
            if (doubleClickCallback_) doubleClickCallback_();
            return true;
        }
        if(msg->message==WM_RBUTTONUP){POINT p{static_cast<LONG>(static_cast<short>(LOWORD(msg->lParam))),static_cast<LONG>(static_cast<short>(HIWORD(msg->lParam)))};ClientToScreen(msg->hwnd,&p);if(rightClickCallback_)rightClickCallback_(QPoint(p.x,p.y));}
        return false;
    }
private:
    QWidget* windowRootWidget_ = nullptr;
    QWidget* videoRootWidget_ = nullptr;
    std::function<void()> moveCallback_;
    std::function<void()> doubleClickCallback_;
    std::function<void(const QPoint&)> rightClickCallback_;
    std::function<bool(WPARAM)> keyCallback_;
    std::function<bool(WPARAM)> keyReleaseCallback_;
};
#else
class PlayerNativeMouseFilter final : public QAbstractNativeEventFilter {
public:
    bool nativeEventFilter(const QByteArray&,void*,qintptr*) override{return false;}
};
#endif

#ifdef Q_OS_WIN
static void suppressDwmAccentBorder(HWND hwnd) noexcept {
    if (!hwnd) return;
    // The reported white line is on the outer non-client edge. Disable DWM's
    // frame renderer and transition animation before applying COLOR_NONE so
    // it cannot briefly repaint its default border during activation/restore.
    const DWMNCRENDERINGPOLICY ncPolicy = DWMNCRP_DISABLED;
    (void)DwmSetWindowAttribute(hwnd, DWMWA_NCRENDERING_POLICY,
                                &ncPolicy, sizeof(ncPolicy));
    const BOOL transitionsDisabled = TRUE;
    (void)DwmSetWindowAttribute(hwnd, DWMWA_TRANSITIONS_FORCEDISABLED,
                                &transitionsDisabled, sizeof(transitionsDisabled));
    const DWM_WINDOW_CORNER_PREFERENCE cornerPreference = DWMWCP_DONOTROUND;
    (void)DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE,
                                &cornerPreference, sizeof(cornerPreference));
    constexpr COLORREF dwmColorNone = static_cast<COLORREF>(0xFFFFFFFEu);
    const HRESULT result = DwmSetWindowAttribute(
        hwnd, DWMWA_BORDER_COLOR, &dwmColorNone, sizeof(dwmColorNone));
    if (FAILED(result)) {
        const COLORREF blackBorder = RGB(0, 0, 0);
        (void)DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR,
                                    &blackBorder, sizeof(blackBorder));
    }
}
#endif

static const char* kPlayerStyle = R"(
QMainWindow,QWidget { background:#111111; color:#eeeeee; }
QPushButton,QToolButton { background:#242424; border:1px solid #383838; color:#eeeeee; padding:5px 9px; }
QPushButton:hover,QToolButton:hover { background:#3b3b3b; }
QSlider::groove:horizontal { height:4px; background:#555555; }
QSlider::sub-page:horizontal { background:#e0c21a; }
QSlider::handle:horizontal { width:10px; margin:-5px 0; border-radius:5px; background:#eeeeee; }
)";

static QPainterPath createPlayMarkPath(const QRectF& bounds) {
    const qreal sx = bounds.width() / 80.0;
    const qreal sy = bounds.height() / 80.0;
    QTransform transform;
    transform.translate(bounds.left(), bounds.top());
    transform.scale(sx, sy);
    QPainterPath playMark;
    playMark.moveTo(30, 20);
    playMark.lineTo(30, 60);
    playMark.quadTo(30, 65, 35, 62);
    playMark.lineTo(63, 42);
    playMark.quadTo(68, 39, 63, 36);
    playMark.lineTo(35, 18);
    playMark.quadTo(30, 15, 30, 20);
    playMark.closeSubpath();
    return transform.map(playMark);
}

// Executable/taskbar glyph: the requested accent color is a flat #A580C0.
static QPainterPath createRefinedAppPlayMarkPath(const QRectF& bounds) {
    const QPainterPath original = createPlayMarkPath(bounds);
    const QPointF center(bounds.left() + bounds.width() * (42.0 / 80.0),
                         bounds.top() + bounds.height() * (40.0 / 80.0));
    QTransform transform;
    transform.translate(center.x() - bounds.width() * 0.005, center.y());
    transform.scale(0.95, 0.95);
    transform.translate(-center.x(), -center.y());
    return transform.map(original);
}

static void paintSyplayerMark(QPainter& painter, const QRectF& bounds) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QColor iconPurple(0xA5, 0x80, 0xC0);
    painter.setPen(Qt::NoPen);
    painter.setBrush(iconPurple);
    painter.drawRoundedRect(bounds, bounds.width() * 0.27, bounds.width() * 0.27);
    painter.setBrush(QColor(255, 255, 255, 255));
    painter.drawPath(createRefinedAppPlayMarkPath(bounds));
    painter.restore();
}

// In-window brand mark follows the wordmark color; the play triangle is a
// transparent cut-out so the whole mark reads as one monochrome symbol.
static void paintSyplayerLogoMark(QPainter& painter, const QRectF& bounds, const QColor& ink) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    painter.setBrush(ink);
    painter.drawRoundedRect(bounds, bounds.width() * 0.27, bounds.width() * 0.27);
    painter.setCompositionMode(QPainter::CompositionMode_Clear);
    painter.drawPath(createPlayMarkPath(bounds));
    painter.restore();
}

static QPixmap createSyplayerLogo() {
    QPixmap image(390, 104);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    const QColor wordmarkColor(68, 68, 72);
    // 10% smaller again than the 72px mark in 0.2.13, centered in its slot.
    paintSyplayerLogoMark(painter, QRectF(19.6, 19.6, 64.8, 64.8), wordmarkColor);
    painter.setPen(wordmarkColor);
    QFont wordmark(QStringLiteral("Segoe UI"), 35, QFont::DemiBold);
    painter.setFont(wordmark);
    painter.drawText(QRectF(105, 20, 270, 62), Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral("SYplayer"));
    return image;
}

static QIcon createSyplayerAppIcon() {
    QIcon icon;
    for (const int size : {16, 24, 32, 48, 64, 128, 256}) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        paintSyplayerMark(painter, QRectF(size * 0.06, size * 0.06, size * 0.88, size * 0.88));
        icon.addPixmap(pixmap);
    }
    return icon;
}

static QString playbackPreparationCacheKey(const QString& path) {
    return QDir::cleanPath(QDir::fromNativeSeparators(QFileInfo(path).absoluteFilePath())).toCaseFolded();
}

static PlaybackPreparationResult preparePlaybackForWorker(const QString& suppliedPath,
                                                           bool adjacentPrefetch = false) {
    PlaybackPreparationResult result;
    QElapsedTimer timer;
    timer.start();
    const QString sourcePath = QDir::cleanPath(
        QDir::fromNativeSeparators(QFileInfo(suppliedPath).absoluteFilePath()));
    const QFileInfo before(sourcePath);
    if (!before.exists() || !before.isFile() || !before.isReadable()) {
        result.sourcePath = sourcePath;
        result.error = QStringLiteral("Source media is missing or unreadable.");
        return result;
    }
    result.sourcePath = sourcePath;
    result.sourceSize = before.size();
    result.sourceModifiedMs = before.lastModified().toMSecsSinceEpoch();
    constexpr qint64 maximumPrefetchBytes = 768ll * 1024ll * 1024ll;
    if (adjacentPrefetch && (result.sourceSize <= 0 || result.sourceSize > maximumPrefetchBytes)) {
        result.prefetchSizeSkipped = true;
        result.error = QStringLiteral("Adjacent prefetch skipped because the file size is outside prefetch bounds.");
        result.preparationMs = timer.elapsed();
        return result;
    }
    // Diagnose the original file only. Do not normalize, rewrite, or create a
    // disk-backed playback copy; mpv receives the user's original media path.
    result.playbackPath = sourcePath;
    result.timeline = probeFragmentedMp4Timeline(sourcePath);
    const QFileInfo after(sourcePath);
    if (!after.exists() || after.size() != result.sourceSize ||
        after.lastModified().toMSecsSinceEpoch() != result.sourceModifiedMs) {
        result.error = QStringLiteral("Source media changed during preparation; result discarded.");
        result.preparationMs = timer.elapsed();
        return result;
    }
    result.preparationMs = timer.elapsed();
    result.valid = true;
    return result;
}


static bool validatePreparedPlaybackForWorker(const PlaybackPreparationResult& result) {
    if (!result.valid || result.sourcePath.isEmpty() || result.playbackPath.isEmpty()) return false;
    const QFileInfo source(result.sourcePath);
    const QFileInfo prepared(result.playbackPath);
    return source.exists() && source.isFile() && source.isReadable() &&
           source.size() == result.sourceSize &&
           source.lastModified().toMSecsSinceEpoch() == result.sourceModifiedMs &&
           prepared.exists() && prepared.isFile();
}

PlayerWindow::PlayerWindow(QWidget* parent, const QString& settingsFilePath) : QMainWindow(parent), playlist_(new PlaylistWindow(nullptr)), mpv_(this), settingsFilePathOverride_(settingsFilePath) {
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        if (loaded_ && !currentPath_.isEmpty()) {
            captureLastPlaybackPosition();
        }
        saveSettings();
    });
    connect(&playbackPreparationWatcher_, &QFutureWatcher<PlaybackPreparationResult>::finished,
            this, &PlayerWindow::handlePlaybackPreparationFinished);
    connect(&adjacentPrefetchWatcher_, &QFutureWatcher<PlaybackPreparationResult>::finished,
            this, &PlayerWindow::handleAdjacentPrefetchFinished);
    setWindowTitle("SYplayer"); setMinimumSize(620,420);setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
    const QIcon syplayerIcon = createSyplayerAppIcon();
    setWindowIcon(syplayerIcon);
    qApp->setWindowIcon(syplayerIcon);
    if (playlist_) playlist_->setWindowIcon(syplayerIcon);
    if(QScreen* screen=QApplication::primaryScreen()){const QRect available=screen->availableGeometry();const int pw=275;const int mw=qMin(1280,qMax(620,available.width()-pw));const int mh=qMin(820,available.height());resize(mw,mh);move(available.left()+pw,available.top());playlist_->resize(pw,mh);playlist_->move(available.left(),available.top());}else resize(1280,820);
    setAcceptDrops(true); setStyleSheet(kPlayerStyle);
    rootWidget_=new QWidget(this);
    rootWidget_->setObjectName(QStringLiteral("SYplayerRoot"));
    rootWidget_->setStyleSheet(QStringLiteral("#SYplayerRoot { background-color: #000000; border: 0px; }"));
    // Create the central native surface before videoHost_ so the MPV HWND and
    // our overlay HWNDs are direct siblings with deterministic Windows z-order.
    rootWidget_->setAttribute(Qt::WA_NativeWindow);
    rootWidget_->winId();
    outerLayout_=new QVBoxLayout(rootWidget_);
    auto* root=rootWidget_;
    auto* outer=outerLayout_;
    outer->setContentsMargins(2,2,2,2); outer->setSpacing(0);
    titleBar_=new QWidget(root); titleBar_->setFixedHeight(34); titleBar_->setStyleSheet("background:#1d1d1d;border-bottom:1px solid #383838;");
    auto* titleLayout=new QHBoxLayout(titleBar_); titleLayout->setContentsMargins(10,0,5,0); titleLayout->setSpacing(4);
    auto* menu=new QToolButton(titleBar_);
    menu->setStyleSheet("QToolButton { border:0; background:transparent; padding:0px; } QToolButton::menu-indicator { image:none; width:0px; }");
    menu->setCursor(Qt::PointingHandCursor);
    auto* menuContents = new QHBoxLayout(menu);
    menuContents->setContentsMargins(0, 0, 0, 0);
    menuContents->setSpacing(2);
    auto* menuName = new QLabel(QStringLiteral("SYplayer"), menu);
    menuName->setStyleSheet("color:#e8e8e8; font-size:12px; font-weight:600; padding:0px;");
    menuName->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto* menuArrow = new QLabel(QStringLiteral("▼"), menu);
    menuArrow->setStyleSheet("color:#e8e8e8; font-size:7px; font-weight:600; padding:0px 0px 1px 0px;");
    menuArrow->setAlignment(Qt::AlignCenter);
    menuArrow->setFixedSize(8, 10);
    menuArrow->setAttribute(Qt::WA_TransparentForMouseEvents);
    menuContents->addWidget(menuName);
    menuContents->addWidget(menuArrow);
    menuContents->activate();
    menu->setFixedSize(menuContents->sizeHint().width(), 24);
    titleLabel_=new QLabel("",titleBar_); titleLabel_->setStyleSheet("color:#b8b8b8;padding-left:8px;");titleLabel_->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto* minBtn=new QToolButton(titleBar_);minBtn->setText("－");
    auto* maximizeBtn=new QToolButton(titleBar_);maximizeBtn->setText("□");maximizeBtn->setToolTip("최대화 / 사용자 크기로 복원");
    auto* closeBtn=new QToolButton(titleBar_);closeBtn->setText("×");
    titleLayout->addWidget(menu);titleLayout->addWidget(titleLabel_,1);titleLayout->addWidget(minBtn);titleLayout->addWidget(maximizeBtn);titleLayout->addWidget(closeBtn);
    outer->addWidget(titleBar_);
    videoHost_=new QWidget(root);videoHost_->setAttribute(Qt::WA_NativeWindow);videoHost_->setAttribute(Qt::WA_DontCreateNativeAncestors);videoHost_->setStyleSheet("background:#000000;");videoHost_->setMinimumSize(320,180);videoHost_->setFocusPolicy(Qt::StrongFocus);videoHost_->setMouseTracking(true);videoHost_->setAcceptDrops(true);videoHost_->installEventFilter(this);
    placeholder_=new QLabel(root);placeholder_->setAlignment(Qt::AlignCenter);placeholder_->setPixmap(createSyplayerLogo());placeholder_->setAttribute(Qt::WA_TransparentForMouseEvents);placeholder_->setAttribute(Qt::WA_NativeWindow);placeholder_->setAttribute(Qt::WA_TranslucentBackground);placeholder_->winId();
    osd_ = new SeekOsdWindow(this);
    infoOverlay_=new QLabel(root);infoOverlay_->setStyleSheet("QLabel { color:#f2f2f2; background:rgba(0,0,0,215); border:1px solid rgba(255,255,255,90); border-radius:5px; padding:10px; font-family:Consolas,monospace; font-size:14.4px; }");infoOverlay_->setTextInteractionFlags(Qt::TextSelectableByMouse);infoOverlay_->setAlignment(Qt::AlignLeft|Qt::AlignTop);infoOverlay_->setWordWrap(true);infoOverlay_->setAttribute(Qt::WA_NativeWindow);infoOverlay_->setAttribute(Qt::WA_TranslucentBackground);infoOverlay_->winId();infoOverlay_->hide();
    outer->addWidget(videoHost_,1);
    controlsWidget_=new QWidget(root);controlsWidget_->setMouseTracking(true);controlsWidget_->setFixedHeight(76);controlsWidget_->setStyleSheet("background:#191919;border-top:1px solid #383838;");auto* controls=new QVBoxLayout(controlsWidget_);controls->setContentsMargins(7,4,7,5);controls->setSpacing(4);
    seekSlider_=new SeekSlider(controlsWidget_);seekSlider_->setRange(0,10000);seekSlider_->setValue(0);seekSlider_->setSingleStep(10);seekSlider_->setPageStep(500);seekSlider_->setMinimumHeight(18);seekSlider_->setToolTip("재생 위치 탐색");controls->addWidget(seekSlider_);
    auto* row=new QHBoxLayout;row->setSpacing(5);
    auto* openBtn=new QPushButton("열기",controlsWidget_);auto* prevBtn=new QPushButton("|◀",controlsWidget_);playButton_=new QPushButton("▶",controlsWidget_);stopButton_=new QPushButton("■",controlsWidget_);auto* nextBtn=new QPushButton("▶|",controlsWidget_);
    playButton_->setFixedWidth(42); // Keep neighboring transport-button gaps identical for ▶ and II.
    timeLabel_=new QLabel("00:00:00 / 00:00:00",controlsWidget_);timeLabel_->setMinimumWidth(180);timeLabel_->setStyleSheet("color:#eeeeee;font-size:13px;");
    row->addWidget(openBtn);row->addWidget(prevBtn);row->addWidget(playButton_);row->addWidget(stopButton_);row->addWidget(nextBtn);row->addWidget(timeLabel_);row->addStretch();auto* volumeTitle=new QLabel("볼륨/증폭",controlsWidget_);volumeTitle->setToolTip("플레이어 내부 소프트웨어 볼륨입니다. 100%는 원본 레벨, 200%는 최대 2배 증폭입니다. Windows 볼륨 믹서는 변경하지 않습니다.");row->addWidget(volumeTitle);volumeSlider_=new QSlider(Qt::Horizontal,controlsWidget_);volumeSlider_->setRange(0,200);volumeSlider_->setValue(100);volumeSlider_->setFixedWidth(120);volumeSlider_->setToolTip("플레이어 자체 볼륨: 100% = 원본 레벨, 최대 200% = 2배 증폭");row->addWidget(volumeSlider_);volumeValueLabel_=new QLabel("100%",controlsWidget_);volumeValueLabel_->setMinimumWidth(42);volumeValueLabel_->setAlignment(Qt::AlignRight|Qt::AlignVCenter);volumeValueLabel_->setStyleSheet("color:#eeeeee;font-size:11px;");row->addWidget(volumeValueLabel_);playlistButton_=new QToolButton(controlsWidget_);playlistButton_->setText("재생목록");playlistButton_->setToolTip("재생목록 창 표시/숨기기");playlistButton_->setStyleSheet("padding:3px 8px;");row->addWidget(playlistButton_);controls->addLayout(row);outer->addWidget(controlsWidget_);setCentralWidget(root);root->setAcceptDrops(true);root->setMouseTracking(true);root->installEventFilter(this);titleBar_->setAcceptDrops(true);titleBar_->setMouseTracking(true);controlsWidget_->setAcceptDrops(true);controlsWidget_->installEventFilter(this);titleBar_->installEventFilter(this);

    auto* menuPopup=new QMenu(menu);menuPopup->addAction("파일 열기",this,&PlayerWindow::openFiles);menuPopup->addAction("폴더 열기",this,&PlayerWindow::openFolder);menuPopup->addSeparator();menuPopup->addAction("재생목록",this,[this]{playlist_->show();playlist_->activateWindow();enforcePlaylistBehindPlayer();});menuPopup->addAction("전체화면",this,&PlayerWindow::toggleFullscreen);menuPopup->addAction("재생 정보 (Tab)",this,&PlayerWindow::togglePlaybackInfo);menuPopup->addSeparator();menuPopup->addAction("종료",this,&QWidget::close, QKeySequence(QStringLiteral("Ctrl+Q")));
    watchMenuCursor(menuPopup);
    auto* aspectMenu=menuPopup->addMenu("화면 비율");
    watchMenuCursor(aspectMenu);
    for(const QString& ratio:aspectRatios_){const QString label=ratio=="auto"?"원본 비율":ratio;aspectMenu->addAction(label,this,[this,ratio]{QString error;if(!mpv_.setVideoAspectRatio(ratio,&error)&&!error.isEmpty())QMessageBox::warning(this,"화면 비율",error);else{const int index=aspectRatios_.indexOf(ratio);if(index>=0)aspectIndex_=index;}});}
    auto* optionsMenu = menuPopup->addMenu("옵션");
    watchMenuCursor(optionsMenu);
    rememberPositionAction_ = optionsMenu->addAction("마지막 재생 위치 기억하기");
    rememberPositionAction_->setCheckable(true);
    rememberPositionAction_->setChecked(true);
    connect(rememberPositionAction_, &QAction::toggled, this, [this](bool enabled) {
        rememberLastPlaybackPosition_ = enabled;
        if (!enabled) {
            pendingResumePosition_ = -1.0;
            resumeSeekGuardTarget_ = -1.0;
            lastPlaybackPosition_ = 0.0;
            playbackPositions_.clear();
        } else {
            captureLastPlaybackPosition();
        }
        saveSettings();
    });
    optionsMenu->addAction(QStringLiteral("오디오 출력 장치 다시 검색"), this, [this] {
        refreshAudioDevices();
    });
    optionsMenu->addSeparator();
    auto* alwaysOnTopAction = optionsMenu->addAction(QStringLiteral("항상 위"));
    alwaysOnTopAction->setCheckable(true);
    alwaysOnTopAction->setChecked(bool(windowFlags() & Qt::WindowStaysOnTopHint));
    connect(alwaysOnTopAction, &QAction::toggled, this, [this](bool enabled) {
        setWindowFlag(Qt::WindowStaysOnTopHint, enabled);
        show();
        applyTaskbarStyle();
        saveSettings();
    });
    connect(optionsMenu, &QMenu::aboutToShow, this, [this, alwaysOnTopAction] {
        const QSignalBlocker blocker(alwaysOnTopAction);
        alwaysOnTopAction->setChecked(bool(windowFlags() & Qt::WindowStaysOnTopHint));
    });
    menuPopup->addSeparator();menuPopup->addAction("단축키 설정",this,&PlayerWindow::showShortcutDialog);menu->setMenu(menuPopup);menu->setPopupMode(QToolButton::InstantPopup);
    connect(openBtn, &QPushButton::clicked, this, &PlayerWindow::openFiles);
    connect(prevBtn, &QPushButton::clicked, this, [this] { playAdjacentFile(false); });
    connect(playButton_, &QPushButton::clicked, this, &PlayerWindow::togglePlayPause);
    connect(stopButton_, &QPushButton::clicked, this, &PlayerWindow::closeCurrentMedia);
    connect(nextBtn, &QPushButton::clicked, this, [this] { playAdjacentFile(true); });
    connect(playlistButton_,&QToolButton::clicked,this,[this]{if(playlist_->isVisible())playlist_->hide();else{playlist_->show();playlist_->activateWindow();enforcePlaylistBehindPlayer();}});
    connect(seekSlider_,&QSlider::sliderPressed,this,[this]{
        releaseNativeSeekKeys();
        seeking_=true;
        seekSliderMoved_=false;
        seekPreviewMoveCount_ = 0;
        pendingSeekTarget_=-1.0;
        seekCoalesceTimer_.stop();
        logPlaybackTimelineDiagnostic(QStringLiteral("seekbar_drag_begin"), currentPath_, {
            {QStringLiteral("position_before_sec"), mpv_.timePosition()},
            {QStringLiteral("fragmented_mp4"), fragmentedMp4Current_}
        });
    });
    connect(seekSlider_,&QSlider::sliderMoved,this,&PlayerWindow::seekPreviewMoved);
    connect(seekSlider_,&QSlider::sliderReleased,this,&PlayerWindow::seekReleased);
    connect(volumeSlider_,&QSlider::valueChanged,this,&PlayerWindow::setVolumeFromSlider);
    connect(playlist_, &PlaylistWindow::playRequested, this, &PlayerWindow::loadPath);
    connect(playlist_, &PlaylistWindow::previousFileRequested, this, [this] { playAdjacentFile(false); });
    connect(playlist_, &PlaylistWindow::nextFileRequested, this, [this] { playAdjacentFile(true); });
    connect(playlist_, &PlaylistWindow::audioDeviceRequested, this, [this](const QString&) {
        saveSettings();
    });
    connect(&mpv_, &MpvEngine::playbackEnded, this, &PlayerWindow::handlePlaybackEnded);
    connect(&mpv_, &MpvEngine::seekStarted, this, [this] {
        if (seekSyncDiagnosticSamplesRemaining_ <= 0 ||
            seekSyncDiagnosticTarget_ < 0.0 || currentPath_.isEmpty()) return;
        const qint64 sinceCommitMs = seekCommitDiagnosticClock_.isValid()
            ? seekCommitDiagnosticClock_.elapsed() : -1;
        logPlaybackTimelineDiagnostic(QStringLiteral("seekbar_demuxer_seek_started"), currentPath_, {
            {QStringLiteral("seek_sequence"), static_cast<double>(seekDiagnosticSequence_)},
            {QStringLiteral("target_sec"), seekSyncDiagnosticTarget_},
            {QStringLiteral("since_commit_ms"), sinceCommitMs},
            {QStringLiteral("mpv_sync"), mpv_.syncDiagnosticSnapshot()},
            {QStringLiteral("note"), QStringLiteral("MPV_EVENT_SEEK observed; cache state and seekable ranges are diagnostic snapshots, not proof of output presentation")}
        });
    });
    connect(&mpv_, &MpvEngine::playbackRestarted, this, [this] {
        const QJsonObject diagnosticSnapshot = mpv_.syncDiagnosticSnapshot();
        // time_pos_sec is normalized to the player timeline; preserve the raw
        // MPV PTS as a separate field for fragmented-MP4 offset diagnosis.
        const QJsonValue actualPositionValue = diagnosticSnapshot.value(QStringLiteral("time_pos_sec"));
        const QJsonValue rawActualPositionValue = diagnosticSnapshot.value(QStringLiteral("raw_time_pos_sec"));
        const QJsonValue positionErrorValue = actualPositionValue.isDouble() &&
                seekCommitDiagnosticTarget_ >= 0.0
            ? QJsonValue(actualPositionValue.toDouble() - seekCommitDiagnosticTarget_)
            : QJsonValue(QJsonValue::Null);
        if (seekCommitDiagnosticPending_) {
            seekSyncDiagnosticRestartElapsedMs_ = seekCommitDiagnosticClock_.isValid()
                ? seekCommitDiagnosticClock_.elapsed() : -1;
            seekSyncDiagnosticRestartSeen_ = true;
            logPlaybackTimelineDiagnostic(QStringLiteral("seekbar_playback_restart"), currentPath_, {
                {QStringLiteral("seek_sequence"), static_cast<double>(seekDiagnosticSequence_)},
                {QStringLiteral("target_sec"), seekCommitDiagnosticTarget_},
                {QStringLiteral("actual_position_sec"), actualPositionValue},
                {QStringLiteral("raw_actual_position_sec"), rawActualPositionValue},
                {QStringLiteral("position_error_sec"), positionErrorValue},
                {QStringLiteral("commit_to_restart_ms"), seekSyncDiagnosticRestartElapsedMs_},
                {QStringLiteral("mpv_sync"), diagnosticSnapshot},
                {QStringLiteral("note"), QStringLiteral("MPV playback-restart event; not proof of compositor-presented frame")}
            });
            seekCommitDiagnosticPending_ = false;
            seekCommitDiagnosticTarget_ = -1.0;
        }
        if (!firstPlaybackRestartLogged_ && mpvFileReady_) {
            firstPlaybackRestartLogged_ = true;
            if (mpvLoadCommandClock_.isValid())
                qInfo() << "MPV first PLAYBACK_RESTART latency ms:" << mpvLoadCommandClock_.elapsed()
                        << "source:" << currentPath_
                        << "(playback-start event; not a compositor-presented-frame measurement)";
        }
        // MPV can publish time-pos=0 at FILE_LOADED before the first packet.
        // Resolve the timestamp mode only after playback has produced a real PTS.
        if (loaded_ && mpvFileReady_ && !playbackTimestampModeResolved_)
            resolvePlaybackTimelineMode();
        if (!seekOsdAwaitingActual_ || !loaded_ || !mpv_.isReady() || !osd_) return;
        const double actualPosition = actualPositionValue.toDouble(-1.0);
        if (std::isfinite(actualPosition) && actualPosition >= 0.0)
            updateSeekOsdActual(actualPosition);
    });
    connect(playlist_, &PlaylistWindow::pathsAboutToBePermanentlyDeleted, this,
            [this](const QStringList& paths) {
                if (!currentPath_.isEmpty() && paths.contains(currentPath_, Qt::CaseInsensitive)) {
                    pendingDeletedPlaybackPath_ = currentPath_;
                    closeCurrentMedia();
                }
            });
    connect(playlist_, &PlaylistWindow::itemsRemoved, this,
            [this](const QStringList& removed, const QString& nextPath) {
                if (!lastClosedPlaybackPath_.isEmpty() &&
                    removed.contains(lastClosedPlaybackPath_, Qt::CaseInsensitive))
                    lastClosedPlaybackPath_.clear();
                if (!pendingDeletedPlaybackPath_.isEmpty()) {
                    const QString pendingPath = pendingDeletedPlaybackPath_;
                    pendingDeletedPlaybackPath_.clear();
                    if (removed.contains(pendingPath, Qt::CaseInsensitive)) {
                        if (!nextPath.isEmpty()) loadPath(nextPath);
                        else closeCurrentMedia();
                        lastClosedPlaybackPath_.clear();
                    } else {
                        // A confirmed network deletion can still fail on the NAS.
                        // Reopen the file if it remained on disk.
                        if (QFileInfo::exists(pendingPath)) loadPath(pendingPath);
                    }
                    return;
                }
                if (!removed.contains(currentPath_, Qt::CaseInsensitive)) return;
                if (!nextPath.isEmpty()) loadPath(nextPath);
                else {
                    closeCurrentMedia();
                    lastClosedPlaybackPath_.clear();
                }
            });
    connect(playlist_, &PlaylistWindow::zOrderMaintenanceRequested,
            this, &PlayerWindow::enforcePlaylistBehindPlayer);
    connect(playlist_, &PlaylistWindow::windowActivatedByUser,
            this, &PlayerWindow::raisePlaylistForActivation);
    connect(playlist_, &PlaylistWindow::visibilityChanged, this, [this](bool visible) {
        if (suppressPlaylistVisibilityPersistence_ || fullscreen_ || wasMinimized_) return;
        playlistVisibleOnStartup_ = visible;
        saveSettings();
    });
    connect(&mpv_, &MpvEngine::fileLoaded, this, [this] {
        if (!loaded_ || currentPath_.isEmpty()) return;
        QString reportedPath = mpv_.currentFilePath();
        const QUrl reportedUrl(reportedPath);
        if (reportedUrl.isLocalFile()) reportedPath = reportedUrl.toLocalFile();
        if (!reportedPath.isEmpty() && !currentPlaybackEnginePath_.isEmpty()) {
            const QString actual = QDir::cleanPath(QDir::fromNativeSeparators(QFileInfo(reportedPath).absoluteFilePath()));
            const QString expected = QDir::cleanPath(QDir::fromNativeSeparators(QFileInfo(currentPlaybackEnginePath_).absoluteFilePath()));
            if (actual.compare(expected, Qt::CaseInsensitive) != 0) {
                qWarning() << "Ignoring stale MPV FILE_LOADED event:"
                           << "reported:" << reportedPath << "expected:" << currentPlaybackEnginePath_;
                return;
            }
        }
        mpvFileReady_ = true;
        if (mpvLoadCommandClock_.isValid())
            qInfo() << "MPV FILE_LOADED latency ms:" << mpvLoadCommandClock_.elapsed()
                    << "source:" << currentPath_;
        configurePlaybackTimeline();
        QString audioSyncError;
        if (!applyCurrentFileAudioSync(&audioSyncError))
            qWarning() << "Per-file audio sync apply failed:" << audioSyncError
                       << "source:" << currentPath_;
        resumePositionReady_ = pendingResumePosition_ >= 0.0;
        // Duration may not be populated on the first FILE_LOADED notification.
        // updatePlayback() retries until a valid duration and timestamp mode are available.
        applyPendingResumePosition();
        mpv_.play();
        const QString loadedSource = currentPath_;
        QTimer::singleShot(250, this, [this, loadedSource] {
            if (loaded_ && currentPath_ == loadedSource && pendingPlaybackPath_.isEmpty())
                startAdjacentPrefetch();
        });
    });
    connect(&refreshTimer_,&QTimer::timeout,this,&PlayerWindow::updatePlayback);refreshTimer_.start(150);
    // Poll MPV lifecycle events independently from the slower UI refresh.
    // END_FILE can then trigger the next item promptly after actual unload.
    mpvEventTimer_.setTimerType(Qt::PreciseTimer);
    mpvEventTimer_.setInterval(20);
    connect(&mpvEventTimer_, &QTimer::timeout, this, [this] {
        if (mpv_.isReady()) mpv_.pollEvents();
    });
    seekSyncDiagnosticTimer_.setTimerType(Qt::PreciseTimer);
    seekSyncDiagnosticTimer_.setInterval(250);
    connect(&seekSyncDiagnosticTimer_, &QTimer::timeout, this, [this] {
        if (seekSyncDiagnosticSamplesRemaining_ <= 0 || !mpv_.isReady() ||
            currentPath_.isEmpty() || currentPath_ != seekSyncDiagnosticPath_) {
            seekSyncDiagnosticTimer_.stop();
            seekSyncDiagnosticSamplesRemaining_ = 0;
            seekSyncDiagnosticTarget_ = -1.0;
            return;
        }
        ++seekSyncDiagnosticSampleIndex_;
        const qint64 sinceCommitMs = seekCommitDiagnosticClock_.isValid()
            ? seekCommitDiagnosticClock_.elapsed() : -1;
        const qint64 sinceRestartMs = seekSyncDiagnosticRestartSeen_ && sinceCommitMs >= 0 && seekSyncDiagnosticRestartElapsedMs_ >= 0
            ? sinceCommitMs - seekSyncDiagnosticRestartElapsedMs_ : -1;
        const QJsonObject diagnosticSnapshot = mpv_.syncDiagnosticSnapshot();
        const QJsonValue positionValue = diagnosticSnapshot.value(QStringLiteral("time_pos_sec"));
        const QJsonValue seekingValue = diagnosticSnapshot.value(QStringLiteral("seeking"));
        const bool positionValid = positionValue.isDouble() &&
            std::isfinite(positionValue.toDouble()) && positionValue.toDouble() >= 0.0;
        const bool seekingKnown = seekingValue.isBool();
        const bool isSeeking = seekingKnown && seekingValue.toBool();
        QJsonValue positionErrorValue(QJsonValue::Null);
        double positionErrorSeconds = 0.0;
        if (positionValid && seekSyncDiagnosticTarget_ >= 0.0) {
            positionErrorSeconds = positionValue.toDouble() - seekSyncDiagnosticTarget_;
            positionErrorValue = QJsonValue(positionErrorSeconds);
        }
        constexpr double kTargetToleranceSeconds = 0.5;
        const bool targetPositionMatch = seekSyncDiagnosticRestartSeen_ &&
            positionValid && seekingKnown && !isSeeking &&
            seekSyncDiagnosticTarget_ >= 0.0 &&
            std::abs(positionErrorSeconds) <= kTargetToleranceSeconds;
        if (targetPositionMatch && !seekSyncDiagnosticTargetReached_) {
            seekSyncDiagnosticTargetReached_ = true;
            seekSyncDiagnosticTargetReachedElapsedMs_ = sinceCommitMs;
            logPlaybackTimelineDiagnostic(QStringLiteral("seekbar_target_reached"), currentPath_, {
                {QStringLiteral("seek_sequence"), static_cast<double>(seekDiagnosticSequence_)},
                {QStringLiteral("target_sec"), seekSyncDiagnosticTarget_},
                {QStringLiteral("timeline_position_sec"), positionValue},
                {QStringLiteral("raw_time_pos_sec"), diagnosticSnapshot.value(QStringLiteral("raw_time_pos_sec"))},
                {QStringLiteral("position_error_sec"), positionErrorValue},
                {QStringLiteral("commit_to_target_ms"), sinceCommitMs},
                {QStringLiteral("restart_to_target_ms"), sinceRestartMs},
                {QStringLiteral("seeking"), false},
                {QStringLiteral("mpv_sync"), diagnosticSnapshot},
                {QStringLiteral("note"), QStringLiteral("First cached sample after PLAYBACK_RESTART with seeking=false and timeline position within +/-0.5 s; not proof of compositor presentation or audible output")}
            });
        }
        logPlaybackTimelineDiagnostic(QStringLiteral("seekbar_sync_sample"), currentPath_, {
            {QStringLiteral("seek_sequence"), static_cast<double>(seekDiagnosticSequence_)},
            {QStringLiteral("sample_index"), seekSyncDiagnosticSampleIndex_},
            {QStringLiteral("since_commit_ms"), sinceCommitMs},
            {QStringLiteral("since_restart_ms"), sinceRestartMs},
            {QStringLiteral("restart_seen"), seekSyncDiagnosticRestartSeen_},
            {QStringLiteral("phase"), seekSyncDiagnosticRestartSeen_ ? QStringLiteral("after_playback_restart") : QStringLiteral("waiting_for_playback_restart")},
            {QStringLiteral("target_sec"), seekSyncDiagnosticTarget_},
            {QStringLiteral("position_error_sec"), positionErrorValue},
            {QStringLiteral("target_position_match"), targetPositionMatch},
            {QStringLiteral("target_reached"), seekSyncDiagnosticTargetReached_},
            {QStringLiteral("seeking_known"), seekingKnown},
            {QStringLiteral("seeking"), seekingKnown ? QJsonValue(isSeeking) : QJsonValue(QJsonValue::Null)},
            {QStringLiteral("mpv_sync"), diagnosticSnapshot}
        });
        --seekSyncDiagnosticSamplesRemaining_;
        if (seekSyncDiagnosticSamplesRemaining_ <= 0) {
            if (!seekSyncDiagnosticTargetReached_) {
                logPlaybackTimelineDiagnostic(QStringLiteral("seekbar_target_not_reached_timeout"), currentPath_, {
                    {QStringLiteral("seek_sequence"), static_cast<double>(seekDiagnosticSequence_)},
                    {QStringLiteral("target_sec"), seekSyncDiagnosticTarget_},
                    {QStringLiteral("samples_collected"), seekSyncDiagnosticSampleIndex_},
                    {QStringLiteral("observation_window_ms"), sinceCommitMs},
                    {QStringLiteral("restart_seen"), seekSyncDiagnosticRestartSeen_},
                    {QStringLiteral("mpv_sync"), diagnosticSnapshot},
                    {QStringLiteral("note"), QStringLiteral("Target was not observed with seeking=false within the 10-second diagnostic window; this is an observation timeout, not proof that playback never reached the target")}
                });
            }
            seekSyncDiagnosticTimer_.stop();
            seekSyncDiagnosticTarget_ = -1.0;
        }
    });

    connect(&osdTimer_, &QTimer::timeout, this, [this] {
        seekOsdAwaitingActual_ = false;
        if (osd_) osd_->hide();
    });
    osdTimer_.setSingleShot(true);
    seekCoalesceTimer_.setSingleShot(true);
    connect(&seekCoalesceTimer_, &QTimer::timeout, this, [this] { pendingSeekTarget_ = -1.0; });
    settingsSaveTimer_.setInterval(1000);
    connect(&settingsSaveTimer_, &QTimer::timeout, this, &PlayerWindow::saveSettings);
    settingsSaveTimer_.start();
    connect(&controlsTimer_, &QTimer::timeout, this, &PlayerWindow::updateFullscreenControlsForCursor);
    controlsTimer_.setSingleShot(false);
    controlsTimer_.setInterval(30);
    cursorIdleTimer_.setSingleShot(true);
    cursorIdleTimer_.setInterval(2000);
    connect(&cursorIdleTimer_, &QTimer::timeout, this, &PlayerWindow::hideCursorWhenIdle);
    createShortcutActions();
    titleBar_->installEventFilter(this);qApp->installEventFilter(this);
    connect(minBtn,&QToolButton::clicked,this,[this]{rememberMinimizeState();showMinimized();});connect(maximizeBtn,&QToolButton::clicked,this,&PlayerWindow::toggleWindowMaximize);connect(closeBtn,&QToolButton::clicked,this,&QWidget::close);
    restoreSettings();
    // Always launch in the saved user-sized window. The legacy playerMaximized
    // preference caused repeated starts directly into maximized mode, leaving no
    // visible custom-size state to return to.
    lastNormalWasMaximized_ = false;
    if (restoreGeometry_.isValid()) lastNormalGeometry_ = restoreGeometry_;
    if (!lastNormalGeometry_.isValid()) lastNormalGeometry_ = geometry();
    customWindowGeometry_ = lastNormalGeometry_;
    applyTaskbarStyle();
    updatePlaceholder();
    // The companion tool window is restored after the main player is actually visible.
    initializeMpv();
    if (mpv_.isReady()) mpvEventTimer_.start();
    // libmpv may create/reorder its native render child after placeholder creation.
    // Re-raise the idle logo after engine initialization and once the event loop runs.
    updatePlaceholder();
    QTimer::singleShot(0, this, [this] { updatePlaceholder(); updateOsdGeometry(); });
#ifdef Q_OS_WIN
    lastPlayerPointerGlobal_ = QCursor::pos();
    hasLastPlayerPointerGlobal_ = true;
    nativeMouseFilter_=new PlayerNativeMouseFilter(this, videoHost_,
        [this]{
            const QPoint pointer = QCursor::pos();
            if (!hasLastPlayerPointerGlobal_ || pointer != lastPlayerPointerGlobal_) {
                lastPlayerPointerGlobal_ = pointer;
                hasLastPlayerPointerGlobal_ = true;
                handlePlayerPointerActivity();
            }
        },
        [this]{togglePlayPause();},
        [this](const QPoint& global){QTimer::singleShot(0,this,[this,global]{QMenu menu(this);menu.addAction("파일 열기",this,&PlayerWindow::openFiles);menu.addAction("폴더 열기",this,&PlayerWindow::openFolder);menu.addSeparator();menu.addAction(mpv_.paused()?"재생":"일시 정지",this,&PlayerWindow::togglePlayPause);menu.addAction("재생목록",this,[this]{playlist_->show();playlist_->activateWindow();enforcePlaylistBehindPlayer();});menu.addAction("전체화면",this,&PlayerWindow::toggleFullscreen);menu.addSeparator();menu.addAction("종료",this,&QWidget::close);watchMenuCursor(&menu);menu.exec(global);});},
        [this](WPARAM key){ return handleNativeKey(quintptr(key)); },
        [this](WPARAM key){ return handleNativeKeyRelease(quintptr(key)); });
    qApp->installNativeEventFilter(nativeMouseFilter_);
#endif
}
void PlayerWindow::closeEvent(QCloseEvent* event) {
    releaseNativeSeekKeys();
    if (loaded_ && !currentPath_.isEmpty()) {
        captureLastPlaybackPosition();
    }
    if (fullscreen_) playlistVisibleOnStartup_ = playlistWasVisible_;
    else if (wasMinimized_) playlistVisibleOnStartup_ = playlistVisibleBeforeMinimize_;
    else if (playlist_) playlistVisibleOnStartup_ = playlist_->isVisible();
    closing_ = true;
    suppressPlaylistVisibilityPersistence_ = true;
    saveSettings();
    event->accept();
}

PlayerWindow::~PlayerWindow(){
    releaseNativeSeekKeys();
    if (loaded_ && !currentPath_.isEmpty()) captureLastPlaybackPosition();
    saveSettings();qApp->removeEventFilter(this);
#ifdef Q_OS_WIN
    if(nativeMouseFilter_){qApp->removeNativeEventFilter(nativeMouseFilter_);delete nativeMouseFilter_;nativeMouseFilter_=nullptr;}
#endif
    if(playlist_){playlist_->close();delete playlist_;playlist_=nullptr;}
}
QString PlayerWindow::mpvPath() const {return QCoreApplication::applicationDirPath()+"/mpv/libmpv-2.dll";}
QString PlayerWindow::settingsPath() const {return settingsFilePathOverride_.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)+"/SYplayer/settings.json" : settingsFilePathOverride_;}
void PlayerWindow::initializeMpv(){
    QString error;
    const quintptr id=quintptr(videoHost_->winId());
    if(!mpv_.initialize(id,mpvPath(),&error)){
        QMessageBox::critical(this,"SYplayer - libmpv 초기화 오류",error);
        return;
    }
    refreshAudioDevices();
    mpv_.setVolume(volumeSlider_->value());
    if (aspectIndex_ >= 0 && aspectIndex_ < aspectRatios_.size())
        mpv_.setVideoAspectRatio(aspectRatios_[aspectIndex_]);
}
void PlayerWindow::refreshAudioDevices(){
    QString diagnostic; const auto devices=mpv_.audioDevices(&diagnostic); QVector<QPair<QString,QString>> options;
    options.push_back({"auto","자동 (Windows 기본 장치)"});
    for(const auto& d:devices) if(d.name!="auto") options.push_back({d.name,d.description});
#ifdef Q_OS_WIN
    if(options.size()==1){
        // Fallback enumeration through Windows Core Audio. The WASAPI endpoint ID is
        // passed to libmpv using its documented wasapi/{endpoint-id} device namespace.
        const HRESULT init=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
        const bool uninit=(init==S_OK||init==S_FALSE);
        Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
        if(SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,__uuidof(IMMDeviceEnumerator),reinterpret_cast<void**>(enumerator.GetAddressOf())))){
            Microsoft::WRL::ComPtr<IMMDeviceCollection> collection;
            if(SUCCEEDED(enumerator->EnumAudioEndpoints(eRender,DEVICE_STATE_ACTIVE,&collection))){
                UINT count=0; collection->GetCount(&count);
                for(UINT i=0;i<count;++i){Microsoft::WRL::ComPtr<IMMDevice> device;if(FAILED(collection->Item(i,device.GetAddressOf())))continue;LPWSTR endpoint=nullptr;if(FAILED(device->GetId(&endpoint))||!endpoint)continue;
                    Microsoft::WRL::ComPtr<IPropertyStore> store;QString description;
                    if(SUCCEEDED(device->OpenPropertyStore(STGM_READ,store.GetAddressOf()))){PROPVARIANT value;PropVariantInit(&value);if(SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName,&value))&&value.vt==VT_LPWSTR)description=QString::fromWCharArray(value.pwszVal);PropVariantClear(&value);}
                    const QString endpointId=QString::fromWCharArray(endpoint);CoTaskMemFree(endpoint);
                    if(!endpointId.isEmpty())options.push_back({QStringLiteral("wasapi/")+endpointId,description.isEmpty()?endpointId:description});
                }
            }
        }
        if(uninit)CoUninitialize();
    }
#endif
    playlist_->setAudioDevices(options);
    if(options.size()==1)qWarning()<<"Audio device enumeration:"<<diagnostic;
}
void PlayerWindow::openFiles(){const auto files=QFileDialog::getOpenFileNames(this,"미디어 파일 열기",QString(),"미디어 파일 (*.*)");if(!files.isEmpty()){playlist_->addFiles(files);loadPath(files.first());}}
void PlayerWindow::openFolder(){const QString folder=QFileDialog::getExistingDirectory(this,"폴더 열기");if(!folder.isEmpty()){playlist_->addFolder(folder);const auto tabs=playlist_->tabs();const int i=playlist_->currentTabIndex();if(i>=0&&i<tabs.size()&&!tabs[i].files.isEmpty())loadPath(tabs[i].files.first());}}

void PlayerWindow::loadPath(const QString& path) {
    requestPlaybackPath(path);
}

void PlayerWindow::requestPlaybackPath(const QString& path) {
    if (path.isEmpty() || !mpv_.isReady()) return;
    const QString normalizedPath = QDir::cleanPath(
        QDir::fromNativeSeparators(QFileInfo(path).absoluteFilePath()));
    // While a file is being prepared, this becomes the reference for subsequent
    // PageUp/PageDown presses, even before the player has switched to it.
    pendingNavigationPath_ = normalizedPath;
    ++playbackRequestSerial_;
    pendingPlaybackSerial_ = playbackRequestSerial_;
    pendingPlaybackPath_ = normalizedPath;
    playbackPreparationRequestClock_.restart();

    if (loaded_ && !currentPath_.isEmpty() &&
        playbackPreparationCacheKey(normalizedPath) == playbackPreparationCacheKey(currentPath_)) {
        pendingPlaybackPath_.clear();
        pendingPlaybackSerial_ = 0;
        pendingNavigationPath_.clear();
        bringPlayerAbovePlaylist(true);
        mpv_.play();
        syncCursorIdleTracking();
        return;
    }
    processPendingPlaybackRequest();
}

void PlayerWindow::cachePreparedPlayback(const PlaybackPreparationResult& result) {
    // The worker already checked the source fingerprint and prepared output.
    // Keep all file-system validation off the GUI thread.
    if (!result.valid || result.sourcePath.isEmpty() || result.playbackPath.isEmpty()) return;
    preparedPlaybackCache_.insert(playbackPreparationCacheKey(result.sourcePath), result);
    // Keep only the small in-memory metadata working set; media files are never copied.
    while (preparedPlaybackCache_.size() > 3)
        preparedPlaybackCache_.erase(preparedPlaybackCache_.begin());
}

void PlayerWindow::processPendingPlaybackRequest() {
    if (pendingPlaybackPath_.isEmpty() ||
        pendingPlaybackSerial_ != playbackRequestSerial_) return;

    const QString key = playbackPreparationCacheKey(pendingPlaybackPath_);
    const auto cached = preparedPlaybackCache_.constFind(key);
    if (cached != preparedPlaybackCache_.cend()) {
        if (!playbackPreparationActivePath_.isEmpty()) return;
        const PlaybackPreparationResult cachedResult = cached.value();
        playbackPreparationActivePath_ = pendingPlaybackPath_;
        playbackPreparationActiveSerial_ = pendingPlaybackSerial_;
        playbackPreparationCacheValidation_ = true;
        playbackPreparationWatcher_.setFuture(QtConcurrent::run([cachedResult] {
            PlaybackPreparationResult checked = cachedResult;
            if (!validatePreparedPlaybackForWorker(checked)) {
                checked.valid = false;
                checked.error = QStringLiteral("Prepared playback cache is stale or no longer available.");
            }
            return checked;
        }));
        return;
    }

    // Active paths remain set until the queued finished signal is handled, so
    // a just-finished watcher cannot be replaced before its result is consumed.
    if (!playbackPreparationActivePath_.isEmpty()) return;
    if (!adjacentPrefetchActivePath_.isEmpty() &&
        playbackPreparationCacheKey(adjacentPrefetchActivePath_) == key) return;
    startPlaybackPreparation(pendingPlaybackPath_, pendingPlaybackSerial_);
}

void PlayerWindow::startPlaybackPreparation(const QString& path, quint64 requestSerial) {
    if (!playbackPreparationActivePath_.isEmpty()) return;
    playbackPreparationActivePath_ = path;
    playbackPreparationActiveSerial_ = requestSerial;
    playbackPreparationCacheValidation_ = false;
    qInfo() << "Read-only playback diagnosis started:" << QFileInfo(path).fileName()
            << "request:" << requestSerial;
    playbackPreparationWatcher_.setFuture(QtConcurrent::run([path] {
        return preparePlaybackForWorker(path);
    }));
}

void PlayerWindow::handlePlaybackPreparationFinished() {
    const QString finishedPath = playbackPreparationActivePath_;
    const quint64 finishedSerial = playbackPreparationActiveSerial_;
    const bool wasCacheValidation = playbackPreparationCacheValidation_;
    playbackPreparationActivePath_.clear();
    playbackPreparationActiveSerial_ = 0;
    playbackPreparationCacheValidation_ = false;
    const PlaybackPreparationResult result = playbackPreparationWatcher_.result();

    const bool stillRequested = pendingPlaybackSerial_ == finishedSerial &&
        playbackPreparationCacheKey(pendingPlaybackPath_) == playbackPreparationCacheKey(finishedPath);
    if (wasCacheValidation) {
        if (stillRequested && result.valid) {
            applyPreparedPlayback(result, finishedSerial);
            return;
        }
        if (stillRequested) {
            preparedPlaybackCache_.remove(playbackPreparationCacheKey(finishedPath));
            startPlaybackPreparation(pendingPlaybackPath_, pendingPlaybackSerial_);
            return;
        }
        processPendingPlaybackRequest();
        return;
    }

    if (result.valid) cachePreparedPlayback(result);
    if (stillRequested) {
        if (result.valid) {
            applyPreparedPlayback(result, finishedSerial);
            return;
        }
        qWarning() << "Playback preparation failed; keeping current playback active:"
                   << finishedPath << result.error;
        pendingPlaybackPath_.clear();
        pendingPlaybackSerial_ = 0;
        if (playbackPreparationCacheKey(pendingNavigationPath_) ==
            playbackPreparationCacheKey(finishedPath))
            pendingNavigationPath_.clear();
        return;
    }
    processPendingPlaybackRequest();
}

void PlayerWindow::startAdjacentPrefetch() {
    if (!loaded_ || currentPath_.isEmpty() || !playlist_ ||
        !pendingPlaybackPath_.isEmpty() ||
        !playbackPreparationActivePath_.isEmpty() ||
        !adjacentPrefetchActivePath_.isEmpty()) return;

    const QString candidate = playlist_->adjacentMediaPath(lastNavigationWasNext_, currentPath_);
    if (candidate.isEmpty() ||
        playbackPreparationCacheKey(candidate) == playbackPreparationCacheKey(currentPath_)) return;
    const QString normalizedCandidate = QDir::cleanPath(
        QDir::fromNativeSeparators(QFileInfo(candidate).absoluteFilePath()));
    const QString key = playbackPreparationCacheKey(normalizedCandidate);
    const auto cached = preparedPlaybackCache_.constFind(key);
    if (cached != preparedPlaybackCache_.cend()) return;

    adjacentPrefetchActivePath_ = normalizedCandidate;
    qInfo() << "Adjacent media read-only diagnosis started:" << QFileInfo(normalizedCandidate).fileName()
            << "direction:" << (lastNavigationWasNext_ ? "next" : "previous");
    adjacentPrefetchWatcher_.setFuture(QtConcurrent::run([normalizedCandidate] {
        return preparePlaybackForWorker(normalizedCandidate, true);
    }));
}

void PlayerWindow::handleAdjacentPrefetchFinished() {
    const QString finishedPath = adjacentPrefetchActivePath_;
    adjacentPrefetchActivePath_.clear();
    const PlaybackPreparationResult result = adjacentPrefetchWatcher_.result();
    if (result.valid) {
        cachePreparedPlayback(result);
        qInfo() << "Adjacent playback prefetch ready:" << finishedPath
                << "preparation ms:" << result.preparationMs;
    } else if (result.prefetchSizeSkipped) {
        qInfo() << "Adjacent prefetch skipped by size limit:" << finishedPath
                << "bytes:" << result.sourceSize;
    } else {
        qWarning() << "Adjacent playback prefetch failed:" << finishedPath << result.error;
    }

    if (!pendingPlaybackPath_.isEmpty() &&
        playbackPreparationCacheKey(pendingPlaybackPath_) == playbackPreparationCacheKey(finishedPath)) {
        // An oversized item is still eligible for normal on-demand preparation.
        if (result.prefetchSizeSkipped) {
            qInfo() << "Requested item exceeds prefetch size limit; starting on-demand preparation:"
                    << finishedPath;
            processPendingPlaybackRequest();
            return;
        }
        if (!result.valid) {
            qWarning() << "Requested adjacent media could not be prepared; current playback was retained:"
                       << finishedPath;
            pendingPlaybackPath_.clear();
            pendingPlaybackSerial_ = 0;
            if (playbackPreparationCacheKey(pendingNavigationPath_) ==
                playbackPreparationCacheKey(finishedPath))
                pendingNavigationPath_.clear();
            return;
        }
        applyPreparedPlayback(result, pendingPlaybackSerial_);
        return;
    }
    processPendingPlaybackRequest();
}

void PlayerWindow::applyPreparedPlayback(const PlaybackPreparationResult& result, quint64 requestSerial) {
    if (requestSerial != playbackRequestSerial_ ||
        pendingPlaybackSerial_ != requestSerial ||
        playbackPreparationCacheKey(pendingPlaybackPath_) != playbackPreparationCacheKey(result.sourcePath) ||
        !result.valid || result.playbackPath.isEmpty()) return;

    const QString normalizedPath = result.sourcePath;
    const QString normalizedLast = lastPlayedPath_.isEmpty() ? QString() :
        QDir::cleanPath(QDir::fromNativeSeparators(QFileInfo(lastPlayedPath_).absoluteFilePath()));
    const bool sameAsLast = !normalizedLast.isEmpty() &&
        normalizedPath.compare(normalizedLast, Qt::CaseInsensitive) == 0;

    ++webmDurationProbeGeneration_;
    webmDurationProbePath_.clear();
    webmDurationProbeDuration_ = 0.0;

    // Do not interrupt the outgoing media until the replacement is ready.
    if (loaded_ && !currentPath_.isEmpty()) captureLastPlaybackPosition();

    lastClosedPlaybackPath_.clear();
    const QString positionKey = playbackPositionKey(normalizedPath);
    const bool hasPerFilePosition = playbackPositions_.contains(positionKey);
    const bool hasLegacyLastPosition = sameAsLast;
    const double savedPosition = hasPerFilePosition ? playbackPositions_.value(positionKey) :
        (hasLegacyLastPosition ? lastPlaybackPosition_ : 0.0);
    pendingResumePosition_ = (rememberLastPlaybackPosition_ &&
        (hasPerFilePosition || hasLegacyLastPosition)) ? qMax(0.0, savedPosition) : -1.0;
    resumeSeekGuardTarget_ = pendingResumePosition_ > 0.5 ? pendingResumePosition_ : -1.0;
    resumePositionReady_ = false;
    mpvFileReady_ = false;
    lastPlaybackPosition_ = pendingResumePosition_ >= 0.0 ? pendingResumePosition_ : 0.0;
    seekOsdAwaitingActual_ = false;

    currentPath_ = normalizedPath;
    currentPlaybackEnginePath_ = result.playbackPath;
    playlist_->setCurrentPlaybackPath(normalizedPath);
    playbackEndHandled_ = false;
    lastPlayedPath_ = normalizedPath;
    loaded_ = true;
    pendingPlaybackPath_.clear();
    pendingPlaybackSerial_ = 0;

    const FragmentedMp4TimelineInfo& mp4Timeline = result.timeline;
    if (mp4Timeline.fragmented) {
        logPlaybackTimelineDiagnostic(QStringLiteral("fragmented_mp4_index_probe"),
            normalizedPath, {
                {QStringLiteral("file_size_bytes"), static_cast<double>(mp4Timeline.fileSizeBytes)},
                {QStringLiteral("fragment_count"), mp4Timeline.fragmentCount},
                {QStringLiteral("mfra_present"), mp4Timeline.mfraPresent},
                {QStringLiteral("tfra_track_count"), mp4Timeline.tfraTrackCount},
                {QStringLiteral("tfra_entry_count"), mp4Timeline.tfraEntryCount},
                {QStringLiteral("sidx_box_count"), mp4Timeline.sidxBoxCount},
                {QStringLiteral("sidx_reference_count"), mp4Timeline.sidxReferenceCount},
                {QStringLiteral("sidx_indirect_reference_count"), mp4Timeline.sidxIndirectReferenceCount},
                {QStringLiteral("video_sample_count_first_epoch"), static_cast<double>(mp4Timeline.videoSampleCountFirstEpoch)},
                {QStringLiteral("video_sample_flags_known_count_first_epoch"), static_cast<double>(mp4Timeline.videoSampleFlagsKnownCountFirstEpoch)},
                {QStringLiteral("video_sync_sample_count_first_epoch"), static_cast<double>(mp4Timeline.videoSyncSampleCountFirstEpoch)},
                {QStringLiteral("max_video_sync_gap_first_epoch_sec"), mp4Timeline.maxVideoSyncGapSeconds},
                {QStringLiteral("timestamp_reset_count"), mp4Timeline.timestampResetCount}
            });
    }
    fragmentedMp4Current_ = mp4Timeline.fragmented;
    fragmentedMp4OriginKnown_ = mp4Timeline.startTimeValid;
    fragmentedMp4DurationSeconds_ = mp4Timeline.durationValid ? mp4Timeline.durationSeconds : 0.0;
    playbackStartDiagnosticLogged_ = false;
    playbackDurationDiagnosticLogged_ = false;
    playbackTimestampOffset_ = fragmentedMp4OriginKnown_ ? qMax(0.0, mp4Timeline.startTimeSeconds) : 0.0;
    playbackTimestampsRebased_ = true;
    playbackTimestampModeResolved_ = false;
    playbackTimelineProbeFirstRawPosition_ = -1.0;
    playbackTimelineProbeFirstElapsedMs_ = -1;
    playbackTimelineProbeLastRawPosition_ = -1.0;
    playbackTimelineProbeAdvancingSamples_ = 0;
    mpv_.setTimelineTimestampOffset(0.0, true, false);

    qInfo() << "MP4 read-only timeline probe:"
            << "fragmented:" << fragmentedMp4Current_
            << "start valid:" << fragmentedMp4OriginKnown_
            << "start:" << playbackTimestampOffset_
            << "duration valid:" << mp4Timeline.durationValid
            << "duration:" << fragmentedMp4DurationSeconds_
            << "timestamp resets:" << mp4Timeline.timestampResetCount
            << "preparation ms:" << result.preparationMs;

    bringPlayerAbovePlaylist(true);
    playlist_->selectPath(normalizedPath);
    const QString requestedDevice = playlist_->currentAudioDevice();
    QString audioError;
    if (!mpv_.setAudioDevice(requestedDevice, &audioError) && !audioError.isEmpty())
        qWarning() << "Audio device apply at file start:" << audioError;

    firstPlaybackRestartLogged_ = false;
    mpvLoadCommandClock_.restart();
    const double fileAudioSync = audioSyncOffsets_.value(
        playbackPositionKey(normalizedPath), 0.0);
    mpv_.loadFile(result.playbackPath, fileAudioSync);
    qInfo() << "Playback load command issued:" << normalizedPath
            << "request:" << requestSerial
            << "preparation ms:" << result.preparationMs
            << "request-to-load-command ms:" << playbackPreparationRequestClock_.elapsed();
    if (QFileInfo(normalizedPath).suffix().compare(QStringLiteral("webm"), Qt::CaseInsensitive) == 0)
        startWebmDurationProbe(normalizedPath);
    mpv_.play();
    syncCursorIdleTracking();
    updateTitle();
    updatePlaceholder();
    saveSettings();
}

void PlayerWindow::togglePlayPause(){
    if(!mpv_.isReady())return;
    if(!loaded_){
        if(!lastPlayedPath_.isEmpty() && QFileInfo::exists(lastPlayedPath_)) {
            loadPath(lastPlayedPath_);
            return;
        }
        const auto tabs=playlist_->tabs();
        const int i=playlist_->currentTabIndex();
        if(i>=0&&i<tabs.size()){
            const int selected=tabs[i].selectedIndex;
            if(selected>=0&&selected<tabs[i].files.size()) loadPath(tabs[i].files[selected]);
            else if(!tabs[i].files.isEmpty()) loadPath(tabs[i].files.first());
        }
        return;
    }
    const bool wasPaused = mpv_.paused();
    mpv_.togglePause();
    syncCursorIdleTracking();
}
void PlayerWindow::configurePlaybackTimeline() {
    const double demuxerOrigin = mpv_.demuxerStartTime();
    if (!fragmentedMp4OriginKnown_ &&
        std::isfinite(demuxerOrigin) && demuxerOrigin > 0.5) {
        playbackTimestampOffset_ = demuxerOrigin;
        fragmentedMp4OriginKnown_ = true;
    }

    if (!fragmentedMp4OriginKnown_)
        playbackTimestampOffset_ = 0.0;

    if (!playbackStartDiagnosticLogged_ && playbackTimestampOffset_ > 0.5) {
        logPlaybackTimelineDiagnostic(QStringLiteral("playback_start_nonzero"),
            currentPath_, {
                {QStringLiteral("start_sec"), playbackTimestampOffset_},
                {QStringLiteral("demuxer_start_sec"), demuxerOrigin},
                {QStringLiteral("fragmented_mp4"), fragmentedMp4Current_}
            });
        playbackStartDiagnosticLogged_ = true;
    }

    playbackTimestampModeResolved_ =
        playbackTimestampOffset_ <= 0.5 &&
        (!fragmentedMp4Current_ || fragmentedMp4OriginKnown_);
    playbackTimestampsRebased_ = true;
    playbackTimelineProbeFirstRawPosition_ = -1.0;
    playbackTimelineProbeFirstElapsedMs_ = -1;
    playbackTimelineProbeLastRawPosition_ = -1.0;
    playbackTimelineProbeAdvancingSamples_ = 0;
    // Start the elapsed reference immediately before mpv_.play() in FILE_LOADED.
    playbackTimelineProbeClock_.restart();

    mpv_.setTimelineTimestampOffset(
        playbackTimestampOffset_, true, playbackTimestampModeResolved_);

    qInfo() << "Playback timeline probe:"
            << currentPath_
            << "origin:" << playbackTimestampOffset_
            << "origin known:" << fragmentedMp4OriginKnown_
            << "fragmented MP4:" << fragmentedMp4Current_
            << "parsed elapsed duration:" << fragmentedMp4DurationSeconds_
            << "mode resolved:" << playbackTimestampModeResolved_;
}

void PlayerWindow::resolvePlaybackTimelineMode() {
    if (playbackTimestampModeResolved_)
        return;

    double rawPosition = 0.0;
    if (!mpv_.tryRawTimePosition(&rawPosition) ||
        !std::isfinite(rawPosition) || rawPosition <= 0.5)
        return;

    const qint64 elapsedMs = playbackTimelineProbeClock_.isValid()
        ? playbackTimelineProbeClock_.elapsed() : 0;

    if (playbackTimelineProbeFirstRawPosition_ < 0.0) {
        playbackTimelineProbeFirstRawPosition_ = rawPosition;
        playbackTimelineProbeFirstElapsedMs_ = elapsedMs;
        playbackTimelineProbeLastRawPosition_ = rawPosition;
        playbackTimelineProbeAdvancingSamples_ = 1;
        return;
    }

    if (rawPosition > playbackTimelineProbeLastRawPosition_ + 0.01) {
        ++playbackTimelineProbeAdvancingSamples_;
    } else if (rawPosition < playbackTimelineProbeLastRawPosition_ - 0.5) {
        // An unexpected backward jump before mode resolution invalidates the
        // candidate sample sequence; wait for a new advancing sequence.
        playbackTimelineProbeFirstRawPosition_ = rawPosition;
        playbackTimelineProbeFirstElapsedMs_ = elapsedMs;
        playbackTimelineProbeAdvancingSamples_ = 1;
    }
    playbackTimelineProbeLastRawPosition_ = rawPosition;
    if (playbackTimelineProbeAdvancingSamples_ < 3)
        return;

    // Re-read the MPV property only as a fallback. The file probe is preferred
    // because it reads tfdt, trun composition offsets and each track timescale.
    if (!fragmentedMp4OriginKnown_) {
        const double demuxerOrigin = mpv_.demuxerStartTime();
        if (std::isfinite(demuxerOrigin) && demuxerOrigin > 0.5) {
            playbackTimestampOffset_ = demuxerOrigin;
            fragmentedMp4OriginKnown_ = true;
        }
    }

    const double firstRaw = playbackTimelineProbeFirstRawPosition_;
    const double elapsedAtFirst = qMax<qint64>(0, playbackTimelineProbeFirstElapsedMs_) / 1000.0;

    if (fragmentedMp4OriginKnown_ && playbackTimestampOffset_ > 0.5) {
        // At the first advancing packet the two possible clocks are:
        //   rebased: elapsed media time
        //   raw:     file start PTS + elapsed media time
        // Compare both candidates using the elapsed time measured from FILE_LOADED.
        const double rebasedDistance = std::abs(firstRaw - elapsedAtFirst);
        const double rawDistance = std::abs(
            firstRaw - (playbackTimestampOffset_ + elapsedAtFirst));
        playbackTimestampsRebased_ = rebasedDistance < rawDistance;
        if (std::abs(rebasedDistance - rawDistance) < 0.5) {
            qWarning() << "Playback timestamp mode has low confidence:"
                       << "first raw:" << firstRaw
                       << "elapsed:" << elapsedAtFirst
                       << "origin:" << playbackTimestampOffset_
                       << "file:" << currentPath_;
        }
    } else if (fragmentedMp4Current_) {
        // If neither the container probe nor MPV published an origin, infer
        // it from the first real advancing sample, not FILE_LOADED's transient 0.
        const double inferredOrigin = firstRaw - elapsedAtFirst;
        if (inferredOrigin > 0.5) {
            playbackTimestampOffset_ = inferredOrigin;
            fragmentedMp4OriginKnown_ = true;
            playbackTimestampsRebased_ = false;
        } else {
            playbackTimestampOffset_ = 0.0;
            playbackTimestampsRebased_ = true;
        }
    } else {
        playbackTimestampsRebased_ = playbackTimestampOffset_ <= 0.5 ||
            firstRaw < playbackTimestampOffset_ * 0.5 + elapsedAtFirst;
    }

    if (!playbackStartDiagnosticLogged_ && playbackTimestampOffset_ > 0.5) {
        logPlaybackTimelineDiagnostic(QStringLiteral("playback_start_nonzero"),
            currentPath_, {
                {QStringLiteral("first_raw_position_sec"), firstRaw},
                {QStringLiteral("elapsed_sec"), elapsedAtFirst},
                {QStringLiteral("timestamp_offset_sec"), playbackTimestampOffset_},
                {QStringLiteral("timestamps_rebased"), playbackTimestampsRebased_}
            });
        playbackStartDiagnosticLogged_ = true;
    }

    mpv_.setTimelineTimestampOffset(
        playbackTimestampOffset_, playbackTimestampsRebased_, true);
    playbackTimestampModeResolved_ = true;

    qInfo() << "Playback timestamp mode:"
            << (playbackTimestampsRebased_ ? "rebased-relative" : "raw-offset")
            << "first raw position:" << firstRaw
            << "elapsed at first sample:" << elapsedAtFirst
            << "current raw position:" << rawPosition
            << "origin:" << playbackTimestampOffset_
            << "file:" << currentPath_;
}

double PlayerWindow::playbackDuration() const {
    double engineDuration = mpv_.duration();

    // The container probe calculates end PTS minus first presentation PTS
    // from actual fragment samples. This remains correct whether MPV's
    // duration property is rebased or reports an absolute endpoint.
    if (fragmentedMp4Current_ && fragmentedMp4DurationSeconds_ > 0.0 &&
        std::isfinite(fragmentedMp4DurationSeconds_)) {
        engineDuration = fragmentedMp4DurationSeconds_;
    } else if (fragmentedMp4Current_ && playbackTimestampOffset_ > 0.0 &&
               std::isfinite(engineDuration) && engineDuration > playbackTimestampOffset_) {
        engineDuration -= playbackTimestampOffset_;
    }

    if (webmDurationProbePath_.isEmpty() || !std::isfinite(webmDurationProbeDuration_) ||
        webmDurationProbeDuration_ <= 0.0)
        return engineDuration;
    return qMax(engineDuration, webmDurationProbeDuration_);
}

void PlayerWindow::startWebmDurationProbe(const QString& normalizedPath) {
    const quint64 generation = webmDurationProbeGeneration_;
    webmDurationProbePath_ = normalizedPath;
    QTimer::singleShot(900, this, [this, normalizedPath, generation] {
        const QString activePath = QDir::cleanPath(QFileInfo(currentPath_).absoluteFilePath());
        if (!loaded_ || generation != webmDurationProbeGeneration_ ||
            activePath.compare(normalizedPath, Qt::CaseInsensitive) != 0)
            return;
        auto* watcher = new QFutureWatcher<double>(this);
        connect(watcher, &QFutureWatcher<double>::finished, this,
                [this, watcher, normalizedPath, generation] {
            const double probedDuration = watcher->result();
            watcher->deleteLater();
            if (generation != webmDurationProbeGeneration_ || !loaded_ ||
                webmDurationProbePath_.compare(normalizedPath, Qt::CaseInsensitive) != 0)
                return;
            if (!std::isfinite(probedDuration) || probedDuration <= 0.0)
                return;
            if (probedDuration > playbackDuration() + 0.25) {
                webmDurationProbeDuration_ = probedDuration;
                qInfo() << "WebM bounded duration probe:" << normalizedPath << "duration" << probedDuration;
                updatePlayback();
            }
        });
        watcher->setFuture(WebmDurationProbe::probeAsync(normalizedPath));
    });
}

void PlayerWindow::updatePlayback(){
    if(!mpv_.isReady())return;
    if (loaded_ && mpvFileReady_ && !playbackEndHandled_ && mpv_.eofReached())
        handlePlaybackEnded();
    if (!loaded_) {
        if (!seeking_) seekSlider_->setValue(0);
        timeLabel_->setText(formatTime(0) + QStringLiteral(" / 00:00:00"));
        playButton_->setText(QStringLiteral("▶"));
        playButton_->setStyleSheet(QStringLiteral("font-size:17px;font-weight:700;padding:1px 7px;"));
        return;
    }
    if (mpvFileReady_) resolvePlaybackTimelineMode();
    applyPendingResumePosition();
    const double duration=playbackDuration(),pos=mpv_.timePosition();
    if (mpvFileReady_ && !playbackDurationDiagnosticLogged_ &&
        mpvLoadCommandClock_.isValid() && mpvLoadCommandClock_.elapsed() >= 3000) {
        const double engineDuration = mpv_.duration();
        const bool displayDurationInvalid = !std::isfinite(duration) || duration <= 0.0;
        const bool parsedMp4DurationMissing = fragmentedMp4Current_ &&
            (!std::isfinite(fragmentedMp4DurationSeconds_) || fragmentedMp4DurationSeconds_ <= 0.0);
        const double durationTolerance = qMax(2.0, fragmentedMp4DurationSeconds_ * 0.03);
        const bool parsedMp4DurationMismatch = fragmentedMp4Current_ &&
            std::isfinite(engineDuration) && engineDuration > 0.0 &&
            std::isfinite(fragmentedMp4DurationSeconds_) && fragmentedMp4DurationSeconds_ > 0.0 &&
            std::abs(engineDuration - fragmentedMp4DurationSeconds_) > durationTolerance &&
            std::abs(engineDuration - (fragmentedMp4DurationSeconds_ + playbackTimestampOffset_)) > durationTolerance;
        if (displayDurationInvalid || parsedMp4DurationMissing || parsedMp4DurationMismatch) {
            const QString event = parsedMp4DurationMissing
                ? QStringLiteral("mp4_duration_probe_missing")
                : (parsedMp4DurationMismatch ? QStringLiteral("mp4_duration_mismatch")
                                             : QStringLiteral("playback_duration_invalid"));
            logPlaybackTimelineDiagnostic(event, currentPath_, {
                {QStringLiteral("mpv_duration_sec"), std::isfinite(engineDuration) ? engineDuration : -1.0},
                {QStringLiteral("parsed_mp4_duration_sec"), fragmentedMp4DurationSeconds_},
                {QStringLiteral("display_duration_sec"), std::isfinite(duration) ? duration : -1.0},
                {QStringLiteral("timestamp_offset_sec"), playbackTimestampOffset_},
                {QStringLiteral("fragmented_mp4"), fragmentedMp4Current_}
            });
            playbackDurationDiagnosticLogged_ = true;
        }
    }
    if (loaded_ && mpvFileReady_ && rememberLastPlaybackPosition_ &&
        std::isfinite(pos) && pos >= 0.0 && lastPlayedPath_.compare(currentPath_, Qt::CaseInsensitive) == 0) {
        if (resumeSeekGuardTarget_ >= 0.0 && pos < resumeSeekGuardTarget_ - 1.0) {
            lastPlaybackPosition_ = resumeSeekGuardTarget_;
        } else {
            resumeSeekGuardTarget_ = -1.0;
            lastPlaybackPosition_ = (duration > 0.0 && pos >= duration - 3.0) ? 0.0 : pos;
        }
    }
    if(!seeking_)seekSlider_->setValue(duration>0?qBound(0,int(pos/duration*10000.0),10000):0);
    timeLabel_->setText(formatTime(pos)+" / "+formatTime(duration));
    playButton_->setText(!loaded_ || mpv_.paused() ? QStringLiteral("▶") : QStringLiteral("II"));
    playButton_->setStyleSheet(!loaded_ || mpv_.paused()
        ? QStringLiteral("font-size:17px;font-weight:700;padding:1px 7px;")
        : QStringLiteral("font-size:17px;font-weight:900;padding:1px 7px;"));
    if(!currentPath_.isEmpty())titleLabel_->setText(QFileInfo(currentPath_).fileName());
    syncCursorIdleTracking();
    if(infoOverlay_&&infoOverlay_->isVisible()){
        infoOverlay_->setText(mpv_.playbackInfo(currentPath_));
        infoOverlay_->adjustSize();
        updateOsdGeometry();
    }
}
void PlayerWindow::seekReleased(){
    seekOsdAwaitingActual_ = false;
    if(mpv_.isReady()&&playbackDuration()>0){
        const bool wasDragged = seekSliderMoved_;
        const double positionBefore = mpv_.timePosition();
        const double target=playbackDuration()*seekSlider_->value()/10000.0;
        pendingResumePosition_ = -1.0;
        resumePositionReady_ = false;
        resumeSeekGuardTarget_ = -1.0;

        // Keep the proven precise absolute seek for mouse seeking.
        // The 0.2.87 keyframe-only route on this fragmented MP4 source emitted
        // a transient target position, then resumed playback near the file
        // start. Do not use absolute+keyframes for the seek bar.
        seekSyncDiagnosticTimer_.stop();
        seekSyncDiagnosticSampleIndex_ = 0;
        seekSyncDiagnosticSamplesRemaining_ = 40;
        seekSyncDiagnosticRestartElapsedMs_ = -1;
        seekSyncDiagnosticRestartSeen_ = false;
        seekSyncDiagnosticTarget_ = target;
        seekSyncDiagnosticTargetReached_ = false;
        seekSyncDiagnosticTargetReachedElapsedMs_ = -1;
        seekSyncDiagnosticPath_ = currentPath_;
        ++seekDiagnosticSequence_;
        seekCommitDiagnosticTarget_ = target;
        seekCommitDiagnosticPending_ = true;
        seekCommitDiagnosticClock_.restart();
        logPlaybackTimelineDiagnostic(QStringLiteral("seekbar_commit"), currentPath_, {
            {QStringLiteral("seek_type"), wasDragged ? QStringLiteral("drag") : QStringLiteral("click")},
            {QStringLiteral("seek_mode"), QStringLiteral("absolute+exact")},
            {QStringLiteral("target_sec"), target},
            {QStringLiteral("position_before_sec"), positionBefore},
            {QStringLiteral("audio_delay_sec"), mpv_.audioDelay()},
            {QStringLiteral("fragmented_mp4"), fragmentedMp4Current_},
            {QStringLiteral("preview_move_count"), seekPreviewMoveCount_},
            {QStringLiteral("seek_sequence"), static_cast<double>(seekDiagnosticSequence_)},
            {QStringLiteral("timestamp_context"), mpv_.syncDiagnosticSnapshot()}
        });
        // Start collecting before dispatching the seek so samples can capture the
        // pending-demux/decoder interval as well as the post-restart timeline.
        seekSyncDiagnosticTimer_.start();
        QElapsedTimer seekCommandClock;
        seekCommandClock.start();
        mpv_.seekAbsolute(target);
        logPlaybackTimelineDiagnostic(QStringLiteral("seekbar_command_return"), currentPath_, {
            {QStringLiteral("seek_sequence"), static_cast<double>(seekDiagnosticSequence_)},
            {QStringLiteral("command_call_ms"), seekCommandClock.elapsed()},
            {QStringLiteral("since_commit_ms"), seekCommitDiagnosticClock_.elapsed()}
        });
        showSeekOsd("이동",target);
    }
    seeking_=false;
    seekSliderMoved_=false;
}

void PlayerWindow::seekPreviewMoved(int value) {
    if (!seeking_ || !mpv_.isReady() || !loaded_) return;
    const double duration = playbackDuration();
    if (!std::isfinite(duration) || duration <= 0.0) return;

    seekSliderMoved_ = true;
    ++seekPreviewMoveCount_;
    pendingResumePosition_ = -1.0;
    resumePositionReady_ = false;
    resumeSeekGuardTarget_ = -1.0;
    seekOsdAwaitingActual_ = false;
    seekOsdDirection_ = QStringLiteral("미리보기");
    pendingSeekTarget_ = -1.0;
    seekCoalesceTimer_.stop();

    // Keep pointer dragging responsive without issuing repeated libmpv seeks.
    // The final position is committed once by seekReleased().
    const double previewTarget = qBound(0.0, duration * value / 10000.0, duration);
    const int percent = int(previewTarget / duration * 100.0);
    osd_->setText(QString("%1  %2 / %3 (%4%)")
        .arg(QStringLiteral("미리보기"), formatTime(previewTarget), formatTime(duration))
        .arg(percent));
    osd_->adjustSize();
    updateOsdGeometry();
    osd_->show();
    osd_->raise();
    osdTimer_.start(1300);
}
void PlayerWindow::setVolumeFromSlider(int value){
    if (volumeValueLabel_) volumeValueLabel_->setText(QStringLiteral("%1%").arg(value));
    if (mpv_.isReady()) mpv_.setVolume(value);
}
QString PlayerWindow::playbackPositionKey(const QString& path) const {
    if (path.trimmed().isEmpty()) return QString();
    const QString absolute = QDir::cleanPath(
        QDir::fromNativeSeparators(QFileInfo(path).absoluteFilePath()));
    return absolute.toCaseFolded();
}

void PlayerWindow::captureLastPlaybackPosition(){
    if (!rememberLastPlaybackPosition_ || !loaded_ || currentPath_.isEmpty() ||
        lastPlayedPath_.compare(currentPath_, Qt::CaseInsensitive) != 0 || !mpv_.isReady() ||
        !mpvFileReady_ || !playbackTimestampModeResolved_) return;
    const QString positionKey = playbackPositionKey(currentPath_);
    if (positionKey.isEmpty()) return;
    if (resumeSeekGuardTarget_ >= 0.0) {
        lastPlaybackPosition_ = resumeSeekGuardTarget_;
        playbackPositions_.insert(positionKey, lastPlaybackPosition_);
        return;
    }
    if (pendingResumePosition_ >= 0.0) {
        lastPlaybackPosition_ = pendingResumePosition_;
        playbackPositions_.insert(positionKey, lastPlaybackPosition_);
        return;
    }
    double pos = -1.0;
    if (!mpv_.tryTimePosition(&pos)) return;
    const double duration = playbackDuration();
    if (!std::isfinite(pos) || pos < 0.0) return;
    // A file that is essentially finished should restart from the beginning next time.
    lastPlaybackPosition_ = (duration > 0.0 && pos >= duration - 3.0) ? 0.0 : pos;
    playbackPositions_.insert(positionKey, lastPlaybackPosition_);
}
void PlayerWindow::applyPendingResumePosition(){
    if (pendingResumePosition_ < 0.0 || !resumePositionReady_ || !loaded_ || !mpv_.isReady()) return;
    if (!playbackTimestampModeResolved_) return;
    seekOsdAwaitingActual_ = false;
    const double duration = playbackDuration();
    if (!std::isfinite(duration) || duration <= 0.0) return;
    double target = qBound(0.0, pendingResumePosition_, duration);
    if (target >= duration - 3.0) target = 0.0;
    if (target > 0.5) {
        resumeSeekGuardTarget_ = target;
        mpv_.seekAbsolute(target);
        showSeekOsd("이어서 재생", target);
    } else {
        resumeSeekGuardTarget_ = -1.0;
    }
    lastPlaybackPosition_ = target;
    pendingResumePosition_ = -1.0;
    resumePositionReady_ = false;
    // The new position is already in the durable settings snapshot from loadPath().
    // Avoid sampling mpv's pre-seek time-pos immediately after issuing the seek.
}
void PlayerWindow::handlePlaybackEnded() {
    if (!loaded_ || playbackEndHandled_) return;
    playbackEndHandled_ = true;
    if (!pendingPlaybackPath_.isEmpty()) {
        qInfo() << "Playback ended while requested adjacent media is being prepared; keeping latest request:"
                << pendingPlaybackPath_;
        return;
    }
    const QString endedPath = currentPath_;
    lastNavigationWasNext_ = true;
    const QString nextPath = playlist_ ? playlist_->adjacentMediaPath(true, endedPath) : QString();
    if (!nextPath.isEmpty() && nextPath.compare(endedPath, Qt::CaseInsensitive) != 0) {
        loadPath(nextPath);
        return;
    }
    // No next item means the last or only playlist item has finished.
    closeCurrentMedia();
}

void PlayerWindow::playAdjacentFile(bool next) {
    if (!playlist_) return;
    const QString referencePath = pendingNavigationPath_.isEmpty()
        ? currentPath_ : pendingNavigationPath_;
    const QString path = playlist_->adjacentMediaPath(next, referencePath);
    if (path.isEmpty()) return;
    lastNavigationWasNext_ = next;
    requestPlaybackPath(path);
}

void PlayerWindow::closeCurrentMedia(){
    ++playbackRequestSerial_;
    pendingPlaybackSerial_ = 0;
    pendingPlaybackPath_.clear();
    pendingNavigationPath_.clear();
    playbackPreparationRequestClock_.invalidate();
    currentPlaybackEnginePath_.clear();
    firstPlaybackRestartLogged_ = false;
    releaseNativeSeekKeys();
    seekOsdAwaitingActual_ = false;
    captureLastPlaybackPosition();
    pendingResumePosition_ = -1.0;
    resumeSeekGuardTarget_ = -1.0;
    resumePositionReady_ = false;
    mpvFileReady_ = false;
    if (mpv_.isReady()) mpv_.stop();
    loaded_ = false;
    playbackEndHandled_ = false;
    if (playlist_) playlist_->setCurrentPlaybackPath(QString());
    if (playButton_) {
        playButton_->setText(QStringLiteral("▶"));
        playButton_->setStyleSheet(QStringLiteral("font-size:17px;font-weight:700;padding:1px 7px;"));
    }
    cursorIdleTimer_.stop();
    restoreApplicationCursor();
    if (!currentPath_.isEmpty()) lastClosedPlaybackPath_ = currentPath_;
    ++webmDurationProbeGeneration_;
    webmDurationProbePath_.clear();
    webmDurationProbeDuration_ = 0.0;
    currentPath_.clear();
    fragmentedMp4Current_ = false;
    fragmentedMp4OriginKnown_ = false;
    fragmentedMp4DurationSeconds_ = 0.0;
    playbackTimestampOffset_ = 0.0;
    playbackTimestampsRebased_ = true;
    playbackTimestampModeResolved_ = true;
    playbackTimelineProbeFirstRawPosition_ = -1.0;
    playbackTimelineProbeFirstElapsedMs_ = -1;
    playbackTimelineProbeLastRawPosition_ = -1.0;
    playbackTimelineProbeAdvancingSamples_ = 0;
    playbackTimelineProbeClock_.invalidate();
    mpv_.setTimelineTimestampOffset(0.0, true, true);
    updateTitle();
    updatePlaceholder();
    saveSettings();
}


QString PlayerWindow::formatTime(double s) const {if(!std::isfinite(s)||s<0)s=0;const int total=int(s);return QString("%1:%2:%3").arg(total/3600,2,10,QChar('0')).arg((total/60)%60,2,10,QChar('0')).arg(total%60,2,10,QChar('0'));}
void PlayerWindow::showSeekOsd(const QString& direction,double target){
    const double duration=playbackDuration();
    const double clamped=qBound(0.0,target,duration>0?duration:target);
    pendingSeekTarget_ = clamped;
    seekCoalesceTimer_.start(650);
    const int percent=duration>0?int(clamped/duration*100.0):0;
    osd_->setText(QString("%1  %2 / %3 (%4%)").arg(direction,formatTime(clamped),formatTime(duration)).arg(percent));
    osd_->adjustSize();updateOsdGeometry();osd_->show();osd_->raise();
    if (!leftSeekKeyName_.isEmpty() || !rightSeekKeyName_.isEmpty()) osdTimer_.stop();
    else osdTimer_.start(seekOsdAwaitingActual_ ? 5000 : 1300);
}
void PlayerWindow::updateSeekOsdActual(double seconds) {
    if (!osd_ || seekOsdDirection_.isEmpty() || !std::isfinite(seconds) || seconds < 0.0) return;
    const double duration = playbackDuration();
    const double actual = qBound(0.0, seconds, duration > 0.0 ? duration : seconds);
    const int percent = duration > 0.0 ? int(actual / duration * 100.0) : 0;
    // Do not update pendingSeekTarget_: it remains the logical base for rapid
    // consecutive key presses during the existing coalescing window.
    osd_->setText(QString("%1  %2 / %3 (%4%)")
        .arg(seekOsdDirection_, formatTime(actual), formatTime(duration)).arg(percent));
    osd_->adjustSize();
    updateOsdGeometry();
    osd_->show();
    osd_->raise();
    const bool nativeKeyHeld = !leftSeekKeyName_.isEmpty() || !rightSeekKeyName_.isEmpty();
    seekOsdAwaitingActual_ = nativeKeyHeld;
    if (nativeKeyHeld) osdTimer_.stop();
    else osdTimer_.start(1300);
}
void PlayerWindow::seekByOffset(double seconds) {
    if (!mpv_.isReady() || !loaded_) return;
    const double base = pendingSeekTarget_ >= 0.0 ? pendingSeekTarget_ : mpv_.timePosition();
    const double duration = playbackDuration();
    const double target = qBound(0.0, base + seconds, duration > 0.0 ? duration : qMax(0.0, base + seconds));
    pendingResumePosition_ = -1.0;
    resumePositionReady_ = false;
    resumeSeekGuardTarget_ = -1.0;
    seekOsdDirection_ = seconds < 0
        ? QStringLiteral("−%1초").arg(int(-seconds))
        : QStringLiteral("+%1초").arg(int(seconds));
    seekOsdAwaitingActual_ = true;
    mpv_.seekRelative(seconds);
    showSeekOsd(seekOsdDirection_, target);
}

bool PlayerWindow::applyCurrentFileAudioSync(QString* error) {
    if (!mpv_.isReady() || !loaded_ || !mpvFileReady_ || currentPath_.isEmpty()) {
        if (error) *error = QStringLiteral("현재 재생 파일이 준비되지 않았습니다.");
        return false;
    }
    const QString key = playbackPositionKey(currentPath_);
    if (key.isEmpty()) {
        if (error) *error = QStringLiteral("현재 파일 경로를 확인할 수 없습니다.");
        return false;
    }
    const double seconds = audioSyncOffsets_.value(key, 0.0);
    if (!mpv_.setFileAudioSync(seconds, error)) return false;
    qInfo() << "Applied file-local audio sync:" << currentPath_
            << "delay:" << seconds
            << "initial-audio-sync: yes"
            << "video-sync:" << (std::abs(seconds) >= 0.000001 ? "desync" : "audio");
    return true;
}

void PlayerWindow::adjustAudioSync(double deltaSeconds) {
    if (!mpv_.isReady() || !loaded_ || !mpvFileReady_ || !std::isfinite(deltaSeconds)) return;
    const QString key = playbackPositionKey(currentPath_);
    if (key.isEmpty()) return;
    // Keep the displayed value on exact 0.01-second steps so repeated 0.05-second
    // adjustments do not accumulate binary floating-point display drift.
    const double current = audioSyncOffsets_.value(key, 0.0);
    const double next = std::round((current + deltaSeconds) * 100.0) / 100.0;
    QString error;
    if (!mpv_.setFileAudioSync(next, &error)) {
        qWarning() << "Audio sync adjustment failed:" << error;
        return;
    }
    if (!mpv_.resyncAudioSyncAtCurrentPosition(&error)) {
        QString rollbackError;
        mpv_.setFileAudioSync(current, &rollbackError);
        qWarning() << "Audio sync immediate reapplication failed:" << error
                   << "rollback:" << rollbackError;
        return;
    }
    if (std::abs(next) < 0.000001) audioSyncOffsets_.remove(key);
    else audioSyncOffsets_.insert(key, next);
    const QString value = (next > 0.0 ? QStringLiteral("+") : QString())
                          + QString::number(next, 'f', 2);
    const QString direction = next > 0.0 ? QStringLiteral("음성 뒤로 밀기")
        : next < 0.0 ? QStringLiteral("음성 앞으로 당기기")
                     : QStringLiteral("원래 싱크");
    osd_->setText(QStringLiteral("음성 싱크: %1초 (%2)").arg(value, direction));
    osd_->adjustSize();
    updateOsdGeometry();
    osd_->show();
    osd_->raise();
    osdTimer_.start(1500);
}

void PlayerWindow::resetAudioSync() {
    if (!mpv_.isReady() || !loaded_ || !mpvFileReady_) return;
    const QString key = playbackPositionKey(currentPath_);
    const double previous = audioSyncOffsets_.value(key, 0.0);
    QString error;
    if (!mpv_.setFileAudioSync(0.0, &error)) {
        qWarning() << "Audio sync reset failed:" << error;
        return;
    }
    if (!mpv_.resyncAudioSyncAtCurrentPosition(&error)) {
        QString rollbackError;
        mpv_.setFileAudioSync(previous, &rollbackError);
        qWarning() << "Audio sync reset reapplication failed:" << error
                   << "rollback:" << rollbackError;
        return;
    }
    if (!key.isEmpty()) audioSyncOffsets_.remove(key);
    osd_->setText(QStringLiteral("음성 싱크: 0.00초 (초기화)"));
    osd_->adjustSize();
    updateOsdGeometry();
    osd_->show();
    osd_->raise();
    osdTimer_.start(1500);
}

void PlayerWindow::updateTitle(){setWindowTitle(currentPath_.isEmpty()?"SYplayer":QString("%1 - SYplayer").arg(QFileInfo(currentPath_).fileName()));}
void PlayerWindow::updatePlaceholder(){
    if(!placeholder_||!videoHost_||!rootWidget_)return;
    const QPoint videoOrigin=videoHost_->mapTo(rootWidget_,QPoint(0,0));
    placeholder_->setGeometry(QRect(videoOrigin,videoHost_->size()));
    placeholder_->setVisible(!loaded_);
    if(!loaded_)placeholder_->raise();
    if(osd_&&osd_->isVisible())osd_->raise();
    if(infoOverlay_&&infoOverlay_->isVisible())infoOverlay_->raise();
    if(fullscreen_&&controlsWidget_&&controlsWidget_->isVisible())controlsWidget_->raise();
}

bool PlayerWindow::isActuallyMaximized() const {
#ifdef Q_OS_WIN
    // This query is also reached from nativeEvent()/WM_NCHITTEST and from
    // minimize notifications. Use the existing handle only: winId() can
    // create/re-enter a native window while Windows is already dispatching.
    const HWND hwnd = reinterpret_cast<HWND>(internalWinId());
    if (hwnd) {
        if (IsIconic(hwnd)) {
            return wasMinimized_ ? wasMaximizedBeforeMinimize_ : lastNormalWasMaximized_;
        }
        if (IsZoomed(hwnd)) return true;
        WINDOWPLACEMENT placement{};
        placement.length = sizeof(placement);
        if (GetWindowPlacement(hwnd, &placement) && placement.showCmd == SW_SHOWMAXIMIZED)
            return true;
        // Qt's state can lead the native placement during show/restore transitions.
        // Do not return false just because Win32 has not caught up yet.
        return isMaximized() || (windowState() & Qt::WindowMaximized);
    }
#endif
    return isMaximized() || (windowState() & Qt::WindowMaximized);
}

void PlayerWindow::toggleWindowMaximize(){
    if (fullscreen_ || isMinimized()) return;

    const bool maximized = isActuallyMaximized();

    if (!maximized) {
        // Capture the visible, user-sized rectangle before Windows changes it.
        const QRect current = geometry();
        if (current.isValid() && current.width() >= minimumWidth() &&
            current.height() >= minimumHeight()) {
            customWindowGeometry_ = current;
            lastNormalGeometry_ = current;
        }

        changingWindowMode_ = true;
        lastNormalWasMaximized_ = true;
        showMaximized();
        QTimer::singleShot(0, this, [this] {
            applyTaskbarStyle();
            if (isMinimized() || fullscreen_) {
                changingWindowMode_ = false;
                return;
            }
            lastNormalWasMaximized_ = isActuallyMaximized();
            changingWindowMode_ = false;
            saveSettings();
            enforcePlaylistBehindPlayer();
        });
        return;
    }

    // Use the separately saved normal rectangle, never the maximized frame.
    QRect restore=customWindowGeometry_;
    if (!restore.isValid()) restore = lastNormalGeometry_;
    if (!restore.isValid()) restore = restoreGeometry_;
    if (!restore.isValid()) {
        QScreen* target = QGuiApplication::screenAt(frameGeometry().center());
        if (!target) target = QGuiApplication::primaryScreen();
        const QRect area = target ? target->availableGeometry() : QRect(0, 0, 1280, 800);
        const QSize size(qMin(1280, qMax(minimumWidth(), area.width() * 3 / 4)),
                         qMin(820, qMax(minimumHeight(), area.height() * 3 / 4)));
        restore = QRect(area.center().x() - size.width() / 2,
                        area.center().y() - size.height() / 2,
                        size.width(), size.height());
    }

    changingWindowMode_ = true;
    lastNormalWasMaximized_ = false;
    showNormal();
    if (restore.isValid()) setGeometry(restore);
    customWindowGeometry_ = restore;
    lastNormalGeometry_ = restore;

    // Keep event-based geometry tracking paused until Windows and Qt have
    // finished the restore. Only the saved normal rectangle is re-applied.
    QTimer::singleShot(0, this, [this, restore] {
        applyTaskbarStyle();
        if (fullscreen_ || isMinimized() || !restore.isValid()) {
            changingWindowMode_ = false;
            return;
        }
        if (!isActuallyMaximized()) setGeometry(restore);
        customWindowGeometry_ = restore;
        lastNormalGeometry_ = restore;
        lastNormalWasMaximized_ = isActuallyMaximized();
        changingWindowMode_ = false;
        saveSettings();
        enforcePlaylistBehindPlayer();
    });
}

void PlayerWindow::toggleFullscreen(){
    if(!fullscreen_){
        const bool currentlyMaximized=isActuallyMaximized();
        fullscreenReturnGeometry_=customWindowGeometry_;
        if(!fullscreenReturnGeometry_.isValid())fullscreenReturnGeometry_=lastNormalGeometry_;
        if(!fullscreenReturnGeometry_.isValid())fullscreenReturnGeometry_=currentlyMaximized?normalGeometry():geometry();
        if(!fullscreenReturnGeometry_.isValid())fullscreenReturnGeometry_=restoreGeometry_;
        restoreGeometry_=fullscreenReturnGeometry_;
        playlistWasVisible_=playlist_&&playlist_->isVisible();
#ifdef Q_OS_WIN
        suppressDwmAccentBorder(reinterpret_cast<HWND>(internalWinId()));
#endif
        fullscreen_=true;
        suppressPlaylistVisibilityPersistence_=true;
        if(playlist_)playlist_->hide();
        suppressPlaylistVisibilityPersistence_=false;
        controlsHidden_=true;
        setFullscreenControlOverlay(true);
        showFullScreen();
        controlsTimer_.start();
        QTimer::singleShot(0,this,[this]{updatePlaceholder();updateOsdGeometry();updateFullscreenControlsForCursor();});
    }else{
#ifdef Q_OS_WIN
        // Keep the border disabled while Qt restores the user's window rectangle.
        suppressDwmAccentBorder(reinterpret_cast<HWND>(internalWinId()));
#endif
        fullscreen_=false;
        controlsTimer_.stop();
        controlsHidden_=false;
        setFullscreenControlOverlay(false);
        const QRect returnGeometry=fullscreenReturnGeometry_;
        // Leaving fullscreen restores the saved user-sized rectangle;
        // maximize/restore remains a separate title-bar operation.
        showNormal();
        setWindowState(Qt::WindowNoState);
        if(returnGeometry.isValid())setGeometry(returnGeometry);
        show();
        lastNormalGeometry_=returnGeometry;
        customWindowGeometry_=returnGeometry;
        lastNormalWasMaximized_=false;
        QTimer::singleShot(0,this,[this,returnGeometry]{
            if(fullscreen_||isMinimized()||!returnGeometry.isValid())return;
            changingWindowMode_=true;
            if(!isActuallyMaximized())setGeometry(returnGeometry);
            lastNormalGeometry_=returnGeometry;
            customWindowGeometry_=returnGeometry;
            lastNormalWasMaximized_=false;
            changingWindowMode_=false;
            saveSettings();
        });
        if(playlistWasVisible_){
            suppressPlaylistVisibilityPersistence_=true;
            playlist_->show();
            suppressPlaylistVisibilityPersistence_=false;
        }
        QTimer::singleShot(0, this, [this] { if (!fullscreen_) applyTaskbarStyle(); });
        snapToScreenEdges();
        bringPlayerAbovePlaylist(true);
        QTimer::singleShot(0, this, [this] { bringPlayerAbovePlaylist(false); });
        saveSettings();
    }
}

void PlayerWindow::setFullscreenControlOverlay(bool enabled){
    if(!titleBar_||!controlsWidget_||!videoHost_||!rootWidget_||!outerLayout_)return;
    if(enabled){
        // Fullscreen intentionally has no title bar. Remove its layout space
        // and hide the complete bar instead of keeping a native overlay above video.
        outerLayout_->removeWidget(titleBar_);
        titleBar_->hide();

        // Keep only the bottom playback controls as a native sibling above MPV.
        outerLayout_->removeWidget(controlsWidget_);
        if(controlsWidget_->parentWidget()!=rootWidget_)controlsWidget_->setParent(rootWidget_);
        controlsWidget_->setAttribute(Qt::WA_NativeWindow,true);
        controlsWidget_->winId();
        controlsWidget_->setMouseTracking(true);
        controlsWidget_->hide();
        controlsHidden_=true;
    }else{
        controlsWidget_->hide();
        if(controlsWidget_->parentWidget()!=rootWidget_)controlsWidget_->setParent(rootWidget_);
        controlsWidget_->setAttribute(Qt::WA_NativeWindow,false);
        if(outerLayout_->indexOf(controlsWidget_)<0)outerLayout_->addWidget(controlsWidget_);
        controlsWidget_->show();

        titleBar_->setAttribute(Qt::WA_NativeWindow,false);
        if(outerLayout_->indexOf(titleBar_)<0)outerLayout_->insertWidget(0,titleBar_);
        titleBar_->show();
    }
}

void PlayerWindow::moveEvent(QMoveEvent* e){
    QMainWindow::moveEvent(e);
    if (!fullscreen_ && !isMinimized() && !changingWindowMode_) {
        const bool maximized = isActuallyMaximized();
        if (maximized) {
            lastNormalWasMaximized_ = true;
        } else {
            lastNormalWasMaximized_ = false;
            lastNormalGeometry_ = geometry();
            customWindowGeometry_ = geometry();
        }
    }
    if(!fullscreen_&&!snapping_)snapToScreenEdges();
    updateOsdGeometry();updatePlaceholder();enforcePlaylistBehindPlayer();
}
void PlayerWindow::resizeEvent(QResizeEvent* e){
    QMainWindow::resizeEvent(e);
    if (!fullscreen_ && !isMinimized() && !changingWindowMode_) {
        const bool maximized = isActuallyMaximized();
        if (maximized) {
            lastNormalWasMaximized_ = true;
        } else {
            lastNormalWasMaximized_ = false;
            lastNormalGeometry_ = geometry();
            customWindowGeometry_ = geometry();
        }
    }
    updatePlaceholder();updateOsdGeometry();
    if(fullscreen_) updateFullscreenControlsForCursor();
    enforcePlaylistBehindPlayer();
    if (!fullscreen_ && !isMinimized() && !isActuallyMaximized() && !snapping_) {
        QTimer::singleShot(0, this, [this] { if (!fullscreen_ && !isMinimized()) snapToScreenEdges(); });
    }
}
void PlayerWindow::showEvent(QShowEvent* e){
    QMainWindow::showEvent(e);
    if (!fullscreen_) applyTaskbarStyle();
    if (!startupPlaylistRestored_) {
        startupPlaylistRestored_ = true;
        QTimer::singleShot(0, this, [this] {
            if (!playlist_) return;
            suppressPlaylistVisibilityPersistence_ = true;
            if (playlistVisibleOnStartup_) playlist_->show(); else playlist_->hide();
            suppressPlaylistVisibilityPersistence_ = false;
            enforcePlaylistBehindPlayer();
        });
    }
    QTimer::singleShot(0, this, [this] { if (!fullscreen_ && !isMinimized()) snapToScreenEdges(); });
    enforcePlaylistBehindPlayer();
    if (fullscreen_) {
        controlsTimer_.start();
        QTimer::singleShot(0, this, &PlayerWindow::updateFullscreenControlsForCursor);
    }
}
void PlayerWindow::applyTaskbarStyle(){
#ifdef Q_OS_WIN
    const HWND hwnd=reinterpret_cast<HWND>(winId());
    if(!hwnd)return;

    // Suppress DWM's accent outline before touching frame styles. The previous
    // implementation unconditionally sent SWP_FRAMECHANGED on every showEvent;
    // Windows briefly repainted its default bright border during restore/fullscreen.
    suppressDwmAccentBorder(hwnd);

    // FramelessWindowHint removes the standard non-client frame. Restore only
    // the native sizing/minimize/maximize capabilities while keeping the custom
    // Qt title bar (do not add WS_CAPTION).
    const LONG_PTR oldStyle=GetWindowLongPtrW(hwnd,GWL_STYLE);
    LONG_PTR style=oldStyle;
    style |= WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU;
    style &= ~static_cast<LONG_PTR>(WS_CAPTION);

    const LONG_PTR oldExStyle=GetWindowLongPtrW(hwnd,GWL_EXSTYLE);
    LONG_PTR exStyle=(oldExStyle|WS_EX_APPWINDOW)&~static_cast<LONG_PTR>(WS_EX_TOOLWINDOW);

    const bool frameStyleChanged = style != oldStyle || exStyle != oldExStyle;
    if (style != oldStyle) SetWindowLongPtrW(hwnd,GWL_STYLE,style);
    if (exStyle != oldExStyle) SetWindowLongPtrW(hwnd,GWL_EXSTYLE,exStyle);

    if (frameStyleChanged) {
        // The no-border attribute is already active before Windows recalculates
        // the native frame. Reassert it immediately after the style transaction.
        suppressDwmAccentBorder(hwnd);
        SetWindowPos(hwnd,nullptr,0,0,0,0,
            SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
    }
    suppressDwmAccentBorder(hwnd);
#endif
}
void PlayerWindow::scheduleMinimizeStateSync(){
    const quint64 serial = ++minimizeTransitionSerial_;
    QTimer::singleShot(35, this, [this, serial] {
        if (serial != minimizeTransitionSerial_) return;
#ifdef Q_OS_WIN
        const HWND hwnd = reinterpret_cast<HWND>(internalWinId());
        const bool nativeMinimized = hwnd && IsIconic(hwnd);
#else
        const bool nativeMinimized = isMinimized();
#endif
        if (nativeMinimized) {
            rememberMinimizeState();
        } else if (wasMinimized_) {
            restoreAfterMinimize();
        }
    });
}

void PlayerWindow::rememberMinimizeState(){
    if (wasMinimized_) return;

    // Snapshot only the companion-window state. Windows already retains the
    // main window's normal/maximized/fullscreen placement for taskbar restore.
    wasMaximizedBeforeMinimize_ = isActuallyMaximized();
    wasFullscreenBeforeMinimize_ = fullscreen_;
    minimizeRestoreGeometry_ = fullscreen_ ? fullscreenReturnGeometry_
        : (customWindowGeometry_.isValid() ? customWindowGeometry_
            : (lastNormalGeometry_.isValid() ? lastNormalGeometry_ : geometry()));
    playlistVisibleBeforeMinimize_ = fullscreen_ ? playlistWasVisible_ : (playlist_ && playlist_->isVisible());
    wasMinimized_ = true;

    suppressPlaylistVisibilityPersistence_ = true;
    if (playlist_) playlist_->hide();
    suppressPlaylistVisibilityPersistence_ = false;
}

void PlayerWindow::restoreAfterMinimize(){
    if (!wasMinimized_) return;
#ifdef Q_OS_WIN
    const HWND hwnd = reinterpret_cast<HWND>(internalWinId());
    if (hwnd && IsIconic(hwnd)) return;
#else
    if (isMinimized()) return;
#endif

    const bool restoreFullscreen = wasFullscreenBeforeMinimize_;
    const bool restorePlaylist = playlistVisibleBeforeMinimize_;

    // Do not call showNormal/showMaximized/showFullScreen here. The taskbar's
    // shell command has already restored the main HWND to its previous mode.
    wasMinimized_ = false;
    wasMaximizedBeforeMinimize_ = false;
    wasFullscreenBeforeMinimize_ = false;

    if (restoreFullscreen) {
        setFullscreenControlOverlay(true);
        controlsHidden_ = false;
        controlsTimer_.start();
        QTimer::singleShot(0, this, &PlayerWindow::updateFullscreenControlsForCursor);
    } else {
        setFullscreenControlOverlay(false);
        controlsTimer_.stop();
        controlsHidden_ = false;
        if (restorePlaylist && playlist_) {
            suppressPlaylistVisibilityPersistence_ = true;
            playlist_->show();
            suppressPlaylistVisibilityPersistence_ = false;
        }
    }

    QTimer::singleShot(0, this, [this] {
#ifdef Q_OS_WIN
        const HWND restored = reinterpret_cast<HWND>(internalWinId());
        if (restored && IsIconic(restored)) return;
#endif
        enforcePlaylistBehindPlayer();
        saveSettings();
    });
}

void PlayerWindow::changeEvent(QEvent* event){
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::ActivationChange && !isMinimized() &&
        QApplication::activeWindow() == this)
        enforcePlaylistBehindPlayer();

    if (event->type() == QEvent::WindowStateChange) {
        if (isMinimized()) {
            rememberMinimizeState();
            scheduleMinimizeStateSync();
        } else if (wasMinimized_) {
            scheduleMinimizeStateSync();
        } else if (!fullscreen_ && !changingWindowMode_) {
            const bool maximized = isActuallyMaximized();
            lastNormalWasMaximized_ = maximized;
            if (!maximized) {
                lastNormalGeometry_ = geometry();
                customWindowGeometry_ = geometry();
            }
        }
        if (!isMinimized()) enforcePlaylistBehindPlayer();
    }
}

void PlayerWindow::updateOsdGeometry(){
    if(!videoHost_||!rootWidget_)return;
    const QPoint videoGlobalOrigin=videoHost_->mapToGlobal(QPoint(0,0));
    if(osd_){
        osd_->adjustSize();
        osd_->move(videoGlobalOrigin+QPoint(18,10));
        if(osd_->isVisible())osd_->raise();
    }
    const QPoint origin=videoHost_->mapTo(rootWidget_,QPoint(0,0));
    if(infoOverlay_&&infoOverlay_->isVisible()){
        infoOverlay_->setMaximumWidth(qMax(220,qMin(560,videoHost_->width()-28)));
        infoOverlay_->adjustSize();
        infoOverlay_->move(origin+QPoint(qMax(14,videoHost_->width()-infoOverlay_->width()-14),14));
        infoOverlay_->raise();
    }
    if(fullscreen_&&controlsWidget_&&controlsWidget_->isVisible())controlsWidget_->raise();
}

void PlayerWindow::updateFullscreenControlsForCursor(){
    if(!fullscreen_||!controlsWidget_||!videoHost_||!rootWidget_||!isVisible())return;
    const int barHeight=qBound(68,controlsWidget_->sizeHint().height(),110);
    const QRect videoRect=videoHost_->rect();
    const QPoint origin=videoHost_->mapTo(rootWidget_,QPoint(0,0));
    const int barTop=qMax(0,videoRect.height()-barHeight);
    controlsWidget_->setGeometry(QRect(origin+QPoint(0,barTop),QSize(videoRect.width(),barHeight)));
    const QPoint globalCursor=QCursor::pos();
    const QPoint cursor=videoHost_->mapFromGlobal(globalCursor);
    const int revealTop=qMax(0,barTop-8);
    const QRect hoverArea(0,revealTop,videoRect.width(),videoRect.height()-revealTop);
    bool pointerOverControls=hoverArea.contains(cursor);
    // At the very bottom screen row Windows can report the cursor just outside
    // the Qt client rectangle (frameless/DWM border rounding). Treat that edge
    // as part of the playback-bar hover zone so moving to the screen's bottom
    // never hides the controls before the user can reach them.
    const QPoint globalVideoOrigin=videoHost_->mapToGlobal(QPoint(0,0));
    QRect globalBottomArea(globalVideoOrigin.x()-6,
                           globalVideoOrigin.y()+barTop-18,
                           videoRect.width()+12,barHeight+48);
    if (QScreen* cursorScreen=QGuiApplication::screenAt(globalCursor)) {
        const QRect screenGeometry=cursorScreen->geometry();
        globalBottomArea.setBottom(qMin(globalBottomArea.bottom(),screenGeometry.bottom()));
    }
    pointerOverControls = pointerOverControls || globalBottomArea.contains(globalCursor);
    if(pointerOverControls){
        if(controlsHidden_||!controlsWidget_->isVisible())controlsWidget_->show();
        controlsWidget_->raise();
        controlsHidden_=false;
#ifdef Q_OS_WIN
        const HWND overlay=reinterpret_cast<HWND>(controlsWidget_->winId());
        if(overlay)SetWindowPos(overlay,HWND_TOP,controlsWidget_->x(),controlsWidget_->y(),
            controlsWidget_->width(),controlsWidget_->height(),SWP_NOACTIVATE|SWP_SHOWWINDOW|SWP_NOSENDCHANGING);
#endif
    }else if(!controlsHidden_||controlsWidget_->isVisible()){
        controlsWidget_->hide();
        controlsHidden_=true;
    }
}


void PlayerWindow::restoreApplicationCursor(){
    // The blank override is process-wide. Remove it even if a menu/activation
    // transition caused cursorHidden_ to drift from the actual Qt override stack.
    while (QApplication::overrideCursor() &&
           QApplication::overrideCursor()->shape() == Qt::BlankCursor) {
        QApplication::restoreOverrideCursor();
    }
    cursorHidden_ = false;
}

void PlayerWindow::syncCursorIdleTracking(){
    const bool activelyPlaying = loaded_ && mpv_.isReady() && !mpv_.paused() &&
                                 isVisible() && !isMinimized() && !closing_;
    if (!activelyPlaying || visibleMenuCount_ > 0) {
        cursorIdleTimer_.stop();
        restoreApplicationCursor();
        return;
    }
    if (!cursorHidden_ && !cursorIdleTimer_.isActive())
        cursorIdleTimer_.start(2000);
}

void PlayerWindow::handlePlayerPointerActivity(){
    restoreApplicationCursor();
    if (visibleMenuCount_ > 0) {
        cursorIdleTimer_.stop();
        return;
    }
    if (loaded_ && mpv_.isReady() && !mpv_.paused() && isVisible() && !isMinimized())
        cursorIdleTimer_.start(2000);
    else
        cursorIdleTimer_.stop();
    if (fullscreen_) updateFullscreenControlsForCursor();
}

void PlayerWindow::watchMenuCursor(QMenu* menu){
    if (!menu) return;
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        if (!menu->property("syplayerCursorMenuTracked").toBool()) {
            menu->setProperty("syplayerCursorMenuTracked", true);
            ++visibleMenuCount_;
        }
        cursorIdleTimer_.stop();
        restoreApplicationCursor();
    });
    connect(menu, &QMenu::aboutToHide, this, [this, menu] {
        if (menu->property("syplayerCursorMenuTracked").toBool()) {
            menu->setProperty("syplayerCursorMenuTracked", false);
            visibleMenuCount_ = qMax(0, visibleMenuCount_ - 1);
        }
        QTimer::singleShot(0, this, [this] {
            if (visibleMenuCount_ == 0) handlePlayerPointerActivity();
            else {
                cursorIdleTimer_.stop();
                restoreApplicationCursor();
            }
        });
    });
}

void PlayerWindow::hideCursorWhenIdle(){
    if (visibleMenuCount_ > 0 || !loaded_ || !mpv_.isReady() || mpv_.paused() || !isVisible() || isMinimized() ||
        closing_ || QApplication::activeWindow() != this ||
        !frameGeometry().contains(QCursor::pos())) return;
    if (!cursorHidden_) {
        QApplication::setOverrideCursor(QCursor(Qt::BlankCursor));
        cursorHidden_ = true;
    }
}

void PlayerWindow::bringPlayerAbovePlaylist(bool activatePlayer){
    if (!isVisible() || isMinimized() || fullscreen_) return;
    if (activatePlayer) {
        raise();
        activateWindow();
    }
#ifdef Q_OS_WIN
    const HWND player = reinterpret_cast<HWND>(internalWinId());
    const HWND list = playlist_ ? reinterpret_cast<HWND>(playlist_->internalWinId()) : nullptr;
    if (!player) return;
    SetWindowPos(player, HWND_TOP, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING);
    if (list && playlist_->isVisible()) {
        // Keep the playlist immediately below the player and above older apps.
        SetWindowPos(list, player, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING);
    }
#else
    if (playlist_ && playlist_->isVisible()) playlist_->lower();
#endif
}

void PlayerWindow::snapToScreenEdges(){
    if (snapping_ || fullscreen_ || isActuallyMaximized()) return;
#ifdef Q_OS_WIN
    // GetWindowRect includes invisible resize borders on Windows. Use DWM's
    // visible frame bounds and the monitor's physical work area so the painted
    // bottom edge lands exactly on the taskbar edge (no 1-3px phantom gap).
    const HWND hwnd = reinterpret_cast<HWND>(internalWinId());
    RECT visibleBounds{};
    RECT windowBounds{};
    if (hwnd && SUCCEEDED(DwmGetWindowAttribute(
                    hwnd, DWMWA_EXTENDED_FRAME_BOUNDS,
                    &visibleBounds, sizeof(visibleBounds))) &&
        GetWindowRect(hwnd, &windowBounds)) {
        const HMONITOR monitor = MonitorFromRect(&visibleBounds, MONITOR_DEFAULTTONEAREST);
        MONITORINFO monitorInfo{};
        monitorInfo.cbSize = sizeof(monitorInfo);
        if (monitor && GetMonitorInfoW(monitor, &monitorInfo)) {
            const RECT work = monitorInfo.rcWork;
            UINT dpi = 96;
            using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
            if (const HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
                if (const auto getDpi = reinterpret_cast<GetDpiForWindowFn>(
                        GetProcAddress(user32, "GetDpiForWindow"))) {
                    const UINT measured = getDpi(hwnd);
                    if (measured) dpi = measured;
                }
            }
            const int threshold = qMax(8, qRound(16.0 * static_cast<double>(dpi) / 96.0));
            const int visibleWidth = visibleBounds.right - visibleBounds.left;
            const int visibleHeight = visibleBounds.bottom - visibleBounds.top;
            int targetVisibleLeft = visibleBounds.left;
            int targetVisibleTop = visibleBounds.top;
            if (qAbs(visibleBounds.left - work.left) <= threshold)
                targetVisibleLeft = work.left;
            if (qAbs(visibleBounds.right - work.right) <= threshold)
                targetVisibleLeft = work.right - visibleWidth;
            if (qAbs(visibleBounds.top - work.top) <= threshold)
                targetVisibleTop = work.top;
            if (qAbs(visibleBounds.bottom - work.bottom) <= threshold)
                targetVisibleTop = work.bottom - visibleHeight;

            const int dx = targetVisibleLeft - visibleBounds.left;
            const int dy = targetVisibleTop - visibleBounds.top;
            if (dx || dy) {
                snapping_ = true;
                SetWindowPos(hwnd, nullptr, windowBounds.left + dx, windowBounds.top + dy,
                             0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                                     SWP_NOSENDCHANGING);
                snapping_ = false;
                return;
            }
            return;
        }
    }
#endif
    // Non-Windows fallback and recovery path if DWM cannot report bounds.
    QScreen* screen = QGuiApplication::screenAt(frameGeometry().center());
    if (!screen) screen = QApplication::primaryScreen();
    if (!screen) return;
    const QRect area = screen->availableGeometry();
    const QRect frame = frameGeometry();
    constexpr int threshold = 16;
    int targetLeft = frame.left();
    int targetTop = frame.top();
    if (qAbs(frame.left() - area.left()) <= threshold) targetLeft = area.left();
    if (qAbs(frame.right() - area.right()) <= threshold) targetLeft = area.right() - frame.width() + 1;
    if (qAbs(frame.top() - area.top()) <= threshold) targetTop = area.top();
    if (qAbs(frame.bottom() - area.bottom()) <= threshold) targetTop = area.bottom() - frame.height() + 1;
    const int dx = targetLeft - frame.left();
    const int dy = targetTop - frame.top();
    if (dx || dy) {
        snapping_ = true;
        move(x() + dx, y() + dy);
        snapping_ = false;
    }
}

bool PlayerWindow::eventFilter(QObject* watched,QEvent* event){
    auto* widget=qobject_cast<QWidget*>(watched);

    // PageUp/PageDown always navigate relative to the active playback file,
    // even when the playlist selection points at another item.
    if (playlist_ && QApplication::activeWindow() == playlist_ &&
        (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)) {
        QWidget* focus = QApplication::focusWidget();
        bool playlistOwnsFocus = false;
        for (QWidget* current = focus ? focus : widget; current; current = current->parentWidget()) {
            if (current == playlist_) { playlistOwnsFocus = true; break; }
        }
        if (!playlistOwnsFocus && widget && widget->window() == playlist_) playlistOwnsFocus = true;
        if (playlistOwnsFocus) {
            auto* keyEvent = static_cast<QKeyEvent*>(event);
            if (keyEvent->key() == Qt::Key_PageUp || keyEvent->key() == Qt::Key_PageDown) {
                if (event->type() == QEvent::KeyPress && keyEvent->isAutoRepeat()) {
                    keyEvent->accept();
                    return true;
                }
                if (event->type() == QEvent::ShortcutOverride) {
                    keyEvent->accept();
                    return false;
                }
                playAdjacentFile(keyEvent->key() == Qt::Key_PageDown);
                keyEvent->accept();
                return true;
            }
        }
    }

    // QWindow::startSystemResize is preferred, but some frameless/native-host
    // combinations reject it. Keep a Qt mouse-grab fallback so all four edges
    // and corners remain draggable instead of silently doing nothing.
    if (customResizeActive_ && widget && widget->window() == this) {
        if (event->type() == QEvent::MouseMove) {
            const QPoint delta = static_cast<QMouseEvent*>(event)->globalPosition().toPoint() - customResizeStartGlobal_;
            const int minWidth = minimumWidth();
            const int minHeight = minimumHeight();
            int x = customResizeStartGeometry_.x();
            int y = customResizeStartGeometry_.y();
            int width = customResizeStartGeometry_.width();
            int height = customResizeStartGeometry_.height();
            if (customResizeEdges_.testFlag(Qt::LeftEdge)) { x += delta.x(); width -= delta.x(); }
            if (customResizeEdges_.testFlag(Qt::RightEdge)) width += delta.x();
            if (customResizeEdges_.testFlag(Qt::TopEdge)) { y += delta.y(); height -= delta.y(); }
            if (customResizeEdges_.testFlag(Qt::BottomEdge)) height += delta.y();
            if (width < minWidth) {
                if (customResizeEdges_.testFlag(Qt::LeftEdge)) x -= (minWidth - width);
                width = minWidth;
            }
            if (height < minHeight) {
                if (customResizeEdges_.testFlag(Qt::TopEdge)) y -= (minHeight - height);
                height = minHeight;
            }
            setGeometry(x, y, width, height);
            event->accept();
            return true;
        }
        if (event->type() == QEvent::MouseButtonRelease &&
            static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton) {
            customResizeActive_ = false;
            customResizeEdges_ = Qt::Edges{};
            if (QWidget::mouseGrabber() == widget) widget->releaseMouse();
            event->accept();
            return true;
        }
    }

    if (widget && widget->window() == this && !fullscreen_ && !isMinimized() &&
        !isActuallyMaximized() && event->type() == QEvent::MouseButtonPress) {
        auto* mouse = static_cast<QMouseEvent*>(event);
        const QPoint global = mouse->globalPosition().toPoint();
        const QRect frame = frameGeometry();
        const int margin = 12;
        const bool left = global.x() < frame.left() + margin;
        const bool right = global.x() >= frame.right() - margin + 1;
        const bool top = global.y() < frame.top() + margin;
        const bool bottom = global.y() >= frame.bottom() - margin + 1;
        Qt::Edges edges;
        if (top && left) edges = Qt::TopEdge | Qt::LeftEdge;
        else if (top && right) edges = Qt::TopEdge | Qt::RightEdge;
        else if (bottom && left) edges = Qt::BottomEdge | Qt::LeftEdge;
        else if (bottom && right) edges = Qt::BottomEdge | Qt::RightEdge;
        else if (left) edges = Qt::LeftEdge;
        else if (right) edges = Qt::RightEdge;
        else if (top) edges = Qt::TopEdge;
        else if (bottom) edges = Qt::BottomEdge;
        if (mouse->button() == Qt::LeftButton && edges != Qt::Edges{} && windowHandle()) {
            if (windowHandle()->startSystemResize(edges)) {
                mouse->accept();
                return true;
            }
            customResizeActive_ = true;
            customResizeEdges_ = edges;
            customResizeStartGlobal_ = global;
            customResizeStartGeometry_ = geometry();
            widget->grabMouse();
            mouse->accept();
            return true;
        }
    }
    if (event->type() == QEvent::ApplicationDeactivate || event->type() == QEvent::WindowDeactivate) {
        releaseNativeSeekKeys();
        cursorIdleTimer_.stop();
        restoreApplicationCursor();
    }
    if (event->type() == QEvent::MouseMove && widget) {
        if (widget->window() == this) {
            const QPoint pointer = static_cast<QMouseEvent*>(event)->globalPosition().toPoint();
            if (!hasLastPlayerPointerGlobal_ || pointer != lastPlayerPointerGlobal_) {
                lastPlayerPointerGlobal_ = pointer;
                hasLastPlayerPointerGlobal_ = true;
                handlePlayerPointerActivity();
            }
        } else if (widget->window() == playlist_) {
            cursorIdleTimer_.stop();
            restoreApplicationCursor();
        }
    }
    if (event->type() == QEvent::Leave && widget && widget->window() == this) {
        QTimer::singleShot(0, this, [this] {
            if (!frameGeometry().contains(QCursor::pos())) {
                hasLastPlayerPointerGlobal_ = false;
                cursorIdleTimer_.stop();
                restoreApplicationCursor();
            }
        });
    }
    if (event->type() == QEvent::KeyPress && widget &&
        (widget->window() == this || widget->window() == playlist_)) {
        auto* keyEvent = static_cast<QKeyEvent*>(event);
        const auto modifiers = keyEvent->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
        const QKeySequence pressed(keyEvent->key() | int(modifiers));
        if (!(keyEvent->key() == Qt::Key_Tab && keyEvent->isAutoRepeat()) && playbackShortcutAllowed()) {
            for (auto it = shortcutActions_.cbegin(); it != shortcutActions_.cend(); ++it) {
                if (it.value() && it.value()->isEnabled() && it.value()->shortcut() == pressed) {
                    it.value()->trigger();
                    keyEvent->accept();
                    return true;
                }
            }
        }
    }
    if(watched==videoHost_&&(event->type()==QEvent::Resize||event->type()==QEvent::Move)){
        updatePlaceholder();
        updateOsdGeometry();
        if(fullscreen_)updateFullscreenControlsForCursor();
    }
    if (watched == videoHost_ && event->type() == QEvent::MouseButtonDblClick) {
        auto* mouse = static_cast<QMouseEvent*>(event);
        if (mouse->button() == Qt::LeftButton) {
            togglePlayPause();
            mouse->accept();
            return true;
        }
    }
    if(widget&&widget->window()==this){
        if(event->type()==QEvent::Wheel){
            auto* wheel=static_cast<QWheelEvent*>(event);
            const int delta=wheel->angleDelta().y();
            if(delta!=0){
                const int next=qBound(0,volumeSlider_->value()+(delta>0?5:-5),200);
                volumeSlider_->setValue(next);
                osd_->setText(QString("볼륨 %1%").arg(next));osd_->adjustSize();updateOsdGeometry();osd_->show();osd_->raise();osdTimer_.start(1000);
                wheel->accept();return true;
            }
        }
        if(event->type()==QEvent::DragEnter){
            auto* drag=static_cast<QDragEnterEvent*>(event);
            if(drag->mimeData()->hasUrls()){drag->acceptProposedAction();return true;}
        }
        if(event->type()==QEvent::DragMove){
            auto* drag=static_cast<QDragMoveEvent*>(event);
            if(drag->mimeData()->hasUrls()){drag->setDropAction(Qt::CopyAction);drag->accept();return true;}
        }
        if(event->type()==QEvent::Drop){
            auto* drop=static_cast<QDropEvent*>(event);
            if(drop->mimeData()->hasUrls()){handleDrop(drop->mimeData(),true);drop->setDropAction(Qt::CopyAction);drop->accept();return true;}
        }
    }
    if(event->type()==QEvent::MouseMove && fullscreen_ && widget &&
       (widget == this || isAncestorOf(widget))) {
        updateFullscreenControlsForCursor();
    }
    if(watched==titleBar_){
        if(event->type()==QEvent::MouseButtonDblClick){if(!fullscreen_)toggleWindowMaximize();return true;}
        if(event->type()==QEvent::MouseButtonPress){
            auto* mouse=static_cast<QMouseEvent*>(event);
            if(mouse->button()==Qt::LeftButton){
                if(!fullscreen_&&windowHandle())windowHandle()->startSystemMove();
                return true;
            }
        }
    }
    return QMainWindow::eventFilter(watched,event);
}
void PlayerWindow::keyPressEvent(QKeyEvent* e){if(e->key()==Qt::Key_Escape&&fullscreen_){toggleFullscreen();return;}QMainWindow::keyPressEvent(e);}
void PlayerWindow::dragEnterEvent(QDragEnterEvent* e){if(e->mimeData()->hasUrls()){e->setDropAction(Qt::CopyAction);e->accept();}else QMainWindow::dragEnterEvent(e);}
void PlayerWindow::dragMoveEvent(QDragMoveEvent* e){if(e->mimeData()->hasUrls()){e->setDropAction(Qt::CopyAction);e->accept();}else QMainWindow::dragMoveEvent(e);}
void PlayerWindow::handleDrop(const QMimeData* mime,bool playFirst){
    if(!mime||!mime->hasUrls())return;
    QStringList files;bool hadFolder=false;
    for(const auto& url:mime->urls()){
        if(!url.isLocalFile() && url.scheme().compare(QStringLiteral("file"), Qt::CaseInsensitive) != 0) continue;
        QString localPath = url.toLocalFile();
        if (localPath.isEmpty()) continue;
        localPath = QDir::toNativeSeparators(QDir::cleanPath(QDir::fromNativeSeparators(localPath)));
        const QFileInfo info(localPath);
        if(info.isDir()){hadFolder=true;playlist_->addFolder(info.absoluteFilePath());}
        else if(info.isFile() && PlaylistWindow::isSupportedMediaPath(localPath))files<<info.absoluteFilePath();
    }
    if(!files.isEmpty())playlist_->addFiles(files);
    if(playFirst){
        if(!files.isEmpty())loadPath(files.first());
        else if(hadFolder){const auto tabs=playlist_->tabs();const int index=playlist_->currentTabIndex();if(index>=0&&index<tabs.size()&&!tabs[index].files.isEmpty())loadPath(tabs[index].files.first());}
    }
}
void PlayerWindow::dropEvent(QDropEvent* e){handleDrop(e->mimeData(),true);e->acceptProposedAction();}
void PlayerWindow::contextMenuEvent(QContextMenuEvent* e){QMenu menu(this);menu.addAction("파일 열기",this,&PlayerWindow::openFiles);menu.addAction("폴더 열기",this,&PlayerWindow::openFolder);menu.addSeparator();menu.addAction(mpv_.paused()?"재생":"일시 정지",this,&PlayerWindow::togglePlayPause);menu.addAction("재생목록",this,[this]{playlist_->show();enforcePlaylistBehindPlayer();});menu.addAction("전체화면",this,&PlayerWindow::toggleFullscreen);menu.addAction("화면 비율 전환",this,&PlayerWindow::cycleVideoAspect);menu.addAction("단축키 설정",this,&PlayerWindow::showShortcutDialog);menu.addSeparator();menu.addAction("종료",this,&QWidget::close);watchMenuCursor(&menu);menu.exec(e->globalPos());}
bool PlayerWindow::nativeEvent(const QByteArray& eventType,void* message,qintptr* result){
#ifdef Q_OS_WIN
    Q_UNUSED(eventType);
    if (message) {
        auto* msg = static_cast<MSG*>(message);
        if (msg->message == WM_WINDOWPOSCHANGING || msg->message == WM_STYLECHANGING ||
            msg->message == WM_SIZE || msg->message == WM_ACTIVATE ||
            msg->message == WM_NCACTIVATE || msg->message == WM_DWMCOMPOSITIONCHANGED ||
            msg->message == WM_DWMNCRENDERINGCHANGED) {
            suppressDwmAccentBorder(msg->hwnd);
        }
        if (msg->message == WM_NCACTIVATE) {
            // Frameless windows have no native caption/frame to activate.
            // TRUE prevents DefWindowProc from repainting a white outer edge.
            if (result) *result = TRUE;
            return true;
        }
        if (msg->message == WM_SYSCOMMAND) {
            const UINT command = static_cast<UINT>(msg->wParam) & 0xFFF0u;
            if (command == SC_MINIMIZE) rememberMinimizeState();
            if (command == SC_MINIMIZE || command == SC_RESTORE)
                scheduleMinimizeStateSync();
        }
        if (msg->message == WM_SIZE) {
            // Rapid taskbar clicks can enqueue minimize/restore messages before
            // Qt has processed the prior state. Sync once the last native state
            // has settled, rather than acting on an intermediate transition.
            scheduleMinimizeStateSync();
        }

        // Keep WS_THICKFRAME for real drag-resizing, but let Qt draw the complete
        // client area. Suppress the system non-client painting that produced the
        // unwanted white top edge; the existing 1px black root inset is the frame.
        if (msg->message == WM_NCCALCSIZE) {
            if (result) *result = 0;
            return true;
        }
        if (msg->message == WM_NCPAINT) {
            if (result) *result = 0;
            return true;
        }

        if (!IsZoomed(msg->hwnd) && !fullscreen_ && msg->message == WM_NCHITTEST) {
            const int sx = static_cast<short>(LOWORD(msg->lParam));
            const int sy = static_cast<short>(HIWORD(msg->lParam));
            RECT windowRect{};
            if (GetWindowRect(msg->hwnd, &windowRect)) {
                UINT dpi = 96;
                using GetDpiForWindowFn = UINT (WINAPI*)(HWND);
                using GetSystemMetricsForDpiFn = int (WINAPI*)(int, UINT);
                const HMODULE user32 = GetModuleHandleW(L"user32.dll");
                const auto getDpiForWindow = user32 ? reinterpret_cast<GetDpiForWindowFn>(GetProcAddress(user32, "GetDpiForWindow")) : nullptr;
                const auto getSystemMetricsForDpi = user32 ? reinterpret_cast<GetSystemMetricsForDpiFn>(GetProcAddress(user32, "GetSystemMetricsForDpi")) : nullptr;
                if (getDpiForWindow) dpi = qMax<UINT>(96, getDpiForWindow(msg->hwnd));
                const int frameX = getSystemMetricsForDpi
                    ? getSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) + getSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi)
                    : GetSystemMetrics(SM_CXSIZEFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                const int border = qMax(MulDiv(10, int(dpi), 96), frameX);
                const bool left = sx < windowRect.left + border;
                const bool right = sx >= windowRect.right - border;
                const bool top = sy < windowRect.top + border;
                const bool bottom = sy >= windowRect.bottom - border;
                int hit = HTCLIENT;
                if (top && left) hit = HTTOPLEFT;
                else if (top && right) hit = HTTOPRIGHT;
                else if (bottom && left) hit = HTBOTTOMLEFT;
                else if (bottom && right) hit = HTBOTTOMRIGHT;
                else if (left) hit = HTLEFT;
                else if (right) hit = HTRIGHT;
                else if (top) hit = HTTOP;
                else if (bottom) hit = HTBOTTOM;
                if (hit != HTCLIENT) {
                    *result = hit;
                    return true;
                }
            }
        }
    }
#else
    Q_UNUSED(eventType); Q_UNUSED(message); Q_UNUSED(result);
#endif
    return QMainWindow::nativeEvent(eventType,message,result);
}

void PlayerWindow::createShortcutActions(){
    auto add=[this](const QString& id,const QString& label,const QKeySequence& keys,std::function<void()> callback){
        auto* action=new QAction(label,this);action->setShortcut(keys);action->setShortcutContext(Qt::ApplicationShortcut);addAction(action);shortcutActions_.insert(id,action);connect(action,&QAction::triggered,this,[this,callback]{if(nativeShortcutDispatch_||playbackShortcutAllowed())callback();});
    };
    add("playPause","재생 / 일시정지",QKeySequence(Qt::Key_Space),[this]{togglePlayPause();});
    add("fullscreen","전체화면 전환 (Enter)",QKeySequence(Qt::Key_Return),[this]{toggleFullscreen();});
    add("fullscreenNumEnter","전체화면 전환 (숫자 키패드 Enter)",QKeySequence(Qt::Key_Enter),[this]{toggleFullscreen();});
    add("seekBack","5초 뒤로",QKeySequence(Qt::Key_Left),[this]{seekByOffset(-5);});
    add("seekForward","5초 앞으로",QKeySequence(Qt::Key_Right),[this]{seekByOffset(5);});
    add("seekStart","처음으로 이동",QKeySequence(Qt::Key_Backspace),[this]{pendingResumePosition_=-1.0;resumePositionReady_=false;resumeSeekGuardTarget_=-1.0;mpv_.seekAbsolute(0);showSeekOsd("처음으로",0);});
    add("seekBack10","10초 뒤로",QKeySequence(QStringLiteral("Shift+Left")),[this]{seekByOffset(-10);});
    add("seekForward10","10초 앞으로",QKeySequence(QStringLiteral("Shift+Right")),[this]{seekByOffset(10);});
    add("volumeUp","볼륨 +5",QKeySequence(Qt::Key_Up),[this]{volumeSlider_->setValue(qBound(0,volumeSlider_->value()+5,200));osd_->setText(QString("볼륨 %1%").arg(volumeSlider_->value()));osd_->adjustSize();updateOsdGeometry();osd_->show();osd_->raise();osdTimer_.start(1000);});
    add("volumeDown","볼륨 -5",QKeySequence(Qt::Key_Down),[this]{volumeSlider_->setValue(qBound(0,volumeSlider_->value()-5,200));osd_->setText(QString("볼륨 %1%").arg(volumeSlider_->value()));osd_->adjustSize();updateOsdGeometry();osd_->show();osd_->raise();osdTimer_.start(1000);});
    add("open","파일 열기",QKeySequence(QStringLiteral("Ctrl+O")),[this]{openFiles();});
    add("closeMedia","현재 파일 닫기",QKeySequence(QStringLiteral("Ctrl+W")),[this]{closeCurrentMedia();});
    add("deleteToTrash","선택/재생 파일 삭제",QKeySequence(QStringLiteral("Shift+Delete")),[this]{
        QWidget* focus = QApplication::focusWidget();
        const bool playlistActive = (QApplication::activeWindow() == playlist_) || (focus && focus->window() == playlist_);
        if (playlistActive) {
            playlist_->moveSelectedItemsToTrash();
            return;
        }
        const bool playerActive = (QApplication::activeWindow() == this) || (focus && focus->window() == this);
        if (playerActive && loaded_ && !currentPath_.isEmpty()) {
            playlist_->movePathToTrash(currentPath_);
        } else if (playerActive && !lastClosedPlaybackPath_.isEmpty() &&
                   QFileInfo::exists(lastClosedPlaybackPath_)) {
            playlist_->movePathToTrash(lastClosedPlaybackPath_);
        }
    });
    add("playbackInfo","재생 정보 표시/숨김 (Tab)",QKeySequence(Qt::Key_Tab),[this]{togglePlaybackInfo();});
    add("playlist","재생목록 표시",QKeySequence(QStringLiteral("Ctrl+L")),[this]{playlist_->show();playlist_->activateWindow();enforcePlaylistBehindPlayer();});
    add("stop","정지",QKeySequence(Qt::Key_S),[this]{closeCurrentMedia();});
    add("mute","음소거 전환",QKeySequence(Qt::Key_M),[this]{mpv_.toggleMute();});
    add("aspect","화면 비율 전환",QKeySequence(Qt::Key_V),[this]{cycleVideoAspect();});
    add("fullscreenEscape","전체화면 종료",QKeySequence(Qt::Key_Escape),[this]{if(fullscreen_)toggleFullscreen();});
    add("previous", "이전 파일", QKeySequence(QStringLiteral("Ctrl+Left")), [this] { playAdjacentFile(false); });
    add("next", "다음 파일", QKeySequence(QStringLiteral("Ctrl+Right")), [this] { playAdjacentFile(true); });
    auto addPageNavigation = [this](const QString& label, Qt::Key key, bool next) {
        auto* action = new QAction(label, this);
        action->setAutoRepeat(false);
        action->setShortcut(QKeySequence(key));
        action->setShortcutContext(Qt::ApplicationShortcut);
        addAction(action);
        connect(action, &QAction::triggered, this, [this, next] {
            if (playbackShortcutAllowed()) playAdjacentFile(next);
        });
    };
    addPageNavigation(QStringLiteral("PgUp: 이전 파일"), Qt::Key_PageUp, false);
    addPageNavigation(QStringLiteral("PgDn: 다음 파일"), Qt::Key_PageDown, true);
}
bool PlayerWindow::playbackShortcutAllowed() const {
    QWidget* focus = QApplication::focusWidget();
    if (!focus) return true;
    if (focus == videoHost_ || focus == this) return true;
    for (QWidget* current = focus; current; current = current->parentWidget()) {
        if (qobject_cast<QLineEdit*>(current) || qobject_cast<QTextEdit*>(current) ||
            qobject_cast<QPlainTextEdit*>(current) || qobject_cast<QAbstractSpinBox*>(current) ||
            qobject_cast<QKeySequenceEdit*>(current)) return false;
        if (auto* combo = qobject_cast<QComboBox*>(current); combo && combo->isEditable()) return false;
        if (current->property("syplayerBlockPlaybackShortcuts").toBool()) return false;
    }
    return true;
}
bool PlayerWindow::handleNativeKey(quintptr virtualKey) {
    if (!playbackShortcutAllowed()) return false;
#ifdef Q_OS_WIN
    const bool shifted = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool control = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    const bool meta = (GetKeyState(VK_LWIN) & 0x8000) != 0 ||
                      (GetKeyState(VK_RWIN) & 0x8000) != 0;
    // These are physical OEM key codes for comma, period and slash. Handling
    // them in the native player filter also works while the MPV child HWND has focus.
    if (shifted && !control && !alt && !meta) {
        switch (virtualKey) {
        case VK_OEM_COMMA:
            if (mpv_.isReady() && loaded_) adjustAudioSync(0.05);
            return true;
        case VK_OEM_PERIOD:
            if (mpv_.isReady() && loaded_) adjustAudioSync(-0.05);
            return true;
        case VK_OEM_2:
            if (mpv_.isReady() && loaded_) resetAudioSync();
            return true;
        default:
            break;
        }
    }

    // Forward only the physical press to libmpv. Windows auto-repeat messages
    // are consumed below; libmpv owns the repeat delay/rate and seek execution.
    if (virtualKey == VK_LEFT || virtualKey == VK_RIGHT) {
        QString& activeKey = virtualKey == VK_LEFT ? leftSeekKeyName_ : rightSeekKeyName_;
        // Consume Windows repeat messages for an already-held key even if the
        // user changes modifiers while holding it. The original key chord stays latched.
        if (!activeKey.isEmpty()) return true;

        // Preserve other modifier combinations for the existing shortcut system.
        // Shift is the one supported seek modifier (the established 10-second step).
        if (control || alt || meta) return false;

        if (!mpv_.isReady() || !loaded_) return true;

        const bool backward = virtualKey == VK_LEFT;
        const QString keyName = backward
            ? (shifted ? QStringLiteral("Shift+LEFT") : QStringLiteral("LEFT"))
            : (shifted ? QStringLiteral("Shift+RIGHT") : QStringLiteral("RIGHT"));
        activeKey = keyName;

        pendingResumePosition_ = -1.0;
        resumePositionReady_ = false;
        resumeSeekGuardTarget_ = -1.0;
        const double seconds = shifted ? 10.0 : 5.0;
        seekOsdDirection_ = backward
            ? QStringLiteral("−%1초").arg(int(seconds))
            : QStringLiteral("+%1초").arg(int(seconds));
        seekOsdAwaitingActual_ = true;
        const double base = mpv_.timePosition();
        const double duration = playbackDuration();
        const double target = qBound(0.0, base + (backward ? -seconds : seconds),
            duration > 0.0 ? duration : qMax(0.0, base + (backward ? -seconds : seconds)));
        mpv_.keyDown(activeKey);
        showSeekOsd(seekOsdDirection_, target);
        return true;
    }

    if (virtualKey == VK_PRIOR) { playAdjacentFile(false); return true; }
    if (virtualKey == VK_NEXT) { playAdjacentFile(true); return true; }
    int key = 0;
    switch (virtualKey) {
    case VK_LEFT: key = Qt::Key_Left; break;
    case VK_RIGHT: key = Qt::Key_Right; break;
    case VK_UP: key = Qt::Key_Up; break;
    case VK_DOWN: key = Qt::Key_Down; break;
    case VK_SPACE: key = Qt::Key_Space; break;
    case VK_RETURN: key = Qt::Key_Return; break;
    case VK_BACK: key = Qt::Key_Backspace; break;
    case VK_DELETE: key = Qt::Key_Delete; break;
    case VK_TAB: key = Qt::Key_Tab; break;
    case 'O': key = Qt::Key_O; break;
    case 'L': key = Qt::Key_L; break;
    case 'W': key = Qt::Key_W; break;
    default: return false;
    }
    Qt::KeyboardModifiers modifiers = Qt::NoModifier;
    if (GetKeyState(VK_SHIFT) & 0x8000) modifiers |= Qt::ShiftModifier;
    if (GetKeyState(VK_CONTROL) & 0x8000) modifiers |= Qt::ControlModifier;
    if (GetKeyState(VK_MENU) & 0x8000) modifiers |= Qt::AltModifier;
    if ((GetKeyState(VK_LWIN) & 0x8000) || (GetKeyState(VK_RWIN) & 0x8000))
        modifiers |= Qt::MetaModifier;
    const QKeySequence pressed(int(modifiers) | key);
    for (auto it = shortcutActions_.cbegin(); it != shortcutActions_.cend(); ++it) {
        if (it.value() && it.value()->isEnabled() && it.value()->shortcut() == pressed) {
            nativeShortcutDispatch_ = true;
            it.value()->trigger();
            nativeShortcutDispatch_ = false;
            return true;
        }
    }
#endif
    return false;
}

bool PlayerWindow::handleNativeKeyRelease(quintptr virtualKey) {
#ifdef Q_OS_WIN
    QString* activeKey = nullptr;
    if (virtualKey == VK_LEFT) activeKey = &leftSeekKeyName_;
    else if (virtualKey == VK_RIGHT) activeKey = &rightSeekKeyName_;
    if (!activeKey || activeKey->isEmpty()) return false;

    mpv_.keyUp(*activeKey);
    activeKey->clear();
    pendingSeekTarget_ = -1.0;
    seekCoalesceTimer_.stop();
    seekOsdAwaitingActual_ = true;
    if (!leftSeekKeyName_.isEmpty() || !rightSeekKeyName_.isEmpty()) osdTimer_.stop();
    else osdTimer_.start(5000);
    return true;
#else
    Q_UNUSED(virtualKey);
    return false;
#endif
}

void PlayerWindow::releaseNativeSeekKeys() {
#ifdef Q_OS_WIN
    const bool hadHeldKey = !leftSeekKeyName_.isEmpty() || !rightSeekKeyName_.isEmpty();
    if (hadHeldKey && mpv_.isReady()) mpv_.keyUpAll();
    leftSeekKeyName_.clear();
    rightSeekKeyName_.clear();
    if (hadHeldKey) {
        pendingSeekTarget_ = -1.0;
        seekCoalesceTimer_.stop();
        seekOsdAwaitingActual_ = true;
        osdTimer_.start(5000);
    }
#endif
}

void PlayerWindow::enforcePlaylistBehindPlayer() {
#ifdef Q_OS_WIN
    if (!playlist_ || !isVisible() || !playlist_->isVisible() || isMinimized() || fullscreen_) return;
    if (QApplication::activeWindow() == playlist_) return;
    const HWND player = reinterpret_cast<HWND>(internalWinId());
    const HWND list = reinterpret_cast<HWND>(playlist_->internalWinId());
    if (!player || !list || player == list) return;
    SetWindowPos(list, player, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING);
#endif
}
void PlayerWindow::raisePlaylistForActivation(){
    if (!playlist_ || !playlist_->isVisible() || isMinimized() || fullscreen_) return;
    // Keep playlist as the activated top window and move the player directly
    // underneath it. This lifts the pair above the previously active browser.
    playlist_->raise();
#ifdef Q_OS_WIN
    const HWND player = reinterpret_cast<HWND>(internalWinId());
    const HWND list = reinterpret_cast<HWND>(playlist_->internalWinId());
    if (player && list) {
        SetWindowPos(player, HWND_TOP, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING);
        SetWindowPos(list, HWND_TOP, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING);
    }
#else
    raise();
    playlist_->raise();
#endif
}

void PlayerWindow::togglePlaybackInfo() {
    if (!infoOverlay_) return;
    if (infoOverlay_->isVisible()) { infoOverlay_->hide(); return; }
    infoOverlay_->setText(mpv_.isReady() ? mpv_.playbackInfo(currentPath_) : QStringLiteral("재생 엔진 정보 없음"));
    infoOverlay_->show();
    updateOsdGeometry();
    infoOverlay_->raise();
    videoHost_->update();
}

void PlayerWindow::cycleVideoAspect(){
    if(aspectRatios_.isEmpty())return;
    aspectIndex_=(aspectIndex_+1)%aspectRatios_.size();
    const QString ratio=aspectRatios_[aspectIndex_];QString error;
    if(!mpv_.setVideoAspectRatio(ratio,&error)&&!error.isEmpty())QMessageBox::warning(this,"화면 비율",error);
    else{osd_->setText(ratio=="auto"?"화면 비율: 원본":"화면 비율: "+ratio);osd_->adjustSize();updateOsdGeometry();osd_->show();osd_->raise();osdTimer_.start(1100);}
}
void PlayerWindow::showShortcutDialog(){
    QDialog dialog(this);dialog.setWindowTitle("단축키 설정");dialog.setMinimumWidth(420);
    auto* layout=new QVBoxLayout(&dialog);auto* form=new QFormLayout;QMap<QString,QKeySequenceEdit*> editors;
    for(auto it=shortcutActions_.begin();it!=shortcutActions_.end();++it){auto* edit=new QKeySequenceEdit(it.value()->shortcut(),&dialog);form->addRow(it.value()->text(),edit);editors.insert(it.key(),edit);}
    layout->addLayout(form);auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);layout->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    if(dialog.exec()==QDialog::Accepted){for(auto it=editors.cbegin();it!=editors.cend();++it)shortcutActions_[it.key()]->setShortcut(it.value()->keySequence());saveSettings();}
}
void PlayerWindow::restoreSettings(){
    QFile f(settingsPath());
    if(!f.open(QIODevice::ReadOnly)){
        playlist_->move(x()-playlist_->width(),y());
        if (rememberPositionAction_) { QSignalBlocker blocker(rememberPositionAction_); rememberPositionAction_->setChecked(true); }
        return;
    }
    const QJsonObject o=QJsonDocument::fromJson(f.readAll()).object();
    const QJsonObject savedShortcuts=o["shortcuts"].toObject();
    for(auto it=savedShortcuts.begin();it!=savedShortcuts.end();++it){
        if(shortcutActions_.contains(it.key()))shortcutActions_[it.key()]->setShortcut(QKeySequence(it.value().toString()));
    }
    if(o.contains("playerGeometry")){
        const auto g=o["playerGeometry"].toObject();
        restoreGeometry_=QRect(g["x"].toInt(),g["y"].toInt(),g["w"].toInt(),g["h"].toInt());
    }else if(o.contains("MainWidth")){
        restoreGeometry_=QRect(int(o["MainLeft"].toDouble(300)),int(o["MainTop"].toDouble(30)),int(o["MainWidth"].toDouble(1280)),int(o["MainHeight"].toDouble(820)));
    }
    if(restoreGeometry_.isValid()){
        setGeometry(restoreGeometry_);
        customWindowGeometry_ = restoreGeometry_;
        lastNormalGeometry_ = restoreGeometry_;
    }
    // Legacy playerMaximized is intentionally ignored. Startup always uses
    // the saved user-sized rectangle; maximize is an explicit user action.
    alwaysOnTop_=o["alwaysOnTop"].toBool(false);
    if(alwaysOnTop_)setWindowFlag(Qt::WindowStaysOnTopHint,true);

    const int savedVolume = qBound(0, o["volume"].toInt(100), 200);
    volumeSlider_->setValue(savedVolume);
    aspectIndex_ = qBound(0, o["aspectIndex"].toInt(0), aspectRatios_.size()-1);
    rememberLastPlaybackPosition_ = o["rememberLastPlaybackPosition"].toBool(true);
    if (rememberPositionAction_) { QSignalBlocker blocker(rememberPositionAction_); rememberPositionAction_->setChecked(rememberLastPlaybackPosition_); }
    lastPlayedPath_ = o["lastPlayedPath"].toString();
    lastPlaybackPosition_ = rememberLastPlaybackPosition_ ? qMax(0.0, o["lastPlaybackPosition"].toDouble(0.0)) : 0.0;
    playbackPositions_.clear();
    if (rememberLastPlaybackPosition_) {
        const QJsonObject savedPlaybackPositions = o["playbackPositions"].toObject();
        for (auto it = savedPlaybackPositions.begin(); it != savedPlaybackPositions.end(); ++it) {
            const double position = it.value().toDouble(-1.0);
            if (std::isfinite(position) && position >= 0.0)
                playbackPositions_.insert(it.key().toCaseFolded(), position);
        }
        // Migrate settings created by 0.2.35 and earlier, which stored only
        // the most recently played file and its single resume position.
        if (!lastPlayedPath_.isEmpty()) {
            const QString legacyKey = playbackPositionKey(lastPlayedPath_);
            if (!legacyKey.isEmpty() && !playbackPositions_.contains(legacyKey))
                playbackPositions_.insert(legacyKey, lastPlaybackPosition_);
        }
    }
    playlistVisibleOnStartup_ = o["playlistVisible"].toBool(true);

    QJsonArray savedTabs=o["tabs"].toArray();if(savedTabs.isEmpty())savedTabs=o["Tabs"].toArray();
    QVector<PlaylistTabData> tabs;
    for(const auto& v:savedTabs){
        const auto t=v.toObject();PlaylistTabData d;
        d.id=t["id"].toString();
        d.isDefaultAlbum=t["isDefaultAlbum"].toBool(false);
        d.explorerMode=t["explorerMode"].toBool(false);
        d.explorerPath=t["explorerPath"].toString();
        d.name=t["name"].toString(t["Name"].toString("기본 앨범"));
        d.audioDevice=t["audioDevice"].toString(t["AudioDeviceName"].toString("auto"));
        QJsonArray files=t["files"].toArray();if(files.isEmpty())files=t["Files"].toArray();
        for(const auto& p:files)d.files<<p.toString();
        QJsonArray folders=t["folders"].toArray();if(folders.isEmpty())folders=t["Folders"].toArray();
        for(const auto& p:folders)d.folders<<p.toString();
        d.selectedIndex=t["selectedIndex"].toInt(t["SelectedIndex"].toInt(-1));
        tabs<<d;
    }
    const int selected=o["selectedTab"].toInt(o["SelectedTabIndex"].toInt(0));
    if(!tabs.isEmpty())playlist_->restoreTabs(tabs,selected);
    if(o.contains("playlistGeometry")){
        const auto p=o["playlistGeometry"].toObject();
        playlist_->setGeometry(p["x"].toInt(),p["y"].toInt(),p["w"].toInt(300),p["h"].toInt(760));
    }else if(o.contains("PlaylistWidth")){
        const int w=int(o["PlaylistWidth"].toDouble(275)),h=int(o["PlaylistHeight"].toDouble(height()));
        playlist_->setGeometry(x()-w,y(),w,h);
    }else playlist_->move(x()-playlist_->width(),y());
}
QString PlayerWindow::addExternalFileToDefaultAlbum(const QString& path, QString* albumId, QString* albumName) {
    return addExternalFilesToDefaultAlbum({path}, nullptr, nullptr, albumId, albumName);
}

QString PlayerWindow::addExternalFilesToDefaultAlbum(const QStringList& paths,
                                                     QStringList* acceptedPaths,
                                                     QStringList* rejectedPaths,
                                                     QString* albumId,
                                                     QString* albumName) {
    if (acceptedPaths) acceptedPaths->clear();
    if (rejectedPaths) rejectedPaths->clear();
    if (!playlist_) return QStringLiteral("PLAYLIST_ERROR");
    const int defaultIndex = playlist_->defaultAlbumIndex();
    if (defaultIndex < 0) return QStringLiteral("PLAYLIST_ERROR");
    const auto currentTabs = playlist_->tabs();
    if (defaultIndex >= currentTabs.size()) return QStringLiteral("PLAYLIST_ERROR");
    if (albumId) *albumId = currentTabs[defaultIndex].id;
    if (albumName) *albumName = currentTabs[defaultIndex].name;
    if (paths.isEmpty()) return QStringLiteral("INVALID_PATH");

    QStringList validPaths;
    QStringList invalidPaths;
    QStringList seenPaths;
    bool missingFile = false;
    for (const QString& supplied : paths) {
        const QString trimmed = supplied.trimmed();
        if (trimmed.isEmpty()) {
            invalidPaths << supplied;
            continue;
        }
        const QString normalized = QDir::cleanPath(
            QDir::fromNativeSeparators(QFileInfo(trimmed).absoluteFilePath()));
        const QString comparisonKey = normalized.toCaseFolded();
        if (seenPaths.contains(comparisonKey)) continue;
        seenPaths << comparisonKey;

        const QFileInfo info(normalized);
        if (!info.exists()) {
            invalidPaths << normalized;
            missingFile = true;
            continue;
        }
        if (!info.isFile() || !info.isReadable()) {
            invalidPaths << normalized;
            continue;
        }
        validPaths << normalized;
    }

    if (acceptedPaths) *acceptedPaths = validPaths;
    if (rejectedPaths) *rejectedPaths = invalidPaths;
    if (validPaths.isEmpty())
        return missingFile ? QStringLiteral("FILE_NOT_FOUND") : QStringLiteral("INVALID_PATH");

    const int added = playlist_->addFilesToDefaultAlbum(validPaths);
    if (added < 0) return QStringLiteral("PLAYLIST_ERROR");
    if (!saveSettings()) return QStringLiteral("PLAYLIST_ERROR");
    return invalidPaths.isEmpty() ? QStringLiteral("SUCCESS") : QStringLiteral("PARTIAL_SUCCESS");
}

bool PlayerWindow::saveSettings(){
    if (loaded_) captureLastPlaybackPosition();
    QJsonObject o;
    // Persist the custom rectangle, not the temporary maximized/fullscreen
    // presentation mode. This prevents old playerMaximized=true settings from
    // trapping the next launch in maximized mode.
    o["playerMaximized"] = false;
    o["alwaysOnTop"] = bool(windowFlags() & Qt::WindowStaysOnTopHint);
    o["volume"] = volumeSlider_ ? volumeSlider_->value() : 100;
    o["aspectIndex"] = aspectIndex_;
    o["rememberLastPlaybackPosition"] = rememberLastPlaybackPosition_;
    o["lastPlayedPath"] = lastPlayedPath_;
    o["lastPlaybackPosition"] = rememberLastPlaybackPosition_ ? lastPlaybackPosition_ : 0.0;
    QJsonObject savedPlaybackPositions;
    if (rememberLastPlaybackPosition_) {
        for (auto it = playbackPositions_.cbegin(); it != playbackPositions_.cend(); ++it)
            savedPlaybackPositions.insert(it.key(), it.value());
    }
    o["playbackPositions"] = savedPlaybackPositions;
    bool shouldShowPlaylist = playlistVisibleOnStartup_;
    if (!closing_) {
        if (!fullscreen_ && !wasMinimized_ && playlist_) shouldShowPlaylist = playlist_->isVisible();
        else if (fullscreen_) shouldShowPlaylist = playlistWasVisible_;
        else if (wasMinimized_) shouldShowPlaylist = playlistVisibleBeforeMinimize_;
    }
    o["playlistVisible"] = shouldShowPlaylist;
    QRect rect;
    if (fullscreen_ && fullscreenReturnGeometry_.isValid()) rect = fullscreenReturnGeometry_;
    else if (wasMinimized_ && minimizeRestoreGeometry_.isValid()) rect = minimizeRestoreGeometry_;
    else if (customWindowGeometry_.isValid()) rect = customWindowGeometry_;
    else if (isActuallyMaximized()) rect = normalGeometry();
    else rect = geometry();
    o["playerGeometry"]=QJsonObject{{"x",rect.x()},{"y",rect.y()},{"w",rect.width()},{"h",rect.height()}};
    const auto pr=playlist_->geometry();
    o["playlistGeometry"]=QJsonObject{{"x",pr.x()},{"y",pr.y()},{"w",pr.width()},{"h",pr.height()}};
    QJsonArray arr;
    for(const auto& d:playlist_->tabs()){
        QJsonArray files,folders;
        for(const auto& p:d.files)files.append(p);
        for(const auto& p:d.folders)folders.append(p);
        arr.append(QJsonObject{{"id",d.id},{"isDefaultAlbum",d.isDefaultAlbum},{"name",d.name},{"audioDevice",d.audioDevice},{"selectedIndex",d.selectedIndex},{"files",files},{"folders",folders},{"explorerMode",d.explorerMode},{"explorerPath",d.explorerPath}});
    }
    o["tabs"]=arr;
    o["selectedTab"]=playlist_->currentTabIndex();
    QJsonObject shortcuts;
    for(auto it=shortcutActions_.cbegin();it!=shortcutActions_.cend();++it)
        shortcuts[it.key()]=it.value()->shortcut().toString(QKeySequence::PortableText);
    o["shortcuts"]=shortcuts;

    const QString filePath = settingsPath();
    if (!QDir().mkpath(QFileInfo(filePath).absolutePath())) return false;
    QSaveFile f(filePath);
    if (!f.open(QIODevice::WriteOnly)) return false;
    const QByteArray data = QJsonDocument(o).toJson(QJsonDocument::Indented);
    if (f.write(data) != data.size()) {
        f.cancelWriting();
        return false;
    }
    return f.commit();
}

QString PlayerWindow::playExternalFilesNow(const QStringList& paths) {
    QStringList acceptedPaths;
    const QString result = addExternalFilesToDefaultAlbum(paths, &acceptedPaths);
    if (result != QStringLiteral("SUCCESS") && result != QStringLiteral("PARTIAL_SUCCESS"))
        return result;
    if (acceptedPaths.isEmpty()) return QStringLiteral("INVALID_PATH");
    loadPath(acceptedPaths.first());
    return result;
}

QString PlayerWindow::playExternalFileNow(const QString& path) {
    return playExternalFilesNow(QStringList{path});
}
