#include "screens/atlas/shell/atlas_connection_panel_detail.hpp"

namespace rp::dashboard::atlas_shell {

using namespace detail_atlas_connection_panel;

void AtlasConnectionPanel::render_result() {
  clear_results_layout();

  if (!result_.active()) {
    summary_label_->setStyleSheet(QStringLiteral(
        "QLabel { background: #19110d; color: #bfb09e; border: 1px solid #443022; "
        "border-radius: 6px; padding: 6px 8px; font-size: 11px; }"));
    summary_label_->setText(
        QStringLiteral("Pick two §7 graph entities or use Ctrl+K → Connect to highlight shortest "
                       "paths (up to 3 hops)."));
    return;
  }

  if (!result_.found) {
    summary_label_->setStyleSheet(QStringLiteral(
        "QLabel { background: #2a1513; color: #f5c2b6; border: 1px solid #a15242; "
        "border-radius: 6px; padding: 7px 9px; font-size: 11px; font-weight: bold; }"));
    summary_label_->setText(QString::fromStdString(result_.summary));
    return;
  }

  summary_label_->setStyleSheet(QStringLiteral(
      "QLabel { background: #261d11; color: #f7e3bd; border: 1px solid #b58b42; "
      "border-radius: 6px; padding: 7px 9px; font-size: 11px; font-weight: bold; }"));
  summary_label_->setText(QString::fromStdString(result_.summary));

  if (result_.hop_count == 0) return;

  const std::size_t total_paths = result_.paths.size();
  for (std::size_t pi = 0; pi < total_paths; ++pi) {
    const auto& path = result_.paths[pi];

    auto* path_box = new QFrame(this);
    path_box->setMinimumWidth(0);
    path_box->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
    path_box->setStyleSheet(QStringLiteral(
        "QFrame { background: #1b120e; border: 1px solid #4c3627; border-radius: 7px; }"));
    auto* p_lay = new QVBoxLayout(path_box);
    p_lay->setContentsMargins(8, 7, 8, 7);
    p_lay->setSpacing(6);

    // Clickable, naturally-wrapping breadcrumb route header.
    QStringList linked_crumbs;
    for (const auto& nid : path.node_ids) {
      const QString qid = QString::fromStdString(nid);
      const QString ndisp = QString::fromStdString(
          index_ ? graph_node_display(*index_, nid) : nid);
      linked_crumbs << QStringLiteral("<a href=\"%1\" style=\"color:#f6d37b;text-decoration:none;\">%2</a>")
                           .arg(qid.toHtmlEscaped(), ndisp.toHtmlEscaped());
    }
    const QString route_html =
        (total_paths > 1
             ? QStringLiteral("<span style=\"color:#c4aa8e;\">Path %1/%2 ·</span> ").arg(pi + 1).arg(total_paths)
             : QString{}) +
        linked_crumbs.join(QStringLiteral(" <span style=\"color:#8c735f;\">→</span> "));

    auto* chain_lbl = new QLabel(route_html, path_box);
    chain_lbl->setTextFormat(Qt::RichText);
    chain_lbl->setWordWrap(true);
    chain_lbl->setMinimumWidth(0);
    chain_lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
    chain_lbl->setStyleSheet(QStringLiteral(
        "QLabel { background: transparent; border: none; color: #f6d37b; "
        "font-weight: bold; font-size: 11px; }"));
    connect(chain_lbl, &QLabel::linkActivated, this,
            [this](const QString& id) { emit entity_selected(id); });
    p_lay->addWidget(chain_lbl);

    // Each hop's §7 edge(s): label, style (decided/inferred/open), verbatim source quote.
    for (std::size_t si = 0; si < path.steps.size(); ++si) {
      const auto& step = path.steps[si];
      for (const PathEdgeEvidence& ev : step.edges) {
        ++rendered_edge_cards_;
        auto* card = new QFrame(path_box);
        card->setMinimumWidth(0);
        card->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
        const QString card_border = ev.decided ? QStringLiteral("1px solid #493426")
                                               : QStringLiteral("1px dashed #915c2d");
        card->setStyleSheet(
            QStringLiteral("QFrame { background: #140d0a; border: %1; border-radius: 6px; }")
                .arg(card_border));
        auto* c_lay = new QVBoxLayout(card);
        c_lay->setContentsMargins(8, 6, 8, 6);
        c_lay->setSpacing(4);

        // Top row: hop endpoints (original §7 edge direction) + status/style pill.
        auto* top = new QHBoxLayout();
        top->setSpacing(6);
        const QString ef_disp = QString::fromStdString(
            index_ ? graph_node_display(*index_, ev.edge_from) : ev.edge_from);
        const QString et_disp = QString::fromStdString(
            index_ ? graph_node_display(*index_, ev.edge_to) : ev.edge_to);
        auto* dir_lbl = new QLabel(
            QStringLiteral("%1. %2 %3 %4")
                .arg(si + 1)
                .arg(ef_disp, style_arrow_symbol(ev.style), et_disp),
            card);
        dir_lbl->setWordWrap(true);
        dir_lbl->setMinimumWidth(0);
        dir_lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
        dir_lbl->setStyleSheet(QStringLiteral(
            "QLabel { background: transparent; border: none; color: #d8c7b5; "
            "font-size: 11px; font-weight: bold; }"));
        top->addWidget(dir_lbl, 1);

        auto* status_pill = new QLabel(
            QStringLiteral("%1 · %2")
                .arg(QString::fromStdString(edge_status_label(ev.status)),
                     QString::fromStdString(ev.style)),
            card);
        status_pill->setStyleSheet(status_pill_style(ev.status));
        top->addWidget(status_pill, 0, Qt::AlignTop);
        c_lay->addLayout(top);

        // Label row (honoring Rule 4: show_mechanics_).
        const std::string shown_str = show_mechanics_ ? ev.label : ev.lore_label;
        QString label_text = QString::fromStdString(shown_str);
        if (label_text.isEmpty() && !ev.label.empty()) {
          label_text =
              QStringLiteral("§7 relationship (enable GDD / Mechanics to show gate title)");
        }
        auto* label_lbl = new QLabel(label_text, card);
        label_lbl->setWordWrap(true);
        label_lbl->setMinimumWidth(0);
        label_lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
        label_lbl->setStyleSheet(QStringLiteral(
            "QLabel { background: transparent; border: none; color: #f4e7d6; font-size: 12px; }"));
        c_lay->addWidget(label_lbl);

        // Source quote + read-only Open Source button.
        const QString quote_text = clean_quote(ev.source.quote);
        if (!quote_text.isEmpty()) {
          auto* quote_lbl = new QLabel(QStringLiteral("“%1”").arg(quote_text), card);
          quote_lbl->setWordWrap(true);
          quote_lbl->setMinimumWidth(0);
          quote_lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
          quote_lbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
          quote_lbl->setStyleSheet(QStringLiteral(
              "QLabel { background: #1d1410; color: #c7b49f; border: none; "
              "border-left: 2px solid #6b4e35; padding: 3px 6px; "
              "font-family: monospace; font-size: 10px; }"));
          c_lay->addWidget(quote_lbl);
        }

        if (!ev.source.file.empty()) {
          auto* src_row = new QHBoxLayout();
          src_row->setSpacing(6);
          QString file_short = QString::fromStdString(ev.source.file);
          const int slash = file_short.lastIndexOf(QLatin1Char('/'));
          if (slash >= 0) file_short = file_short.mid(slash + 1);
          QString cite = file_short;
          if (!ev.source.anchor.empty()) {
            cite += QString::fromStdString(ev.source.anchor);
          } else if (ev.source.line > 0) {
            cite += QStringLiteral(":%1").arg(ev.source.line);
          }
          auto* cite_lbl = new QLabel(cite, card);
          cite_lbl->setToolTip(QString::fromStdString(ev.source.file + ev.source.anchor));
          cite_lbl->setMinimumWidth(0);
          cite_lbl->setWordWrap(true);
          cite_lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
          cite_lbl->setStyleSheet(QStringLiteral(
              "QLabel { background: transparent; border: none; color: #9c8673; font-size: 10px; }"));
          src_row->addWidget(cite_lbl, 1);

          auto* open_btn = new QPushButton(QStringLiteral("Open Source"), card);
          open_btn->setObjectName(QStringLiteral("atlasConnectOpenSourceBtn"));
          open_btn->setFixedHeight(20);
          open_btn->setStyleSheet(QStringLiteral(
              "QPushButton { background: #261b15; color: #d9c6b2; border: 1px solid #593e2e; "
              "border-radius: 4px; padding: 0 7px; font-size: 10px; }"
              "QPushButton:hover { border-color: #f6d37b; color: #f6d37b; }"));
          const QString f = QString::fromStdString(ev.source.file);
          const QString a = QString::fromStdString(ev.source.anchor);
          const int ln = ev.source.line;
          connect(open_btn, &QPushButton::clicked, this,
                  [this, f, a, ln]() { emit source_requested(f, a, ln); });
          src_row->addWidget(open_btn, 0, Qt::AlignTop);
          c_lay->addLayout(src_row);
        }

        p_lay->addWidget(card);
      }
    }

    results_layout_->addWidget(path_box);
  }
}

// ---------------------------------------------------------------------------
// AtlasConnectDialog (Ctrl+K "Connect two entities…")
// ---------------------------------------------------------------------------

AtlasConnectDialog::AtlasConnectDialog(const AtlasIndex& index, const QString& initial_from,
                                       const QString& initial_to, bool initial_decided_only,
                                       QWidget* parent)
    : QDialog(parent), index_(index) {
  setWindowTitle(QStringLiteral("Connect Entities — §7 Relationship Path Finder"));
  setMinimumWidth(440);
  setStyleSheet(QStringLiteral(
      "QDialog { background: #1c130f; color: #f0e2d0; }"
      "QLabel { color: #e2d1be; }"
      "QLineEdit { background: #140d0a; color: #f0e2d0; border: 1px solid #593e2e; "
      "border-radius: 5px; padding: 6px 8px; }"
      "QLineEdit:focus { border-color: #c49a45; }"));

  auto* lay = new QVBoxLayout(this);
  lay->setContentsMargins(16, 14, 16, 14);
  lay->setSpacing(10);

  auto* subtitle = new QLabel(
      QStringLiteral("Highlight the shortest §7 path(s) between two entities (up to 3 hops)."),
      this);
  subtitle->setWordWrap(true);
  subtitle->setStyleSheet(QStringLiteral("QLabel { color: #cbb69e; font-size: 12px; }"));
  lay->addWidget(subtitle);

  quick_edit_ = new QLineEdit(this);
  quick_edit_->setPlaceholderText(
      QStringLiteral("Quick type: e.g. \"Connect Scarlett and Thalassa\" or pick below…"));
  lay->addWidget(quick_edit_);

  parse_hint_label_ = new QLabel(this);
  parse_hint_label_->setStyleSheet(QStringLiteral("QLabel { color: #8ae6c1; font-size: 11px; }"));
  parse_hint_label_->hide();
  lay->addWidget(parse_hint_label_);

  from_combo_ = new QComboBox(this);
  from_combo_->setStyleSheet(combo_style());
  to_combo_ = new QComboBox(this);
  to_combo_->setStyleSheet(combo_style());
  from_combo_->addItem(QStringLiteral("— pick entity A —"), QString{});
  to_combo_->addItem(QStringLiteral("— pick entity B —"), QString{});
  for (const auto& ch : sorted_graph_choices(&index_)) {
    from_combo_->addItem(ch.display, ch.id);
    to_combo_->addItem(ch.display, ch.id);
  }
  select_combo_by_id(from_combo_, initial_from);
  select_combo_by_id(to_combo_, initial_to);

  auto* row_a = new QHBoxLayout();
  row_a->addWidget(new QLabel(QStringLiteral("From (A):"), this));
  row_a->addWidget(from_combo_, 1);
  lay->addLayout(row_a);

  auto* row_b = new QHBoxLayout();
  row_b->addWidget(new QLabel(QStringLiteral("To (B):"), this));
  row_b->addWidget(to_combo_, 1);
  lay->addLayout(row_b);

  decided_only_check_ = new QCheckBox(QStringLiteral("Decided only (avoid inferred / open)"), this);
  decided_only_check_->setChecked(initial_decided_only);
  lay->addWidget(decided_only_check_);

  auto* btns = new QHBoxLayout();
  btns->addStretch(1);
  auto* cancel_btn = new QPushButton(QStringLiteral("Cancel"), this);
  cancel_btn->setStyleSheet(QStringLiteral(
      "QPushButton { background: #261b15; color: #d9c6b2; border: 1px solid #593e2e; "
      "border-radius: 5px; padding: 6px 14px; }"));
  connect(cancel_btn, &QPushButton::clicked, this, &QDialog::reject);
  btns->addWidget(cancel_btn);

  connect_btn_ = new QPushButton(QStringLiteral("Find Shortest Path"), this);
  connect_btn_->setDefault(true);
  connect_btn_->setStyleSheet(QStringLiteral(
      "QPushButton { background: #5a3f1d; color: #f7e3bd; border: 1px solid #c49a45; "
      "border-radius: 5px; padding: 6px 16px; font-weight: bold; }"
      "QPushButton:hover { background: #6e4e25; }"
      "QPushButton:disabled { background: #2a2018; color: #6e5a4b; border-color: #3d2e22; }"));
  connect(connect_btn_, &QPushButton::clicked, this, &QDialog::accept);
  btns->addWidget(connect_btn_);
  lay->addLayout(btns);

  auto sync_ok = [this]() {
    connect_btn_->setEnabled(!selected_from_id().isEmpty() && !selected_to_id().isEmpty());
  };
  connect(quick_edit_, &QLineEdit::textChanged, this, [this, sync_ok]() {
    apply_quick_query();
    sync_ok();
  });
  connect(from_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this,
          [sync_ok](int) { sync_ok(); });
  connect(to_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this,
          [sync_ok](int) { sync_ok(); });
  sync_ok();
}

void AtlasConnectDialog::apply_quick_query() {
  const QString raw = quick_edit_->text().trimmed();
  if (raw.isEmpty()) {
    parse_hint_label_->hide();
    return;
  }
  const auto parsed = parse_connect_query(index_, raw.toStdString());
  if (parsed.has_value()) {
    select_combo_by_id(from_combo_, QString::fromStdString(parsed->first));
    select_combo_by_id(to_combo_, QString::fromStdString(parsed->second));
    parse_hint_label_->setText(
        QStringLiteral("Matched: %1 ↔ %2")
            .arg(QString::fromStdString(graph_node_display(index_, parsed->first)),
                 QString::fromStdString(graph_node_display(index_, parsed->second))));
    parse_hint_label_->show();
  } else {
    parse_hint_label_->hide();
  }
}

QString AtlasConnectDialog::selected_from_id() const {
  return from_combo_ ? from_combo_->currentData().toString() : QString{};
}

QString AtlasConnectDialog::selected_to_id() const {
  return to_combo_ ? to_combo_->currentData().toString() : QString{};
}

bool AtlasConnectDialog::decided_only() const {
  return decided_only_check_ && decided_only_check_->isChecked();
}

}  // namespace rp::dashboard::atlas_shell
