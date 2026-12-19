#include "app/session_state.hpp"

#include <QAbstractButton>
#include <QAbstractSpinBox>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QObject>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QTabBar>
#include <QTabWidget>
#include <QTextEdit>
#include <QToolButton>
#include <QVariant>
#include <QWidget>

#include <algorithm>
#include <map>
#include <string>
#include <vector>

namespace rp::dashboard {

namespace {

constexpr size_t kMaxTextCaptureBytes = 64 * 1024;

bool should_skip_widget(const QWidget* w) {
  if (!w) return true;
  if (w->property("sessionRestoreSkip").toBool()) return true;
  const QString name = w->objectName();
  return name.startsWith(QLatin1String("qt_"));
}

bool is_leaf_composite_control(const QWidget* w) {
  return qobject_cast<const QAbstractSpinBox*>(w) != nullptr ||
         qobject_cast<const QComboBox*>(w) != nullptr ||
         qobject_cast<const QTabBar*>(w) != nullptr ||
         qobject_cast<const QLineEdit*>(w) != nullptr ||
         qobject_cast<const QAbstractButton*>(w) != nullptr ||
         qobject_cast<const QSlider*>(w) != nullptr;
}

std::vector<QWidget*> direct_child_widgets(const QWidget* parent) {
  std::vector<QWidget*> out;
  if (!parent) return out;
  for (QObject* child : parent->children()) {
    if (auto* w = qobject_cast<QWidget*>(child)) {
      if (!should_skip_widget(w)) out.push_back(w);
    }
  }
  return out;
}

std::string widget_segment_key(const QWidget* w, std::map<std::string, int>& class_counts) {
  const std::string cls = w->metaObject() ? w->metaObject()->className() : "QWidget";
  const QString obj_name = w->objectName();
  if (!obj_name.isEmpty()) {
    return cls + "#" + obj_name.toStdString();
  }
  const int idx = class_counts[cls]++;
  return cls + "[" + std::to_string(idx) + "]";
}

bool capture_single_widget(const QWidget* w, json_util::JsonObject& out) {
  if (const auto* tabs = qobject_cast<const QTabWidget*>(w)) {
    if (tabs->count() <= 0) return false;
    out["type"] = "tab";
    out["index"] = tabs->currentIndex();
    return true;
  }
  if (const auto* splitter = qobject_cast<const QSplitter*>(w)) {
    const QList<int> sizes = splitter->sizes();
    if (sizes.isEmpty()) return false;
    json_util::JsonArray arr;
    arr.reserve(static_cast<size_t>(sizes.size()));
    int sum = 0;
    for (int sz : sizes) {
      arr.emplace_back(sz);
      sum += std::max(0, sz);
    }
    if (sum <= 0) return false;
    out["type"] = "splitter";
    out["sizes"] = std::move(arr);
    return true;
  }
  if (const auto* edit = qobject_cast<const QLineEdit*>(w)) {
    if (edit->echoMode() != QLineEdit::Normal || edit->isReadOnly()) return false;
    const std::string text = edit->text().toStdString();
    if (text.size() > kMaxTextCaptureBytes) return false;
    out["type"] = "line_edit";
    out["text"] = text;
    return true;
  }
  if (const auto* combo = qobject_cast<const QComboBox*>(w)) {
    if (combo->count() <= 0 && !combo->isEditable()) return false;
    out["type"] = "combo";
    out["index"] = combo->currentIndex();
    out["text"] = combo->currentText().toStdString();
    const QVariant data = combo->currentData();
    if (data.isValid() && !data.isNull()) {
      const QString data_str = data.toString();
      if (!data_str.isEmpty() && data_str.size() <= 512) {
        out["data"] = data_str.toStdString();
      }
    }
    return true;
  }
  if (const auto* spin = qobject_cast<const QSpinBox*>(w)) {
    if (spin->isReadOnly()) return false;
    out["type"] = "spin";
    out["value"] = spin->value();
    return true;
  }
  if (const auto* dspin = qobject_cast<const QDoubleSpinBox*>(w)) {
    if (dspin->isReadOnly()) return false;
    out["type"] = "double_spin";
    out["value"] = dspin->value();
    return true;
  }
  if (const auto* btn = qobject_cast<const QAbstractButton*>(w)) {
    const bool checkable_type = qobject_cast<const QCheckBox*>(w) != nullptr ||
                                qobject_cast<const QRadioButton*>(w) != nullptr ||
                                qobject_cast<const QToolButton*>(w) != nullptr ||
                                qobject_cast<const QPushButton*>(w) != nullptr;
    if (!checkable_type || !btn->isCheckable()) return false;
    out["type"] = "check";
    out["checked"] = btn->isChecked();
    return true;
  }
  if (const auto* pte = qobject_cast<const QPlainTextEdit*>(w)) {
    if (pte->isReadOnly()) return false;
    const std::string text = pte->toPlainText().toStdString();
    if (text.size() > kMaxTextCaptureBytes) return false;
    out["type"] = "plain_text";
    out["text"] = text;
    return true;
  }
  if (const auto* te = qobject_cast<const QTextEdit*>(w)) {
    if (te->isReadOnly()) return false;
    const std::string text = te->toPlainText().toStdString();
    if (text.size() > kMaxTextCaptureBytes) return false;
    out["type"] = "text_edit";
    out["text"] = text;
    return true;
  }
  if (const auto* slider = qobject_cast<const QSlider*>(w)) {
    if (!slider->isEnabled()) return false;
    out["type"] = "slider";
    out["value"] = slider->value();
    return true;
  }
  return false;
}

void restore_single_widget(QWidget* w, const json_util::JsonObject& state) {
  auto it_type = state.find("type");
  if (it_type == state.end()) return;
  const std::string type = it_type->second.as_string();

  if (type == "tab") {
    auto* tabs = qobject_cast<QTabWidget*>(w);
    auto it = state.find("index");
    if (!tabs || tabs->count() <= 0 || it == state.end()) return;
    const int idx = std::clamp(static_cast<int>(it->second.as_int(0)), 0, tabs->count() - 1);
    if (tabs->currentIndex() != idx) tabs->setCurrentIndex(idx);
    return;
  }
  if (type == "splitter") {
    auto* splitter = qobject_cast<QSplitter*>(w);
    auto it = state.find("sizes");
    const auto* arr = (it != state.end()) ? it->second.as_array() : nullptr;
    if (!splitter || !arr || static_cast<int>(arr->size()) != splitter->count()) return;
    QList<int> sizes;
    sizes.reserve(static_cast<int>(arr->size()));
    int sum = 0;
    for (const auto& entry : *arr) {
      const int v = std::max(0, static_cast<int>(entry.as_int(0)));
      sizes.push_back(v);
      sum += v;
    }
    if (sum > 0) splitter->setSizes(sizes);
    return;
  }
  if (type == "line_edit") {
    auto* edit = qobject_cast<QLineEdit*>(w);
    auto it = state.find("text");
    if (!edit || edit->echoMode() != QLineEdit::Normal || edit->isReadOnly() ||
        it == state.end() || !it->second.is_string()) {
      return;
    }
    const QString text = QString::fromStdString(it->second.as_string());
    if (edit->text() != text) edit->setText(text);
    return;
  }
  if (type == "combo") {
    auto* combo = qobject_cast<QComboBox*>(w);
    if (!combo) return;
    int target = -1;
    if (auto it = state.find("data"); it != state.end() && it->second.is_string()) {
      const QString data_str = QString::fromStdString(it->second.as_string());
      if (!data_str.isEmpty()) target = combo->findData(data_str);
    }
    if (target < 0) {
      if (auto it = state.find("text"); it != state.end() && it->second.is_string()) {
        const QString text = QString::fromStdString(it->second.as_string());
        if (!text.isEmpty()) target = combo->findText(text);
        if (target < 0 && combo->isEditable()) {
          if (combo->currentText() != text) combo->setCurrentText(text);
          return;
        }
      }
    }
    if (target < 0) {
      if (auto it = state.find("index"); it != state.end()) {
        const int idx = static_cast<int>(it->second.as_int(-1));
        if (idx >= 0 && idx < combo->count()) target = idx;
      }
    }
    if (target >= 0 && target < combo->count() && combo->currentIndex() != target) {
      combo->setCurrentIndex(target);
    }
    return;
  }
  if (type == "spin") {
    auto* spin = qobject_cast<QSpinBox*>(w);
    auto it = state.find("value");
    if (!spin || spin->isReadOnly() || it == state.end()) return;
    const int val = std::clamp(static_cast<int>(it->second.as_int(spin->value())),
                               spin->minimum(), spin->maximum());
    if (spin->value() != val) spin->setValue(val);
    return;
  }
  if (type == "double_spin") {
    auto* dspin = qobject_cast<QDoubleSpinBox*>(w);
    auto it = state.find("value");
    if (!dspin || dspin->isReadOnly() || it == state.end()) return;
    const double val = std::clamp(it->second.as_double(dspin->value()),
                                  dspin->minimum(), dspin->maximum());
    if (dspin->value() != val) dspin->setValue(val);
    return;
  }
  if (type == "check") {
    auto* btn = qobject_cast<QAbstractButton*>(w);
    auto it = state.find("checked");
    if (!btn || !btn->isCheckable() || it == state.end() || !it->second.is_bool()) return;
    const bool checked = it->second.as_bool(btn->isChecked());
    if (btn->isChecked() != checked) btn->setChecked(checked);
    return;
  }
  if (type == "plain_text") {
    auto* pte = qobject_cast<QPlainTextEdit*>(w);
    auto it = state.find("text");
    if (!pte || pte->isReadOnly() || it == state.end() || !it->second.is_string()) return;
    const QString text = QString::fromStdString(it->second.as_string());
    if (pte->toPlainText() != text) pte->setPlainText(text);
    return;
  }
  if (type == "text_edit") {
    auto* te = qobject_cast<QTextEdit*>(w);
    auto it = state.find("text");
    if (!te || te->isReadOnly() || it == state.end() || !it->second.is_string()) return;
    const QString text = QString::fromStdString(it->second.as_string());
    if (te->toPlainText() != text) te->setPlainText(text);
    return;
  }
  if (type == "slider") {
    auto* slider = qobject_cast<QSlider*>(w);
    auto it = state.find("value");
    if (!slider || !slider->isEnabled() || it == state.end()) return;
    const int val = std::clamp(static_cast<int>(it->second.as_int(slider->value())),
                               slider->minimum(), slider->maximum());
    if (slider->value() != val) slider->setValue(val);
  }
}

void capture_recursive(const QWidget* parent, const std::string& prefix,
                       json_util::JsonObject& out) {
  std::map<std::string, int> class_counts;
  for (const QWidget* child : direct_child_widgets(parent)) {
    const std::string seg = widget_segment_key(child, class_counts);
    const std::string path = prefix.empty() ? seg : (prefix + "/" + seg);
    json_util::JsonObject entry;
    if (capture_single_widget(child, entry)) {
      out[path] = json_util::JsonValue(std::move(entry));
    }
    if (!is_leaf_composite_control(child)) {
      capture_recursive(child, path, out);
    }
  }
}

void restore_recursive(QWidget* parent, const std::string& prefix,
                       const json_util::JsonObject& state) {
  std::map<std::string, int> class_counts;
  for (QWidget* child : direct_child_widgets(parent)) {
    const std::string seg = widget_segment_key(child, class_counts);
    const std::string path = prefix.empty() ? seg : (prefix + "/" + seg);
    if (auto it = state.find(path); it != state.end()) {
      if (const auto* entry = it->second.as_object()) {
        restore_single_widget(child, *entry);
      }
    }
    if (!is_leaf_composite_control(child)) {
      restore_recursive(child, path, state);
    }
  }
}

}  // namespace

json_util::JsonObject capture_widget_tree_state(const QWidget* root) {
  json_util::JsonObject out;
  if (!root) return out;
  capture_recursive(root, "", out);
  return out;
}

void restore_widget_tree_state(QWidget* root, const json_util::JsonObject& state) {
  if (!root || state.empty()) return;
  restore_recursive(root, "", state);
}

}  // namespace rp::dashboard
