#pragma once

#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QWidget>

#include "core/screen.h"
#include "net/api_link.hpp"
#include "provenance_join_model.hpp"

namespace rp::dashboard::provenance_join {

class ProvenanceJoinWidget : public QWidget {
  Q_OBJECT

 public:
  explicit ProvenanceJoinWidget(QWidget* parent = nullptr);
  void set_api_client(ApiClient* api);
  void apply_join(const JoinView& view);
  void apply_rerun(const RerunPreview& preview);
  const JoinView& view() const { return view_; }
  const RerunPreview& preview() const { return preview_; }

 private:
  void build_ui();
  void request_join();
  void request_rerun();
  void fill_table();

  ApiLink api_{this};
  JoinView view_;
  RerunPreview preview_;
  QLineEdit* path_edit_ = nullptr;
  QPushButton* join_btn_ = nullptr;
  QPushButton* rerun_btn_ = nullptr;
  QLabel* notice_ = nullptr;
  QLabel* facts_ = nullptr;
  QLabel* guessed_ = nullptr;
  QTableWidget* table_ = nullptr;
  QPlainTextEdit* rerun_view_ = nullptr;
};

class ProvenanceJoinScreen final : public Screen {
 public:
  explicit ProvenanceJoinScreen(QWidget* parent = nullptr) : parent_(parent) {}
  ScreenDescriptor descriptor() const override;
  QWidget* widget() override;
  void attach(const ScreenContext& ctx) override;

 private:
  QWidget* parent_;
  ProvenanceJoinWidget* widget_ = nullptr;
};

}  // namespace rp::dashboard::provenance_join
