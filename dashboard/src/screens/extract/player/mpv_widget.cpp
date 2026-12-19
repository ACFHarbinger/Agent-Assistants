#include "mpv_widget.hpp"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QMetaObject>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QOpenGLWidget>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <clocale>
#include <cstring>

#include "shortcuts.hpp"

namespace rp::dashboard::extract {

class MpvGlSurface final : public QOpenGLWidget {
 public:
  explicit MpvGlSurface(MpvWidget* owner) : QOpenGLWidget(owner), owner_(owner) {
    setAttribute(Qt::WA_TransparentForMouseEvents);
  }

 protected:
  void initializeGL() override { owner_->initialize_gl(this); }
  void paintGL() override { owner_->paint_gl(this); }

 private:
  MpvWidget* owner_;
};

bool MpvWidget::desktop_opengl_available() {
  const QString platform = QGuiApplication::platformName();
  // Desktop platforms only: elsewhere (offscreen, minimal, vnc, eglfs...) a
  // QOpenGLWidget can SIGSEGV or come up empty with no error to fall back on.
  return platform == QLatin1String("xcb") || platform.startsWith(QLatin1String("wayland")) ||
         platform == QLatin1String("windows") || platform == QLatin1String("cocoa");
}

MpvWidget::MpvWidget(QWidget* parent) : QWidget(parent) {
  setMinimumSize(320, 180);
  setFocusPolicy(Qt::ClickFocus);
  setMouseTracking(true);

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);
  if (desktop_opengl_available()) {
    surface_ = new MpvGlSurface(this);
  } else {
    surface_ = new QWidget(this);
    surface_->setStyleSheet(QStringLiteral("background-color: #0b0d12;"));
    gl_initialized_ = true;
  }
  layout->addWidget(surface_);

  std::setlocale(LC_NUMERIC, "C");
  MpvEngineOptions opts;
  opts.vo = "libmpv";
  opts.ao = "auto";
  opts.start_muted = true;
  opts.start_volume = 0;

  std::string err;
  if (!engine_.init(opts, &err)) {
    emit error_occurred(QString::fromStdString(err));
    return;
  }

  auto alive = alive_;
  engine_.set_wakeup_callback([this, alive]() {
    if (!alive->load(std::memory_order_acquire)) return;
    QMetaObject::invokeMethod(
        this,
        [this, alive]() {
          if (alive->load(std::memory_order_acquire)) {
            on_mpv_events();
          }
        },
        Qt::QueuedConnection);
  });
  engine_.set_state_changed_callback([this, alive](const MpvSnapshot& snap) {
    if (!alive->load(std::memory_order_acquire)) return;
    emit state_updated(snap);
    if (!snap.last_error.empty()) {
      emit error_occurred(QString::fromStdString(snap.last_error));
    }
  });
}

MpvWidget::~MpvWidget() {
  alive_->store(false, std::memory_order_release);
  engine_.set_wakeup_callback(nullptr);
  engine_.set_render_update_callback(nullptr);
  engine_.set_state_changed_callback(nullptr);
  if (auto* gl = qobject_cast<QOpenGLWidget*>(surface_)) {
    if (QOpenGLContext* gl_ctx = gl->context()) {
      disconnect(gl_ctx, &QOpenGLContext::aboutToBeDestroyed, this,
                 &MpvWidget::on_gl_context_about_to_destroy);
      gl->makeCurrent();
      engine_.destroy_render_context();
      gl->doneCurrent();
    }
  }
  engine_.shutdown();
  QCoreApplication::removePostedEvents(this);
}

void MpvWidget::set_wheel_seek_ms(int64_t ms) {
  wheel_seek_ms_ = std::clamp<int64_t>(ms, kMinWheelSeekMs, kMaxWheelSeekMs);
}

void* MpvWidget::get_proc_address(void* ctx, const char* name) {
  auto* gl_ctx = static_cast<QOpenGLContext*>(ctx);
  if (!gl_ctx) {
    gl_ctx = QOpenGLContext::currentContext();
  }
  if (!gl_ctx || !name) {
    return nullptr;
  }
  return reinterpret_cast<void*>(gl_ctx->getProcAddress(name));
}

void MpvWidget::initialize_gl(QOpenGLWidget* surface) {
  QOpenGLContext* gl_ctx = surface->context();
  if (!gl_ctx || !engine_.is_initialized()) {
    return;
  }

  connect(gl_ctx, &QOpenGLContext::aboutToBeDestroyed, this,
          &MpvWidget::on_gl_context_about_to_destroy, Qt::DirectConnection);

  std::string err;
  if (!engine_.init_opengl_render(&MpvWidget::get_proc_address, gl_ctx, &err)) {
    emit error_occurred(QString::fromStdString(err));
    return;
  }

  auto alive = alive_;
  engine_.set_render_update_callback([this, alive]() {
    if (!alive->load(std::memory_order_acquire)) return;
    QMetaObject::invokeMethod(
        this,
        [this, alive]() {
          if (alive->load(std::memory_order_acquire)) {
            on_render_update();
          }
        },
        Qt::QueuedConnection);
  });
  gl_initialized_ = true;

  if (!pending_open_path_.isEmpty()) {
    const QString path = pending_open_path_;
    const bool paused = pending_open_paused_;
    const int64_t pos = pending_open_pos_ms_;
    pending_open_path_.clear();
    open_file(path, paused, pos);
  }
}

void MpvWidget::paint_gl(QOpenGLWidget* surface) {
  if (!engine_.has_render_context()) {
    return;
  }
  const qreal dpr = surface->devicePixelRatioF();
  const int w = std::max(1, static_cast<int>(surface->width() * dpr));
  const int h = std::max(1, static_cast<int>(surface->height() * dpr));
  engine_.render_opengl(static_cast<int>(surface->defaultFramebufferObject()), w, h, true);
  engine_.report_swap();
}

void MpvWidget::on_gl_context_about_to_destroy() {
  if (auto* gl = qobject_cast<QOpenGLWidget*>(surface_)) {
    gl->makeCurrent();
    engine_.destroy_render_context();
    gl->doneCurrent();
  }
  gl_initialized_ = false;
}

void MpvWidget::on_mpv_events() { engine_.poll_events(0.0); }

void MpvWidget::on_render_update() {
  if (engine_.render_update_needed() && surface_) {
    surface_->update();
  }
}

bool MpvWidget::open_file(const QString& path, bool start_paused, int64_t initial_pos_ms) {
  if (path.isEmpty()) return false;
  if (!gl_initialized_) {
    pending_open_path_ = path;
    pending_open_paused_ = start_paused;
    pending_open_pos_ms_ = initial_pos_ms;
    return true;
  }
  std::string err;
  if (!engine_.open_file(path.toStdString(), start_paused, initial_pos_ms, &err)) {
    emit error_occurred(QString::fromStdString(err));
    return false;
  }
  return true;
}

void MpvWidget::play() { engine_.play(); }
void MpvWidget::pause() { engine_.pause(); }
void MpvWidget::toggle_pause() { engine_.toggle_pause(); }
void MpvWidget::seek_absolute_ms(int64_t ms, bool exact) { engine_.seek_absolute_ms(ms, exact); }
void MpvWidget::seek_relative_ms(int64_t delta_ms, bool exact) {
  engine_.seek_relative_ms(delta_ms, exact);
}
void MpvWidget::frame_step() { engine_.frame_step(); }
void MpvWidget::frame_back_step() { engine_.frame_back_step(); }
void MpvWidget::set_speed(double speed) { engine_.set_speed(speed); }
void MpvWidget::set_volume(int volume) { engine_.set_volume(volume); }
void MpvWidget::set_muted(bool muted) { engine_.set_muted(muted); }
void MpvWidget::set_ab_loop(std::optional<int64_t> a_ms, std::optional<int64_t> b_ms) {
  engine_.set_ab_loop(a_ms, b_ms);
}
void MpvWidget::clear_ab_loop() { engine_.clear_ab_loop(); }

QImage MpvWidget::grab_current_frame() {
  std::vector<uint8_t> bgra;
  int w = 0;
  int h = 0;
  if (!engine_.grab_screenshot_raw_bgra(bgra, w, h) || w <= 0 || h <= 0) {
    return QImage();
  }
  QImage img(w, h, QImage::Format_ARGB32);
  const size_t row_bytes = static_cast<size_t>(w) * 4;
  for (int y = 0; y < h; ++y) {
    std::memcpy(img.scanLine(y), bgra.data() + static_cast<size_t>(y) * row_bytes, row_bytes);
  }
  return img;
}

void MpvWidget::mousePressEvent(QMouseEvent* event) {
  if (event->button() == Qt::LeftButton) {
    toggle_pause();
    emit playback_toggled_by_click();
    event->accept();
    return;
  }
  if (event->button() == Qt::RightButton) {
    emit context_menu_requested(event->globalPosition().toPoint());
    event->accept();
    return;
  }
  QWidget::mousePressEvent(event);
}

void MpvWidget::mouseDoubleClickEvent(QMouseEvent* event) {
  if (event->button() == Qt::LeftButton) {
    emit fullscreen_toggle_requested();
    event->accept();
    return;
  }
  QWidget::mouseDoubleClickEvent(event);
}

void MpvWidget::wheelEvent(QWheelEvent* event) {
  const int delta_y = event->angleDelta().y();
  if (delta_y == 0) {
    QWidget::wheelEvent(event);
    return;
  }
  int steps = delta_y / 120;
  if (steps == 0) {
    steps = (delta_y > 0) ? 1 : -1;
  }
  const bool shift = event->modifiers().testFlag(Qt::ShiftModifier);
  const int64_t delta_ms = compute_wheel_seek_delta_ms(steps, wheel_seek_ms_, shift);
  if (delta_ms != 0) {
    emit wheel_seek_requested(static_cast<qint64>(delta_ms));
    event->accept();
    return;
  }
  QWidget::wheelEvent(event);
}

}  // namespace rp::dashboard::extract
