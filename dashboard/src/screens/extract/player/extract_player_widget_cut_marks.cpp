#include "extract_player_widget.hpp"

namespace rp::dashboard::extract {

// Cut marks are held here, not in PlayerSession: they are a pending edit, so the
// session format does not change. They reset after Add Cut and when the active
// video changes (refresh_cut_marks_ui).

void ExtractPlayerWidget::set_cut_start_here() {
  if (!session_.active()) return;
  pending_cut_start_ms_ = current_position_ms();
  refresh_cut_marks_ui();
}

void ExtractPlayerWidget::set_cut_end_here() {
  if (!session_.active()) return;
  pending_cut_end_ms_ = current_position_ms();
  refresh_cut_marks_ui();
}

void ExtractPlayerWidget::clear_cut_marks() {
  pending_cut_start_ms_.reset();
  pending_cut_end_ms_.reset();
  refresh_cut_marks_ui();
}

void ExtractPlayerWidget::add_cut_from_marks() {
  if (!pending_cut_start_ms_.has_value() || !pending_cut_end_ms_.has_value()) {
    emit status_message("Set Cut Start and Cut End before adding a cut.");
    return;
  }
  const auto res = session_.add_cut(*pending_cut_start_ms_, *pending_cut_end_ms_);
  if (!res.ok) {
    const QString msg = QString::fromStdString(res.message);
    status_banner_->setText(msg);
    status_banner_->setStyleSheet("color: #feca57; padding: 2px 4px;");
    status_banner_->show();
    emit status_message(msg);
    return;
  }
  status_banner_->hide();
  pending_cut_start_ms_.reset();
  pending_cut_end_ms_.reset();
  refresh_ui_from_session();
  emit cuts_changed();
}

void ExtractPlayerWidget::refresh_cut_marks_ui() {
  if (!cut_start_btn_ || !cut_end_btn_ || !add_cut_btn_) return;
  const auto* cur = session_.active();
  const std::string path = cur ? cur->path : std::string();
  if (path != cut_marks_path_) {
    cut_marks_path_ = path;
    pending_cut_start_ms_.reset();
    pending_cut_end_ms_.reset();
  }
  const auto fmt = session_.preferences().time_format;
  const auto label = [fmt](const char* unset, const char* set, const std::optional<int64_t>& ms) {
    return ms.has_value() ? QString("%1 [%2]").arg(QString::fromLatin1(set),
                                                    QString::fromStdString(format_time_ms(*ms, fmt)))
                          : QString::fromLatin1(unset);
  };
  cut_start_btn_->setText(label("Set Cut Start", "Cut Start", pending_cut_start_ms_));
  cut_end_btn_->setText(label("Set Cut End", "Cut End", pending_cut_end_ms_));
  cut_start_btn_->setEnabled(cur != nullptr);
  cut_end_btn_->setEnabled(cur != nullptr);
  add_cut_btn_->setEnabled(cur != nullptr && pending_cut_start_ms_.has_value() &&
                           pending_cut_end_ms_.has_value() &&
                           *pending_cut_end_ms_ > *pending_cut_start_ms_);
}

}  // namespace rp::dashboard::extract
