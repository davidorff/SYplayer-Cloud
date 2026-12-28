#include "mp4timelineprobe.h"

#include <QByteArray>
#include <algorithm>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QVector>
#include <QtGlobal>
#include <cmath>
#include <limits>

namespace {
constexpr qint64 kMaximumMoovBytes = 64 * 1024 * 1024;
constexpr qint64 kMaximumMoofBytes = 16 * 1024 * 1024;
constexpr int kMaximumTopLevelBoxes = 2000000;
constexpr int kMaximumDeferredMoofs = 4096;

quint16 readU16(const QByteArray& bytes, int offset) {
    if (offset < 0 || offset > bytes.size() - 2) return 0;
    const auto* p = reinterpret_cast<const uchar*>(bytes.constData() + offset);
    return (quint16(p[0]) << 8) | quint16(p[1]);
}

quint32 readU32(const QByteArray& bytes, int offset) {
    if (offset < 0 || offset > bytes.size() - 4) return 0;
    const auto* p = reinterpret_cast<const uchar*>(bytes.constData() + offset);
    return (quint32(p[0]) << 24) | (quint32(p[1]) << 16) |
           (quint32(p[2]) << 8) | quint32(p[3]);
}

quint64 readU64(const QByteArray& bytes, int offset) {
    if (offset < 0 || offset > bytes.size() - 8) return 0;
    return (quint64(readU32(bytes, offset)) << 32) |
           quint64(readU32(bytes, offset + 4));
}

struct MemoryBox {
    int payload = 0;
    int end = 0;
    QByteArray type;
    int headerSize = 8;
};

bool nextMemoryBox(const QByteArray& bytes, int& cursor, int parentEnd, MemoryBox* box) {
    if (!box || cursor < 0 || parentEnd > bytes.size() || parentEnd - cursor < 8)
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

    box->payload = cursor + headerSize;
    box->end = cursor + int(boxSize);
    box->type = type;
    box->headerSize = headerSize;
    cursor = box->end;
    return true;
}

struct FileBox {
    qint64 offset = 0;
    qint64 size = 0;
    int headerSize = 0;
    QByteArray type;
};

bool readFileBoxHeader(QFile& file, qint64 offset, qint64 fileSize, FileBox* box) {
    if (!box || offset < 0 || fileSize - offset < 8 || !file.seek(offset))
        return false;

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
    } else if (size32 == 0) {
        size = quint64(fileSize - offset);
    }

    if (size < quint64(headerSize) ||
        size > quint64(fileSize - offset) ||
        size > quint64(std::numeric_limits<qint64>::max()))
        return false;

    box->offset = offset;
    box->size = qint64(size);
    box->headerSize = headerSize;
    box->type = header.mid(4, 4);
    return true;
}

bool readWholeBox(QFile& file, const FileBox& box, qint64 maximumBytes, QByteArray* bytes) {
    if (!bytes || box.size <= 0 || box.size > maximumBytes ||
        box.size > std::numeric_limits<int>::max() || !file.seek(box.offset))
        return false;
    *bytes = file.read(box.size);
    return bytes->size() == int(box.size);
}

struct TrackInfo {
    quint32 timescale = 0;
    quint32 defaultSampleDuration = 0;
    QByteArray handler;
    bool hasFirstPresentationTime = false;
    double firstPresentationTime = 0.0;
    bool hasPresentationEnd = false;
    double presentationEnd = 0.0;
    bool hasDecodeEnd = false;
    quint64 lastDecodeEndTicks = 0;
    bool startEpochClosed = false;
    int timestampResetCount = 0;
    quint32 defaultSampleFlags = 0;
    bool hasDefaultSampleFlags = false;
    quint64 videoSampleCountFirstEpoch = 0;
    quint64 videoSampleFlagsKnownCountFirstEpoch = 0;
    QVector<double> videoSyncPresentationTimes;
};

bool parseTrackBox(const QByteArray& moov, const MemoryBox& trak,
                   quint32* trackId, TrackInfo* track) {
    if (!trackId || !track) return false;
    quint32 parsedTrackId = 0;
    quint32 timescale = 0;
    QByteArray handler;

    int cursor = trak.payload;
    while (cursor < trak.end) {
        MemoryBox child;
        if (!nextMemoryBox(moov, cursor, trak.end, &child)) break;

        if (child.type == QByteArrayLiteral("tkhd")) {
            if (child.end - child.payload < 16) continue;
            const quint8 version = quint8(moov.at(child.payload));
            const int idOffset = child.payload + (version == 1 ? 20 : 12);
            if (idOffset >= child.payload && idOffset <= child.end - 4)
                parsedTrackId = readU32(moov, idOffset);
        } else if (child.type == QByteArrayLiteral("mdia")) {
            int mediaCursor = child.payload;
            while (mediaCursor < child.end) {
                MemoryBox mediaChild;
                if (!nextMemoryBox(moov, mediaCursor, child.end, &mediaChild)) break;

                if (mediaChild.type == QByteArrayLiteral("mdhd")) {
                    if (mediaChild.end - mediaChild.payload < 16) continue;
                    const quint8 version = quint8(moov.at(mediaChild.payload));
                    const int scaleOffset = mediaChild.payload + (version == 1 ? 20 : 12);
                    if (scaleOffset >= mediaChild.payload && scaleOffset <= mediaChild.end - 4)
                        timescale = readU32(moov, scaleOffset);
                } else if (mediaChild.type == QByteArrayLiteral("hdlr")) {
                    const int handlerOffset = mediaChild.payload + 8;
                    if (handlerOffset >= mediaChild.payload && handlerOffset <= mediaChild.end - 4)
                        handler = moov.mid(handlerOffset, 4);
                }
            }
        }
    }

    if (parsedTrackId == 0 || timescale == 0 ||
        (handler != QByteArrayLiteral("vide") && handler != QByteArrayLiteral("soun")))
        return false;

    *trackId = parsedTrackId;
    track->timescale = timescale;
    track->handler = handler;
    return true;
}

void parseMovieBox(const QByteArray& moov, QMap<quint32, TrackInfo>* tracks) {
    if (!tracks || moov.size() < 8) return;
    MemoryBox root;
    int rootCursor = 0;
    if (!nextMemoryBox(moov, rootCursor, moov.size(), &root) ||
        root.type != QByteArrayLiteral("moov"))
        return;

    QMap<quint32, quint32> defaultDurations;
    QMap<quint32, quint32> defaultSampleFlags;
    int cursor = root.payload;
    while (cursor < root.end) {
        MemoryBox child;
        if (!nextMemoryBox(moov, cursor, root.end, &child)) break;

        if (child.type == QByteArrayLiteral("trak")) {
            quint32 trackId = 0;
            TrackInfo track;
            if (parseTrackBox(moov, child, &trackId, &track))
                tracks->insert(trackId, track);
        } else if (child.type == QByteArrayLiteral("mvex")) {
            int mvexCursor = child.payload;
            while (mvexCursor < child.end) {
                MemoryBox mvexChild;
                if (!nextMemoryBox(moov, mvexCursor, child.end, &mvexChild)) break;
                if (mvexChild.type != QByteArrayLiteral("trex") ||
                    mvexChild.end - mvexChild.payload < 24)
                    continue;
                const quint32 trackId = readU32(moov, mvexChild.payload + 4);
                const quint32 defaultDuration = readU32(moov, mvexChild.payload + 12);
                const quint32 sampleFlags = readU32(moov, mvexChild.payload + 20);
                if (trackId != 0) {
                    if (defaultDuration != 0)
                        defaultDurations.insert(trackId, defaultDuration);
                    defaultSampleFlags.insert(trackId, sampleFlags);
                }
            }
        }
    }

    for (auto it = tracks->begin(); it != tracks->end(); ++it) {
        const quint32 duration = defaultDurations.value(it.key(), 0);
        if (it->defaultSampleDuration == 0)
            it->defaultSampleDuration = duration;
        if (defaultSampleFlags.contains(it.key())) {
            it->defaultSampleFlags = defaultSampleFlags.value(it.key());
            it->hasDefaultSampleFlags = true;
        }
    }
}

void recordSample(TrackInfo* track, quint64 decodeTime, qint64 compositionOffset,
                  quint32 sampleDuration, bool includeInStartEpoch) {
    if (!track || track->timescale == 0) return;
    const long double ptsTicks = static_cast<long double>(decodeTime) +
                                 static_cast<long double>(compositionOffset);
    const double pts = static_cast<double>(ptsTicks / track->timescale);
    if (!std::isfinite(pts)) return;

    if (includeInStartEpoch &&
        (!track->hasFirstPresentationTime || pts < track->firstPresentationTime)) {
        // Presentation order can differ from decode order when a track contains
        // reordered frames. Keep the minimum PTS, not merely the first DTS sample.
        track->hasFirstPresentationTime = true;
        track->firstPresentationTime = pts;
    }
    if (sampleDuration > 0) {
        const double end = static_cast<double>(
            (ptsTicks + static_cast<long double>(sampleDuration)) / track->timescale);
        if (std::isfinite(end) &&
            (!track->hasPresentationEnd || end > track->presentationEnd)) {
            track->hasPresentationEnd = true;
            track->presentationEnd = end;
        }
    }
}

void parseTrackFragment(const QByteArray& moof, const MemoryBox& traf,
                        QMap<quint32, TrackInfo>* tracks) {
    if (!tracks) return;
    quint32 trackId = 0;
    quint32 defaultDuration = 0;
    quint32 tfhdDefaultFlags = 0;
    bool hasTfhdDefaultFlags = false;
    quint64 decodeTime = 0;
    bool hasDecodeTime = false;
    QVector<MemoryBox> truns;

    int cursor = traf.payload;
    while (cursor < traf.end) {
        MemoryBox child;
        if (!nextMemoryBox(moof, cursor, traf.end, &child)) break;

        if (child.type == QByteArrayLiteral("tfhd")) {
            if (child.end - child.payload < 8) continue;
            const quint32 flags = (quint32(quint8(moof.at(child.payload + 1))) << 16) |
                                  (quint32(quint8(moof.at(child.payload + 2))) << 8) |
                                  quint32(quint8(moof.at(child.payload + 3)));
            trackId = readU32(moof, child.payload + 4);
            int optional = child.payload + 8;
            if (flags & 0x000001) optional += 8; // base_data_offset
            if (flags & 0x000002) optional += 4; // sample_description_index
            if (flags & 0x000008) {              // default_sample_duration
                if (optional > child.end - 4) continue;
                defaultDuration = readU32(moof, optional);
                optional += 4;
            }
            if (flags & 0x000010) optional += 4; // default_sample_size
            if (flags & 0x000020) {              // default_sample_flags
                if (optional <= child.end - 4) {
                    tfhdDefaultFlags = readU32(moof, optional);
                    hasTfhdDefaultFlags = true;
                }
            }
        } else if (child.type == QByteArrayLiteral("tfdt")) {
            if (child.end - child.payload < 8) continue;
            const quint8 version = quint8(moof.at(child.payload));
            if (version == 1) {
                if (child.end - child.payload < 12) continue;
                decodeTime = readU64(moof, child.payload + 4);
            } else {
                decodeTime = readU32(moof, child.payload + 4);
            }
            hasDecodeTime = true;
        } else if (child.type == QByteArrayLiteral("trun")) {
            truns.push_back(child);
        }
    }

    auto trackIt = tracks->find(trackId);
    if (trackIt == tracks->end() || !hasDecodeTime) return;
    if (defaultDuration == 0) defaultDuration = trackIt->defaultSampleDuration;

    const quint64 fragmentDecodeStart = decodeTime;
    const quint64 resetTolerance = qMax<quint64>(1, trackIt->timescale / 2);
    if (trackIt->hasDecodeEnd &&
        fragmentDecodeStart < trackIt->lastDecodeEndTicks &&
        trackIt->lastDecodeEndTicks - fragmentDecodeStart > resetTolerance) {
        // A late fragment may carry a reset tfdt; it must not redefine file origin.
        trackIt->startEpochClosed = true;
        ++trackIt->timestampResetCount;
    }
    const bool includeInStartEpoch = !trackIt->startEpochClosed;

    for (const MemoryBox& trun : truns) {
        if (trun.end - trun.payload < 8) continue;
        const quint8 version = quint8(moof.at(trun.payload));
        const quint32 flags = (quint32(quint8(moof.at(trun.payload + 1))) << 16) |
                              (quint32(quint8(moof.at(trun.payload + 2))) << 8) |
                              quint32(quint8(moof.at(trun.payload + 3)));
        const quint32 sampleCount = readU32(moof, trun.payload + 4);
        int sampleCursor = trun.payload + 8;
        if (flags & 0x000001) sampleCursor += 4; // data_offset
        quint32 firstSampleFlags = 0;
        bool hasFirstSampleFlags = false;
        if (flags & 0x000004) {
            if (sampleCursor > trun.end - 4) break;
            firstSampleFlags = readU32(moof, sampleCursor);
            hasFirstSampleFlags = true;
            sampleCursor += 4;
        }
        if (sampleCursor > trun.end) break;

        for (quint32 sample = 0; sample < sampleCount; ++sample) {
            quint32 duration = defaultDuration;
            if (flags & 0x000100) {
                if (sampleCursor > trun.end - 4) break;
                duration = readU32(moof, sampleCursor);
                sampleCursor += 4;
            }
            if (flags & 0x000200) {
                if (sampleCursor > trun.end - 4) break;
                sampleCursor += 4; // sample_size
            }
            quint32 sampleFlags = 0;
            bool sampleFlagsKnown = false;
            if (flags & 0x000400) {
                if (sampleCursor > trun.end - 4) break;
                sampleFlags = readU32(moof, sampleCursor);
                sampleFlagsKnown = true;
                sampleCursor += 4;
            } else if (sample == 0 && hasFirstSampleFlags) {
                sampleFlags = firstSampleFlags;
                sampleFlagsKnown = true;
            } else if (hasTfhdDefaultFlags) {
                sampleFlags = tfhdDefaultFlags;
                sampleFlagsKnown = true;
            } else if (trackIt->hasDefaultSampleFlags) {
                sampleFlags = trackIt->defaultSampleFlags;
                sampleFlagsKnown = true;
            }

            qint64 compositionOffset = 0;
            if (flags & 0x000800) {
                if (sampleCursor > trun.end - 4) break;
                const quint32 rawOffset = readU32(moof, sampleCursor);
                compositionOffset = version == 1
                    ? qint64(static_cast<qint32>(rawOffset))
                    : qint64(rawOffset);
                sampleCursor += 4;
            }
            if (sampleCursor > trun.end) break;

            recordSample(&trackIt.value(), decodeTime, compositionOffset, duration,
                         includeInStartEpoch);
            if (trackIt->handler == QByteArrayLiteral("vide") && includeInStartEpoch) {
                ++trackIt->videoSampleCountFirstEpoch;
                if (sampleFlagsKnown) {
                    ++trackIt->videoSampleFlagsKnownCountFirstEpoch;
                    const bool isNonSync = (sampleFlags & 0x00010000u) != 0;
                    const quint32 sampleDependsOn = (sampleFlags >> 24) & 0x3u;
                    if (!isNonSync && sampleDependsOn != 1u) {
                        const double pts = static_cast<double>(
                            (static_cast<long double>(decodeTime) +
                             static_cast<long double>(compositionOffset)) /
                            trackIt->timescale);
                        if (std::isfinite(pts))
                            trackIt->videoSyncPresentationTimes.push_back(pts);
                    }
                }
            }
            if (duration > 0) decodeTime += duration;
        }
    }
    if (!trackIt->hasDecodeEnd || decodeTime > trackIt->lastDecodeEndTicks)
        trackIt->lastDecodeEndTicks = decodeTime;
    trackIt->hasDecodeEnd = true;
}

void parseSegmentIndexBox(const QByteArray& sidx,
                           int* referenceCount, int* indirectReferenceCount) {
    if (!referenceCount || !indirectReferenceCount || sidx.size() < 8) return;
    MemoryBox root;
    int rootCursor = 0;
    if (!nextMemoryBox(sidx, rootCursor, sidx.size(), &root) ||
        root.type != QByteArrayLiteral("sidx") ||
        root.end - root.payload < 20)
        return;

    const quint8 version = quint8(sidx.at(root.payload));
    int cursor = root.payload + 12; // FullBox + reference_ID + timescale
    if (version == 0) {
        cursor += 8; // earliest_presentation_time + first_offset
    } else if (version == 1) {
        cursor += 16;
    } else {
        return;
    }
    if (cursor > root.end - 4) return;
    cursor += 2; // reserved
    const quint16 entryCount = readU16(sidx, cursor);
    cursor += 2;
    if (entryCount > (root.end - cursor) / 12) return;

    for (quint16 i = 0; i < entryCount; ++i) {
        const quint32 reference = readU32(sidx, cursor);
        if (reference & 0x80000000u)
            ++(*indirectReferenceCount);
        ++(*referenceCount);
        cursor += 12; // referenced_size, subsegment_duration, SAP fields
    }
}

void parseMovieRandomAccessBox(const QByteArray& mfra,
                                int* tfraTrackCount, int* tfraEntryCount) {
    if (!tfraTrackCount || !tfraEntryCount || mfra.size() < 8) return;
    MemoryBox root;
    int rootCursor = 0;
    if (!nextMemoryBox(mfra, rootCursor, mfra.size(), &root) ||
        root.type != QByteArrayLiteral("mfra"))
        return;

    int cursor = root.payload;
    while (cursor < root.end) {
        MemoryBox child;
        if (!nextMemoryBox(mfra, cursor, root.end, &child)) break;
        if (child.type != QByteArrayLiteral("tfra") ||
            child.end - child.payload < 16)
            continue;

        const quint32 entries = readU32(mfra, child.payload + 12);
        ++(*tfraTrackCount);
        if (entries <= quint32(std::numeric_limits<int>::max() - *tfraEntryCount))
            *tfraEntryCount += int(entries);
        else
            *tfraEntryCount = std::numeric_limits<int>::max();
    }
}

void parseMovieFragment(const QByteArray& moof, QMap<quint32, TrackInfo>* tracks) {
    if (!tracks || moof.size() < 8) return;
    MemoryBox root;
    int rootCursor = 0;
    if (!nextMemoryBox(moof, rootCursor, moof.size(), &root) ||
        root.type != QByteArrayLiteral("moof"))
        return;

    int cursor = root.payload;
    while (cursor < root.end) {
        MemoryBox child;
        if (!nextMemoryBox(moof, cursor, root.end, &child)) break;
        if (child.type == QByteArrayLiteral("traf"))
            parseTrackFragment(moof, child, tracks);
    }
}

} // namespace

FragmentedMp4TimelineInfo probeFragmentedMp4Timeline(const QString& path) {
    FragmentedMp4TimelineInfo result;
    const QString suffix = QFileInfo(path).suffix();
    if (suffix.compare(QStringLiteral("mp4"), Qt::CaseInsensitive) != 0 &&
        suffix.compare(QStringLiteral("m4v"), Qt::CaseInsensitive) != 0 &&
        suffix.compare(QStringLiteral("mov"), Qt::CaseInsensitive) != 0)
        return result;

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return result;
    const qint64 fileSize = file.size();
    result.fileSizeBytes = fileSize;
    if (fileSize < 16) return result;

    QMap<quint32, TrackInfo> tracks;
    QVector<FileBox> moofsBeforeMoov;
    bool movieParsed = false;
    qint64 offset = 0;
    int boxesScanned = 0;

    while (offset <= fileSize - 8 && boxesScanned++ < kMaximumTopLevelBoxes) {
        FileBox box;
        if (!readFileBoxHeader(file, offset, fileSize, &box)) break;
        if (box.type == QByteArrayLiteral("moof")) {
            result.fragmented = true;
            ++result.fragmentCount;
            if (movieParsed) {
                QByteArray bytes;
                if (readWholeBox(file, box, kMaximumMoofBytes, &bytes))
                    parseMovieFragment(bytes, &tracks);
            } else if (moofsBeforeMoov.size() < kMaximumDeferredMoofs) {
                moofsBeforeMoov.push_back(box);
            }
        } else if (box.type == QByteArrayLiteral("sidx")) {
            ++result.sidxBoxCount;
            QByteArray bytes;
            if (readWholeBox(file, box, kMaximumMoovBytes, &bytes))
                parseSegmentIndexBox(bytes, &result.sidxReferenceCount,
                                     &result.sidxIndirectReferenceCount);
        } else if (box.type == QByteArrayLiteral("mfra")) {
            result.mfraPresent = true;
            QByteArray bytes;
            if (readWholeBox(file, box, kMaximumMoovBytes, &bytes))
                parseMovieRandomAccessBox(bytes, &result.tfraTrackCount,
                                          &result.tfraEntryCount);
        } else if (box.type == QByteArrayLiteral("moov") && !movieParsed) {
            QByteArray bytes;
            if (readWholeBox(file, box, kMaximumMoovBytes, &bytes)) {
                parseMovieBox(bytes, &tracks);
                movieParsed = !tracks.isEmpty();
            }
            if (movieParsed) {
                for (const FileBox& deferred : moofsBeforeMoov) {
                    QByteArray fragment;
                    if (readWholeBox(file, deferred, kMaximumMoofBytes, &fragment))
                        parseMovieFragment(fragment, &tracks);
                }
                moofsBeforeMoov.clear();
            }
        }

        if (box.size <= 0 || box.offset > fileSize - box.size) break;
        offset = box.offset + box.size;
    }

    if (!result.fragmented || tracks.isEmpty()) return result;

    double earliestStart = std::numeric_limits<double>::max();
    double latestEnd = -std::numeric_limits<double>::max();
    bool hasStart = false;
    bool hasEnd = false;
    int tracksWithSamples = 0;

    for (auto it = tracks.cbegin(); it != tracks.cend(); ++it) {
        const TrackInfo& track = it.value();
        if (track.hasFirstPresentationTime) {
            earliestStart = qMin(earliestStart, track.firstPresentationTime);
            hasStart = true;
            ++tracksWithSamples;
        }
        if (track.hasPresentationEnd) {
            latestEnd = qMax(latestEnd, track.presentationEnd);
            hasEnd = true;
        }
        result.timestampResetCount += track.timestampResetCount;
        if (track.handler == QByteArrayLiteral("vide")) {
            result.videoSampleCountFirstEpoch += track.videoSampleCountFirstEpoch;
            result.videoSampleFlagsKnownCountFirstEpoch += track.videoSampleFlagsKnownCountFirstEpoch;
            QVector<double> syncTimes = track.videoSyncPresentationTimes;
            std::sort(syncTimes.begin(), syncTimes.end());
            result.videoSyncSampleCountFirstEpoch += static_cast<quint64>(syncTimes.size());
            for (int index = 1; index < syncTimes.size(); ++index) {
                const double gap = syncTimes.at(index) - syncTimes.at(index - 1);
                if (std::isfinite(gap) && gap > result.maxVideoSyncGapSeconds)
                    result.maxVideoSyncGapSeconds = gap;
            }
        }
    }

    result.mediaTrackCount = tracksWithSamples;
    if (hasStart && std::isfinite(earliestStart)) {
        result.startTimeValid = true;
        result.startTimeSeconds = earliestStart;
    }
    if (hasStart && hasEnd && std::isfinite(latestEnd) && latestEnd > earliestStart) {
        result.durationValid = true;
        result.endTimeSeconds = latestEnd;
        result.durationSeconds = latestEnd - earliestStart;
    }
    return result;
}
