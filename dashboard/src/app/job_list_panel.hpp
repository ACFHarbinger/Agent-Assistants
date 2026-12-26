#pragma once

// The list behind the job strip: a row for each pipeline job, workbench run and review queue.
// A row says what it is and how far, stops it when the server can, and opens the screen that
// shows it. A popup: Esc or a click outside closes it. The rows are core/job_list.hpp's.

#include <QFrame>
#include <QLabel>
#include <QString>

#include <vector>

#include "core/job_list.hpp"

class QGridLayout;
class QProgressBar;
class QPushButton;

namespace rp::dashboard {

// One line of text that is cut short with "…" where it has less room than it needs, and then
// shows the whole text as its tooltip. It asks for the room the text needs and insists on
// none, so a long line from the server never widens the window it is in.
class ElidedLabel : public QLabel {
 public:
  explicit ElidedLabel(QWidget* parent = nullptr);

  void set_full_text(const QString& text);
  const QString& full_text() const { return full_; }

  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;

 protected:
  void resizeEvent(QResizeEvent* event) override;
  void changeEvent(QEvent* event) override;

 private:
  void fit();
  int text_width() const;

  QString full_;
};

class JobListPanel : public QFrame {
  Q_OBJECT

 public:
  explicit JobListPanel(QWidget* parent = nullptr);

  // Shows these rows. While the same jobs are listed, with the same buttons, the widgets stay
  // and only their text and progress change, so a button being pressed is not replaced under
  // the pointer. Returns true when the rows had to be built again.
  bool set_rows(const std::vector<JobListRow>& rows);
  const std::vector<JobListRow>& rows() const { return rows_; }

  // A row's buttons. Null when the row has none: nothing stops it, or no screen shows it.
  QPushButton* stop_button(int row) const;
  QPushButton* open_button(int row) const;
  QProgressBar* progress_bar(int row) const;
  // "Extract · running 42% · frame 42/100"
  QString row_text(int row) const;
  // "Open Extract": what a button that opens this screen says, named as the sidebar names it.
  static QString open_text(const std::string& screen_id);
  // Shown in place of the rows when there are none.
  QLabel* empty_label() const { return empty_; }

 signals:
  void stop_requested(const QString& stop_path);
  void open_requested(const QString& screen_id);

 private:
  // A row of the grid: the words, then the stop button's column, then the open button's, so
  // each kind of button stands in a column of its own whichever rows have it.
  struct RowWidgets {
    QFrame* words = nullptr;
    QLabel* title = nullptr;
    ElidedLabel* status = nullptr;
    QProgressBar* bar = nullptr;
    QPushButton* stop = nullptr;
    QPushButton* open = nullptr;
  };

  void build(const std::vector<JobListRow>& rows);
  RowWidgets build_row(const JobListRow& row, int at_row);
  const RowWidgets* at(int row) const;

  std::vector<JobListRow> rows_;
  std::vector<RowWidgets> widgets_;
  QGridLayout* grid_ = nullptr;
  QLabel* empty_ = nullptr;
};

}  // namespace rp::dashboard
