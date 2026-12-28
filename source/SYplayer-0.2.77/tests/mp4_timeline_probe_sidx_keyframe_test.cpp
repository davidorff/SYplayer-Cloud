#include "mp4timelineprobe.h"

#include <QByteArray>
#include <QDir>
#include <QTemporaryFile>
#include <QtGlobal>

#include <cmath>
#include <cstdio>

namespace {
void appendU16(QByteArray& out, quint16 value) {
    out.append(char((value >> 8) & 0xff));
    out.append(char(value & 0xff));
}

void appendU32(QByteArray& out, quint32 value) {
    out.append(char((value >> 24) & 0xff));
    out.append(char((value >> 16) & 0xff));
    out.append(char((value >> 8) & 0xff));
    out.append(char(value & 0xff));
}

QByteArray makeBox(const char* type, const QByteArray& payload) {
    QByteArray out;
    appendU32(out, static_cast<quint32>(payload.size() + 8));
    out.append(type, 4);
    out.append(payload);
    return out;
}

bool require(bool condition, const char* message) {
    if (condition) return true;
    std::fprintf(stderr, "FAILED: %s\n", message);
    return false;
}

QByteArray makeMinimalFragmentedMp4() {
    QByteArray ftypPayload("isom", 4);
    appendU32(ftypPayload, 0);
    ftypPayload.append("isom", 4);
    const QByteArray ftyp = makeBox("ftyp", ftypPayload);

    QByteArray tkhdPayload(12, '\0');
    appendU32(tkhdPayload, 1);
    const QByteArray tkhd = makeBox("tkhd", tkhdPayload);

    QByteArray mdhdPayload;
    appendU32(mdhdPayload, 0);
    appendU32(mdhdPayload, 0);
    appendU32(mdhdPayload, 0);
    appendU32(mdhdPayload, 100);
    const QByteArray mdhd = makeBox("mdhd", mdhdPayload);

    QByteArray hdlrPayload;
    appendU32(hdlrPayload, 0);
    appendU32(hdlrPayload, 0);
    hdlrPayload.append("vide", 4);
    const QByteArray hdlr = makeBox("hdlr", hdlrPayload);
    const QByteArray mdia = makeBox("mdia", mdhd + hdlr);
    const QByteArray trak = makeBox("trak", tkhd + mdia);

    QByteArray trexPayload;
    appendU32(trexPayload, 0);
    appendU32(trexPayload, 1);
    appendU32(trexPayload, 1);
    appendU32(trexPayload, 100);
    appendU32(trexPayload, 0);
    appendU32(trexPayload, 0);
    const QByteArray trex = makeBox("trex", trexPayload);
    const QByteArray moov = makeBox("moov", trak + makeBox("mvex", trex));

    QByteArray sidxPayload;
    appendU32(sidxPayload, 0);
    appendU32(sidxPayload, 1);
    appendU32(sidxPayload, 100);
    appendU32(sidxPayload, 0);
    appendU32(sidxPayload, 0);
    appendU16(sidxPayload, 0);
    appendU16(sidxPayload, 1);
    appendU32(sidxPayload, 100);
    appendU32(sidxPayload, 300);
    appendU32(sidxPayload, 0x90000000u);
    const QByteArray sidx = makeBox("sidx", sidxPayload);

    QByteArray tfhdPayload;
    appendU32(tfhdPayload, 0);
    appendU32(tfhdPayload, 1);
    const QByteArray tfhd = makeBox("tfhd", tfhdPayload);

    QByteArray tfdtPayload;
    appendU32(tfdtPayload, 0);
    appendU32(tfdtPayload, 0);
    const QByteArray tfdt = makeBox("tfdt", tfdtPayload);

    QByteArray trunPayload;
    appendU32(trunPayload, 0x00000500u);
    appendU32(trunPayload, 3);
    appendU32(trunPayload, 100);
    appendU32(trunPayload, 0x02000000u);
    appendU32(trunPayload, 100);
    appendU32(trunPayload, 0x01010000u);
    appendU32(trunPayload, 100);
    appendU32(trunPayload, 0x02000000u);
    const QByteArray trun = makeBox("trun", trunPayload);

    const QByteArray moof = makeBox("moof", makeBox("traf", tfhd + tfdt + trun));
    const QByteArray mdat = makeBox("mdat", QByteArray());
    return ftyp + moov + sidx + moof + mdat;
}
} // namespace

int main() {
    QTemporaryFile file(QDir::tempPath() + QStringLiteral("/syplayer-probe-XXXXXX.mp4"));
    if (!file.open())
        return require(false, "could not create temporary MP4") ? 0 : 1;

    const QByteArray bytes = makeMinimalFragmentedMp4();
    if (file.write(bytes) != bytes.size() || !file.flush())
        return require(false, "could not write temporary MP4") ? 0 : 1;
    const QString path = file.fileName();
    file.close();

    const FragmentedMp4TimelineInfo info = probeFragmentedMp4Timeline(path);
    bool ok = true;
    ok &= require(info.fragmented, "fragmented MP4 was not detected");
    ok &= require(info.fragmentCount == 1, "unexpected moof count");
    ok &= require(info.sidxBoxCount == 1, "sidx box count mismatch");
    ok &= require(info.sidxReferenceCount == 1, "sidx reference count mismatch");
    ok &= require(info.sidxIndirectReferenceCount == 0, "unexpected indirect sidx reference");
    ok &= require(info.videoSampleCountFirstEpoch == 3, "video sample count mismatch");
    ok &= require(info.videoSampleFlagsKnownCountFirstEpoch == 3, "known sample flags count mismatch");
    ok &= require(info.videoSyncSampleCountFirstEpoch == 2, "video sync sample count mismatch");
    ok &= require(std::abs(info.maxVideoSyncGapSeconds - 2.0) < 0.000001,
                  "maximum sync sample gap mismatch");
    ok &= require(!info.mfraPresent && info.tfraEntryCount == 0,
                  "unexpected mfra/tfra index");
    return ok ? 0 : 1;
}
