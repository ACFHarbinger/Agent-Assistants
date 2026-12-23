#include "inspect_screen.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFont>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace rp::dashboard::inspect {

InspectWidget::Load InspectWidget::begin_load(bool is_a) {
    Load& load = is_a ? load_a_ : load_b_;
    if (load) load->store(false);
    load = std::make_shared<std::atomic<bool>>(true);
    (is_a ? error_a_ : error_b_).clear();
    (is_a ? new_a_ : new_b_) = false;  // decoded for the ref before this one, and never shown
    (is_a ? a_on_canvas_ : b_on_canvas_) = false;
    status_strip_->set_loading(QStringLiteral("Loading images for comparison…"));
    return load;
}

void InspectWidget::decode(bool is_a, const Load& load, std::function<QImage()> read, const QString& failure) {
    decode_pool_.start([this, is_a, load, read = std::move(read), failure] {
        if (!*load) return;  // replaced while it waited for a thread
        QMetaObject::invokeMethod(this, [this, is_a, load, image = read(), failure] {
            if (!*load) return;
            (is_a ? img_a_ : img_b_) = image;
            (is_a ? new_a_ : new_b_) = true;
            if (image.isNull()) fail_load(is_a, failure);
            end_load(is_a);
        }, Qt::QueuedConnection);
    });
}

void InspectWidget::end_load(bool is_a) {
    (is_a ? load_a_ : load_b_).reset();
    if (load_a_ || load_b_) {
        one_side_timer_->start();
        return;
    }
    show_loaded();
    const QString& error = error_b_.isEmpty() ? error_a_ : error_b_;
    if (error.isEmpty()) status_strip_->settle();
    else status_strip_->set_error(error);
}

void InspectWidget::show_loaded() {
    one_side_timer_->stop();
    const bool a = std::exchange(new_a_, false), b = std::exchange(new_b_, false);
    if (!a && !b) return;
    canvas_->set_images(img_a_, img_b_);
    if (a) a_on_canvas_ = !img_a_.isNull();
    if (b) b_on_canvas_ = !img_b_.isNull();
    // Only now, so that the name in the status is the picture on screen.
    if (a && !img_a_.isNull()) set_status("Loaded Image A.");
    if (b && !img_b_.isNull()) set_status("Loaded Image B.");
}

void InspectWidget::fail_load(bool is_a, const QString& message) {
    (is_a ? error_a_ : error_b_) = message;
    set_status(message);
}

void InspectWidget::drop_loads() {
    for (Load* load : {&load_a_, &load_b_}) {
        if (*load) (*load)->store(false);
        load->reset();
    }
    one_side_timer_->stop();
    new_a_ = new_b_ = false;
    error_a_.clear();
    error_b_.clear();
}

void InspectWidget::load_local(bool is_a, const QString& path, const QString& failure) {
    decode(is_a, begin_load(is_a), [path] { return path.isEmpty() ? QImage() : QImage(path); }, failure);
}

void InspectWidget::fetch_ref(bool is_a, const InspectRef& ref, const std::string& worktree) {
    (is_a ? worktree_a_ : worktree_b_) = worktree;
    QUrlQuery q;
    q.addQueryItem("root", QString::fromStdString(ref.root));
    q.addQueryItem("path", QString::fromStdString(ref.path));
    if (!worktree.empty()) q.addQueryItem("worktree", QString::fromStdString(worktree));
    const QString route = "/media/file?" + q.toString(QUrl::FullyEncoded);

    QPointer<InspectWidget> guard(this);
    api_.get_bytes(route, [guard, is_a, load = begin_load(is_a)](const rp::dashboard::ApiResponse& r) {
        if (!guard || !*load) return;
        if (!r.ok) {
            guard->fail_load(is_a, "Failed to fetch image: " + r.error);
            guard->end_load(is_a);
            return;
        }
        guard->decode(is_a, load, [body = r.raw_body] { return QImage::fromData(body); },
                      is_a ? "Image A could not be read as an image." : "Image B could not be read as an image.");
    });
}

void InspectWidget::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_BracketLeft) {
        set_mode(next_mode(canvas_->mode(), -1));
        return;
    }
    if (event->key() == Qt::Key_BracketRight) {
        set_mode(next_mode(canvas_->mode(), 1));
        return;
    }
    if (event->key() == Qt::Key_Space && canvas_->mode() == Mode::Blink) {
        canvas_->toggle_blink();
        return;
    }
    QWidget::keyPressEvent(event);
}

void InspectWidget::on_browse_a() {
    const QString f = QFileDialog::getOpenFileName(this, "Select Image A", QString(), "Images (*.png *.jpg *.jpeg *.webp)");
    if (!f.isEmpty()) {
        a_edit_->setText(f);
        ref_a_.reset();
        load_local(true, f, "Failed to load local Image A: " + f);
    }
}

void InspectWidget::on_browse_b() {
    const QString f = QFileDialog::getOpenFileName(this, "Select Image B", QString(), "Images (*.png *.jpg *.jpeg *.webp)");
    if (!f.isEmpty()) {
        b_edit_->setText(f);
        ref_b_.reset();
        load_local(false, f, "Failed to load local Image B: " + f);
    }
}

void InspectWidget::on_load_refs() {
    const std::string raw_a = a_edit_->text().trimmed().toStdString();
    const std::string raw_b = b_edit_->text().trimmed().toStdString();
    if (!raw_a.empty()) {
        if (auto r = parse_ref(raw_a)) {
            const bool same = ref_a_ && ref_text(*ref_a_) == ref_text(*r);
            ref_a_ = r;
            fetch_ref(true, *r, same ? worktree_a_ : worktree_);
        } else {
            ref_a_.reset();
            const QString path = QString::fromStdString(raw_a);
            load_local(true, path, "Failed to load local Image A: " + path);
        }
    }
    if (!raw_b.empty()) {
        if (auto r = parse_ref(raw_b)) {
            const bool same = ref_b_ && ref_text(*ref_b_) == ref_text(*r);
            ref_b_ = r;
            fetch_ref(false, *r, same ? worktree_b_ : worktree_);
        } else {
            ref_b_.reset();
            const QString path = QString::fromStdString(raw_b);
            load_local(false, path, "Failed to load local Image B: " + path);
        }
    }
}

void InspectWidget::on_submit_verdict(const QString& verdict) {
    if (!ref_b_.has_value()) {
        set_status("Image B must be a media root ref (root:path) to save a verdict.");
        return;
    }
    if (!b_on_canvas_) {
        set_status(load_b_ ? "Image B is still loading. Nothing was saved."
                           : "Image B did not load. Nothing was saved.");
        return;
    }
    // An A that is late or failed is not what B was compared with.
    const std::string note = rating_note(a_on_canvas_ ? ref_a_ : std::nullopt, mode_id(canvas_->mode()), note_edit_->text().toStdString());
    QJsonObject payload;
    payload["root"] = QString::fromStdString(ref_b_->root);
    payload["path"] = QString::fromStdString(ref_b_->path);
    payload["verdict"] = verdict;
    payload["score"] = score_combo_->currentData().toInt();
    payload["note"] = QString::fromStdString(note);
    payload["watched_all"] = true;
    if (!worktree_b_.empty()) payload["worktree"] = QString::fromStdString(worktree_b_);

    if (api_.has_shared()) {
        QPointer<InspectWidget> guard(this);
        api_.client()->post_json("/media/verdict", payload, [guard, verdict](const rp::dashboard::ApiResponse& r) {
            if (!guard) return;
            if (!r.ok) guard->set_status("Verdict failed: " + r.error);
            else guard->set_status("Saved Inspect verdict (" + verdict + ") for Image B.");
        });
        return;
    }
    set_status("Verdict ready (" + verdict + ") — connect control API to save.");
}

}  // namespace rp::dashboard::inspect
