// Internal helpers shared by the tasks_model*.cpp files.
#pragma once


#include <algorithm>
#include <cctype>
#include <sstream>

#include "core/json/json_lite.hpp"

#include "tasks_model.hpp"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"

namespace rp::dashboard::tasks {


namespace {

using json_lite::Value;

std::string trim(std::string_view sv) {
  while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) sv.remove_prefix(1);
  while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back()))) sv.remove_suffix(1);
  return std::string(sv);
}

std::string to_lower(std::string_view sv) {
  std::string out(sv);
  for (char& c : out) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return out;
}

NoteQuestion parse_question(const Value& j) {
  NoteQuestion q;
  q.id = j.string_or("id");
  q.type = parse_question_type(j.string_or("type", "text"));
  q.prompt = j.string_or("prompt");
  q.required = j.bool_or("required", true);
  q.hint = j.string_or("hint");

  if (const auto* opts = j.find("options"); opts && opts->is_array()) {
    for (const auto& item : opts->arr_val) {
      if (item.is_string()) q.options.push_back(item.str_val);
    }
  }
  q.allow_other = j.bool_or("other", false);
  const std::string ol = j.string_or("other_label");
  if (!ol.empty()) q.other_label = ol;

  q.min_value = static_cast<int>(j.int_or("min", 1));
  q.max_value = static_cast<int>(j.int_or("max", 5));
  q.low_label = j.string_or("low_label");
  q.high_label = j.string_or("high_label");
  return q;
}

std::optional<AnswerValue> parse_answer_value(const NoteQuestion& q, const Value& v) {
  if (v.is_null()) return std::nullopt;
  switch (q.type) {
    case QuestionType::Text:
    case QuestionType::Short:
      if (v.is_string() && !v.str_val.empty()) {
        return AnswerValue::make_text(v.str_val, q.type == QuestionType::Short);
      }
      return std::nullopt;
    case QuestionType::YesNo:
      if (v.is_string() && (v.str_val == "yes" || v.str_val == "no")) {
        return AnswerValue::make_yesno(v.str_val);
      }
      return std::nullopt;
    case QuestionType::Scale:
      if (v.is_number()) {
        return AnswerValue::make_scale(static_cast<int>(v.int_val));
      }
      return std::nullopt;
    case QuestionType::Single:
      if (v.is_object()) {
        const std::string choice = v.string_or("choice");
        const std::string other = v.string_or("other");
        if (!choice.empty()) {
          return AnswerValue::make_single(choice, other);
        }
      }
      return std::nullopt;
    case QuestionType::Multi:
      if (v.is_object()) {
        std::vector<std::string> selected;
        if (const auto* arr = v.find("choices"); arr && arr->is_array()) {
          for (const auto& item : arr->arr_val) {
            if (item.is_string()) selected.push_back(item.str_val);
          }
        }
        const std::string other = v.string_or("other");
        if (!selected.empty() || !trim(other).empty()) {
          return AnswerValue::make_multi(std::move(selected), other);
        }
      }
      return std::nullopt;
  }
  return std::nullopt;
}

bool parse_task_value(const Value& j, Task& out) {
  if (!j.is_object()) return false;
  out = Task{};
  out.id = j.string_or("id");
  if (out.id.empty()) return false;
  out.title = j.string_or("title");
  out.description = j.string_or("description");
  out.where = j.string_or("where");
  out.link = j.string_or("link");
  out.created_by = j.string_or("created_by");
  out.created_at = j.string_or("created_at");
  out.status = parse_task_status(j.string_or("status", "pending"));
  out.read_at = j.opt_string("read_at");

  if (const auto* items = j.find("items"); items && items->is_array()) {
    for (const auto& it : items->arr_val) {
      if (!it.is_object()) continue;
      TaskItem ti;
      ti.worktree = it.string_or("worktree");
      ti.root = it.string_or("root");
      ti.path = it.string_or("path");
      out.items.push_back(std::move(ti));
    }
  }

  if (const auto* files = j.find("attachments"); files && files->is_array()) {
    for (const auto& it : files->arr_val) {
      if (!it.is_object()) continue;
      TaskAttachment attachment;
      attachment.name = it.string_or("name");
      attachment.file = it.string_or("file");
      attachment.size = it.int_or("size", 0);
      out.attachments.push_back(std::move(attachment));
    }
  }

  if (const auto* hist = j.find("history"); hist && hist->is_array()) {
    for (const auto& ev : hist->arr_val) {
      if (!ev.is_object()) continue;
      HistoryEvent he;
      he.status = ev.string_or("status");
      he.at = ev.string_or("at");
      he.note = ev.string_or("note");
      out.history.push_back(std::move(he));
    }
  }

  if (const auto* doc_v = j.find("doc"); doc_v && doc_v->is_object()) {
    NoteDoc doc;
    doc.markdown = doc_v->string_or("markdown");
    if (const auto* qs = doc_v->find("questions"); qs && qs->is_array()) {
      for (const auto& qv : qs->arr_val) {
        if (qv.is_object()) {
          NoteQuestion q = parse_question(qv);
          if (!q.id.empty()) doc.questions.push_back(std::move(q));
        }
      }
    }
    out.doc = std::move(doc);
  }

  if (const auto* ans_v = j.find("answers"); ans_v && ans_v->is_object()) {
    TaskAnswers ans;
    ans.saved_at = ans_v->opt_string("saved_at");
    ans.submitted_at = ans_v->opt_string("submitted_at");
    if (out.doc.has_value()) {
      if (const auto* vals = ans_v->find("values"); vals && vals->is_object()) {
        for (const auto& q : out.doc->questions) {
          if (const auto* raw = vals->find(q.id)) {
            if (auto parsed = parse_answer_value(q, *raw)) {
              ans.values[q.id] = std::move(*parsed);
            }
          }
        }
      }
    }
    out.answers = std::move(ans);
  }

  return true;
}

}  // namespace

}  // namespace rp::dashboard::tasks

#pragma GCC diagnostic pop
