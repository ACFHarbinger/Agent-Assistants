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

namespace rp::dashboard::inspect {

void InspectWidget::fetch_ref(bool is_a, const InspectRef& ref) {
    QUrlQuery q;
    q.addQueryItem("root", QString::fromStdString(ref.root));
    q.addQueryItem("path", QString::fromStdString(ref.path));
    if (!worktree_.empty()) q.addQueryItem("worktree", QString::fromStdString(worktree_));
    const QString route = "/media/file?" + q.toString(QUrl::FullyEncoded);

    QPointer<InspectWidget> guard(this);
    api_.get_bytes(route, [guard, is_a](const rp::dashboard::ApiResponse& r) {
        if (!guard) return;
        if (!r.ok) {
            guard->in_flight_ = 0;
            guard->set_status("Failed to fetch image: " + r.error);
            guard->status_strip_->set_error(QStringLiteral("Failed to fetch image: %1").arg(r.error));
            return;
        }
        QImage loaded;
        if (loaded.loadFromData(r.raw_body)) {
            if (is_a) guard->img_a_ = loaded;
            else guard->img_b_ = loaded;
            guard->canvas_->set_images(guard->img_a_, guard->img_b_);
            if (guard->in_flight_ > 0 && --guard->in_flight_ == 0) guard->status_strip_->settle();
            guard->set_status(is_a ? "Loaded Image A." : "Loaded Image B.");
        } else if (guard->in_flight_ > 0 && --guard->in_flight_ == 0) {
            guard->status_strip_->settle();
        }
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
        img_a_.load(f);
        canvas_->set_images(img_a_, img_b_);
    }
}

void InspectWidget::on_browse_b() {
    const QString f = QFileDialog::getOpenFileName(this, "Select Image B", QString(), "Images (*.png *.jpg *.jpeg *.webp)");
    if (!f.isEmpty()) {
        b_edit_->setText(f);
        ref_b_.reset();
        img_b_.load(f);
        canvas_->set_images(img_a_, img_b_);
    }
}

void InspectWidget::on_load_refs() {
    const std::string raw_a = a_edit_->text().trimmed().toStdString();
    const std::string raw_b = b_edit_->text().trimmed().toStdString();
    if (!raw_a.empty()) {
        if (auto r = parse_ref(raw_a)) {
            ref_a_ = r;
            fetch_ref(true, *r);
        } else {
            ref_a_.reset();
            if (!img_a_.load(QString::fromStdString(raw_a))) {
                img_a_ = QImage();
                set_status("Failed to load local Image A: " + QString::fromStdString(raw_a));
            }
        }
    }
    if (!raw_b.empty()) {
        if (auto r = parse_ref(raw_b)) {
            ref_b_ = r;
            fetch_ref(false, *r);
        } else {
            ref_b_.reset();
            if (!img_b_.load(QString::fromStdString(raw_b))) {
                img_b_ = QImage();
                set_status("Failed to load local Image B: " + QString::fromStdString(raw_b));
            }
        }
    }
    canvas_->set_images(img_a_, img_b_);
}

void InspectWidget::on_submit_verdict(const QString& verdict) {
    if (!ref_b_.has_value()) {
        set_status("Image B must be a media root ref (root:path) to save a verdict.");
        return;
    }
    const std::string note = rating_note(ref_a_, mode_id(canvas_->mode()), note_edit_->text().toStdString());
    QJsonObject payload;
    payload["root"] = QString::fromStdString(ref_b_->root);
    payload["path"] = QString::fromStdString(ref_b_->path);
    payload["verdict"] = verdict;
    payload["score"] = score_combo_->currentData().toInt();
    payload["note"] = QString::fromStdString(note);
    payload["watched_all"] = true;
    if (!worktree_.empty()) payload["worktree"] = QString::fromStdString(worktree_);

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
