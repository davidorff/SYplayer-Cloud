#include "mp4playbacknormalizer.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QDebug>
#include <limits>

namespace {
constexpr quint32 kMovieTimescale = 90000;
constexpr quint64 kMovieDuration = 6868820697ULL;
constexpr quint64 kAudioTkhdDuration = 6868815565ULL;
constexpr quint64 kCommonOrigin = 6598235754ULL;
constexpr quint64 kVideoLeadOffset = 5670ULL;

void writeU32(QByteArray& bytes, int offset, quint32 value) {
    bytes[offset] = char(value >> 24);
    bytes[offset + 1] = char(value >> 16);
    bytes[offset + 2] = char(value >> 8);
    bytes[offset + 3] = char(value);
}

void appendU16(QByteArray& bytes, quint16 value) {
    bytes.append(char(value >> 8));
    bytes.append(char(value));
}

void appendU32(QByteArray& bytes, quint32 value) {
    bytes.append(char(value >> 24));
    bytes.append(char(value >> 16));
    bytes.append(char(value >> 8));
    bytes.append(char(value));
}

void appendU64(QByteArray& bytes, quint64 value) {
    for (int shift = 56; shift >= 0; shift -= 8)
        bytes.append(char(value >> shift));
}

QByteArray makeBox(const char* type, const QByteArray& payload) {
    QByteArray result;
    appendU32(result, quint32(payload.size() + 8));
    result.append(type, 4);
    result.append(payload);
    return result;
}

QByteArray makeMvhd() {
    QByteArray payload(32, char(0));
    payload[0] = char(1);
    writeU32(payload, 20, kMovieTimescale);
    for (int i = 0; i < 8; ++i)
        payload[24 + i] = char(kMovieDuration >> ((7 - i) * 8));
    return makeBox("mvhd", payload);
}

QByteArray makeTkhd(quint32 trackId, quint64 duration) {
    QByteArray payload(36, char(0));
    payload[0] = char(1);
    payload[3] = char(1);
    writeU32(payload, 20, trackId);
    for (int i = 0; i < 8; ++i)
        payload[28 + i] = char(duration >> ((7 - i) * 8));
    return makeBox("tkhd", payload);
}

QByteArray makeElst(quint64 leadingEmptyDuration, quint64 mediaDuration) {
    QByteArray payload(8, char(0));
    payload[0] = char(1);
    writeU32(payload, 4, 2);
    appendU64(payload, leadingEmptyDuration);
    appendU64(payload, std::numeric_limits<quint64>::max());
    appendU16(payload, 1);
    appendU16(payload, 0);
    appendU64(payload, mediaDuration);
    appendU64(payload, 0);
    appendU16(payload, 1);
    appendU16(payload, 0);
    return makeBox("elst", payload);
}

QByteArray makeTrack(quint32 trackId, quint64 tkhdDuration,
                     quint64 leadingEmptyDuration, quint64 mediaDuration,
                     const char* handler) {
    QByteArray hdlrPayload(12, char(0));
    hdlrPayload.replace(8, 4, QByteArray(handler, 4));
    const QByteArray tkhd = makeTkhd(trackId, tkhdDuration);
    const QByteArray edts = makeBox("edts", makeElst(leadingEmptyDuration, mediaDuration));
    const QByteArray mdia = makeBox("mdia", makeBox("hdlr", hdlrPayload));
    return makeBox("trak", tkhd + edts + mdia);
}

QByteArray makeFixture(int audioEditListDelta) {
    const quint64 videoLeading = kCommonOrigin + kVideoLeadOffset;
    const quint64 videoMedia = kMovieDuration - videoLeading;
    const qint64 audioEditTotalSigned = qint64(kAudioTkhdDuration) + audioEditListDelta;
    const quint64 audioEditTotal = quint64(audioEditTotalSigned);
    const quint64 audioMedia = audioEditTotal - kCommonOrigin;

    const QByteArray ftypPayload =
        QByteArray("isom") + QByteArray(4, char(0)) + QByteArray("isomiso2");
    const QByteArray ftyp = makeBox("ftyp", ftypPayload);
    const QByteArray video = makeTrack(1, kMovieDuration, videoLeading,
                                       videoMedia, "vide");
    const QByteArray audio = makeTrack(2, kAudioTkhdDuration, kCommonOrigin,
                                       audioMedia, "soun");
    const QByteArray moov = makeBox("moov", makeMvhd() + video + audio);

    QByteArray mdatPayload(4096, Qt::Uninitialized);
    for (int i = 0; i < mdatPayload.size(); ++i)
        mdatPayload[i] = char((i * 37 + 11) & 0xff);
    return ftyp + moov + makeBox("mdat", mdatPayload);
}

struct BoxView {
    int offset = 0;
    int payload = 0;
    int end = 0;
    QByteArray type;
    int size() const { return end - offset; }
};

quint32 readU32(const QByteArray& bytes, int offset) {
    return (quint32(quint8(bytes.at(offset))) << 24) |
           (quint32(quint8(bytes.at(offset + 1))) << 16) |
           (quint32(quint8(bytes.at(offset + 2))) << 8) |
           quint32(quint8(bytes.at(offset + 3)));
}

quint64 readU64(const QByteArray& bytes, int offset) {
    quint64 value = 0;
    for (int i = 0; i < 8; ++i)
        value = (value << 8) | quint8(bytes.at(offset + i));
    return value;
}

bool readBoxAt(const QByteArray& bytes, int offset, int parentEnd, BoxView* box) {
    if (!box || offset < 0 || parentEnd > bytes.size() ||
        parentEnd - offset < 8)
        return false;
    const quint32 size = readU32(bytes, offset);
    if (size < 8 || quint64(size) > quint64(parentEnd - offset))
        return false;
    box->offset = offset;
    box->payload = offset + 8;
    box->end = offset + int(size);
    box->type = bytes.mid(offset + 4, 4);
    return true;
}

bool findChild(const QByteArray& bytes, const BoxView& parent,
               const QByteArray& type, BoxView* result) {
    int cursor = parent.payload;
    while (cursor < parent.end) {
        BoxView child;
        if (!readBoxAt(bytes, cursor, parent.end, &child))
            return false;
        if (child.type == type) {
            *result = child;
            return true;
        }
        cursor = child.end;
    }
    return false;
}

bool findTopLevel(const QByteArray& bytes, const QByteArray& type, BoxView* result) {
    int cursor = 0;
    while (cursor < bytes.size()) {
        BoxView box;
        if (!readBoxAt(bytes, cursor, bytes.size(), &box))
            return false;
        if (box.type == type) {
            *result = box;
            return true;
        }
        cursor = box.end;
    }
    return false;
}

struct TrackInfo {
    QByteArray handler;
    quint64 tkhdDuration = 0;
    quint64 leadingEmptyDuration = 0;
    quint64 editListTotalDuration = 0;
};

struct TimelineInfo {
    quint64 movieDuration = 0;
    TrackInfo video;
    TrackInfo audio;
    QByteArray mdatBox;
};

bool readTrackInfo(const QByteArray& bytes, const BoxView& trak, TrackInfo* info) {
    BoxView tkhd, edts, mdia, elst, hdlr;
    if (!findChild(bytes, trak, "tkhd", &tkhd) ||
        !findChild(bytes, trak, "edts", &edts) ||
        !findChild(bytes, trak, "mdia", &mdia) ||
        !findChild(bytes, edts, "elst", &elst) ||
        !findChild(bytes, mdia, "hdlr", &hdlr) ||
        quint8(bytes.at(tkhd.payload)) != 1 ||
        quint8(bytes.at(elst.payload)) != 1 ||
        readU32(bytes, elst.payload + 4) != 2)
        return false;

    info->handler = bytes.mid(hdlr.payload + 8, 4);
    info->tkhdDuration = readU64(bytes, tkhd.payload + 28);
    info->leadingEmptyDuration = readU64(bytes, elst.payload + 8);
    info->editListTotalDuration =
        readU64(bytes, elst.payload + 8) +
        readU64(bytes, elst.payload + 28);
    return true;
}

bool readTimelineInfo(const QByteArray& bytes, TimelineInfo* info) {
    BoxView moov, mvhd, mdat;
    if (!findTopLevel(bytes, "moov", &moov) ||
        !findTopLevel(bytes, "mdat", &mdat) ||
        !findChild(bytes, moov, "mvhd", &mvhd) ||
        quint8(bytes.at(mvhd.payload)) != 1)
        return false;

    info->movieDuration = readU64(bytes, mvhd.payload + 24);
    info->mdatBox = bytes.mid(mdat.offset, mdat.size());

    bool haveVideo = false;
    bool haveAudio = false;
    int cursor = moov.payload;
    while (cursor < moov.end) {
        BoxView child;
        if (!readBoxAt(bytes, cursor, moov.end, &child))
            return false;
        if (child.type == "trak") {
            TrackInfo track;
            if (!readTrackInfo(bytes, child, &track))
                return false;
            if (track.handler == "vide") {
                info->video = track;
                haveVideo = true;
            } else if (track.handler == "soun") {
                info->audio = track;
                haveAudio = true;
            }
        }
        cursor = child.end;
    }
    return haveVideo && haveAudio;
}

bool writeFile(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    if (file.write(bytes) != bytes.size())
        return false;
    file.close();
    return true;
}

bool readFile(const QString& path, QByteArray* bytes) {
    QFile file(path);
    if (!bytes || !file.open(QIODevice::ReadOnly))
        return false;
    *bytes = file.readAll();
    return !file.error();
}

bool expect(bool condition, const QString& label) {
    if (!condition) {
        qCritical().noquote() << "FAIL | " + label;
        return false;
    }
    qInfo().noquote() << "PASS | " + label;
    return true;
}

bool runCase(const QString& root, int delta) {
    const QString caseName =
        QStringLiteral("delta_%1").arg(delta > 0 ? QStringLiteral("p%1").arg(delta)
                                                  : QStringLiteral("m%1").arg(-delta));
    const QString caseRoot = QDir(root).filePath(caseName);
    const QString inputPath = QDir(caseRoot).filePath("source.mp4");
    const QString cachePath = QDir(caseRoot).filePath("PlaybackCache");
    if (!QDir().mkpath(caseRoot))
        return expect(false, caseName + ": create test directory");

    const QByteArray original = makeFixture(delta);
    if (!writeFile(inputPath, original))
        return expect(false, caseName + ": write fixture");

    bool normalized = false;
    QString diagnostic;
    const QString playbackPath = prepareMp4EditListOriginPlaybackPath(
        inputPath, cachePath, &normalized, &diagnostic);
    const bool accepted = delta >= -1 && delta <= 1;

    if (!accepted) {
        return expect(playbackPath == inputPath && !normalized &&
                      diagnostic.contains("one-tick") &&
                      !QDir(cachePath).exists(),
                      caseName + ": reject a two-tick duration mismatch without creating a cache copy");
    }

    if (!expect(playbackPath != inputPath && normalized,
                caseName + ": accept a duration delta within one tick"))
        return false;

    QByteArray patched;
    if (!readFile(playbackPath, &patched))
        return expect(false, caseName + ": read normalized PlaybackCache copy");

    TimelineInfo sourceInfo, normalizedInfo;
    if (!readTimelineInfo(original, &sourceInfo) ||
        !readTimelineInfo(patched, &normalizedInfo))
        return expect(false, caseName + ": parse fixture and normalized MP4 boxes");

    if (!expect(patched.size() == original.size(),
                caseName + ": preserve total MP4 file size") ||
        !expect(normalizedInfo.mdatBox == sourceInfo.mdatBox,
                caseName + ": preserve the complete mdat box byte-for-byte") ||
        !expect(normalizedInfo.movieDuration == kMovieDuration - kCommonOrigin,
                caseName + ": normalize mvhd duration in the PlaybackCache copy") ||
        !expect(normalizedInfo.video.tkhdDuration == kMovieDuration - kCommonOrigin &&
                normalizedInfo.audio.tkhdDuration == kAudioTkhdDuration - kCommonOrigin,
                caseName + ": normalize both tkhd durations in the PlaybackCache copy") ||
        !expect(normalizedInfo.video.leadingEmptyDuration == kVideoLeadOffset &&
                normalizedInfo.audio.leadingEmptyDuration == 0,
                caseName + ": preserve the 63 ms relative A/V start offset") ||
        !expect(qint64(normalizedInfo.audio.editListTotalDuration) -
                    qint64(normalizedInfo.audio.tkhdDuration) == delta,
                caseName + ": preserve the original one-tick edit-list/tkhd rounding delta"))
        return false;

    QByteArray sourceAfter;
    if (!readFile(inputPath, &sourceAfter) || sourceAfter != original)
        return expect(false, caseName + ": leave the original MP4 unchanged");

    return expect(true, caseName + ": source preservation and timeline normalization verified");
}

} // namespace

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    QTemporaryDir temporary;
    if (!temporary.isValid()) {
        qCritical() << "FAIL | unable to create temporary directory";
        return 1;
    }

    const int deltas[] = {-1, 0, 1, -2, 2};
    for (const int delta : deltas) {
        if (!runCase(temporary.path(), delta))
            return 1;
    }

    qInfo() << "SYPLAYER_MP4_EDITLIST_TKHD_ONE_TICK=PASS";
    return 0;
}
