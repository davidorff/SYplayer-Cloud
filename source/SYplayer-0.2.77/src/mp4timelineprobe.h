#pragma once

#include <QString>
#include <QtGlobal>

struct FragmentedMp4TimelineInfo {
    bool fragmented = false;
    bool startTimeValid = false;
    bool durationValid = false;
    double startTimeSeconds = 0.0;
    double endTimeSeconds = 0.0;
    double durationSeconds = 0.0;
    int mediaTrackCount = 0;
    int timestampResetCount = 0;
    qint64 fileSizeBytes = 0;
    int fragmentCount = 0;
    bool mfraPresent = false;
    int tfraTrackCount = 0;
    int tfraEntryCount = 0;
    int sidxBoxCount = 0;
    int sidxReferenceCount = 0;
    int sidxIndirectReferenceCount = 0;
    quint64 videoSampleCountFirstEpoch = 0;
    quint64 videoSampleFlagsKnownCountFirstEpoch = 0;
    quint64 videoSyncSampleCountFirstEpoch = 0;
    double maxVideoSyncGapSeconds = 0.0;
};

// Reads only ISO-BMFF box headers and fragment metadata; mdat payloads are skipped.
FragmentedMp4TimelineInfo probeFragmentedMp4Timeline(const QString& path);
