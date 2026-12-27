#include "screens/atlas/common/atlas_style.hpp"
#include "screens/atlas/shell/atlas_commit_diff_dialog.hpp"

#include <QApplication>
#include <QClipboard>
#include <QFontDatabase>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QTextBrowser>
#include <QTextDocument>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

#include "net/api_client.hpp"
#include "screens/atlas/shell/atlas_changes_model.hpp"

namespace rp::dashboard::atlas_shell {

namespace {

QString escape_html_diff(const std::string& raw) {
  QString s = QString::fromUtf8(raw.data(), static_cast<int>(raw.size()));
  s.replace('&', QStringLiteral("&amp;"));
  s.replace('<', QStringLiteral("&lt;"));
  s.replace('>', QStringLiteral("&gt;"));
  s.replace('\t', QStringLiteral("    "));
  return s;
}

QString build_hunk_html(const CommitDiffHunk& hunk) {
  QString html;
  html.reserve(512 + static_cast<int>(hunk.lines.size()) * 160);
  html += QStringLiteral(
      "<table cellspacing=\"0\" cellpadding=\"2\" width=\"100%\" "
      "style=\"border-collapse:collapse; font-family:monospace; font-size:11px;\">");

  for (const auto& line : hunk.lines) {
    QString row_bg = QStringLiteral("#17100c");
    QString text_fg = QStringLiteral("#dfd0bf");
    QString gutter_fg = QStringLiteral("#7f6c5d");
    QString prefix_fg = QStringLiteral("#7f6c5d");

    if (line.op == DiffLineOp::Add) {
      row_bg = QStringLiteral("#122b20");
      text_fg = QStringLiteral("#9cf5c7");
      gutter_fg = QStringLiteral("#56b888");
      prefix_fg = QStringLiteral("#5de2a4");
    } else if (line.op == DiffLineOp::Remove) {
      row_bg = QStringLiteral("#331618");
      text_fg = QStringLiteral("#f7a9ae");
      gutter_fg = QStringLiteral("#c96b72");
      prefix_fg = QStringLiteral("#ef747d");
    } else if (line.op == DiffLineOp::Meta) {
      row_bg = QStringLiteral("#1c1512");
      text_fg = QStringLiteral("#9c8774");
      gutter_fg = QStringLiteral("#6f5e50");
      prefix_fg = QStringLiteral("#9c8774");
    }

    const QString old_col =
        line.old_line.has_value() ? QString::number(*line.old_line) : QStringLiteral("&nbsp;");
    QString new_col = QStringLiteral("&nbsp;");
    if (line.new_line.has_value() && *line.new_line > 0) {
      const QString num = QString::number(*line.new_line);
      new_col = QStringLiteral(
                    "<a href=\"open:%1\" style=\"color:%2; text-decoration:none;\" "
                    "title=\"Open Source at line %1\">%1</a>")
                    .arg(num, gutter_fg);
    }

    const QString prefix =
        QString::fromStdString(format_diff_line_prefix(line.op))
            .replace(' ', QStringLiteral("&nbsp;"));
    const QString escaped_text = escape_html_diff(line.text);
    const QString rendered_text = escaped_text.isEmpty() ? QStringLiteral("&nbsp;") : escaped_text;

    html += QStringLiteral(
                "<tr style=\"background:%1;\">"
                "<td width=\"44\" align=\"right\" "
                "style=\"color:%2; padding:1px 6px 1px 4px; border-right:1px solid #2e2018; "
                "white-space:pre;\">%3</td>"
                "<td width=\"44\" align=\"right\" "
                "style=\"color:%2; padding:1px 6px 1px 4px; border-right:1px solid #2e2018; "
                "white-space:pre;\">%4</td>"
                "<td width=\"16\" align=\"center\" "
                "style=\"color:%5; font-weight:bold; padding:1px 2px; white-space:pre;\">%6</td>"
                "<td style=\"color:%7; padding:1px 8px 1px 4px; white-space:pre-wrap;\">%8</td>"
                "</tr>")
                .arg(row_bg, gutter_fg, old_col, new_col, prefix_fg, prefix, text_fg,
                     rendered_text);
  }

  html += QStringLiteral("</table>");
  return html;
}

}  // namespace

void AtlasCommitDiffDialog::rebuild_file_cards() {
  clear_file_cards();
  if (!cards_layout_) return;

  const size_t nfiles = payload_.files.size();
  if (expand_all_btn_) expand_all_btn_->setEnabled(nfiles > 0);
  if (collapse_all_btn_) collapse_all_btn_->setEnabled(nfiles > 0);

  for (size_t idx = 0; idx < nfiles; ++idx) {
    const auto& file = payload_.files[idx];
    const QString file_path = QString::fromStdString(file.path);
    const bool start_collapsed = should_diff_file_start_collapsed(payload_, idx);

    auto* card = new QFrame(cards_host_);
    atlas::set_style(card,
        "QFrame { background: @surface_alt; border: 1px solid @border; border-radius: @radius_md; }");
    auto* clay = new QVBoxLayout(card);
    ui::theme_gaps(card, clay, "0", {"0"});

    // File header row: collapsible toggle + stats + read-only Open Source.
    auto* hdr = new QWidget(card);
    atlas::set_style(hdr,
        "QWidget { background: @surface; border-bottom: 1px solid @border; "
        "border-top-left-radius: 7px; border-top-right-radius: 7px; }");
    auto* hdr_lay = new QHBoxLayout(hdr);
    ui::theme_gaps(hdr, hdr_lay, "space_md", {"space_lg", "space_sm"});

    auto* toggle_btn = new QPushButton(hdr);
    toggle_btn->setCursor(Qt::PointingHandCursor);
    atlas::set_style(toggle_btn,
        "QPushButton { background: transparent; border: none; color: @text; "
        "font-family: monospace; font-size: @fs_small; font-weight: bold; text-align: left; "
        "padding: @space_xxs @space_xs; }"
        "QPushButton:hover { color: @accent; }");
    hdr_lay->addWidget(toggle_btn, 1);

    if (file.added > 0) {
      auto* add_pill = new QLabel(QStringLiteral("+%1").arg(file.added), hdr);
      atlas::set_style(add_pill,
          "QLabel { background: @surface; color: @ok; border: 1px solid @border; "
          "border-radius: @radius_sm; padding: @space_xxs @space_sm; font-family: monospace; font-size: @fs_caption; "
          "font-weight: bold; }");
      hdr_lay->addWidget(add_pill);
    }
    if (file.removed > 0) {
      auto* rem_pill = new QLabel(QStringLiteral("-%1").arg(file.removed), hdr);
      atlas::set_style(rem_pill,
          "QLabel { background: @surface; color: @error; border: 1px solid @border; "
          "border-radius: @radius_sm; padding: @space_xxs @space_sm; font-family: monospace; font-size: @fs_caption; "
          "font-weight: bold; }");
      hdr_lay->addWidget(rem_pill);
    }

    const int first_line = file.first_open_source_line();
    auto* open_file_btn = new QPushButton(QStringLiteral("Open Source"), hdr);
    open_file_btn->setCursor(Qt::PointingHandCursor);
    open_file_btn->setToolTip(
        QStringLiteral("Open read-only source preview for %1 at line %2")
            .arg(file_path, QString::number(first_line)));
    atlas::set_style(open_file_btn,
        "QPushButton { background: @button_bg; color: @info; border: 1px solid @button_border; "
        "border-radius: @radius_sm; padding: @space_xxs @space_md; font-size: @fs_caption; font-weight: bold; }"
        "QPushButton:hover { background: @button_hover; border-color: @accent; }");
    connect(open_file_btn, &QPushButton::clicked, this, [this, file_path, first_line]() {
      emit open_source_requested(file_path, first_line);
    });
    hdr_lay->addWidget(open_file_btn);
    clay->addWidget(hdr);

    // Collapsible file body holding unified hunks.
    auto* body = new QWidget(card);
    atlas::set_style(body, "QWidget { background: @surface_alt; border: none; }");
    auto* body_lay = new QVBoxLayout(body);
    ui::theme_gaps(body, body_lay, "space_xs", {"0", "0", "0", "space_xs"});

    if (file.truncated) {
      auto* ftrunc = new QLabel(
          QStringLiteral("File diff truncated by server size cap."), body);
      atlas::set_style(ftrunc,
          "QLabel { background: @surface; color: @accent; padding: @space_xs @space_lg; font-size: @fs_caption; }");
      body_lay->addWidget(ftrunc);
    }

    for (const auto& hunk : file.hunks) {
      const int hunk_line = hunk.open_source_line();

      auto* hunk_bar = new QWidget(body);
      atlas::set_style(hunk_bar,
          "QWidget { background: @surface; border-top: 1px solid @border; "
          "border-bottom: 1px solid @border; }");
      auto* hbl = new QHBoxLayout(hunk_bar);
      ui::theme_gaps(hunk_bar, hbl, "space_md", {"space_lg", "space_xs"});

      auto* hunk_lbl = new QLabel(QString::fromStdString(hunk.header), hunk_bar);
      hunk_lbl->setWordWrap(true);
      hunk_lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
      atlas::set_style(hunk_lbl,
          "QLabel { background: transparent; border: none; color: @text; "
          "font-family: monospace; font-size: @fs_caption; }");
      hbl->addWidget(hunk_lbl, 1);

      auto* hunk_open_btn =
          new QPushButton(QStringLiteral("Open Source :%1").arg(hunk_line), hunk_bar);
      hunk_open_btn->setCursor(Qt::PointingHandCursor);
      hunk_open_btn->setToolTip(
          QStringLiteral("Open read-only source preview at new line %1 of %2")
              .arg(hunk_line)
              .arg(file_path));
      atlas::set_style(hunk_open_btn,
          "QPushButton { background: @button_bg; color: @text; border: 1px solid @button_border; "
          "border-radius: @radius_sm; padding: @space_xxs @space_sm; font-family: monospace; font-size: @fs_micro; "
          "font-weight: bold; }"
          "QPushButton:hover { background: @button_hover; border-color: @accent; }");
      connect(hunk_open_btn, &QPushButton::clicked, this, [this, file_path, hunk_line]() {
        emit open_source_requested(file_path, hunk_line);
      });
      hbl->addWidget(hunk_open_btn);
      body_lay->addWidget(hunk_bar);

      auto* diff_view = new QTextBrowser(body);
      diff_view->setReadOnly(true);
      diff_view->setOpenLinks(false);
      diff_view->setOpenExternalLinks(false);
      diff_view->setFrameShape(QFrame::NoFrame);
      diff_view->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
      diff_view->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
      diff_view->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
      atlas::set_style(diff_view,
          "QTextBrowser { background: @surface_alt; color: @text; border: none; padding: 0px; }");
      diff_view->setHtml(build_hunk_html(hunk));

      // Size vertically to fit all hunk lines cleanly without nested scrollbars.
      diff_view->document()->setTextWidth(860.0);
      const int doc_h = static_cast<int>(std::ceil(diff_view->document()->size().height()));
      const int min_h = std::max(32, static_cast<int>(hunk.lines.size()) * 19 + 8);
      diff_view->setFixedHeight(std::max(min_h, doc_h + 6));

      connect(diff_view, &QTextBrowser::anchorClicked, this, [this, file_path](const QUrl& url) {
        const QString s = url.toString();
        if (s.startsWith(QStringLiteral("open:"))) {
          bool ok = false;
          const int ln = s.mid(5).toInt(&ok);
          if (ok && ln > 0) {
            emit open_source_requested(file_path, ln);
          }
        }
      });
      body_lay->addWidget(diff_view);
    }

    clay->addWidget(body);
    cards_layout_->addWidget(card);

    FileCardWidgets entry;
    entry.toggle_btn = toggle_btn;
    entry.body_widget = body;
    entry.collapsed = start_collapsed;
    entry.path = file_path;
    entry.added = file.added;
    entry.removed = file.removed;
    entry.hunk_count = static_cast<int>(file.hunks.size());
    file_cards_.push_back(entry);

    connect(toggle_btn, &QPushButton::clicked, this, [this, idx]() {
      if (idx < file_cards_.size()) {
        set_file_collapsed(idx, !file_cards_[idx].collapsed);
      }
    });
    sync_file_card_visual(idx);
  }

  cards_layout_->addStretch(1);
}

void AtlasCommitDiffDialog::sync_file_card_visual(size_t index) {
  if (index >= file_cards_.size()) return;
  auto& fc = file_cards_[index];
  if (fc.body_widget) {
    fc.body_widget->setVisible(!fc.collapsed);
  }
  if (fc.toggle_btn) {
    const QString chevron = fc.collapsed ? QStringLiteral("▸") : QStringLiteral("▾");
    const QString hint =
        fc.collapsed
            ? QStringLiteral("  (%1 hunk%2 · click to expand)")
                  .arg(fc.hunk_count)
                  .arg(fc.hunk_count == 1 ? QString() : QStringLiteral("s"))
            : QStringLiteral("  (%1 hunk%2)")
                  .arg(fc.hunk_count)
                  .arg(fc.hunk_count == 1 ? QString() : QStringLiteral("s"));
    fc.toggle_btn->setText(QStringLiteral("%1 %2%3").arg(chevron, fc.path, hint));
  }
}

void AtlasCommitDiffDialog::set_file_collapsed(size_t index, bool collapsed) {
  if (index >= file_cards_.size()) return;
  file_cards_[index].collapsed = collapsed;
  sync_file_card_visual(index);
}

bool AtlasCommitDiffDialog::is_file_collapsed(size_t index) const {
  if (index >= file_cards_.size()) return false;
  return file_cards_[index].collapsed;
}

void AtlasCommitDiffDialog::expand_all_files() {
  for (size_t i = 0; i < file_cards_.size(); ++i) {
    set_file_collapsed(i, false);
  }
}

void AtlasCommitDiffDialog::collapse_all_files() {
  for (size_t i = 0; i < file_cards_.size(); ++i) {
    set_file_collapsed(i, true);
  }
}

void AtlasCommitDiffDialog::copy_sha_to_clipboard() {
  const QString sha =
      !payload_.commit.empty() ? QString::fromStdString(payload_.commit) : commit_sha_;
  if (sha.isEmpty()) return;
  last_copied_sha_ = sha;
  if (auto* cb = QApplication::clipboard()) {
    cb->setText(sha);
  }
  emit commit_hash_copied(sha);
}

}  // namespace rp::dashboard::atlas_shell
