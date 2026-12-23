// Qt 6 Widgets layer for the native dashboard Review screen (#219). See review_screen.hpp.
// Where the open item comes from: the graph that made an image (#483).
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

}  // namespace rp::dashboard::review
