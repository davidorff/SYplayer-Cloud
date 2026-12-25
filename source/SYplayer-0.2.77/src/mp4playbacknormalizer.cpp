#include "mp4playbacknormalizer.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QMap>
#include <QSaveFile>
#include <QStorageInfo>
#include <QVector>
#include <algorithm>
#include <limits>

namespace {
constexpr qint64 kMaximumMoovBytes = 64 * 1024 * 1024;
constexpr quint64 kMaximumTkhdEditListDurationDelta = 1;
constexpr int kMaximumTopLevelBoxes = 2000000;
constexpr qint64 kCopyBufferBytes = 4 * 1024 * 1024;

quint32 readU32(const QByteArray& bytes, int offset) {
    if (offset < 0 || offset > bytes.size() - 4) return 0;
    const auto* p = reinterpret_cast<const uchar*>(bytes.constData() + offset);
    return (quint32(p[0]) << 24) | (quint32(p[1]) << 16) |
           (quint32(p[2]) << 8) | quint32(p[3]);
}
quint64 readU64(const QByteArray& bytes, int offset) {
    return (quint64(readU32(bytes, offset)) << 32) |
           quint64(readU32(bytes, offset + 4));
}
void writeU32(QByteArray* bytes, int offset, quint32 value) {
    if (!bytes || offset < 0 || offset > bytes->size() - 4) return;
    auto* p = reinterpret_cast<uchar*>(bytes->data() + offset);
    p[0] = uchar(value >> 24); p[1] = uchar(value >> 16);
    p[2] = uchar(value >> 8); p[3] = uchar(value);
}
void writeU64(QByteArray* bytes, int offset, quint64 value) {
    writeU32(bytes, offset, quint32(value >> 32));
    writeU32(bytes, offset + 4, quint32(value));
}
struct Box {
    int payload = 0;
    int end = 0;
    int headerSize = 8;
    QByteArray type;
    int offset() const { return payload - headerSize; }
    int size() const { return end - offset(); }
};
bool nextBox(const QByteArray& bytes, int& cursor, int parentEnd, Box* result) {
    if (!result || cursor < 0 || parentEnd > bytes.size() || parentEnd - cursor < 8)
        return false;
    quint64 boxSize = readU32(bytes, cursor);
    const QByteArray type = bytes.mid(cursor + 4, 4);
    int headerSize = 8;
    if (boxSize == 1) {
        if (parentEnd - cursor < 16) return false;
        boxSize = readU64(bytes, cursor + 8);
        headerSize = 16;
    } else if (boxSize == 0) {
        boxSize = quint64(parentEnd - cursor);
    }
    if (boxSize < quint64(headerSize) ||
        boxSize > quint64(parentEnd - cursor) ||
        boxSize > quint64(std::numeric_limits<int>::max()))
        return false;
    result->payload = cursor + headerSize;
    result->end = cursor + int(boxSize);
    result->headerSize = headerSize;
    result->type = type;
    cursor = result->end;
    return true;
}
QVector<Box> childBoxes(const QByteArray& bytes, const Box& parent) {
    QVector<Box> result;
    int cursor = parent.payload;
    while (cursor < parent.end) {
        Box child;
        if (!nextBox(bytes, cursor, parent.end, &child)) break;
        result.push_back(child);
    }
    return result;
}
struct TrackDescriptions {
    quint32 trackId = 0;
    QByteArray handler;
    Box stsd;
    QVector<Box> sizeParents;
    QVector<QByteArray> entries;
};
bool collectTrackDescriptions(const QByteArray& moovBytes,
                              QVector<TrackDescriptions>* tracks) {
    if (!tracks || moovBytes.size() < 8) return false;
    int rootCursor = 0;
    Box root;
    if (!nextBox(moovBytes, rootCursor, moovBytes.size(), &root) ||
        root.type != QByteArrayLiteral("moov")) return false;

    for (const Box& trak : childBoxes(moovBytes, root)) {
        if (trak.type != QByteArrayLiteral("trak")) continue;
        quint32 trackId = 0;
        QByteArray handler;
        Box mdia;
        bool hasMdia = false;
        for (const Box& child : childBoxes(moovBytes, trak)) {
            if (child.type == QByteArrayLiteral("tkhd")) {
                if (child.end - child.payload < 16) continue;
                const quint8 version = quint8(moovBytes.at(child.payload));
                const int idOffset = child.payload + (version == 1 ? 20 : 12);
                if (idOffset <= child.end - 4) trackId = readU32(moovBytes, idOffset);
            } else if (child.type == QByteArrayLiteral("mdia")) {
                mdia = child; hasMdia = true;
            }
        }
        if (!trackId || !hasMdia) continue;
        Box minf;
        bool hasMinf = false;
        for (const Box& child : childBoxes(moovBytes, mdia)) {
            if (child.type == QByteArrayLiteral("hdlr")) {
                const int handlerOffset = child.payload + 8;
                if (handlerOffset <= child.end - 4)
                    handler = moovBytes.mid(handlerOffset, 4);
            } else if (child.type == QByteArrayLiteral("minf")) {
                minf = child; hasMinf = true;
            }
        }
        if (!hasMinf || (handler != QByteArrayLiteral("vide") &&
                         handler != QByteArrayLiteral("soun"))) continue;
        Box stbl;
        bool hasStbl = false;
        for (const Box& child : childBoxes(moovBytes, minf)) {
            if (child.type == QByteArrayLiteral("stbl")) {
                stbl = child; hasStbl = true; break;
            }
        }
        if (!hasStbl) continue;
        Box stsd;
        bool hasStsd = false;
        for (const Box& child : childBoxes(moovBytes, stbl)) {
            if (child.type == QByteArrayLiteral("stsd")) {
                stsd = child; hasStsd = true; break;
            }
        }
        if (!hasStsd || stsd.end - stsd.payload < 8) continue;
        const quint32 entryCount = readU32(moovBytes, stsd.payload + 4);
        if (entryCount == 0 || entryCount > 256) return false;
        int entryCursor = stsd.payload + 8;
        TrackDescriptions item;
        item.trackId = trackId;
        item.handler = handler;
        item.stsd = stsd;
        item.sizeParents = {root, trak, mdia, minf, stbl};
        for (quint32 index = 0; index < entryCount; ++index) {
            Box entry;
            if (!nextBox(moovBytes, entryCursor, stsd.end, &entry)) return false;
            item.entries.push_back(moovBytes.mid(entry.offset(), entry.size()));
        }
        if (entryCursor != stsd.end) return false;
        tracks->push_back(item);
    }
    return !tracks->isEmpty();
}
struct MergedDescriptions {
    QByteArray handler;
    QVector<QByteArray> entries;
};
bool collectMergedDescriptions(const QVector<QByteArray>& moovs,
                               QMap<quint32, MergedDescriptions>* merged,
                               QString* error) {
    if (!merged) return false;
    for (const QByteArray& moov : moovs) {
        QVector<TrackDescriptions> tracks;
        if (!collectTrackDescriptions(moov, &tracks)) {
            if (error) *error = QStringLiteral("An initialization moov has malformed sample descriptions.");
            return false;
        }
        for (const TrackDescriptions& track : tracks) {
            auto it = merged->find(track.trackId);
            if (it == merged->end()) {
                MergedDescriptions value;
                value.handler = track.handler;
                value.entries = track.entries;
                merged->insert(track.trackId, value);
                continue;
            }
            if (it->handler != track.handler) {
                if (error) *error = QStringLiteral("Track handler changed between initialization segments.");
                return false;
            }
            if (it->entries.size() < track.entries.size())
                it->entries.resize(track.entries.size());
            for (int index = 0; index < track.entries.size(); ++index) {
                const QByteArray& candidate = track.entries[index];
                if (it->entries[index].isEmpty()) it->entries[index] = candidate;
                else if (it->entries[index] != candidate) {
                    if (error) {
                        *error = QStringLiteral("Sample-description index %1 conflicts between initialization segments (track %2).")
                            .arg(index + 1).arg(track.trackId);
                    }
                    return false;
                }
            }
        }
    }
    return true;
}
bool increaseBoxSize(QByteArray* bytes, const Box& box, qint64 delta) {
    if (!bytes || delta <= 0) return false;
    const int offset = box.offset();
    if (offset < 0 || offset > bytes->size() - box.headerSize) return false;
    const quint32 size32 = readU32(*bytes, offset);
    if (size32 == 1) {
        const quint64 oldSize = readU64(*bytes, offset + 8);
        if (oldSize > std::numeric_limits<quint64>::max() - quint64(delta)) return false;
        writeU64(bytes, offset + 8, oldSize + quint64(delta));
        return true;
    }
    if (size32 == 0 || quint64(size32) + quint64(delta) >
                       std::numeric_limits<quint32>::max()) return false;
    writeU32(bytes, offset, size32 + quint32(delta));
    return true;
}
struct MoovPatch {
    int offset = 0;
    int oldSize = 0;
    QByteArray replacement;
    QVector<Box> parents;
    int delta = 0;
};
bool buildExpandedFirstMoov(const QVector<QByteArray>& moovBytes,
                            QByteArray* expandedMoov, qint64* totalDelta,
                            QString* diagnostic) {
    if (!expandedMoov || !totalDelta || moovBytes.size() < 2) return false;
    QMap<quint32, MergedDescriptions> merged;
    if (!collectMergedDescriptions(moovBytes, &merged, diagnostic)) return false;
    QVector<TrackDescriptions> firstTracks;
    if (!collectTrackDescriptions(moovBytes.first(), &firstTracks)) {
        if (diagnostic) *diagnostic = QStringLiteral("The first initialization moov has no usable track descriptions.");
        return false;
    }
    QVector<MoovPatch> patches;
    for (const TrackDescriptions& firstTrack : firstTracks) {
        const auto mergedIt = merged.constFind(firstTrack.trackId);
        if (mergedIt == merged.cend()) continue;
        if (mergedIt->handler != firstTrack.handler) {
            if (diagnostic) *diagnostic = QStringLiteral("The first initialization track mapping is inconsistent.");
            return false;
        }
        if (mergedIt->entries.size() <= firstTrack.entries.size()) continue;
        QByteArray replacement = moovBytes.first().mid(
            firstTrack.stsd.offset(), firstTrack.stsd.headerSize + 4);
        QByteArray countBytes(4, char(0));
        writeU32(&countBytes, 0, quint32(mergedIt->entries.size()));
        replacement.append(countBytes);
        for (const QByteArray& entry : mergedIt->entries) {
            if (entry.isEmpty()) {
                if (diagnostic) *diagnostic = QStringLiteral("A sample-description index is missing from all initialization segments.");
                return false;
            }
            replacement.append(entry);
        }
        MoovPatch patch;
        patch.offset = firstTrack.stsd.offset();
        patch.oldSize = firstTrack.stsd.size();
        patch.replacement = replacement;
        patch.parents = firstTrack.sizeParents;
        patch.delta = replacement.size() - patch.oldSize;
        if (patch.delta <= 0) {
            if (diagnostic) *diagnostic = QStringLiteral("Merged sample-description table did not expand as expected.");
            return false;
        }
        patches.push_back(patch);
    }
    if (patches.isEmpty()) {
        *totalDelta = 0;
        *expandedMoov = moovBytes.first();
        return true;
    }
    std::sort(patches.begin(), patches.end(),
              [](const MoovPatch& a, const MoovPatch& b) { return a.offset > b.offset; });
    QByteArray result = moovBytes.first();
    qint64 sumDelta = 0;
    for (const MoovPatch& patch : patches) {
        result.replace(patch.offset, patch.oldSize, patch.replacement);
        for (const Box& parent : patch.parents) {
            if (!increaseBoxSize(&result, parent, patch.delta)) {
                if (diagnostic) *diagnostic = QStringLiteral("A parent MP4 box size cannot be safely expanded.");
                return false;
            }
        }
        sumDelta += patch.delta;
    }
    *expandedMoov = result;
    *totalDelta = sumDelta;
    return true;
}
struct FileBox {
    qint64 offset = 0;
    qint64 size = 0;
    int headerSize = 8;
    QByteArray type;
};
bool readFileBoxHeader(QFile& file, qint64 offset, qint64 fileSize, FileBox* box) {
    if (!box || offset < 0 || fileSize - offset < 8 || !file.seek(offset)) return false;
    const QByteArray header = file.read(8);
    if (header.size() != 8) return false;
    const quint32 size32 = readU32(header, 0);
    quint64 size = size32;
    int headerSize = 8;
    if (size32 == 1) {
        const QByteArray extended = file.read(8);
        if (extended.size() != 8) return false;
        size = readU64(extended, 0);
        headerSize = 16;
    } else if (size32 == 0) size = quint64(fileSize - offset);
    if (size < quint64(headerSize) || size > quint64(fileSize - offset) ||
        size > quint64(std::numeric_limits<qint64>::max())) return false;
    box->offset = offset;
    box->size = qint64(size);
    box->headerSize = headerSize;
    box->type = header.mid(4, 4);
    return true;
}
bool writeAll(QIODevice& destination, const char* data, qint64 size) {
    qint64 written = 0;
    while (written < size) {
        const qint64 count = destination.write(data + written, size - written);
        if (count <= 0) return false;
        written += count;
    }
    return true;
}
bool copyRange(QFile& source, QSaveFile& destination, qint64 length,
               qint64* totalWritten) {
    QByteArray buffer(int(qMin(kCopyBufferBytes, qMax<qint64>(1, length))), Qt::Uninitialized);
    qint64 remaining = length;
    while (remaining > 0) {
        const qint64 wanted = qMin<qint64>(buffer.size(), remaining);
        const qint64 got = source.read(buffer.data(), wanted);
        if (got != wanted || !writeAll(destination, buffer.constData(), got)) return false;
        remaining -= got;
        if (totalWritten) *totalWritten += got;
    }
    return true;
}
QByteArray patchedFreeHeader(QFile& source, const FileBox& freeBox, qint64 newSize) {
    if (!source.seek(freeBox.offset)) return {};
    QByteArray header = source.read(freeBox.headerSize);
    if (header.size() != freeBox.headerSize) return {};
    if (freeBox.headerSize == 8) {
        if (newSize > std::numeric_limits<quint32>::max()) return {};
        writeU32(&header, 0, quint32(newSize));
    } else {
        writeU32(&header, 0, 1);
        writeU64(&header, 8, quint64(newSize));
    }
    return header;
}
QString cacheFilePath(const QFileInfo& info, const QString& cacheDirectory) {
    const QString canonical = info.canonicalFilePath().isEmpty()
        ? info.absoluteFilePath() : info.canonicalFilePath();
    const QString identity = QStringLiteral("fmp4-stsd-v1|%1|%2|%3")
        .arg(canonical).arg(info.size()).arg(info.lastModified().toMSecsSinceEpoch());
    const QByteArray digest = QCryptographicHash::hash(identity.toUtf8(),
                                                       QCryptographicHash::Sha256).toHex();
    return QDir(cacheDirectory).filePath(QString::fromLatin1(digest) + QStringLiteral(".mp4"));
}
} // namespace

QString prepareFragmentedMp4PlaybackPath(const QString& sourcePath,
                                         const QString& cacheDirectory,
                                         bool* normalized,
                                         QString* diagnostic) {
    if (normalized) *normalized = false;
    if (diagnostic) diagnostic->clear();
    const QString suffix = QFileInfo(sourcePath).suffix();
    if (suffix.compare(QStringLiteral("mp4"), Qt::CaseInsensitive) != 0 &&
        suffix.compare(QStringLiteral("m4v"), Qt::CaseInsensitive) != 0 &&
        suffix.compare(QStringLiteral("mov"), Qt::CaseInsensitive) != 0)
        return sourcePath;
    QFileInfo sourceInfo(sourcePath);
    if (!sourceInfo.isFile() || sourceInfo.size() < 32) return sourcePath;
    QFile source(sourcePath);
    if (!source.open(QIODevice::ReadOnly)) {
        if (diagnostic) *diagnostic = QStringLiteral("Unable to open the source MP4 for a read-only compatibility scan.");
        return sourcePath;
    }

    QVector<FileBox> moovBoxes;
    const qint64 fileSize = source.size();
    qint64 offset = 0;
    int boxesScanned = 0;
    while (offset <= fileSize - 8 && boxesScanned++ < kMaximumTopLevelBoxes) {
        FileBox box;
        if (!readFileBoxHeader(source, offset, fileSize, &box)) break;
        if (box.type == QByteArrayLiteral("moov")) moovBoxes.push_back(box);
        offset = box.offset + box.size;
    }
    if (moovBoxes.size() < 2) return sourcePath;
    const FileBox& firstMoov = moovBoxes.first();
    FileBox adjacentFree;
    FileBox candidate;
    if (readFileBoxHeader(source, firstMoov.offset + firstMoov.size, fileSize, &candidate) &&
        candidate.type == QByteArrayLiteral("free"))
        adjacentFree = candidate;
    if (adjacentFree.size == 0) {
        if (diagnostic) *diagnostic = QStringLiteral("Repeated initialization moov boxes need merging, but no adjacent free box permits a no-reflow rewrite.");
        return sourcePath;
    }

    QVector<QByteArray> moovBytes;
    moovBytes.reserve(moovBoxes.size());
    for (const FileBox& box : moovBoxes) {
        if (box.size <= 0 || box.size > kMaximumMoovBytes ||
            box.size > std::numeric_limits<int>::max() || !source.seek(box.offset)) {
            if (diagnostic) *diagnostic = QStringLiteral("An initialization moov is too large or cannot be read safely.");
            return sourcePath;
        }
        const QByteArray bytes = source.read(box.size);
        if (bytes.size() != int(box.size)) {
            if (diagnostic) *diagnostic = QStringLiteral("A repeated initialization moov is truncated.");
            return sourcePath;
        }
        moovBytes.push_back(bytes);
    }
    QByteArray expandedMoov;
    qint64 totalDelta = 0;
    if (!buildExpandedFirstMoov(moovBytes, &expandedMoov, &totalDelta, diagnostic))
        return sourcePath;
    if (totalDelta == 0) return sourcePath;
    if (expandedMoov.size() != firstMoov.size + totalDelta ||
        adjacentFree.size - totalDelta < adjacentFree.headerSize) {
        if (diagnostic) *diagnostic = QStringLiteral("The adjacent free box does not have enough padding for a safe no-reflow rewrite.");
        return sourcePath;
    }

    const QString normalizedPath = cacheFilePath(sourceInfo, cacheDirectory);
    const QFileInfo cachedInfo(normalizedPath);
    if (cachedInfo.isFile()) {
        if (cachedInfo.size() == fileSize) {
            if (normalized) *normalized = true;
            if (diagnostic) *diagnostic = QStringLiteral("Reused a source-keyed MP4 sample-description compatibility copy.");
            return normalizedPath;
        }
        if (diagnostic) *diagnostic = QStringLiteral("A cache file with the expected key has an unexpected size; it was not overwritten.");
        return sourcePath;
    }
    if (!QDir().mkpath(cacheDirectory)) {
        if (diagnostic) *diagnostic = QStringLiteral("Unable to create the per-user MP4 playback cache directory.");
        return sourcePath;
    }
    QStorageInfo storage(cacheDirectory);
    if (storage.isValid() && storage.isReady() && storage.bytesAvailable() > 0 &&
        storage.bytesAvailable() < fileSize + 16 * 1024 * 1024) {
        if (diagnostic) *diagnostic = QStringLiteral("Insufficient free space for a non-destructive MP4 compatibility copy.");
        return sourcePath;
    }
    QLockFile lock(normalizedPath + QStringLiteral(".lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) {
        if (diagnostic) *diagnostic = QStringLiteral("Another SYplayer instance is preparing the same MP4 compatibility copy.");
        return sourcePath;
    }
    const QFileInfo lockedCacheInfo(normalizedPath);
    if (lockedCacheInfo.isFile() && lockedCacheInfo.size() == fileSize) {
        if (normalized) *normalized = true;
        if (diagnostic) *diagnostic = QStringLiteral("Reused a concurrently completed MP4 compatibility copy.");
        return normalizedPath;
    }

    QSaveFile output(normalizedPath);
    output.setDirectWriteFallback(false);
    if (!output.open(QIODevice::WriteOnly)) {
        if (diagnostic) *diagnostic = QStringLiteral("Unable to create the MP4 compatibility cache file: %1").arg(output.errorString());
        return sourcePath;
    }
    qint64 written = 0;
    if (!source.seek(0) ||
        !copyRange(source, output, firstMoov.offset, &written) ||
        !writeAll(output, expandedMoov.constData(), expandedMoov.size())) {
        output.cancelWriting();
        if (diagnostic) *diagnostic = QStringLiteral("Failed to write the expanded first moov.");
        return sourcePath;
    }
    written += expandedMoov.size();

    const qint64 newFreeSize = adjacentFree.size - totalDelta;
    const QByteArray freeHeader = patchedFreeHeader(source, adjacentFree, newFreeSize);
    if (freeHeader.isEmpty() || !writeAll(output, freeHeader.constData(), freeHeader.size())) {
        output.cancelWriting();
        if (diagnostic) *diagnostic = QStringLiteral("Unable to write the adjusted free box header.");
        return sourcePath;
    }
    written += freeHeader.size();
    if (!source.seek(adjacentFree.offset + adjacentFree.headerSize) ||
        !copyRange(source, output, newFreeSize - adjacentFree.headerSize, &written) ||
        !source.seek(adjacentFree.offset + adjacentFree.size) ||
        !copyRange(source, output, fileSize - adjacentFree.offset - adjacentFree.size, &written)) {
        output.cancelWriting();
        if (diagnostic) *diagnostic = QStringLiteral("Failed while copying MP4 fragment and media bytes.");
        return sourcePath;
    }
    const QFileInfo afterCopyInfo(sourcePath);
    if (written != fileSize || afterCopyInfo.size() != sourceInfo.size() ||
        afterCopyInfo.lastModified() != sourceInfo.lastModified()) {
        output.cancelWriting();
        if (diagnostic) *diagnostic = QStringLiteral("The source file changed during compatibility-copy generation; temporary output discarded.");
        return sourcePath;
    }
    if (!output.commit()) {
        if (diagnostic) *diagnostic = QStringLiteral("Unable to commit MP4 compatibility copy: %1").arg(output.errorString());
        return sourcePath;
    }
    if (normalized) *normalized = true;
    if (diagnostic) {
        *diagnostic = QStringLiteral("Created a non-destructive compatibility copy by merging sample descriptions from %1 initialization moov boxes. Fragment and media payload bytes are copied unchanged.")
            .arg(moovBoxes.size());
    }
    return normalizedPath;
}


namespace {
struct TimelineTrackState {
    quint32 timescale = 0;
    quint32 defaultSampleDuration = 0;
    QByteArray handler;
    bool hasDecodeEnd = false;
    quint64 lastDecodeEnd = 0;
    quint64 accumulatedOffset = 0;
};

struct TimelineTfdtPatch {
    qint64 offset = 0;
    int width = 0;
    quint64 value = 0;
};

bool parseTimelineTrackMetadata(const QByteArray& moovBytes,
                                QMap<quint32, TimelineTrackState>* tracks,
                                QString* error) {
    if (!tracks || moovBytes.size() < 8) return false;
    int rootCursor = 0;
    Box root;
    if (!nextBox(moovBytes, rootCursor, moovBytes.size(), &root) ||
        root.type != QByteArrayLiteral("moov"))
        return false;

    for (const Box& child : childBoxes(moovBytes, root)) {
        if (child.type == QByteArrayLiteral("trak")) {
            quint32 trackId = 0;
            quint32 timescale = 0;
            QByteArray handler;
            Box mdia;
            bool hasMdia = false;

            for (const Box& trakChild : childBoxes(moovBytes, child)) {
                if (trakChild.type == QByteArrayLiteral("tkhd")) {
                    if (trakChild.end - trakChild.payload < 16) continue;
                    const quint8 version = quint8(moovBytes.at(trakChild.payload));
                    const int idOffset = trakChild.payload + (version == 1 ? 20 : 12);
                    if (idOffset <= trakChild.end - 4)
                        trackId = readU32(moovBytes, idOffset);
                } else if (trakChild.type == QByteArrayLiteral("mdia")) {
                    mdia = trakChild;
                    hasMdia = true;
                }
            }
            if (!trackId || !hasMdia) continue;

            for (const Box& mediaChild : childBoxes(moovBytes, mdia)) {
                if (mediaChild.type == QByteArrayLiteral("mdhd")) {
                    if (mediaChild.end - mediaChild.payload < 16) continue;
                    const quint8 version = quint8(moovBytes.at(mediaChild.payload));
                    const int scaleOffset = mediaChild.payload + (version == 1 ? 20 : 12);
                    if (scaleOffset <= mediaChild.end - 4)
                        timescale = readU32(moovBytes, scaleOffset);
                } else if (mediaChild.type == QByteArrayLiteral("hdlr")) {
                    const int handlerOffset = mediaChild.payload + 8;
                    if (handlerOffset <= mediaChild.end - 4)
                        handler = moovBytes.mid(handlerOffset, 4);
                }
            }

            if (!timescale ||
                (handler != QByteArrayLiteral("vide") &&
                 handler != QByteArrayLiteral("soun")))
                continue;

            auto it = tracks->find(trackId);
            if (it == tracks->end()) {
                TimelineTrackState state;
                state.timescale = timescale;
                state.handler = handler;
                tracks->insert(trackId, state);
            } else if (it->timescale != timescale || it->handler != handler) {
                if (error)
                    *error = QStringLiteral("Track ID %1 changes timescale or media handler between initialization boxes.")
                        .arg(trackId);
                return false;
            }
        } else if (child.type == QByteArrayLiteral("mvex")) {
            for (const Box& mvexChild : childBoxes(moovBytes, child)) {
                if (mvexChild.type != QByteArrayLiteral("trex") ||
                    mvexChild.end - mvexChild.payload < 24)
                    continue;
                const quint32 trackId = readU32(moovBytes, mvexChild.payload + 4);
                const quint32 defaultDuration = readU32(moovBytes, mvexChild.payload + 12);
                auto it = tracks->find(trackId);
                if (it != tracks->end() && defaultDuration != 0) {
                    if (it->defaultSampleDuration == 0)
                        it->defaultSampleDuration = defaultDuration;
                    else if (it->defaultSampleDuration != defaultDuration)
                        it->defaultSampleDuration = 0; // tfhd/trun must define durations explicitly.
                }
            }
        }
    }
    return !tracks->isEmpty();
}

bool buildTimelineTfdtPatches(QFile& source, const QVector<FileBox>& moofBoxes,
                              const QMap<quint32, TimelineTrackState>& metadata,
                              QVector<TimelineTfdtPatch>* patches,
                              int* resetCount, QString* diagnostic) {
    if (!patches || !resetCount) return false;
    QMap<quint32, TimelineTrackState> states = metadata;
    *resetCount = 0;

    for (const FileBox& fileMoof : moofBoxes) {
        if (fileMoof.size <= 0 || fileMoof.size > kMaximumMoovBytes ||
            fileMoof.size > std::numeric_limits<int>::max() ||
            !source.seek(fileMoof.offset)) {
            if (diagnostic) *diagnostic = QStringLiteral("A movie fragment is too large or cannot be read safely.");
            return false;
        }
        const QByteArray moofBytes = source.read(fileMoof.size);
        if (moofBytes.size() != int(fileMoof.size)) {
            if (diagnostic) *diagnostic = QStringLiteral("A movie fragment is truncated.");
            return false;
        }

        int rootCursor = 0;
        Box root;
        if (!nextBox(moofBytes, rootCursor, moofBytes.size(), &root) ||
            root.type != QByteArrayLiteral("moof")) {
            if (diagnostic) *diagnostic = QStringLiteral("A top-level moof box has an invalid structure.");
            return false;
        }

        for (const Box& traf : childBoxes(moofBytes, root)) {
            if (traf.type != QByteArrayLiteral("traf")) continue;

            quint32 trackId = 0;
            quint32 tfhdDefaultDuration = 0;
            quint64 rawDecodeStart = 0;
            bool hasDecodeTime = false;
            qint64 tfdtValueOffset = -1;
            int tfdtWidth = 0;
            QVector<Box> truns;

            for (const Box& trafChild : childBoxes(moofBytes, traf)) {
                if (trafChild.type == QByteArrayLiteral("tfhd")) {
                    if (trafChild.end - trafChild.payload < 8) continue;
                    const quint32 flags =
                        (quint32(quint8(moofBytes.at(trafChild.payload + 1))) << 16) |
                        (quint32(quint8(moofBytes.at(trafChild.payload + 2))) << 8) |
                        quint32(quint8(moofBytes.at(trafChild.payload + 3)));
                    trackId = readU32(moofBytes, trafChild.payload + 4);
                    int optional = trafChild.payload + 8;
                    if (flags & 0x000001) optional += 8; // base_data_offset
                    if (flags & 0x000002) optional += 4; // sample_description_index
                    if (flags & 0x000008) {              // default_sample_duration
                        if (optional > trafChild.end - 4) {
                            if (diagnostic) *diagnostic = QStringLiteral("A tfhd default sample duration is truncated.");
                            return false;
                        }
                        tfhdDefaultDuration = readU32(moofBytes, optional);
                    }
                } else if (trafChild.type == QByteArrayLiteral("tfdt")) {
                    if (trafChild.end - trafChild.payload < 8) continue;
                    const quint8 version = quint8(moofBytes.at(trafChild.payload));
                    if (version == 1) {
                        if (trafChild.end - trafChild.payload < 12) continue;
                        rawDecodeStart = readU64(moofBytes, trafChild.payload + 4);
                        tfdtWidth = 8;
                    } else if (version == 0) {
                        rawDecodeStart = readU32(moofBytes, trafChild.payload + 4);
                        tfdtWidth = 4;
                    } else {
                        if (diagnostic) *diagnostic = QStringLiteral("An unsupported tfdt version was encountered.");
                        return false;
                    }
                    tfdtValueOffset = fileMoof.offset + trafChild.payload + 4;
                    hasDecodeTime = true;
                } else if (trafChild.type == QByteArrayLiteral("trun")) {
                    truns.push_back(trafChild);
                }
            }

            auto stateIt = states.find(trackId);
            if (stateIt == states.end() || !hasDecodeTime) continue;
            quint32 defaultDuration = tfhdDefaultDuration;
            if (defaultDuration == 0)
                defaultDuration = stateIt->defaultSampleDuration;

            quint64 fragmentDuration = 0;
            quint32 sampleCountTotal = 0;
            for (const Box& trun : truns) {
                if (trun.end - trun.payload < 8) {
                    if (diagnostic) *diagnostic = QStringLiteral("A trun box is truncated.");
                    return false;
                }
                const quint32 flags =
                    (quint32(quint8(moofBytes.at(trun.payload + 1))) << 16) |
                    (quint32(quint8(moofBytes.at(trun.payload + 2))) << 8) |
                    quint32(quint8(moofBytes.at(trun.payload + 3)));
                const quint32 sampleCount = readU32(moofBytes, trun.payload + 4);
                if (sampleCount > 1000000 ||
                    sampleCountTotal > 1000000 - sampleCount) {
                    if (diagnostic) *diagnostic = QStringLiteral("A trun sample count exceeds the safety limit.");
                    return false;
                }
                sampleCountTotal += sampleCount;
                int sampleCursor = trun.payload + 8;
                if (flags & 0x000001) sampleCursor += 4; // data_offset
                if (flags & 0x000004) sampleCursor += 4; // first_sample_flags
                if (sampleCursor > trun.end) {
                    if (diagnostic) *diagnostic = QStringLiteral("A trun optional header is truncated.");
                    return false;
                }

                for (quint32 sample = 0; sample < sampleCount; ++sample) {
                    quint32 duration = defaultDuration;
                    if (flags & 0x000100) {
                        if (sampleCursor > trun.end - 4) {
                            if (diagnostic) *diagnostic = QStringLiteral("A trun sample duration is truncated.");
                            return false;
                        }
                        duration = readU32(moofBytes, sampleCursor);
                        sampleCursor += 4;
                    }
                    if (flags & 0x000200) sampleCursor += 4; // sample_size
                    if (flags & 0x000400) sampleCursor += 4; // sample_flags
                    if (flags & 0x000800) sampleCursor += 4; // composition_time_offset
                    if (sampleCursor > trun.end) {
                        if (diagnostic) *diagnostic = QStringLiteral("A trun sample entry is truncated.");
                        return false;
                    }
                    if (duration == 0 ||
                        fragmentDuration > std::numeric_limits<quint64>::max() - duration) {
                        if (diagnostic) *diagnostic = QStringLiteral("Sample durations are unavailable or overflow the decode-time range.");
                        return false;
                    }
                    fragmentDuration += duration;
                }
            }
            if (sampleCountTotal == 0 || fragmentDuration == 0)
                continue;

            TimelineTrackState& state = stateIt.value();
            if (state.accumulatedOffset >
                std::numeric_limits<quint64>::max() - rawDecodeStart) {
                if (diagnostic) *diagnostic = QStringLiteral("An adjusted fragment decode timestamp would overflow.");
                return false;
            }
            quint64 adjustedDecodeStart = rawDecodeStart + state.accumulatedOffset;
            const quint64 tolerance = qMax<quint64>(1, state.timescale / 2);
            if (state.hasDecodeEnd && adjustedDecodeStart < state.lastDecodeEnd &&
                state.lastDecodeEnd - adjustedDecodeStart > tolerance) {
                const quint64 correction = state.lastDecodeEnd - adjustedDecodeStart;
                if (state.accumulatedOffset >
                    std::numeric_limits<quint64>::max() - correction) {
                    if (diagnostic) *diagnostic = QStringLiteral("A timestamp epoch correction would overflow.");
                    return false;
                }
                state.accumulatedOffset += correction;
                adjustedDecodeStart = rawDecodeStart + state.accumulatedOffset;
                ++(*resetCount);
            }

            if (state.accumulatedOffset > 0) {
                if (tfdtValueOffset < 0 ||
                    (tfdtWidth == 4 && adjustedDecodeStart > std::numeric_limits<quint32>::max())) {
                    if (diagnostic) *diagnostic = QStringLiteral("The corrected tfdt cannot be represented without changing box size.");
                    return false;
                }
                patches->push_back({tfdtValueOffset, tfdtWidth, adjustedDecodeStart});
            }

            if (fragmentDuration >
                std::numeric_limits<quint64>::max() - adjustedDecodeStart) {
                if (diagnostic) *diagnostic = QStringLiteral("A fragment decode end would overflow.");
                return false;
            }
            const quint64 adjustedDecodeEnd = adjustedDecodeStart + fragmentDuration;
            if (!state.hasDecodeEnd || adjustedDecodeEnd > state.lastDecodeEnd)
                state.lastDecodeEnd = adjustedDecodeEnd;
            state.hasDecodeEnd = true;
        }
    }
    return true;
}

QByteArray encodeBigEndianValue(quint64 value, int width) {
    QByteArray bytes(width, Qt::Uninitialized);
    for (int i = 0; i < width; ++i)
        bytes[i] = char((value >> ((width - i - 1) * 8)) & 0xff);
    return bytes;
}
} // namespace

QString prepareFragmentedMp4TimestampPlaybackPath(const QString& sourcePath,
                                                  const QString& cacheDirectory,
                                                  bool* normalized,
                                                  int* repairedFragmentCount,
                                                  QString* diagnostic) {
    if (normalized) *normalized = false;
    if (repairedFragmentCount) *repairedFragmentCount = 0;
    if (diagnostic) diagnostic->clear();

    const QString suffix = QFileInfo(sourcePath).suffix();
    if (suffix.compare(QStringLiteral("mp4"), Qt::CaseInsensitive) != 0 &&
        suffix.compare(QStringLiteral("m4v"), Qt::CaseInsensitive) != 0 &&
        suffix.compare(QStringLiteral("mov"), Qt::CaseInsensitive) != 0)
        return sourcePath;

    const QFileInfo sourceInfo(sourcePath);
    if (!sourceInfo.isFile() || sourceInfo.size() < 32)
        return sourcePath;

    QFile source(sourcePath);
    if (!source.open(QIODevice::ReadOnly)) {
        if (diagnostic) *diagnostic = QStringLiteral("Unable to open the MP4 for a read-only decode-timestamp scan.");
        return sourcePath;
    }

    const qint64 fileSize = source.size();
    QVector<QByteArray> moovBytes;
    QVector<FileBox> moofBoxes;
    qint64 offset = 0;
    int boxesScanned = 0;
    while (offset <= fileSize - 8 && boxesScanned++ < kMaximumTopLevelBoxes) {
        FileBox box;
        if (!readFileBoxHeader(source, offset, fileSize, &box)) {
            if (diagnostic) *diagnostic = QStringLiteral("The top-level MP4 box sequence is invalid; the original will be used.");
            return sourcePath;
        }
        if (box.type == QByteArrayLiteral("moov")) {
            if (box.size <= 0 || box.size > kMaximumMoovBytes ||
                box.size > std::numeric_limits<int>::max() || !source.seek(box.offset)) {
                if (diagnostic) *diagnostic = QStringLiteral("An initialization moov is too large or cannot be read safely.");
                return sourcePath;
            }
            const QByteArray bytes = source.read(box.size);
            if (bytes.size() != int(box.size)) {
                if (diagnostic) *diagnostic = QStringLiteral("An initialization moov is truncated.");
                return sourcePath;
            }
            moovBytes.push_back(bytes);
        } else if (box.type == QByteArrayLiteral("moof")) {
            moofBoxes.push_back(box);
        }
        offset = box.offset + box.size;
    }
    if (offset != fileSize || moovBytes.isEmpty() || moofBoxes.isEmpty())
        return sourcePath;

    QMap<quint32, TimelineTrackState> metadata;
    for (const QByteArray& bytes : moovBytes) {
        if (!parseTimelineTrackMetadata(bytes, &metadata, diagnostic))
            return sourcePath;
    }

    QVector<TimelineTfdtPatch> patches;
    int resetCount = 0;
    if (!buildTimelineTfdtPatches(source, moofBoxes, metadata,
                                  &patches, &resetCount, diagnostic))
        return sourcePath;
    if (resetCount == 0 || patches.isEmpty())
        return sourcePath;

    std::sort(patches.begin(), patches.end(),
              [](const TimelineTfdtPatch& left, const TimelineTfdtPatch& right) {
                  return left.offset < right.offset;
              });
    for (int i = 1; i < patches.size(); ++i) {
        if (patches[i].offset < patches[i - 1].offset + patches[i - 1].width) {
            if (diagnostic) *diagnostic = QStringLiteral("Timestamp repair fields overlap; no compatibility copy was created.");
            return sourcePath;
        }
    }

    const QString canonical = sourceInfo.canonicalFilePath().isEmpty()
        ? sourceInfo.absoluteFilePath() : sourceInfo.canonicalFilePath();
    const QString identity = QStringLiteral("fmp4-monotonic-tfdt-v1|%1|%2|%3")
        .arg(canonical).arg(sourceInfo.size()).arg(sourceInfo.lastModified().toMSecsSinceEpoch());
    const QByteArray digest = QCryptographicHash::hash(identity.toUtf8(),
                                                       QCryptographicHash::Sha256).toHex();
    const QString normalizedPath = QDir(cacheDirectory).filePath(
        QString::fromLatin1(digest) + QStringLiteral(".mp4"));

    const auto cachedCopyMatches = [&patches, fileSize](const QString& path) {
        QFile cached(path);
        if (!cached.open(QIODevice::ReadOnly) || cached.size() != fileSize)
            return false;
        for (const TimelineTfdtPatch& patch : patches) {
            if (!cached.seek(patch.offset)) return false;
            const QByteArray bytes = cached.read(patch.width);
            if (bytes.size() != patch.width) return false;
            quint64 value = 0;
            for (const char byte : bytes)
                value = (value << 8) | quint8(byte);
            if (value != patch.value) return false;
        }
        return true;
    };

    const QFileInfo cachedInfo(normalizedPath);
    if (cachedInfo.isFile()) {
        if (cachedCopyMatches(normalizedPath)) {
            if (normalized) *normalized = true;
            if (repairedFragmentCount) *repairedFragmentCount = patches.size();
            if (diagnostic) {
                *diagnostic = QStringLiteral("Reused a verified cache copy with %1 monotonic tfdt corrections.")
                    .arg(patches.size());
            }
            return normalizedPath;
        }
        if (diagnostic) *diagnostic = QStringLiteral("A cache file with the expected identity exists but does not match the required timestamp patches; it was not overwritten.");
        return sourcePath;
    }

    if (!QDir().mkpath(cacheDirectory)) {
        if (diagnostic) *diagnostic = QStringLiteral("Unable to create the MP4 playback cache directory.");
        return sourcePath;
    }
    const QStorageInfo storage(cacheDirectory);
    if (storage.isValid() && storage.isReady() && storage.bytesAvailable() > 0 &&
        storage.bytesAvailable() < fileSize + 16 * 1024 * 1024) {
        if (diagnostic) *diagnostic = QStringLiteral("Insufficient free space for a non-destructive timestamp-compatible copy.");
        return sourcePath;
    }

    QLockFile lock(normalizedPath + QStringLiteral(".lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) {
        if (diagnostic) *diagnostic = QStringLiteral("Another SYplayer instance is preparing the same timestamp-compatible copy.");
        return sourcePath;
    }
    if (QFileInfo::exists(normalizedPath)) {
        if (cachedCopyMatches(normalizedPath)) {
            if (normalized) *normalized = true;
            if (repairedFragmentCount) *repairedFragmentCount = patches.size();
            if (diagnostic) *diagnostic = QStringLiteral("Reused a concurrently completed timestamp-compatible copy.");
            return normalizedPath;
        }
        if (diagnostic) *diagnostic = QStringLiteral("A concurrently created cache file failed timestamp verification; it was not overwritten.");
        return sourcePath;
    }

    QSaveFile output(normalizedPath);
    output.setDirectWriteFallback(false);
    if (!output.open(QIODevice::WriteOnly)) {
        if (diagnostic) *diagnostic = QStringLiteral("Unable to create the timestamp-compatible cache file: %1")
            .arg(output.errorString());
        return sourcePath;
    }

    qint64 sourceCursor = 0;
    qint64 written = 0;
    for (const TimelineTfdtPatch& patch : patches) {
        if (patch.offset < sourceCursor ||
            !source.seek(sourceCursor) ||
            !copyRange(source, output, patch.offset - sourceCursor, &written)) {
            output.cancelWriting();
            if (diagnostic) *diagnostic = QStringLiteral("Failed while copying the MP4 bytes preceding a timestamp patch.");
            return sourcePath;
        }
        const QByteArray encoded = encodeBigEndianValue(patch.value, patch.width);
        if (encoded.size() != patch.width ||
            !writeAll(output, encoded.constData(), encoded.size()) ||
            !source.seek(patch.offset + patch.width)) {
            output.cancelWriting();
            if (diagnostic) *diagnostic = QStringLiteral("Failed while writing a corrected tfdt field.");
            return sourcePath;
        }
        written += encoded.size();
        sourceCursor = patch.offset + patch.width;
    }
    if (!source.seek(sourceCursor) ||
        !copyRange(source, output, fileSize - sourceCursor, &written)) {
        output.cancelWriting();
        if (diagnostic) *diagnostic = QStringLiteral("Failed while copying the remaining MP4 bytes.");
        return sourcePath;
    }

    const QFileInfo afterCopyInfo(sourcePath);
    if (written != fileSize || afterCopyInfo.size() != sourceInfo.size() ||
        afterCopyInfo.lastModified() != sourceInfo.lastModified()) {
        output.cancelWriting();
        if (diagnostic) *diagnostic = QStringLiteral("The source file changed during timestamp repair; the temporary copy was discarded.");
        return sourcePath;
    }
    if (!output.commit()) {
        if (diagnostic) *diagnostic = QStringLiteral("Unable to commit the timestamp-compatible copy: %1")
            .arg(output.errorString());
        return sourcePath;
    }
    if (!cachedCopyMatches(normalizedPath)) {
        QFile::remove(normalizedPath);
        if (diagnostic) *diagnostic = QStringLiteral("The completed timestamp-compatible copy failed verification and was removed.");
        return sourcePath;
    }

    if (normalized) *normalized = true;
    if (repairedFragmentCount) *repairedFragmentCount = patches.size();
    if (diagnostic) {
        *diagnostic = QStringLiteral(
            "Created a non-destructive copy with %1 tfdt fields adjusted across %2 backward timestamp reset(s). Sample payloads, mdat bytes, and file size are unchanged.")
            .arg(patches.size()).arg(resetCount);
    }
    return normalizedPath;
}


namespace {
struct EditListEntryPatchInfo {
    qint64 durationOffset = 0;
    quint64 duration = 0;
    qint64 mediaTime = 0;
    int width = 0;
    qint16 rateInteger = 0;
    qint16 rateFraction = 0;
};

struct EditListTrackInfo {
    qint64 tkhdDurationOffset = 0;
    int tkhdDurationWidth = 0;
    quint64 tkhdDuration = 0;
    quint64 leadingEmptyDuration = 0;
    QVector<EditListEntryPatchInfo> entries;
};

struct Mp4TimelineFieldPatch {
    qint64 offset = 0;
    int width = 0;
    quint64 value = 0;
};

quint64 readUnsignedField(const QByteArray& bytes, int offset, int width) {
    if (width == 4) return readU32(bytes, offset);
    if (width == 8) return readU64(bytes, offset);
    return 0;
}

qint64 readSignedField(const QByteArray& bytes, int offset, int width) {
    if (width == 4)
        return qint64(static_cast<qint32>(readU32(bytes, offset)));
    if (width == 8)
        return static_cast<qint64>(readU64(bytes, offset));
    return 0;
}

qint16 readSigned16(const QByteArray& bytes, int offset) {
    if (offset < 0 || offset > bytes.size() - 2) return 0;
    const quint16 value = (quint16(quint8(bytes.at(offset))) << 8) |
                           quint16(quint8(bytes.at(offset + 1)));
    return static_cast<qint16>(value);
}

bool parseMp4EditListOrigin(const QByteArray& moovBytes,
                            quint32* movieTimescale,
                            quint64* movieDuration,
                            qint64* movieDurationOffset,
                            int* movieDurationWidth,
                            QVector<EditListTrackInfo>* tracks,
                            QString* diagnostic) {
    if (!movieTimescale || !movieDuration || !movieDurationOffset ||
        !movieDurationWidth || !tracks || moovBytes.size() < 8)
        return false;

    int rootCursor = 0;
    Box root;
    if (!nextBox(moovBytes, rootCursor, moovBytes.size(), &root) ||
        root.type != QByteArrayLiteral("moov")) {
        if (diagnostic) *diagnostic = QStringLiteral("The MP4 moov box is malformed.");
        return false;
    }

    bool hasMovieHeader = false;
    bool hasEnabledAudioOrVideo = false;
    for (const Box& child : childBoxes(moovBytes, root)) {
        if (child.type == QByteArrayLiteral("mvhd")) {
            if (hasMovieHeader || child.end - child.payload < 20) {
                if (diagnostic) *diagnostic = QStringLiteral("The MP4 has an ambiguous or truncated mvhd box.");
                return false;
            }
            const quint8 version = quint8(moovBytes.at(child.payload));
            if (version == 0) {
                *movieTimescale = readU32(moovBytes, child.payload + 12);
                *movieDuration = readU32(moovBytes, child.payload + 16);
                *movieDurationOffset = child.payload + 16;
                *movieDurationWidth = 4;
            } else if (version == 1) {
                if (child.end - child.payload < 32) {
                    if (diagnostic) *diagnostic = QStringLiteral("The version-1 mvhd box is truncated.");
                    return false;
                }
                *movieTimescale = readU32(moovBytes, child.payload + 20);
                *movieDuration = readU64(moovBytes, child.payload + 24);
                *movieDurationOffset = child.payload + 24;
                *movieDurationWidth = 8;
            } else {
                if (diagnostic) *diagnostic = QStringLiteral("The MP4 uses an unsupported mvhd version.");
                return false;
            }
            hasMovieHeader = true;
        } else if (child.type == QByteArrayLiteral("mvex")) {
            if (diagnostic) *diagnostic = QStringLiteral("Fragmented MP4 is handled by the separate tfdt timeline path.");
            return false;
        } else if (child.type == QByteArrayLiteral("trak")) {
            Box tkhd;
            Box edts;
            Box mdia;
            bool hasTkhd = false;
            bool hasEdts = false;
            bool hasMdia = false;
            for (const Box& trackChild : childBoxes(moovBytes, child)) {
                if (trackChild.type == QByteArrayLiteral("tkhd")) {
                    if (hasTkhd) {
                        if (diagnostic) *diagnostic = QStringLiteral("A track contains multiple tkhd boxes.");
                        return false;
                    }
                    tkhd = trackChild;
                    hasTkhd = true;
                } else if (trackChild.type == QByteArrayLiteral("edts")) {
                    if (hasEdts) {
                        if (diagnostic) *diagnostic = QStringLiteral("A track contains multiple edit-list containers.");
                        return false;
                    }
                    edts = trackChild;
                    hasEdts = true;
                } else if (trackChild.type == QByteArrayLiteral("mdia")) {
                    mdia = trackChild;
                    hasMdia = true;
                }
            }
            if (!hasTkhd || !hasMdia) {
                if (diagnostic) *diagnostic = QStringLiteral("A timed MP4 track is missing tkhd or mdia metadata.");
                return false;
            }
            if (tkhd.end - tkhd.payload < 24) {
                if (diagnostic) *diagnostic = QStringLiteral("A track's tkhd box is truncated.");
                return false;
            }

            const quint8 tkhdVersion = quint8(moovBytes.at(tkhd.payload));
            const quint32 tkhdFlags =
                (quint32(quint8(moovBytes.at(tkhd.payload + 1))) << 16) |
                (quint32(quint8(moovBytes.at(tkhd.payload + 2))) << 8) |
                quint32(quint8(moovBytes.at(tkhd.payload + 3)));
            if ((tkhdFlags & 0x000001) == 0) continue; // Disabled tracks do not define presentation origin.

            EditListTrackInfo track;
            if (tkhdVersion == 0) {
                track.tkhdDurationOffset = tkhd.payload + 20;
                track.tkhdDurationWidth = 4;
            } else if (tkhdVersion == 1) {
                if (tkhd.end - tkhd.payload < 36) {
                    if (diagnostic) *diagnostic = QStringLiteral("A version-1 tkhd box is truncated.");
                    return false;
                }
                track.tkhdDurationOffset = tkhd.payload + 28;
                track.tkhdDurationWidth = 8;
            } else {
                if (diagnostic) *diagnostic = QStringLiteral("A track uses an unsupported tkhd version.");
                return false;
            }
            track.tkhdDuration = readUnsignedField(
                moovBytes, int(track.tkhdDurationOffset), track.tkhdDurationWidth);
            if (track.tkhdDuration == 0) continue;

            QByteArray handler;
            for (const Box& mediaChild : childBoxes(moovBytes, mdia)) {
                if (mediaChild.type == QByteArrayLiteral("hdlr")) {
                    const int handlerOffset = mediaChild.payload + 8;
                    if (handlerOffset > mediaChild.end - 4) {
                        if (diagnostic) *diagnostic = QStringLiteral("A track handler box is truncated.");
                        return false;
                    }
                    handler = moovBytes.mid(handlerOffset, 4);
                    break;
                }
            }
            if (handler.isEmpty()) {
                if (diagnostic) *diagnostic = QStringLiteral("An enabled timed track has no usable media handler.");
                return false;
            }
            if (handler == QByteArrayLiteral("vide") ||
                handler == QByteArrayLiteral("soun"))
                hasEnabledAudioOrVideo = true;

            if (!hasEdts) {
                if (diagnostic) *diagnostic = QStringLiteral("An enabled timed track has no edit list; a shared timeline shift would be unsafe.");
                return false;
            }
            Box elst;
            bool hasElst = false;
            for (const Box& editChild : childBoxes(moovBytes, edts)) {
                if (editChild.type == QByteArrayLiteral("elst")) {
                    if (hasElst) {
                        if (diagnostic) *diagnostic = QStringLiteral("A track contains multiple elst boxes.");
                        return false;
                    }
                    elst = editChild;
                    hasElst = true;
                }
            }
            if (!hasElst || elst.end - elst.payload < 8) {
                if (diagnostic) *diagnostic = QStringLiteral("An enabled timed track has no valid elst box.");
                return false;
            }

            const quint8 elstVersion = quint8(moovBytes.at(elst.payload));
            const int width = elstVersion == 0 ? 4 : (elstVersion == 1 ? 8 : 0);
            if (width == 0) {
                if (diagnostic) *diagnostic = QStringLiteral("A track uses an unsupported elst version.");
                return false;
            }
            const quint32 entryCount = readU32(moovBytes, elst.payload + 4);
            const int entrySize = width * 2 + 4;
            if (entryCount == 0 || entryCount > 65536 ||
                quint64(entryCount) * quint64(entrySize) !=
                    quint64(elst.end - (elst.payload + 8))) {
                if (diagnostic) *diagnostic = QStringLiteral("An edit list has an invalid entry count or truncated entries.");
                return false;
            }

            quint64 totalEditDuration = 0;
            int entryCursor = elst.payload + 8;
            bool stillLeadingEmpty = true;
            for (quint32 index = 0; index < entryCount; ++index) {
                EditListEntryPatchInfo entry;
                entry.durationOffset = entryCursor;
                entry.width = width;
                entry.duration = readUnsignedField(moovBytes, entryCursor, width);
                entry.mediaTime = readSignedField(moovBytes, entryCursor + width, width);
                entry.rateInteger = readSigned16(moovBytes, entryCursor + width * 2);
                entry.rateFraction = readSigned16(moovBytes, entryCursor + width * 2 + 2);
                if (totalEditDuration > std::numeric_limits<quint64>::max() - entry.duration) {
                    if (diagnostic) *diagnostic = QStringLiteral("Edit-list durations overflow the movie timeline.");
                    return false;
                }
                totalEditDuration += entry.duration;
                if (stillLeadingEmpty && entry.mediaTime == -1) {
                    if (entry.rateInteger != 1 || entry.rateFraction != 0) {
                        if (diagnostic) *diagnostic = QStringLiteral("A leading empty edit uses a non-unit playback rate.");
                        return false;
                    }
                    if (track.leadingEmptyDuration >
                        std::numeric_limits<quint64>::max() - entry.duration) {
                        if (diagnostic) *diagnostic = QStringLiteral("The leading empty-edit duration overflows.");
                        return false;
                    }
                    track.leadingEmptyDuration += entry.duration;
                } else {
                    stillLeadingEmpty = false;
                }
                track.entries.push_back(entry);
                entryCursor += entrySize;
            }
            const quint64 durationDifference =
                totalEditDuration >= track.tkhdDuration
                    ? totalEditDuration - track.tkhdDuration
                    : track.tkhdDuration - totalEditDuration;
            if (durationDifference > kMaximumTkhdEditListDurationDelta) {
                if (diagnostic) {
                    *diagnostic = QStringLiteral(
                        "The tkhd duration and edit-list duration differ by %1 movie-timescale tick(s); only a one-tick rounding delta is accepted.")
                        .arg(QString::number(durationDifference));
                }
                return false;
            }
            tracks->push_back(track);
        }
    }

    if (!hasMovieHeader || *movieTimescale == 0 || *movieDuration == 0 ||
        tracks->isEmpty()) {
        if (diagnostic) *diagnostic = QStringLiteral("The MP4 movie header or timed tracks are unavailable.");
        return false;
    }

    quint64 longestTrackDuration = 0;
    for (const EditListTrackInfo& track : *tracks) {
        longestTrackDuration = qMax(longestTrackDuration, track.tkhdDuration);
    }
    if (*movieDuration < longestTrackDuration ||
        *movieDuration - longestTrackDuration > qMax<quint32>(1, *movieTimescale / 100)) {
        if (diagnostic) *diagnostic = QStringLiteral("The movie duration is not consistent with its enabled track durations.");
        return false;
    }
    if (!hasEnabledAudioOrVideo) {
        if (diagnostic) *diagnostic = QStringLiteral("No enabled audio or video track was found.");
        return false;
    }
    return true;
}
} // namespace

QString prepareMp4EditListOriginPlaybackPath(const QString& sourcePath,
                                             const QString& cacheDirectory,
                                             bool* normalized,
                                             QString* diagnostic) {
    if (normalized) *normalized = false;
    if (diagnostic) diagnostic->clear();

    const QString suffix = QFileInfo(sourcePath).suffix();
    if (suffix.compare(QStringLiteral("mp4"), Qt::CaseInsensitive) != 0 &&
        suffix.compare(QStringLiteral("m4v"), Qt::CaseInsensitive) != 0 &&
        suffix.compare(QStringLiteral("mov"), Qt::CaseInsensitive) != 0)
        return sourcePath;

    const QFileInfo sourceInfo(sourcePath);
    if (!sourceInfo.isFile() || sourceInfo.size() < 32)
        return sourcePath;

    QFile source(sourcePath);
    if (!source.open(QIODevice::ReadOnly)) {
        if (diagnostic) *diagnostic = QStringLiteral("Unable to open the MP4 for a read-only edit-list timeline scan.");
        return sourcePath;
    }

    const qint64 fileSize = source.size();
    QVector<FileBox> moovBoxes;
    bool hasMoof = false;
    qint64 offset = 0;
    int boxesScanned = 0;
    while (offset <= fileSize - 8 && boxesScanned++ < kMaximumTopLevelBoxes) {
        FileBox box;
        if (!readFileBoxHeader(source, offset, fileSize, &box)) {
            if (diagnostic) *diagnostic = QStringLiteral("The top-level MP4 box sequence is invalid; the original will be used.");
            return sourcePath;
        }
        if (box.type == QByteArrayLiteral("moov"))
            moovBoxes.push_back(box);
        else if (box.type == QByteArrayLiteral("moof"))
            hasMoof = true;
        offset = box.offset + box.size;
    }
    if (offset != fileSize || hasMoof || moovBoxes.size() != 1)
        return sourcePath;

    const FileBox& moovBox = moovBoxes.first();
    if (moovBox.size <= 0 || moovBox.size > kMaximumMoovBytes ||
        moovBox.size > std::numeric_limits<int>::max() ||
        !source.seek(moovBox.offset)) {
        if (diagnostic) *diagnostic = QStringLiteral("The MP4 moov box is too large or cannot be read safely.");
        return sourcePath;
    }
    const QByteArray moovBytes = source.read(moovBox.size);
    if (moovBytes.size() != int(moovBox.size)) {
        if (diagnostic) *diagnostic = QStringLiteral("The MP4 moov box is truncated.");
        return sourcePath;
    }

    quint32 movieTimescale = 0;
    quint64 movieDuration = 0;
    qint64 movieDurationOffset = -1;
    int movieDurationWidth = 0;
    QVector<EditListTrackInfo> tracks;
    if (!parseMp4EditListOrigin(moovBytes, &movieTimescale, &movieDuration,
                                &movieDurationOffset, &movieDurationWidth,
                                &tracks, diagnostic))
        return sourcePath;

    quint64 commonOrigin = std::numeric_limits<quint64>::max();
    for (const EditListTrackInfo& track : tracks)
        commonOrigin = qMin(commonOrigin, track.leadingEmptyDuration);
    const quint64 minimumOrigin = qMax<quint64>(1, movieTimescale / 2);
    if (commonOrigin < minimumOrigin)
        return sourcePath;
    if (commonOrigin >= movieDuration) {
        if (diagnostic) *diagnostic = QStringLiteral("The common leading empty-edit origin consumes the entire movie duration.");
        return sourcePath;
    }

    QVector<Mp4TimelineFieldPatch> patches;
    for (const EditListTrackInfo& track : tracks) {
        if (track.leadingEmptyDuration < commonOrigin ||
            track.tkhdDuration < commonOrigin) {
            if (diagnostic) *diagnostic = QStringLiteral("An enabled track cannot preserve the common A/V origin safely.");
            return sourcePath;
        }
        quint64 remaining = commonOrigin;
        for (const EditListEntryPatchInfo& entry : track.entries) {
            if (entry.mediaTime != -1 || remaining == 0)
                break;
            const quint64 reduction = qMin(entry.duration, remaining);
            if (reduction > 0) {
                patches.push_back({moovBox.offset + entry.durationOffset,
                                   entry.width, entry.duration - reduction});
                remaining -= reduction;
            }
        }
        if (remaining != 0) {
            if (diagnostic) *diagnostic = QStringLiteral("The common origin could not be removed from every track's leading empty edits.");
            return sourcePath;
        }
        const quint64 newTrackDuration = track.tkhdDuration - commonOrigin;
        if (track.tkhdDurationWidth == 4 &&
            newTrackDuration > std::numeric_limits<quint32>::max()) {
            if (diagnostic) *diagnostic = QStringLiteral("The adjusted tkhd duration cannot be represented without changing box size.");
            return sourcePath;
        }
        patches.push_back({moovBox.offset + track.tkhdDurationOffset,
                           track.tkhdDurationWidth, newTrackDuration});
    }

    const quint64 newMovieDuration = movieDuration - commonOrigin;
    if (movieDurationWidth == 4 &&
        newMovieDuration > std::numeric_limits<quint32>::max()) {
        if (diagnostic) *diagnostic = QStringLiteral("The adjusted mvhd duration cannot be represented without changing box size.");
        return sourcePath;
    }
    patches.push_back({moovBox.offset + movieDurationOffset,
                       movieDurationWidth, newMovieDuration});

    std::sort(patches.begin(), patches.end(),
              [](const Mp4TimelineFieldPatch& left, const Mp4TimelineFieldPatch& right) {
                  return left.offset < right.offset;
              });
    for (int i = 1; i < patches.size(); ++i) {
        if (patches[i].offset < patches[i - 1].offset + patches[i - 1].width) {
            if (diagnostic) *diagnostic = QStringLiteral("Edit-list timeline fields overlap; no compatibility copy was created.");
            return sourcePath;
        }
    }

    const QString canonical = sourceInfo.canonicalFilePath().isEmpty()
        ? sourceInfo.absoluteFilePath() : sourceInfo.canonicalFilePath();
    const QString identity = QStringLiteral("mp4-editlist-common-origin-v2-one-tick|%1|%2|%3")
        .arg(canonical).arg(sourceInfo.size()).arg(sourceInfo.lastModified().toMSecsSinceEpoch());
    const QByteArray digest = QCryptographicHash::hash(identity.toUtf8(),
                                                       QCryptographicHash::Sha256).toHex();
    const QString normalizedPath = QDir(cacheDirectory).filePath(
        QString::fromLatin1(digest) + QStringLiteral(".mp4"));

    const auto cachedCopyMatches = [&patches, fileSize](const QString& path) {
        QFile cached(path);
        if (!cached.open(QIODevice::ReadOnly) || cached.size() != fileSize)
            return false;
        for (const Mp4TimelineFieldPatch& patch : patches) {
            if (!cached.seek(patch.offset)) return false;
            const QByteArray bytes = cached.read(patch.width);
            if (bytes.size() != patch.width) return false;
            quint64 value = 0;
            for (const char byte : bytes)
                value = (value << 8) | quint8(byte);
            if (value != patch.value) return false;
        }
        return true;
    };

    if (QFileInfo(normalizedPath).isFile()) {
        if (cachedCopyMatches(normalizedPath)) {
            if (normalized) *normalized = true;
            if (diagnostic) *diagnostic = QStringLiteral("Reused a verified PlaybackCache copy with a shared MP4 edit-list origin.");
            return normalizedPath;
        }
        if (diagnostic) *diagnostic = QStringLiteral("A cache file with the expected source identity failed edit-list verification; it was not overwritten or deleted.");
        return sourcePath;
    }

    if (!QDir().mkpath(cacheDirectory)) {
        if (diagnostic) *diagnostic = QStringLiteral("Unable to create the MP4 PlaybackCache directory.");
        return sourcePath;
    }
    const QStorageInfo storage(cacheDirectory);
    if (storage.isValid() && storage.isReady() && storage.bytesAvailable() > 0 &&
        storage.bytesAvailable() < fileSize + 16 * 1024 * 1024) {
        if (diagnostic) *diagnostic = QStringLiteral("Insufficient free space for a non-destructive MP4 edit-list compatibility copy.");
        return sourcePath;
    }

    QLockFile lock(normalizedPath + QStringLiteral(".lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) {
        if (diagnostic) *diagnostic = QStringLiteral("Another SYplayer instance is preparing the same MP4 edit-list compatibility copy.");
        return sourcePath;
    }
    if (QFileInfo::exists(normalizedPath)) {
        if (cachedCopyMatches(normalizedPath)) {
            if (normalized) *normalized = true;
            if (diagnostic) *diagnostic = QStringLiteral("Reused a concurrently completed MP4 edit-list compatibility copy.");
            return normalizedPath;
        }
        if (diagnostic) *diagnostic = QStringLiteral("A concurrently created MP4 edit-list cache failed verification; it was not overwritten or deleted.");
        return sourcePath;
    }

    QSaveFile output(normalizedPath);
    output.setDirectWriteFallback(false);
    if (!output.open(QIODevice::WriteOnly)) {
        if (diagnostic) *diagnostic = QStringLiteral("Unable to create the MP4 edit-list PlaybackCache copy: %1")
            .arg(output.errorString());
        return sourcePath;
    }

    qint64 sourceCursor = 0;
    qint64 written = 0;
    for (const Mp4TimelineFieldPatch& patch : patches) {
        if (patch.offset < sourceCursor ||
            !source.seek(sourceCursor) ||
            !copyRange(source, output, patch.offset - sourceCursor, &written)) {
            output.cancelWriting();
            if (diagnostic) *diagnostic = QStringLiteral("Failed while copying MP4 bytes before an edit-list timeline patch.");
            return sourcePath;
        }
        const QByteArray encoded = encodeBigEndianValue(patch.value, patch.width);
        if (encoded.size() != patch.width ||
            !writeAll(output, encoded.constData(), encoded.size()) ||
            !source.seek(patch.offset + patch.width)) {
            output.cancelWriting();
            if (diagnostic) *diagnostic = QStringLiteral("Failed while writing an MP4 edit-list timeline field.");
            return sourcePath;
        }
        written += encoded.size();
        sourceCursor = patch.offset + patch.width;
    }
    if (!source.seek(sourceCursor) ||
        !copyRange(source, output, fileSize - sourceCursor, &written)) {
        output.cancelWriting();
        if (diagnostic) *diagnostic = QStringLiteral("Failed while copying the remaining MP4 media bytes.");
        return sourcePath;
    }

    const QFileInfo afterCopyInfo(sourcePath);
    if (written != fileSize || afterCopyInfo.size() != sourceInfo.size() ||
        afterCopyInfo.lastModified() != sourceInfo.lastModified()) {
        output.cancelWriting();
        if (diagnostic) *diagnostic = QStringLiteral("The source MP4 changed during timeline normalization; the temporary copy was discarded.");
        return sourcePath;
    }
    if (!output.commit()) {
        if (diagnostic) *diagnostic = QStringLiteral("Unable to commit the MP4 edit-list PlaybackCache copy: %1")
            .arg(output.errorString());
        return sourcePath;
    }
    if (!cachedCopyMatches(normalizedPath)) {
        if (diagnostic) *diagnostic = QStringLiteral("The new MP4 edit-list cache failed field verification; the original will be used and the cache was left untouched.");
        return sourcePath;
    }

    if (normalized) *normalized = true;
    if (diagnostic) {
        *diagnostic = QStringLiteral(
            "Created a non-destructive MP4 playback copy by subtracting the common %1-second leading empty-edit origin from %2 enabled tracks. Per-track residual start offsets, sample tables, encoded samples, mdat bytes and file size are preserved.")
            .arg(double(commonOrigin) / movieTimescale, 0, 'f', 6)
            .arg(tracks.size());
    }
    return normalizedPath;
}
