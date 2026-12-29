#include "library_screen.hpp"

#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QListWidgetItem>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::library {

void LibraryWidget::refresh_catalog_views() {
  const int clean_wf = count_clean_workflows(catalog_.workflows);
  stat_workflows_->setText(QString("%1 (%2 clean)").arg(catalog_.workflows.size()).arg(clean_wf));
  stat_nodes_->setText(QString("%1 pinned").arg(catalog_.nodes.size()));

  style_pos_->setText(QString::fromStdString(catalog_.style.positive_prefix));
  style_neg_->setText(QString::fromStdString(catalog_.style.negative_block));
  const std::string lora =
      catalog_.style.lora_name.empty() ? "none pinned" : catalog_.style.lora_name;
  style_lora_->setText(QString("LoRA name: %1").arg(QString::fromStdString(lora)));

  const std::string q = search_edit_->text().toStdString();
  const bool issues_only = issues_only_check_->isChecked();
  auto wfs = filter_workflows(catalog_.workflows, q, issues_only);
  auto ps = filter_prompts(catalog_.prompts, q, issues_only);
  const QString sort_order = sort_combo_ ? sort_combo_->currentData().toString()
                                         : QStringLiteral("default");
  if (sort_order == "name_asc") {
    std::stable_sort(wfs.begin(), wfs.end(), [](const WorkflowEntry& a, const WorkflowEntry& b) {
      return QString::fromStdString(a.name).toLower() < QString::fromStdString(b.name).toLower();
    });
    std::stable_sort(ps.begin(), ps.end(), [](const PromptEntry& a, const PromptEntry& b) {
      return QString::fromStdString(a.asset_id).toLower() <
             QString::fromStdString(b.asset_id).toLower();
    });
  } else if (sort_order == "name_desc") {
    std::stable_sort(wfs.begin(), wfs.end(), [](const WorkflowEntry& a, const WorkflowEntry& b) {
      return QString::fromStdString(a.name).toLower() > QString::fromStdString(b.name).toLower();
    });
    std::stable_sort(ps.begin(), ps.end(), [](const PromptEntry& a, const PromptEntry& b) {
      return QString::fromStdString(a.asset_id).toLower() >
             QString::fromStdString(b.asset_id).toLower();
    });
  } else if (sort_order == "issues_first") {
    std::stable_sort(wfs.begin(), wfs.end(), [](const WorkflowEntry& a, const WorkflowEntry& b) {
      return a.issues.size() > b.issues.size();
    });
    std::stable_sort(ps.begin(), ps.end(), [](const PromptEntry& a, const PromptEntry& b) {
      return a.issues.size() > b.issues.size();
    });
  }

  stat_prompts_->setText(QString("%1 (%2 shown)").arg(catalog_.prompts.size()).arg(ps.size()));
  workflows_heading_->setText(QString("<b>Workflows (%1)</b>").arg(wfs.size()));
  prompts_heading_->setText(QString("<b>Prompts (%1)</b>").arg(ps.size()));

  workflows_list_->clear();
  for (const auto& w : wfs) {
    QStringList pipe;
    for (const auto& s : w.pipeline) pipe << QString::fromStdString(s);
    QString line = QString("%1 · [%2] · %3")
                       .arg(QString::fromStdString(w.name),
                            QString::fromStdString(w.format),
                            pipe.join(" -> "));
    if (!w.issues.empty()) {
      line += QString(" · %1 issue(s)").arg(w.issues.size());
    } else {
      line += " · ok";
    }
    workflows_list_->addItem(line);
  }

  prompts_list_->clear();
  for (const auto& p : ps) {
    QString line = QString("%1 · %2 · seed %3 · %4")
                       .arg(QString::fromStdString(p.asset_id),
                            QString::fromStdString(p.workflow),
                            p.seed.has_value() ? QString::number(*p.seed) : "none",
                            QString::fromStdString(p.target));
    line += p.issues.empty() ? " · ready" : " · issues";
    prompts_list_->addItem(line);
  }

  nodes_list_->clear();
  for (const auto& n : catalog_.nodes) {
    nodes_list_->addItem(QString("%1 · %2 · %3")
                             .arg(QString::fromStdString(n.id),
                                  QString::fromStdString(n.license),
                                  QString::fromStdString(n.short_commit())));
  }
}

void LibraryWidget::refresh_ledger_view() {
  const int verified = count_verified_models(ledger_.rows);
  stat_models_->setText(QString("%1 / %2").arg(verified).arg(ledger_.rows.size()));
  models_root_label_->setText(
      QString("%1. Hashing reads the whole file.").arg(QString::fromStdString(ledger_.models_root)));

  ledger_table_->setRowCount(static_cast<int>(ledger_.rows.size()));
  for (size_t i = 0; i < ledger_.rows.size(); ++i) {
    const auto& row = ledger_.rows[i];
    const int r = static_cast<int>(i);
    ledger_table_->setItem(r, 0, new QTableWidgetItem(QString::fromStdString(row.key)));
    ledger_table_->setItem(r, 1, new QTableWidgetItem(QString::fromStdString(row.license)));
    ledger_table_->setItem(r, 2, new QTableWidgetItem(QString::fromStdString(format_bytes(row.size))));
    ledger_table_->setItem(r, 3, new QTableWidgetItem(QString::fromStdString(ledger_row_status_label(row))));

    auto* btn = new QPushButton("Hash this file", ledger_table_);
    btn->setEnabled(row.present && hashing_key_ != row.key);
    const std::string key = row.key;
    connect(btn, &QPushButton::clicked, this, [this, key]() { hash_model_file(key); });
    ledger_table_->setCellWidget(r, 4, btn);
  }
}

void LibraryWidget::hash_model_file(const std::string& key) {
  hashing_key_ = key;
  hash_note_label_->setText(QString("Reading %1.").arg(QString::fromStdString(key)));
  hash_note_label_->show();
  refresh_ledger_view();

  api_.post("/ledger/hash", QByteArray::fromStdString(build_hash_request_payload(key)),
            [this, key](const rp::dashboard::ApiResponse& rep) {
    hashing_key_.clear();
    const QByteArray& body = rep.raw_body;
    const int st = rep.status;
    if (rep.ok) {
      HashResult res;
      if (parse_hash_result_json(std::string_view(body.constData(), body.size()), res)) {
        const QString note = res.matches
                                 ? QString("%1 matches the lock.").arg(QString::fromStdString(key))
                                 : QString("%1 hash differs.").arg(QString::fromStdString(key));
        hash_note_label_->setText(note);
        hash_note_label_->show();
        if (status_cb_) status_cb_(note.toStdString());
      }
    } else {
      const QString msg = st > 0 ? QString("HTTP %1: %2").arg(st).arg(rep.transport_error)
                                 : rep.transport_error;
      error_label_->setText(msg);
      error_label_->show();
      emit error_occurred(msg);
    }
    refresh_ledger_view();
  });
}

void LibraryWidget::load_vault_notes() {
  const int generation = ++vault_notes_generation_;
  api_.get(QString::fromStdString(vault_notes_path()),
           [this, generation](const rp::dashboard::ApiResponse& rep) {
    if (generation != vault_notes_generation_) return;
    if (!rep.ok) return;
    std::vector<VaultNoteSummary> parsed;
    std::string err;
    if (parse_vault_notes_json(std::string_view(rep.raw_body.constData(),
                                                static_cast<size_t>(rep.raw_body.size())),
                               parsed, &err)) {
      set_vault_notes(parsed);
    }
  });
}

}  // namespace rp::dashboard::library
