#pragma once

#include <QString>

struct FragmentedMp4TimelineInfo {
    bool fragmented = false;
    bool startTimeValid = false;
    bool durationValid = false;
    double startTimeSeconds = 0.0;
    double endTimeSeconds = 0.0;
    double durationSeconds = 0.0;
    int mediaTrackCount = 0;
    int timestampResetCount = 0;
};

// Reads only ISO-BMFF box headers and fragment metadata; mdat payloads are skipped.
FragmentedMp4TimelineInfo probeFragmentedMp4Timeline(const QString& path);
