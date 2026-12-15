#include "library_frame.hpp"
#include "private_catalog_controls.hpp"

#include <QDialog>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QPointer>
#include <QProcess>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>

namespace rp::dashboard::private_catalog {
namespace {

const QString formats = "matroska,webm,mov,mp4,m4a,3gp,3g2,mj2,avi,asf,flv,mpeg,mpegts,ogg";

bool readable(const QFileInfo& file) {
  return file.isAbsolute() && !file.isSymLink() && file.isFile() && file.isReadable();
}

class FrameDialog final : public QDialog {
 public:
  FrameDialog(QWidget* parent, const QJsonArray& episodes, std::function<void(QImage)> submit)
      : QDialog(parent) {
    setObjectName("libraryFrameDialog");
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("Extract a cover from video"));
    resize(720, 540);
    auto* layout = new QVBoxLayout(this);
    auto* form = new QFormLayout;
    layout->addLayout(form);
    video_ = new QComboBox;
    video_->setObjectName("frameVideo");
    video_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    for (const auto& value : episodes) {
      const auto episode = value.toObject();
      const auto path = episode["path"].toString();
      if (path.isEmpty()) continue;
      auto title = episode["source"].toString();
      if (!title.isEmpty()) title += " · ";
      title += tr("#%1  %2").arg(episode["number"].toInt()).arg(QFileInfo(path).fileName());
      video_->addItem(title, path);
    }
    form->addRow(tr("Video"), video_);
    auto* seek = new QHBoxLayout;
    time_ = new QDoubleSpinBox;
    time_->setObjectName("frameTime");
    time_->setDecimals(3);
    time_->setRange(0, 86400);
    time_->setSuffix(tr(" s"));
    seek->addWidget(time_, 1);
    preview_ = button(tr("Preview"), "framePreview", this);
    preview_->setDefault(true);
    seek->addWidget(preview_);
    form->addRow(tr("Time in seconds"), seek);

    slider_ = new QSlider(Qt::Horizontal);
    slider_->setObjectName("frameSlider");
    slider_->setAccessibleName(tr("Video position"));
    layout->addWidget(slider_);
    image_ = plain_label(this);
    image_->setObjectName("frameImage");
    image_->setAlignment(Qt::AlignCenter);
    image_->setMinimumSize(260, 160);
    image_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    layout->addWidget(image_, 1);
    auto* actions = new QHBoxLayout;
    actions->addStretch();
    auto* cancel = button(tr("Cancel"), "frameCancel", this);
    actions->addWidget(cancel);
    use_ = button(tr("Use frame"), "frameUse", this);
    use_->setProperty("role", "primary");
    actions->addWidget(use_);
    layout->addLayout(actions);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(use_, &QPushButton::clicked, this, [this, submit = std::move(submit)] {
      if (frame_.isNull()) return;
      auto frame = frame_;
      accept();
      submit(frame);
    });
    debounce_.setSingleShot(true);
    connect(&debounce_, &QTimer::timeout, this, &FrameDialog::extract);
    connect(video_, &QComboBox::currentIndexChanged, this, &FrameDialog::loadVideo);
    connect(slider_, &QSlider::valueChanged, this, [this](int ms) { time_->setValue(ms / 1000.0); });
    connect(time_, &QDoubleSpinBox::valueChanged, this, [this](double seconds) {
      const QSignalBlocker block(slider_);
      slider_->setValue(qRound(seconds * 1000));
      invalidate();
      debounce_.start(180);
    });
    connect(preview_, &QPushButton::clicked, this, &FrameDialog::extract);
    loadVideo();
  }

 private:
  void loadVideo() {
    invalidate();
    if (probe_) {
      probe_->disconnect(this);
      probe_->kill();
      probe_->deleteLater();
      probe_ = nullptr;
    }
    const QSignalBlocker block(time_), quiet(slider_);
    time_->setMaximum(86400);
    time_->setValue(0);
    slider_->setEnabled(false);
    slider_->setValue(0);
    const QFileInfo file(video_->currentData().toString());
    if (!video_->count()) return;
    if (!readable(file)) {
      image_->setText(tr("The selected video is missing or unreadable."));
      return;
    }

    // Duration is optional. Seeking by seconds still works when ffprobe is unavailable.
    auto* probe = new QProcess(this);
    probe_ = probe;
    useDefault_ = true;
    probe->setStandardErrorFile(QProcess::nullDevice());
    connect(probe, &QProcess::finished, this, [this, probe](int code, QProcess::ExitStatus status) {
      probe_ = nullptr;
      probe->deleteLater();
      const double duration = probe->readAllStandardOutput().trimmed().toDouble();
      if (code || status != QProcess::NormalExit || !(duration > 0 && duration <= 86400)) return;
      const QSignalBlocker block(slider_);
      slider_->setRange(0, qMax(0, int(duration * 1000) - 1));
      slider_->setSingleStep(100);
      slider_->setPageStep(1000);
      slider_->setValue(qRound(time_->value() * 1000));
      slider_->setEnabled(true);
      if (useDefault_) time_->setValue(duration / 10);
    });
    QTimer::singleShot(5000, probe, [probe] { probe->kill(); });
    probe->start("ffprobe", {"-v", "error", "-max_alloc", "134217728",
                            "-protocol_whitelist", "file", "-format_whitelist", formats,
                            "-show_entries", "format=duration", "-of", "csv=p=0",
                            file.absoluteFilePath()});
  }

  void invalidate() {
    useDefault_ = false;
    debounce_.stop();
    // An earlier seek may finish after the episode or time changes.
    if (pending_) {
      pending_->disconnect(this);
      pending_->kill();
      pending_->deleteLater();
      pending_ = nullptr;
    }
    frame_ = {};
    use_->setEnabled(false);
    preview_->setEnabled(video_->count() > 0);
    image_->setText(video_->count() ? tr("Choose a time and click Preview.")
                                   : tr("No video files are associated with this entry."));
  }

  void extract() {
    const QFileInfo file(video_->currentData().toString());
    invalidate();
    if (!readable(file)) {
      image_->setText(tr("The selected video is missing or unreadable."));
      return;
    }
    preview_->setEnabled(false);
    image_->setText(tr("Extracting frame…"));
    auto* process = new QProcess(this);
    pending_ = process;
    process->setStandardErrorFile(QProcess::nullDevice());
    connect(process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
      if (error != QProcess::FailedToStart) return;
      invalidate();
      image_->setText(tr("Could not start FFmpeg. Check that ffmpeg is installed."));
    });
    connect(process, &QProcess::finished, this, [this, process](int code, QProcess::ExitStatus status) {
      pending_ = nullptr;
      process->deleteLater();
      preview_->setEnabled(true);
      if (status == QProcess::NormalExit && code == 0)
        frame_ = QImage::fromData(process->readAllStandardOutput(), "PNG");
      if (frame_.isNull()) {
        image_->setText(tr("No frame found. Try an earlier time or a different video."));
        return;
      }
      image_->setPixmap(QPixmap::fromImage(frame_).scaled(image_->size(), Qt::KeepAspectRatio,
                                                         Qt::SmoothTransformation));
      use_->setEnabled(true);
    });
    QTimer::singleShot(20000, this, [this, job = QPointer<QProcess>(process)] {
      if (!job || job != pending_) return;
      invalidate();
      image_->setText(tr("Frame extraction timed out. Try another time or video."));
    });
    // Decode one local video frame. Exclude network protocols and playlist demuxers.
    process->start("ffmpeg", {
        "-nostdin", "-v", "error", "-max_alloc", "134217728", "-threads", "2",
        "-filter_threads", "1", "-protocol_whitelist", "file", "-format_whitelist",
        formats,
        "-ss", QString::number(time_->value(), 'f', 3), "-i", file.absoluteFilePath(),
        "-map", "0:V:0", "-an", "-sn", "-frames:v", "1", "-vf",
        "scale='min(iw,1280)':'min(ih,1280)':force_original_aspect_ratio=decrease",
        "-pix_fmt", "rgb24", "-threads", "1", "-f", "image2pipe", "-c:v", "png", "pipe:1"});
  }

  QComboBox* video_;
  QDoubleSpinBox* time_;
  QLabel* image_;
  QPushButton *use_, *preview_;
  QSlider* slider_;
  QTimer debounce_;
  bool useDefault_ = false;
  QProcess* probe_ = nullptr;
  QProcess* pending_ = nullptr;
  QImage frame_;
};

}  // namespace

void openLibraryFrame(QWidget* parent, const QJsonArray& episodes, std::function<void(QImage)> accept) {
  auto* dialog = new FrameDialog(parent, episodes, std::move(accept));
  dialog->open();
}

}  // namespace rp::dashboard::private_catalog
