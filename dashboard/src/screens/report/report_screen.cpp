#include "report_screen.hpp"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QSyntaxHighlighter>
#include <QTemporaryDir>
#include <QTextCharFormat>
#include <QTimer>

#include <algorithm>
#include <utility>

#include "core/json/json_lite.hpp"
#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::report {

namespace {

constexpr int kRunnerTimeoutMs = 5000;

QFont fixed_code_font(const QWidget* widget) {
  QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
  if (widget) {
    const int px = ui::theme_px(widget, QStringLiteral("fs_small"));
    if (px > 0) font.setPixelSize(px);
  }
  return font;
}

class DiffSyntaxHighlighter final : public QSyntaxHighlighter {
 public:
  DiffSyntaxHighlighter(QTextDocument* doc, QWidget* theme_owner)
      : QSyntaxHighlighter(doc), theme_owner_(theme_owner) {
    refresh_palette();
    if (theme_owner_) {
      ui::follow_theme(
          theme_owner_,
          QStringLiteral("reportDiffHighlighter:%1").arg(reinterpret_cast<quintptr>(this), 0, 16),
          [this] {
            refresh_palette();
            rehighlight();
          });
    }
  }

  void refresh_palette() {
    added_fmt_ = QTextCharFormat();
    added_fmt_.setForeground(ui::theme_color(theme_owner_, QStringLiteral("ok")));

    removed_fmt_ = QTextCharFormat();
    removed_fmt_.setForeground(ui::theme_color(theme_owner_, QStringLiteral("error")));

    hunk_fmt_ = QTextCharFormat();
    hunk_fmt_.setForeground(ui::theme_color(theme_owner_, QStringLiteral("info")));
    hunk_fmt_.setFontWeight(QFont::Bold);

    header_fmt_ = QTextCharFormat();
    header_fmt_.setForeground(ui::theme_color(theme_owner_, QStringLiteral("muted")));
  }

 protected:
  void highlightBlock(const QString& text) override {
    if (text.startsWith(QStringLiteral("+++")) || text.startsWith(QStringLiteral("---")) ||
        text.startsWith(QStringLiteral("==="))) {
      setFormat(0, text.size(), header_fmt_);
    } else if (text.startsWith(QStringLiteral("@@"))) {
      setFormat(0, text.size(), hunk_fmt_);
    } else if (text.startsWith(QLatin1Char('+')) || text.startsWith(QStringLiteral("VERDICT: KILLED")) ||
               text.startsWith(QStringLiteral("PASSED"))) {
      setFormat(0, text.size(), added_fmt_);
    } else if (text.startsWith(QLatin1Char('-')) ||
               text.startsWith(QStringLiteral("VERDICT: BROKEN TEST")) ||
               text.startsWith(QStringLiteral("FAILED")) ||
               text.startsWith(QStringLiteral("TIMED OUT"))) {
      setFormat(0, text.size(), removed_fmt_);
    } else if (text.startsWith(QStringLiteral("VERDICT: SURVIVED"))) {
      QTextCharFormat warn_fmt;
      warn_fmt.setForeground(ui::theme_color(theme_owner_, QStringLiteral("warn")));
      warn_fmt.setFontWeight(QFont::Bold);
      setFormat(0, text.size(), warn_fmt);
    }
  }

 private:
  QWidget* theme_owner_ = nullptr;
  QTextCharFormat added_fmt_;
  QTextCharFormat removed_fmt_;
  QTextCharFormat hunk_fmt_;
  QTextCharFormat header_fmt_;
};

void configure_code_view(QPlainTextEdit* view, QWidget* theme_owner, bool read_only) {
  view->setReadOnly(read_only);
  view->setLineWrapMode(QPlainTextEdit::NoWrap);
  view->setFont(fixed_code_font(theme_owner));
  const int space_w = QFontMetrics(view->font()).horizontalAdvance(QLatin1Char(' '));
  if (space_w > 0) {
    view->setTabStopDistance(static_cast<qreal>(space_w * 4));
  }
  if (theme_owner) {
    ui::follow_theme(theme_owner,
                     QStringLiteral("codeFont:%1").arg(reinterpret_cast<quintptr>(view), 0, 16),
                     [view, theme_owner] {
                       view->setFont(fixed_code_font(theme_owner));
                       const int w = QFontMetrics(view->font()).horizontalAdvance(QLatin1Char(' '));
                       if (w > 0) view->setTabStopDistance(static_cast<qreal>(w * 4));
                     });
  }
}

QString sanitize_module_filename(const std::string& module_name) {
  QString base = QFileInfo(QString::fromStdString(module_name)).fileName();
  if (base.isEmpty() || !base.endsWith(QStringLiteral(".py"))) {
    base = QStringLiteral("target_module.py");
  }
  return base;
}

bool write_utf8_file(const QString& path, const QByteArray& bytes) {
  QFile f(path);
  if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
  return f.write(bytes) == bytes.size();
}

const char* kPythonRunnerScript =
    "import importlib.util, os, sys, traceback\n"
    "mod_path, test_path, mod_name = sys.argv[1], sys.argv[2], sys.argv[3]\n"
    "sys.path.insert(0, os.path.dirname(mod_path))\n"
    "try:\n"
    "    spec = importlib.util.spec_from_file_location(mod_name, mod_path)\n"
    "    mod = importlib.util.module_from_spec(spec)\n"
    "    sys.modules[mod_name] = mod\n"
    "    spec.loader.exec_module(mod)\n"
    "    ns = {'__name__': 'user_test'}\n"
    "    for k, v in vars(mod).items():\n"
    "        if not k.startswith('_'):\n"
    "            ns[k] = v\n"
    "    with open(test_path, 'r', encoding='utf-8') as fh:\n"
    "        code = compile(fh.read(), 'user_test.py', 'exec')\n"
    "    exec(code, ns, ns)\n"
    "    tests = [(n, fn) for n, fn in ns.items() if n.startswith('test_') and callable(fn)]\n"
    "    if not tests:\n"
    "        raise AssertionError(\"Define at least one 'def test_...():' function.\")\n"
    "    for n, fn in tests:\n"
    "        fn()\n"
    "    print(f'PASSED {len(tests)} test function(s): ' + ', '.join(n for n, _ in tests))\n"
    "except BaseException:\n"
    "    traceback.print_exc()\n"
    "    sys.exit(1)\n";

}  // namespace

struct ReportWidget::ActiveRun {
  int challenge_index = -1;
  QString python_exe;
  QString module_stem;
  QString orig_mod_path;
  QString orig_test_path;
  QString mut_mod_path;
  QString mut_test_path;
  QString runner_path;
  std::unique_ptr<QTemporaryDir> temp_dir;
  MutantRunOutcome orig_outcome;
  MutantRunOutcome mut_outcome;
  QProcess* process = nullptr;
  QTimer* timeout_timer = nullptr;
  bool running_mutant = false;
  bool timed_out_current = false;
};

ReportWidget::ReportWidget(QWidget* parent) : QWidget(parent) { build_ui(); }

ReportWidget::~ReportWidget() {
  if (active_run_ && active_run_->process) {
    active_run_->process->disconnect(this);
    if (active_run_->process->state() != QProcess::NotRunning) {
      active_run_->process->kill();
      active_run_->process->waitForFinished(1000);
    }
  }
  active_run_.reset();
}

void ReportWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);
  ui::theme_gaps(this, layout, "space_sm", {"space_sm", "space_sm"});

  tabs_ = new QTabWidget(this);
  tabs_->addTab(build_weekly_report_tab(), QStringLiteral("Weekly Report"));
  tabs_->addTab(build_mutant_hunt_tab(), QStringLiteral("Mutant Hunt"));
  layout->addWidget(tabs_, 1);

  rebuild_hunt_list();
  render_hunt_selection();
  update_hunt_progress_ui();
}

QWidget* ReportWidget::build_weekly_report_tab() {
  auto* page = new QWidget(this);
  auto* layout = new QVBoxLayout(page);
  ui::theme_gaps(this, layout, "space_sm", {"space_sm", "space_sm"});

  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(page);
  layout->addWidget(status_strip_);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { reload(); });

  auto* top = new QHBoxLayout();
  ui::theme_gaps(this, top, "space_sm", {"0"});
  auto* reload_btn = new QPushButton(QStringLiteral("Reload"), page);
  connect(reload_btn, &QPushButton::clicked, this, [this] { reload(); });
  auto* copy_btn = new QPushButton(QStringLiteral("Copy markdown"), page);
  connect(copy_btn, &QPushButton::clicked, this, [this] {
    if (loaded_) {
      QGuiApplication::clipboard()->setText(QString::fromStdString(metrics_.markdown));
    }
  });
  top->addWidget(reload_btn);
  top->addWidget(copy_btn);
  top->addStretch();
  layout->addLayout(top);

  error_label_ = new QLabel(page);
  ui::set_label_tone(error_label_, "error");
  layout->addWidget(error_label_);
  summary_ = new QLabel(page);
  summary_->setWordWrap(true);
  layout->addWidget(summary_);
  ledger_line_ = new QLabel(page);
  layout->addWidget(ledger_line_);
  markdown_ = new QTextBrowser(page);
  layout->addWidget(markdown_, 2);

  check_badge_ = new QLabel(page);
  layout->addWidget(check_badge_);
  workflows_list_ = new QListWidget(page);
  layout->addWidget(workflows_list_, 1);
  return page;
}

QWidget* ReportWidget::build_mutant_hunt_tab() {
  auto* page = new QWidget(this);
  auto* root = new QVBoxLayout(page);
  ui::theme_gaps(this, root, "space_sm", {"space_sm", "space_sm"});

  // Top summary & file-loading bar
  auto* top_bar = new QHBoxLayout();
  ui::theme_gaps(this, top_bar, "space_sm", {"0"});
  auto* heading = new QLabel(QStringLiteral("MUTANT HUNT"), page);
  ui::set_text_role(heading, "title");
  top_bar->addWidget(heading);

  hunt_progress_label_ = new QLabel(page);
  ui::set_caption(hunt_progress_label_, "secondary");
  top_bar->addWidget(hunt_progress_label_);

  hunt_progress_bar_ = new QProgressBar(page);
  hunt_progress_bar_->setTextVisible(false);
  hunt_progress_bar_->setMaximumWidth(160);
  top_bar->addWidget(hunt_progress_bar_);

  hunt_load_status_ = new QLabel(page);
  ui::set_caption(hunt_load_status_, "muted");
  top_bar->addWidget(hunt_load_status_, 1);

  auto* load_btn = new QPushButton(QStringLiteral("Load JSON/JSONL..."), page);
  connect(load_btn, &QPushButton::clicked, this, [this] { open_mutant_file_dialog(); });
  top_bar->addWidget(load_btn);

  auto* reset_all_btn = new QPushButton(QStringLiteral("Reset Built-ins"), page);
  connect(reset_all_btn, &QPushButton::clicked, this, [this] { reset_builtin_mutants(); });
  top_bar->addWidget(reset_all_btn);

  root->addLayout(top_bar);

  // Main splitter: Left = surviving mutants queue, Right = inspection + hand-written test
  auto* main_split = new QSplitter(Qt::Horizontal, page);
  main_split->setChildrenCollapsible(false);

  // Left pane
  auto* left_pane = new QWidget(main_split);
  auto* left_layout = new QVBoxLayout(left_pane);
  ui::theme_gaps(this, left_layout, "space_xs", {"0"});

  auto* filter_row = new QHBoxLayout();
  ui::theme_gaps(this, filter_row, "space_xs", {"0"});
  auto* queue_lbl = new QLabel(QStringLiteral("Surviving Mutants"), left_pane);
  ui::set_text_role(queue_lbl, "section");
  filter_row->addWidget(queue_lbl, 1);

  hunt_filter_ = new QComboBox(left_pane);
  hunt_filter_->addItem(QStringLiteral("All"), QStringLiteral("all"));
  hunt_filter_->addItem(QStringLiteral("Untested"), QStringLiteral("untested"));
  hunt_filter_->addItem(QStringLiteral("Survived"), QStringLiteral("survived"));
  hunt_filter_->addItem(QStringLiteral("Broken Test"), QStringLiteral("broken"));
  hunt_filter_->addItem(QStringLiteral("Killed"), QStringLiteral("killed"));
  connect(hunt_filter_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this](int) { rebuild_hunt_list(); });
  filter_row->addWidget(hunt_filter_);
  left_layout->addLayout(filter_row);

  hunt_list_ = new QListWidget(left_pane);
  hunt_list_->setWordWrap(true);
  ui::theme_list_gap(hunt_list_, "space_xs");
  connect(hunt_list_, &QListWidget::currentRowChanged, this, [this](int row) {
    if (row < 0) return;
    QListWidgetItem* item = hunt_list_->item(row);
    if (!item) return;
    const int challenge_idx = item->data(Qt::UserRole).toInt();
    hunt_session_.select(challenge_idx);
    render_hunt_selection();
  });
  left_layout->addWidget(hunt_list_, 1);

  // Right pane: vertical split (top: source + diff, bottom: hand-written test + run output)
  auto* right_split = new QSplitter(Qt::Vertical, main_split);
  right_split->setChildrenCollapsible(false);

  // Top right: metadata + source vs mutant diff
  auto* inspect_pane = new QWidget(right_split);
  auto* inspect_layout = new QVBoxLayout(inspect_pane);
  ui::theme_gaps(this, inspect_layout, "space_xs", {"0"});

  auto* meta_row = new QHBoxLayout();
  ui::theme_gaps(this, meta_row, "space_sm", {"0"});
  mutant_title_ = new QLabel(inspect_pane);
  ui::set_text_role(mutant_title_, "section");
  meta_row->addWidget(mutant_title_);
  mutant_meta_ = new QLabel(inspect_pane);
  ui::set_caption(mutant_meta_, "muted");
  meta_row->addWidget(mutant_meta_, 1);
  mutant_status_pill_ = new QLabel(inspect_pane);
  ui::set_chip_tone(mutant_status_pill_, "muted");
  meta_row->addWidget(mutant_status_pill_);
  inspect_layout->addLayout(meta_row);

  auto* code_split = new QSplitter(Qt::Horizontal, inspect_pane);
  code_split->setChildrenCollapsible(false);

  auto* orig_box = new QWidget(code_split);
  auto* orig_layout = new QVBoxLayout(orig_box);
  ui::theme_gaps(this, orig_layout, "space_xxs", {"0"});
  auto* orig_lbl = new QLabel(QStringLiteral("Original Source (read-only)"), orig_box);
  ui::set_caption(orig_lbl, "secondary");
  orig_layout->addWidget(orig_lbl);
  hunt_original_view_ = new QPlainTextEdit(orig_box);
  configure_code_view(hunt_original_view_, this, true);
  orig_layout->addWidget(hunt_original_view_, 1);

  auto* diff_box = new QWidget(code_split);
  auto* diff_layout = new QVBoxLayout(diff_box);
  ui::theme_gaps(this, diff_layout, "space_xxs", {"0"});
  auto* diff_lbl = new QLabel(QStringLiteral("Surviving Mutant Unified Diff"), diff_box);
  ui::set_caption(diff_lbl, "secondary");
  diff_layout->addWidget(diff_lbl);
  hunt_diff_view_ = new QPlainTextEdit(diff_box);
  configure_code_view(hunt_diff_view_, this, true);
  new DiffSyntaxHighlighter(hunt_diff_view_->document(), this);
  diff_layout->addWidget(hunt_diff_view_, 1);

  code_split->setSizes({440, 440});
  inspect_layout->addWidget(code_split, 1);

  // Bottom right: hand-written test editor + verification output
  auto* work_split = new QSplitter(Qt::Horizontal, right_split);
  work_split->setChildrenCollapsible(false);

  auto* editor_box = new QWidget(work_split);
  auto* editor_layout = new QVBoxLayout(editor_box);
  ui::theme_gaps(this, editor_layout, "space_xs", {"0"});

  auto* editor_hdr = new QHBoxLayout();
  ui::theme_gaps(this, editor_hdr, "space_xs", {"0"});
  auto* editor_lbl = new QLabel(QStringLiteral("Hand-Written Test (def test_...():)"), editor_box);
  ui::set_text_role(editor_lbl, "section");
  editor_hdr->addWidget(editor_lbl, 1);

  hunt_reset_stub_btn_ = new QPushButton(QStringLiteral("Reset Stub"), editor_box);
  connect(hunt_reset_stub_btn_, &QPushButton::clicked, this, [this] {
    const int idx = hunt_session_.selected_index();
    if (idx < 0) return;
    hunt_session_.reset_user_test_code(idx);
    render_hunt_selection();
    rebuild_hunt_list();
    update_hunt_progress_ui();
  });
  editor_hdr->addWidget(hunt_reset_stub_btn_);

  hunt_run_btn_ = new QPushButton(QStringLiteral("Run Test vs Original && Mutant"), editor_box);
  connect(hunt_run_btn_, &QPushButton::clicked, this, [this] { run_current_mutant_test(); });
  editor_hdr->addWidget(hunt_run_btn_);
  editor_layout->addLayout(editor_hdr);

  hunt_test_editor_ = new QPlainTextEdit(editor_box);
  configure_code_view(hunt_test_editor_, this, false);
  hunt_test_editor_->setPlaceholderText(
      QStringLiteral("Write def test_...(): assertions that pass on original and fail on mutant."));
  connect(hunt_test_editor_, &QPlainTextEdit::textChanged, this, [this] {
    const int idx = hunt_session_.selected_index();
    if (idx >= 0) {
      hunt_session_.set_user_test_code(idx, hunt_test_editor_->toPlainText().toStdString());
    }
  });
  editor_layout->addWidget(hunt_test_editor_, 1);

  auto* output_box = new QWidget(work_split);
  auto* output_layout = new QVBoxLayout(output_box);
  ui::theme_gaps(this, output_layout, "space_xs", {"0"});

  auto* output_hdr = new QHBoxLayout();
  ui::theme_gaps(this, output_hdr, "space_xs", {"0"});
  auto* output_lbl = new QLabel(QStringLiteral("Execution & Traceback Diff"), output_box);
  ui::set_text_role(output_lbl, "section");
  output_hdr->addWidget(output_lbl, 1);

  hunt_verdict_pill_ = new QLabel(QStringLiteral("UNTESTED"), output_box);
  ui::set_chip_tone(hunt_verdict_pill_, "muted");
  output_hdr->addWidget(hunt_verdict_pill_);
  output_layout->addLayout(output_hdr);

  hunt_output_view_ = new QPlainTextEdit(output_box);
  configure_code_view(hunt_output_view_, this, true);
  hunt_output_view_->setPlaceholderText(
      QStringLiteral("Run your test against Original vs Mutant to check KILLED / SURVIVED / BROKEN TEST."));
  new DiffSyntaxHighlighter(hunt_output_view_->document(), this);
  output_layout->addWidget(hunt_output_view_, 1);

  work_split->setSizes({480, 400});
  right_split->setSizes({290, 290});
  main_split->setSizes({280, 880});

  root->addWidget(main_split, 1);
  return page;
}

void ReportWidget::set_api(ApiClient* api) { api_ = api; }

void ReportWidget::reload() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) {
    status_strip_->set_empty(QStringLiteral("Control server not attached."));
    return;
  }
  status_strip_->set_loading(QStringLiteral("Loading the report…"));
  ++in_flight_;
  api_->get_json("/metrics", [this](const ApiResponse& resp) {
    if (!resp.ok) {
      in_flight_ = 0;
      status_strip_->set_error(resp.error.isEmpty() ?
          QStringLiteral("Cannot reach the control server") : resp.error);
      error_label_->setText(QStringLiteral("metrics failed: ") + resp.error);
      return;
    }
    rp::dashboard::json_lite::Value root;
    if (!rp::dashboard::json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) {
      error_label_->setText(QStringLiteral("metrics: invalid JSON"));
      return;
    }
    Metrics m;
    if (parse_metrics(root, m)) set_metrics(m);
  });
  api_->get_json("/workflows/check", [this](const ApiResponse& resp) {
    if (!resp.ok) return;
    rp::dashboard::json_lite::Value root;
    if (!rp::dashboard::json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) {
      return;
    }
    WorkflowCheck c;
    if (parse_workflow_check(root, c)) set_workflow_check(c);
  });
#else
  status_strip_->set_empty(QStringLiteral("Control server client disabled in this build."));
#endif
}

void ReportWidget::set_metrics(const Metrics& m) {
  metrics_ = m;
  loaded_ = true;
  render();
}

void ReportWidget::set_workflow_check(const WorkflowCheck& c) {
  check_ = c;
  render();
}

void ReportWidget::render() {
  if (loaded_) {
    if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
    error_label_->clear();
    summary_->setText(QString::fromStdString(summarize_telemetry(metrics_.telemetry)));
    ledger_line_->setText(QString::fromStdString(summarize_ledger(metrics_.ledger)));
    markdown_->setPlainText(QString::fromStdString(metrics_.markdown));
  }
  check_badge_->setText(check_.ok ? QStringLiteral("All clean") : QStringLiteral("Issues found"));
  workflows_list_->clear();
  for (const auto& w : check_.workflows) {
    const QString issues = QString::fromStdString(
        w.issues.empty() ? std::string("ok") : std::to_string(w.issues.size()) + " issue(s)");
    workflows_list_->addItem(QString::fromStdString(w.name + " · " + w.format) + QStringLiteral(" — ") + issues);
  }
}

void ReportWidget::open_mutant_hunt_tab() {
  if (tabs_ && tabs_->count() > 1) {
    tabs_->setCurrentIndex(1);
  }
}

void ReportWidget::rebuild_hunt_list() {
  if (!hunt_list_) return;
  const QSignalBlocker blocker(hunt_list_);
  const QString filter = hunt_filter_ ? hunt_filter_->currentData().toString() : QStringLiteral("all");
  const int selected = hunt_session_.selected_index();
  hunt_list_->clear();

  int row_to_select = -1;
  for (int i = 0; i < hunt_session_.count(); ++i) {
    const MutantChallenge* c = hunt_session_.challenge_at(i);
    const MutantState* st = hunt_session_.state_at(i);
    if (!c || !st) continue;

    bool include = true;
    if (filter == QStringLiteral("untested")) include = st->verdict == HuntVerdict::Untested;
    else if (filter == QStringLiteral("survived")) include = st->verdict == HuntVerdict::Survived;
    else if (filter == QStringLiteral("broken")) include = st->verdict == HuntVerdict::BrokenTest;
    else if (filter == QStringLiteral("killed")) include = st->verdict == HuntVerdict::Killed;
    if (!include) continue;

    const QString badge = QString::fromStdString(hunt_verdict_label(st->verdict));
    const QString text = QStringLiteral("[%1] %2\n%3 · %4:%5")
                             .arg(badge,
                                  QString::fromStdString(c->title),
                                  QString::fromStdString(c->kind),
                                  QString::fromStdString(c->file_path))
                             .arg(c->line_number);
    auto* item = new QListWidgetItem(text);
    item->setData(Qt::UserRole, i);
    ui::set_item_tone(hunt_list_, item, hunt_verdict_tone(st->verdict).c_str());
    hunt_list_->addItem(item);
    if (i == selected) {
      row_to_select = hunt_list_->count() - 1;
    }
  }

  if (row_to_select >= 0) {
    hunt_list_->setCurrentRow(row_to_select);
  } else if (hunt_session_.selected_index() < 0 && hunt_list_->count() > 0) {
    hunt_list_->setCurrentRow(0);
    const int first_idx = hunt_list_->item(0)->data(Qt::UserRole).toInt();
    hunt_session_.select(first_idx);
    render_hunt_selection();
  }
}

void ReportWidget::render_hunt_selection() {
  const int idx = hunt_session_.selected_index();
  const MutantChallenge* c = hunt_session_.challenge_at(idx);
  const MutantState* st = hunt_session_.state_at(idx);
  if (!c || !st) {
    mutant_title_->setText(QStringLiteral("No surviving mutants loaded"));
    mutant_meta_->clear();
    ui::set_chip_tone(mutant_status_pill_, "muted");
    mutant_status_pill_->setText(QStringLiteral("NONE"));
    hunt_original_view_->clear();
    hunt_diff_view_->clear();
    {
      const QSignalBlocker b(hunt_test_editor_);
      hunt_test_editor_->clear();
    }
    hunt_output_view_->clear();
    ui::set_chip_tone(hunt_verdict_pill_, "muted");
    hunt_verdict_pill_->setText(QStringLiteral("UNTESTED"));
    if (hunt_run_btn_) hunt_run_btn_->setEnabled(false);
    return;
  }

  mutant_title_->setText(QString::fromStdString(c->title));
  mutant_meta_->setText(QStringLiteral("%1:%2 · %3 · %4")
                            .arg(QString::fromStdString(c->file_path))
                            .arg(c->line_number)
                            .arg(QString::fromStdString(c->function_name.empty() ? c->module_name : c->function_name))
                            .arg(QString::fromStdString(c->kind)));

  const QString label = QString::fromStdString(hunt_verdict_label(st->verdict));
  const std::string tone = hunt_verdict_tone(st->verdict);
  mutant_status_pill_->setText(label);
  ui::set_chip_tone(mutant_status_pill_, tone.c_str());

  if (c->original_source.empty()) {
    hunt_original_view_->setPlainText(
        QStringLiteral("# Full original_source was not embedded in this JSON record."));
  } else {
    hunt_original_view_->setPlainText(QString::fromStdString(c->original_source));
  }
  hunt_diff_view_->setPlainText(QString::fromStdString(c->unified_diff));

  {
    const QSignalBlocker b(hunt_test_editor_);
    hunt_test_editor_->setPlainText(QString::fromStdString(st->user_test_code));
  }
  hunt_output_view_->setPlainText(QString::fromStdString(st->comparison_text));

  hunt_verdict_pill_->setText(label);
  ui::set_chip_tone(hunt_verdict_pill_, tone.c_str());

  if (hunt_run_btn_) {
    hunt_run_btn_->setEnabled(!hunt_running_ && c->runnable);
  }
}

void ReportWidget::update_hunt_progress_ui() {
  const HuntProgress p = hunt_session_.progress();
  hunt_progress_label_->setText(QString::fromStdString(hunt_session_.summarize_progress()));
  hunt_progress_bar_->setRange(0, std::max(1, p.total));
  hunt_progress_bar_->setValue(p.killed);
}

void ReportWidget::open_mutant_file_dialog() {
  const QString path = QFileDialog::getOpenFileName(
      this,
      QStringLiteral("Load Surviving Mutants JSON/JSONL"),
      QString(),
      QStringLiteral("Mutant Reports (*.json *.jsonl);;All Files (*)"));
  if (path.isEmpty()) return;
  QString err;
  if (!load_mutant_file(path, &err)) {
    ui::set_label_tone(hunt_load_status_, "error");
    hunt_load_status_->setText(err);
  }
}

bool ReportWidget::load_mutant_file(const QString& path, QString* error_out) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    const QString msg = QStringLiteral("Cannot open %1: %2").arg(path, file.errorString());
    if (error_out) *error_out = msg;
    if (hunt_load_status_) {
      ui::set_label_tone(hunt_load_status_, "error");
      hunt_load_status_->setText(msg);
    }
    return false;
  }
  const std::string raw = file.readAll().toStdString();
  std::vector<MutantChallenge> parsed;
  std::string err;
  if (!parse_mutant_report(raw, parsed, &err)) {
    const QString msg = QString::fromStdString(err);
    if (error_out) *error_out = msg;
    if (hunt_load_status_) {
      ui::set_label_tone(hunt_load_status_, "error");
      hunt_load_status_->setText(msg);
    }
    return false;
  }
  if (parsed.empty()) {
    const QString msg = QStringLiteral("All mutants in %1 already passed/killed (0 survivors).")
                            .arg(QFileInfo(path).fileName());
    if (error_out) *error_out = msg;
    if (hunt_load_status_) {
      ui::set_label_tone(hunt_load_status_, "ok");
      hunt_load_status_->setText(msg);
    }
    hunt_session_.load_challenges({});
  } else {
    hunt_session_.load_challenges(std::move(parsed));
    if (hunt_load_status_) {
      ui::set_label_tone(hunt_load_status_, "ok");
      hunt_load_status_->setText(QStringLiteral("Loaded %1 surviving mutant(s) from %2")
                                     .arg(hunt_session_.count())
                                     .arg(QFileInfo(path).fileName()));
    }
  }
  rebuild_hunt_list();
  render_hunt_selection();
  update_hunt_progress_ui();
  return true;
}

void ReportWidget::reset_builtin_mutants() {
  hunt_session_.load_defaults();
  if (hunt_load_status_) {
    ui::set_label_tone(hunt_load_status_, "muted");
    hunt_load_status_->setText(QStringLiteral("Built-in surviving mutant challenges"));
  }
  rebuild_hunt_list();
  render_hunt_selection();
  update_hunt_progress_ui();
}

void ReportWidget::run_current_mutant_test() {
  if (hunt_running_) return;
  const int idx = hunt_session_.selected_index();
  const MutantChallenge* challenge = hunt_session_.challenge_at(idx);
  const MutantState* state = hunt_session_.state_at(idx);
  if (!challenge || !state) return;

  if (!challenge->runnable) {
    hunt_output_view_->setPlainText(QStringLiteral(
        "This mutant record only contains a diff snippet without full original_source/mutant_source."));
    return;
  }

  // Sync editor contents before launching.
  hunt_session_.set_user_test_code(idx, hunt_test_editor_->toPlainText().toStdString());

  auto run = std::make_unique<ActiveRun>();
  run->challenge_index = idx;
  run->python_exe = QStandardPaths::findExecutable(QStringLiteral("python3"));
  if (run->python_exe.isEmpty()) run->python_exe = QStringLiteral("python3");

  run->temp_dir = std::make_unique<QTemporaryDir>();
  if (!run->temp_dir->isValid()) {
    MutantRunOutcome fail;
    fail.started = false;
    fail.stderr_text = "Failed to create isolated temporary directory.";
    finish_hunt_run(idx, fail, fail);
    return;
  }

  const QDir root(run->temp_dir->path());
  if (!root.mkpath(QStringLiteral("orig")) || !root.mkpath(QStringLiteral("mut"))) {
    MutantRunOutcome fail;
    fail.started = false;
    fail.stderr_text = "Failed to create isolated orig/ and mut/ directories.";
    finish_hunt_run(idx, fail, fail);
    return;
  }

  const QString mod_file = sanitize_module_filename(challenge->module_name);
  run->module_stem = QFileInfo(mod_file).completeBaseName();
  run->orig_mod_path = root.filePath(QStringLiteral("orig/%1").arg(mod_file));
  run->mut_mod_path = root.filePath(QStringLiteral("mut/%1").arg(mod_file));
  run->orig_test_path = root.filePath(QStringLiteral("orig/user_test.py"));
  run->mut_test_path = root.filePath(QStringLiteral("mut/user_test.py"));
  run->runner_path = root.filePath(QStringLiteral("_runner.py"));

  const QByteArray test_bytes = hunt_test_editor_->toPlainText().toUtf8();
  if (!write_utf8_file(run->orig_mod_path, QByteArray::fromStdString(challenge->original_source)) ||
      !write_utf8_file(run->mut_mod_path, QByteArray::fromStdString(challenge->mutant_source)) ||
      !write_utf8_file(run->orig_test_path, test_bytes) ||
      !write_utf8_file(run->mut_test_path, test_bytes) ||
      !write_utf8_file(run->runner_path, QByteArray(kPythonRunnerScript))) {
    MutantRunOutcome fail;
    fail.started = false;
    fail.stderr_text = "Failed to write temporary Python test files.";
    finish_hunt_run(idx, fail, fail);
    return;
  }

  hunt_running_ = true;
  if (hunt_run_btn_) hunt_run_btn_->setEnabled(false);
  if (hunt_verdict_pill_) {
    hunt_verdict_pill_->setText(QStringLiteral("RUNNING..."));
    ui::set_chip_tone(hunt_verdict_pill_, "info");
  }
  if (hunt_output_view_) {
    hunt_output_view_->setPlainText(QStringLiteral("Running hand-written test against original and mutant..."));
  }

  run->process = new QProcess(this);
  QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
  env.insert(QStringLiteral("PYTHONDONTWRITEBYTECODE"), QStringLiteral("1"));
  env.remove(QStringLiteral("PYTHONPATH"));
  run->process->setProcessEnvironment(env);

  run->timeout_timer = new QTimer(this);
  run->timeout_timer->setSingleShot(true);
  run->timeout_timer->setInterval(kRunnerTimeoutMs);

  active_run_ = std::move(run);

  auto launch_phase = [this](bool mutant_phase) {
    if (!active_run_ || !active_run_->process) return;
    active_run_->running_mutant = mutant_phase;
    active_run_->timed_out_current = false;
    const QString work_dir = active_run_->temp_dir->filePath(
        mutant_phase ? QStringLiteral("mut") : QStringLiteral("orig"));
    const QString mod_path = mutant_phase ? active_run_->mut_mod_path : active_run_->orig_mod_path;
    const QString test_path = mutant_phase ? active_run_->mut_test_path : active_run_->orig_test_path;
    active_run_->process->setWorkingDirectory(work_dir);
    active_run_->timeout_timer->start();
    active_run_->process->start(
        active_run_->python_exe,
        {QStringLiteral("-B"), active_run_->runner_path, mod_path, test_path, active_run_->module_stem});
  };

  connect(active_run_->timeout_timer, &QTimer::timeout, this, [this] {
    if (!active_run_ || !active_run_->process) return;
    if (active_run_->process->state() != QProcess::NotRunning) {
      active_run_->timed_out_current = true;
      active_run_->process->kill();
    }
  });

  connect(active_run_->process, &QProcess::errorOccurred, this,
          [this](QProcess::ProcessError error) {
            if (!active_run_ || error != QProcess::FailedToStart) return;
            active_run_->timeout_timer->stop();
            MutantRunOutcome fail;
            fail.started = false;
            fail.exit_code = -1;
            fail.stderr_text =
                ("Failed to start python3: " + active_run_->process->errorString()).toStdString();
            const int target_idx = active_run_->challenge_index;
            if (!active_run_->running_mutant) {
              active_run_->orig_outcome = fail;
            }
            active_run_->mut_outcome = fail;
            finish_hunt_run(target_idx, active_run_->orig_outcome, active_run_->mut_outcome);
          });

  connect(active_run_->process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
          [this, launch_phase](int exit_code, QProcess::ExitStatus status) {
            if (!active_run_ || !active_run_->process) return;
            active_run_->timeout_timer->stop();

            MutantRunOutcome outcome;
            outcome.started = true;
            outcome.timed_out = active_run_->timed_out_current;
            outcome.exit_code =
                (status == QProcess::NormalExit && !outcome.timed_out) ? exit_code : -1;
            outcome.stdout_text =
                QString::fromUtf8(active_run_->process->readAllStandardOutput()).toStdString();
            outcome.stderr_text =
                QString::fromUtf8(active_run_->process->readAllStandardError()).toStdString();

            if (!active_run_->running_mutant) {
              active_run_->orig_outcome = std::move(outcome);
              launch_phase(true);
            } else {
              active_run_->mut_outcome = std::move(outcome);
              const int target_idx = active_run_->challenge_index;
              finish_hunt_run(target_idx, active_run_->orig_outcome, active_run_->mut_outcome);
            }
          });

  launch_phase(false);
}

void ReportWidget::finish_hunt_run(int index,
                                   MutantRunOutcome original,
                                   MutantRunOutcome mutant) {
  if (active_run_) {
    if (active_run_->timeout_timer) active_run_->timeout_timer->deleteLater();
    if (active_run_->process) active_run_->process->deleteLater();
    active_run_.reset();
  }
  hunt_running_ = false;
  const HuntVerdict verdict = hunt_session_.record_run(index, original, mutant);
  rebuild_hunt_list();
  render_hunt_selection();
  update_hunt_progress_ui();
  emit hunt_run_finished(index, static_cast<int>(verdict));
}

ReportScreen::ReportScreen(QWidget* parent) { widget_ = new ReportWidget(parent); }

rp::dashboard::ScreenDescriptor ReportScreen::descriptor() const {
  return {"report", "Report", "Command & Telemetry",
          "Weekly report: telemetry + ledger markdown, pinned-workflow check, and Mutant Hunt"};
}

void ReportScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  ctx_ = ctx;
  widget_->set_api(ctx.api);
}

void ReportScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  const auto it = request.params.find("tab");
  if (it != request.params.end() &&
      (it->second == "mutant_hunt" || it->second == "mutants")) {
    widget_->open_mutant_hunt_tab();
  }
  widget_->reload();
}

std::vector<rp::dashboard::ScreenCommand> ReportScreen::commands() {
  return {
      {"report.mutant_hunt",
       "Open Mutant Hunt",
       "Report",
       {},
       "mutant hunt surviving tests",
       [this] { widget_->open_mutant_hunt_tab(); }},
  };
}

}  // namespace rp::dashboard::report
