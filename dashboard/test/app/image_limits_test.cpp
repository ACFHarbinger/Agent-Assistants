#include <QImage>
#include <QImageReader>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include "app/image_limits.hpp"

class ImageLimitsTest : public QObject {
  Q_OBJECT

 private slots:
  void sourceArtPastQtsDefaultLimitDecodes() {
    QTemporaryDir dir;
    const auto path = dir.filePath("large.png");
    {
      QImage image(9000, 7500, QImage::Format_RGB32);  // 257 MB once decoded
      image.fill(Qt::darkGray);
      QVERIFY(image.save(path, "PNG"));
    }
    QImageReader::setAllocationLimit(256);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression("allocation limit"));
    QVERIFY(QImage(path).isNull());

    rp::dashboard::allow_large_art_images();

    QCOMPARE(QImage(path).size(), QSize(9000, 7500));
  }
};

QTEST_GUILESS_MAIN(ImageLimitsTest)
#include "image_limits_test.moc"
