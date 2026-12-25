#pragma once

#include <QString>

QString prepareFragmentedMp4PlaybackPath(const QString& sourcePath,
                                         const QString& cacheDirectory,
                                         bool* normalized,
                                         QString* diagnostic = nullptr);

QString prepareMp4EditListOriginPlaybackPath(const QString& sourcePath,
                                             const QString& cacheDirectory,
                                             bool* normalized,
                                             QString* diagnostic = nullptr);

QString prepareFragmentedMp4TimestampPlaybackPath(const QString& sourcePath,
                                                  const QString& cacheDirectory,
                                                  bool* normalized,
                                                  int* repairedFragmentCount,
                                                  QString* diagnostic = nullptr);
