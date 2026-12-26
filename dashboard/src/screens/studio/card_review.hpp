#pragma once

#include <QDialog>
#include <QJsonObject>
#include <optional>

#include "net/api_client.hpp"

class QCheckBox;
class QComboBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;

namespace rp::dashboard::studio {

using StudioTransport = std::function<void(const ApiRequest&, ApiCallback)>;

struct CardSource {
  QString id;
  QString url;
  QString modelHash;
  std::optional<double> heightMm;
};

class CardReview final : public QDialog {
  Q_OBJECT

 public:
  CardReview(CardSource source, StudioTransport send, QWidget* parent = nullptr);
  void load();

 signals:
  void saved();

 protected:
  void reject() override;

 private:
  void call(const QString& path, const QJsonObject& body, ApiCallback callback);
  void cast(const QString& path, const QJsonObject& body, std::function<void(QJsonObject)> callback);
  void loaded(const QJsonObject& data);
  void invalidate();
  void stop(const QString& reason);
  void preview();
  void checkDiff(bool applying);
  void checkSource(bool applying);
  void checkArt(int index, bool applying);
  void identity(bool applying);
  void apply();
  void commit();
  void showHashes();

  CardSource source_;
  StudioTransport send_;
  QString path_, currentHash_, nextHash_, diff_, account_;
  QJsonObject front_, proposed_;
  QStringList hashes_;
  QWidget* fields_;
  QCheckBox *includeHeight_, *consent_;
  QSpinBox* height_;
  QComboBox *bust_, *build_, *classification_;
  QLabel* status_;
  QPushButton *preview_, *apply_;
  QPlainTextEdit *hashesView_, *diffView_;
  quint64 generation_ = 0;
  bool verified_ = false, writing_ = false;
};
}  // namespace rp::dashboard::studio
