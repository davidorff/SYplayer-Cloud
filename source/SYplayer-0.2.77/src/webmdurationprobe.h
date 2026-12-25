#pragma once
#include <QFuture>
#include <QString>
namespace WebmDurationProbe {
QFuture<double> probeAsync(const QString& path);
double probeFile(const QString& path);
}
