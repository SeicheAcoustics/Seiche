#include <QtTest/QtTest>
#include <QTemporaryFile>
#include <cmath>
#include <cstdint>
#include <limits>
#include "audio/AudioFile.h"
#include "audio/SignalProcessing.h"

using namespace prs;

class TestAudio : public QObject {
    Q_OBJECT
private slots:
    void testAudioFileSaveAndLoad() {
        AudioFile af;
        std::vector<float> samples(1000);
        for (int i = 0; i < 1000; ++i)
            samples[i] = static_cast<float>(i) / 1000.0f;
        af.samples() = samples;

        QTemporaryFile tmp;
        tmp.setAutoRemove(true);
        tmp.setFileTemplate(QDir::tempPath() + "/testXXXXXX.wav");
        QVERIFY(tmp.open());
        QString path = tmp.fileName();
        tmp.close();

        QVERIFY(af.save(path, 44100));

        AudioFile loaded;
        QVERIFY(loaded.load(path));
        QCOMPARE(loaded.sampleRate(), 44100);
        QVERIFY(loaded.samples().size() == 1000);
    }

    void testLoadStreamedWav() {
        AudioFile af;
        af.samples().assign(1000, 0.25f);

        QTemporaryFile tmp;
        tmp.setFileTemplate(QDir::tempPath() + "/testXXXXXX.wav");
        QVERIFY(tmp.open());
        QString path = tmp.fileName();
        tmp.close();
        QVERIFY(af.save(path, 44100));

        // Streamed writers leave the RIFF and data sizes as 0xFFFFFFFF
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadWrite));
        const char unknown[4] = {'\xff', '\xff', '\xff', '\xff'};
        f.seek(4);  f.write(unknown, 4);
        f.seek(40); f.write(unknown, 4);
        f.close();

        AudioFile loaded;
        QVERIFY(loaded.load(path));
        QCOMPARE(loaded.samples().size(), size_t(1000));
    }

    void testLoadDecodesViaQt() {
        // 24-bit PCM: rejected by the built-in WAV parser, so this exercises the QAudioDecoder path
        const int frames = 480;
        QByteArray wav;
        QDataStream out(&wav, QIODevice::WriteOnly);
        out.setByteOrder(QDataStream::LittleEndian);
        out.writeRawData("RIFF", 4); out << quint32(36 + frames * 3);
        out.writeRawData("WAVEfmt ", 8); out << quint32(16) << quint16(1) << quint16(1)
            << quint32(48000) << quint32(48000 * 3) << quint16(3) << quint16(24);
        out.writeRawData("data", 4); out << quint32(frames * 3);
        for (int i = 0; i < frames; ++i) out << quint8(0) << quint8(0) << quint8(0x40);  // +0.5

        QTemporaryFile tmp(QDir::tempPath() + "/testXXXXXX.wav");
        QVERIFY(tmp.open());
        tmp.write(wav);
        tmp.close();

        AudioFile loaded;
        QVERIFY(loaded.load(tmp.fileName()));
        QCOMPARE(loaded.sampleRate(), 48000);
        QCOMPARE(loaded.samples().size(), size_t(frames));
        QVERIFY(std::abs(loaded.samples()[frames / 2] - 0.5f) < 1e-3f);
    }

    void testLoadMissingFileFails() {
        AudioFile af;
        QVERIFY(!af.load(QDir::tempPath() + "/does_not_exist_seiche.mp3"));
    }

    void testMonoConversion() {
        AudioFile af;
        std::vector<float> stereo(200);
        for (int i = 0; i < 200; ++i)
            stereo[i] = (i % 2 == 0) ? 1.0f : 0.0f;
        af.samples() = stereo;
        af.convertToMono();
        QVERIFY(!af.samples().empty());
    }

    void testVolumeApplication() {
        AudioFile af;
        af.samples() = {0.5f, -0.5f, 1.0f};
        af.applyVolume(0.5f);
        QVERIFY(std::abs(af.samples()[0] - 0.25f) < 1e-6f);
        QVERIFY(std::abs(af.samples()[1] + 0.25f) < 1e-6f);
    }

    void testNormalize() {
        std::vector<float> signal = {0.2f, -0.5f, 0.3f};
        SignalProcessing::normalize(signal, 0.95f);
        float maxAbs = 0;
        for (float s : signal) maxAbs = (std::max)(maxAbs, std::abs(s));
        QVERIFY(std::abs(maxAbs - 0.95f) < 1e-5f);
    }

    void testConvolve() {
        std::vector<float> a = {1, 0, 0};
        std::vector<float> b = {1, 2, 3};
        auto result = SignalProcessing::convolve(a, b);
        QCOMPARE(result.size(), static_cast<size_t>(5));
        QVERIFY(std::abs(result[0] - 1.0f) < 1e-5f);
        QVERIFY(std::abs(result[1] - 2.0f) < 1e-5f);
        QVERIFY(std::abs(result[2] - 3.0f) < 1e-5f);
    }

    void testFftConvolve() {
        std::vector<float> a = {1, 0, 0, 0};
        std::vector<float> b = {1, 2, 3, 4};
        auto result = SignalProcessing::fftConvolve(a, b);
        QVERIFY(result.size() >= 4);
        QVERIFY(std::abs(result[0] - 1.0f) < 1e-4f);
        QVERIFY(std::abs(result[1] - 2.0f) < 1e-4f);
        QVERIFY(std::abs(result[2] - 3.0f) < 1e-4f);
        QVERIFY(std::abs(result[3] - 4.0f) < 1e-4f);

        // Larger non-power-of-two signal against direct time-domain reference
        std::vector<float> sig(750), impL(210), impR(195);
        for (size_t i = 0; i < sig.size(); ++i)
            sig[i] = std::sin(0.05f * static_cast<float>(i)) * 0.7f;
        for (size_t i = 0; i < impL.size(); ++i)
            impL[i] = std::exp(-0.02f * static_cast<float>(i)) * ((i % 3 == 0) ? 0.5f : -0.2f);
        for (size_t i = 0; i < impR.size(); ++i)
            impR[i] = std::exp(-0.025f * static_cast<float>(i)) * ((i % 2 == 0) ? 0.4f : -0.15f);

        auto refL = SignalProcessing::convolve(sig, impL);
        auto refR = SignalProcessing::convolve(sig, impR);
        auto fftL = SignalProcessing::fftConvolve(sig, impL);
        auto [stL, stR] = SignalProcessing::fftConvolveStereo(sig, impL, impR);

        QCOMPARE(fftL.size(), refL.size());
        QCOMPARE(stL.size(), refL.size());
        QCOMPARE(stR.size(), refR.size());
        for (size_t i = 0; i < refL.size(); ++i) {
            QVERIFY(std::abs(fftL[i] - refL[i]) < 1e-3f);
            QVERIFY(std::abs(stL[i] - refL[i]) < 1e-3f);
        }
        for (size_t i = 0; i < refR.size(); ++i)
            QVERIFY(std::abs(stR[i] - refR[i]) < 1e-3f);
    }

    void testComplementaryFilterbankPartitionOfUnity() {
        constexpr int fs = 44100;
        constexpr size_t len = 2048;
        constexpr size_t impulseIdx = 512;

        std::array<std::vector<float>, NUM_FREQ_BANDS> bands6;
        for (auto& b : bands6) {
            b.assign(len, 0.0f);
            b[impulseIdx] = 1.0f;
        }
        const auto out6 = SignalProcessing::combineMultibandRIR(bands6, fs);
        QCOMPARE(out6.size(), len);
        for (size_t i = 0; i < len; ++i) {
            const float expected = (i == impulseIdx) ? 1.0f : 0.0f;
            QVERIFY2(std::abs(out6[i] - expected) < 1e-4f,
                     qPrintable(QString("6-band mismatch at %1: got %2").arg(i).arg(out6[i])));
        }

        std::array<std::vector<float>, NUM_SYNTH_BANDS> bands9;
        for (auto& b : bands9) {
            b.assign(len, 0.0f);
            b[impulseIdx] = 0.75f;
        }
        const auto out9 = SignalProcessing::combineSynthMultibandRIR(bands9, fs);
        QCOMPARE(out9.size(), len);
        for (size_t i = 0; i < len; ++i) {
            const float expected = (i == impulseIdx) ? 0.75f : 0.0f;
            QVERIFY2(std::abs(out9[i] - expected) < 1e-4f,
                     qPrintable(QString("9-band mismatch at %1: got %2").arg(i).arg(out9[i])));
        }

        std::vector<float> periodic(4096);
        for (size_t i = 0; i < periodic.size(); ++i)
            periodic[i] = std::sin(0.031f * static_cast<float>(i)) + 0.5f * std::cos(0.47f * static_cast<float>(i));
        const auto split = SignalProcessing::splitPeriodicIntoSynthBands(periodic, 3000, fs);
        for (size_t i = 0; i < 3000; ++i) {
            float sum = 0.0f;
            for (int b = 0; b < NUM_SYNTH_BANDS; ++b)
                sum += split[b][i];
            QVERIFY2(std::abs(sum - periodic[i]) < 1e-4f,
                     qPrintable(QString("Subband sum mismatch at %1: got %2 vs %3").arg(i).arg(sum).arg(periodic[i])));
        }
    }

    void testResamplePreservesTone() {
        constexpr int srcFs = 48000;
        constexpr int dstFs = 44100;
        std::vector<float> tone(srcFs / 2); // 0.5 s of 440 Hz
        for (size_t i = 0; i < tone.size(); ++i)
            tone[i] = std::sin(2.0f * static_cast<float>(M_PI) * 440.0f * static_cast<float>(i) / srcFs);

        const auto resampled = SignalProcessing::resample(tone, srcFs, dstFs);
        QCOMPARE(resampled.size(), static_cast<size_t>(dstFs / 2));

        double sumSq = 0.0;
        const size_t margin = 200;
        for (size_t i = margin; i + margin < resampled.size(); ++i)
            sumSq += static_cast<double>(resampled[i]) * resampled[i];
        const double rms = std::sqrt(sumSq / static_cast<double>(resampled.size() - 2 * margin));
        QVERIFY2(std::abs(rms - 1.0 / std::sqrt(2.0)) < 0.01,
                 qPrintable(QString("Unexpected resampled RMS: %1").arg(rms)));
    }

    void testMalformedWavReturnsFalse() {
        QTemporaryFile tmp;
        tmp.setAutoRemove(true);
        tmp.setFileTemplate(QDir::tempPath() + "/badwavXXXXXX.wav");
        QVERIFY(tmp.open());

        // Truncated fmt chunk (only 4 bytes of fmt payload) + data chunk
        QByteArray data;
        data.append("RIFF", 4);
        const uint32_t fileSize = 40;
        data.append(reinterpret_cast<const char*>(&fileSize), 4);
        data.append("WAVE", 4);
        data.append("fmt ", 4);
        const uint32_t fmtSize = 16;
        data.append(reinterpret_cast<const char*>(&fmtSize), 4);
        data.append(QByteArray(24, '\0')); // bogus zero sr/channels/bitsPerSample
        tmp.write(data);
        tmp.close();

        AudioFile af;
        QVERIFY(!af.load(tmp.fileName()));
        QVERIFY(!af.save(tmp.fileName(), 0));
    }

    void testNormalizeSanitizesNonFinite() {
        std::vector<float> sig = {0.0f, std::numeric_limits<float>::quiet_NaN(),
                                  std::numeric_limits<float>::infinity(), 0.5f, -1.0f};
        SignalProcessing::normalize(sig, 0.9f);
        for (float s : sig)
            QVERIFY(std::isfinite(s));
        QVERIFY(std::abs(sig[4] - (-0.9f)) < 1e-5f);
    }
};

QTEST_MAIN(TestAudio)
#include "test_audio.moc"
