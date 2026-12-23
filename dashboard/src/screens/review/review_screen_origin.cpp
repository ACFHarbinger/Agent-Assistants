// Qt 6 Widgets layer for the native dashboard Review screen (#219). See review_screen.hpp.
// Where the open item comes from: the graph that made an image (#483), and its
// character in Figure Lab (#561).
#include "review_screen_detail.hpp"

namespace rp::dashboard::review {

// The last verdict and the take record, each with its part of the graph panel beside it: the
// viewer is already as tall as a small window allows.
void ReviewWidget::add_notes_rows(QVBoxLayout* viewer_layout) {
  graph_note_ = new QLabel(viewer_);
  graph_note_->setObjectName(QStringLiteral("reviewGraphNote"));
  graph_note_->setTextFormat(Qt::PlainText);
  graph_note_->setWordWrap(true);
  graph_note_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  graph_note_->setAlignment(Qt::AlignRight | Qt::AlignTop);
  graph_view_ = new QPlainTextEdit(viewer_);
  graph_view_->setObjectName(QStringLiteral("reviewGraph"));
  graph_view_->setAccessibleName(QStringLiteral("What made this image"));
  graph_view_->setReadOnly(true);
  graph_view_->setMaximumHeight(180);
  auto* notes_row = new QHBoxLayout();
  notes_row->addWidget(last_verdict_label_, 1);
  notes_row->addWidget(graph_note_, 1);
  viewer_layout->addLayout(notes_row);
  auto* origin_row = new QHBoxLayout();
  origin_row->addWidget(graph_view_);
  origin_row->addWidget(record_view_);
  viewer_layout->addLayout(origin_row);
}

void ReviewWidget::show_graph(const QByteArray& image) {
  const auto graph = png_graph::read({image.constData(), static_cast<std::size_t>(image.size())});
  const bool found = graph.state == png_graph::State::Graph;
  graph_view_->setPlainText(found ? graph_text(graph) : QString());
  graph_view_->setVisible(found);
  graph_note_->setText(graph_note(graph.state));
  graph_note_->setVisible(!graph_note_->text().isEmpty());
}

// An image is matched to a card's lock by its bytes. A model has no lock: its folder names the
// character, and the cards confirm the name.
void ReviewWidget::open_figure_lab() {
  if (open_key_.empty() || (displayed_sha256_.empty() && figure_character_.empty())) return;
  const auto generation = viewer_generation_;
  const auto* item = find_by_key(items_, open_key_);
  const auto path = item && item->library == Library::Concepts ? qstr(item_rel(*item, "")) : QString{};
  const auto origin = api_.origin();
  get_json(QStringLiteral("/figure-lab/subjects"), [this, generation, path, origin](const QString& body) {
    if (open_key_.empty() || generation != viewer_generation_ || api_.origin() != origin) return;
    if (!figure_character_.empty()) {
      const QString character = qstr(figure_character_);
      if (has_figure_subject(body, character)) emit figure_requested(character);
      else set_notice(QStringLiteral("No character card has the id \"%1\" of this model's folder.").arg(character));
      return;
    }
    const auto id = figure_subject(body, qstr(displayed_sha256_), path);
    if (id.isEmpty()) {
      set_notice(QStringLiteral("No unique character link for this image. Check the card locks."));
      return;
    }
    emit figure_requested(id);
  });
}

}  // namespace rp::dashboard::review
