#include <QtTest/QtTest>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include "core/ProjectFile.h"

using namespace prs;

class TestProjectFile : public QObject {
    Q_OBJECT
private slots:
    void testSaveAndLoadRoundTrip() {
        ProjectData data;
        data.stlFilePath = "model.stl";
        data.scaleFactor = 2.5f;
        data.soundSourceFile = "test.wav";
        data.surfaceColors = {{0.1f, 0.2f, 0.3f}, {0.4f, 0.5f, 0.6f}};

        Material mat;
        mat.name = "Concrete";
        mat.absorption = {0.02f, 0.03f, 0.03f, 0.03f, 0.04f, 0.07f};
        mat.scattering = 0.15f;
        mat.thickness = "100mm";
        data.surfaceMaterials = {mat, std::nullopt};

        PlacedPoint pt;
        pt.surfacePoint = Vec3f(1, 2, 3);
        pt.normal = Vec3f(0, 0, 1);
        pt.distance = 0.5f;
        pt.pointType = POINT_TYPE_SOURCE;
        pt.name = "MySource";
        pt.volume = 0.8f;
        pt.audioFile = "sound.wav";
        data.placedPoints.push_back(pt);

        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString path = QDir(tempDir.path()).filePath("roundtrip.room");

        QVERIFY(ProjectFile::save(path, data));
        // Overwriting an existing file must also work (QSaveFile atomic replace on Windows)
        QVERIFY(ProjectFile::save(path, data));

        auto loaded = ProjectFile::load(path);
        QVERIFY(loaded.has_value());

        QCOMPARE(loaded->stlFilePath, QString("model.stl"));
        QVERIFY(std::abs(loaded->scaleFactor - 2.5f) < 1e-5f);
        QCOMPARE(loaded->soundSourceFile, QString("test.wav"));
        QCOMPARE(static_cast<int>(loaded->surfaceColors.size()), 2);
        QVERIFY(std::abs(loaded->surfaceColors[0][0] - 0.1f) < 1e-5f);

        QCOMPARE(static_cast<int>(loaded->surfaceMaterials.size()), 2);
        QVERIFY(loaded->surfaceMaterials[0].has_value());
        QCOMPARE(loaded->surfaceMaterials[0]->name, std::string("Concrete"));
        QCOMPARE(loaded->surfaceMaterials[0]->thickness, std::string("100mm"));
        QVERIFY(!loaded->surfaceMaterials[1].has_value());

        QCOMPARE(static_cast<int>(loaded->placedPoints.size()), 1);
        auto& lpt = loaded->placedPoints[0];
        QVERIFY(std::abs(lpt.surfacePoint.x() - 1.0f) < 1e-5f);
        QCOMPARE(lpt.pointType, std::string(POINT_TYPE_SOURCE));
        QCOMPARE(lpt.name, std::string("MySource"));
        QVERIFY(std::abs(lpt.volume - 0.8f) < 1e-5f);
        QCOMPARE(lpt.audioFile, std::string("sound.wav"));
    }

    void testLoadMissingFile() {
        auto result = ProjectFile::load("/nonexistent/path/file.room");
        QVERIFY(!result.has_value());
    }

    void testLoadCorruptJson() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString path = QDir(tempDir.path()).filePath("corrupt.room");
        {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("{ not valid json !!!");
        }

        auto result = ProjectFile::load(path);
        QVERIFY(!result.has_value());
    }

    void testEmptyProject() {
        ProjectData data;
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString path = QDir(tempDir.path()).filePath("empty.room");

        QVERIFY(ProjectFile::save(path, data));
        auto loaded = ProjectFile::load(path);
        QVERIFY(loaded.has_value());
        QVERIFY(loaded->placedPoints.empty());
        QVERIFY(loaded->surfaceColors.empty());
    }

    void testRejectsNonObjectJsonAndClampsValues() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString arrPath = QDir(tempDir.path()).filePath("arr.room");
        {
            QFile f(arrPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("[1, 2, 3]");
        }
        QVERIFY(!ProjectFile::load(arrPath).has_value());

        const QString clampPath = QDir(tempDir.path()).filePath("clamp.room");
        {
            QFile f(clampPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(R"({
            "scaleFactor": -5.0,
            "sampleRate": 0,
            "surfaceMaterials": [
                {
                    "name": "Weird",
                    "scattering": 2.5,
                    "absorption": {"125": -0.3, "250": 1.8},
                    "color": [-10, 300, 128]
                },
                "not-an-object"
            ],
            "placedPoints": [
                {"surfacePoint": {"x": 1, "y": 2, "z": 3}, "normal": {"x": 0, "y": 0, "z": 0}, "volume": -2.0}
            ]
        })");
        }

        auto loaded = ProjectFile::load(clampPath);
        QVERIFY(loaded.has_value());
        QCOMPARE(loaded->scaleFactor, 1.0f);
        QCOMPARE(loaded->sampleRate, DEFAULT_SAMPLE_RATE);
        QCOMPARE(loaded->surfaceMaterials.size(), size_t(2));
        QVERIFY(loaded->surfaceMaterials[0].has_value());
        QCOMPARE(loaded->surfaceMaterials[0]->scattering, 1.0f);
        QCOMPARE(loaded->surfaceMaterials[0]->absorption[0], 0.0f);
        QCOMPARE(loaded->surfaceMaterials[0]->absorption[1], 1.0f);
        QCOMPARE(loaded->surfaceMaterials[0]->color[0], 0);
        QCOMPARE(loaded->surfaceMaterials[0]->color[1], 255);
        QVERIFY(!loaded->surfaceMaterials[1].has_value());
        QCOMPARE(loaded->placedPoints.size(), size_t(1));
        QVERIFY(loaded->placedPoints[0].normal.norm() > 0.99f);
        QCOMPARE(loaded->placedPoints[0].volume, 1.0f);
        QCOMPARE(loaded->placedPoints[0].pointType, std::string(POINT_TYPE_NONE));
    }
};

QTEST_MAIN(TestProjectFile)
#include "test_project_file.moc"
