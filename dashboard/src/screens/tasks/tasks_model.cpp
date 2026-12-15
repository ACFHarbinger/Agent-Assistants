#include "tasks_model.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

#include "core/json/json_lite.hpp"

#include "tasks_model_detail.hpp"

namespace rp::dashboard::tasks {

std::string TaskItem::display_label() const {
  std::string out = worktree + ":";
  if (!root.empty()) out += root + "/";
  out += path;
  return out;
}

AnswerValue AnswerValue::make_text(std::string value, bool is_short) {
  AnswerValue a;
  a.kind = is_short ? QuestionType::Short : QuestionType::Text;
  a.text = std::move(value);
  return a;
}

AnswerValue AnswerValue::make_yesno(std::string yn) {
  AnswerValue a;
  a.kind = QuestionType::YesNo;
  a.text = std::move(yn);
  return a;
}

AnswerValue AnswerValue::make_scale(int value) {
  AnswerValue a;
  a.kind = QuestionType::Scale;
  a.scale_value = value;
  return a;
}

AnswerValue AnswerValue::make_single(std::string choice, std::string other) {
  AnswerValue a;
  a.kind = QuestionType::Single;
  a.single_choice = std::move(choice);
  a.other_text = std::move(other);
  return a;
}

AnswerValue AnswerValue::make_multi(std::vector<std::string> selected, std::string other) {
  AnswerValue a;
  a.kind = QuestionType::Multi;
  a.choices = std::move(selected);
  a.other_text = std::move(other);
  return a;
}

std::string Task::last_note() const {
  for (auto it = history.rbegin(); it != history.rend(); ++it) {
    const std::string t = trim(it->note);
    if (!t.empty()) return t;
  }
  return "";
}

std::string to_string(TaskStatus status) {
  switch (status) {
    case TaskStatus::Pending: return "pending";
    case TaskStatus::InProgress: return "in_progress";
    case TaskStatus::Done: return "done";
    case TaskStatus::Rejected: return "rejected";
  }
  return "pending";
}

std::string status_label(TaskStatus status) {
  switch (status) {
    case TaskStatus::Pending: return "Pending";
    case TaskStatus::InProgress: return "In progress";
    case TaskStatus::Done: return "Done";
    case TaskStatus::Rejected: return "Rejected";
  }
  return "Pending";
}

TaskStatus parse_task_status(std::string_view raw) {
  const std::string s = to_lower(trim(raw));
  if (s == "in_progress") return TaskStatus::InProgress;
  if (s == "done") return TaskStatus::Done;
  if (s == "rejected") return TaskStatus::Rejected;
  return TaskStatus::Pending;
}

std::vector<TaskStatus> all_task_statuses() {
  return {TaskStatus::Pending, TaskStatus::InProgress, TaskStatus::Done, TaskStatus::Rejected};
}

bool can_transition(TaskStatus from, TaskStatus to) {
  if (from == to) return false;
  switch (from) {
    case TaskStatus::Pending:
      return to == TaskStatus::InProgress || to == TaskStatus::Done || to == TaskStatus::Rejected;
    case TaskStatus::InProgress:
      return to == TaskStatus::Done || to == TaskStatus::Rejected || to == TaskStatus::Pending;
    case TaskStatus::Done:
    case TaskStatus::Rejected:
      return to == TaskStatus::Pending;
  }
  return false;
}

std::string to_string(QuestionType type) {
  switch (type) {
    case QuestionType::Single: return "single";
    case QuestionType::Multi: return "multi";
    case QuestionType::Text: return "text";
    case QuestionType::Short: return "short";
    case QuestionType::Scale: return "scale";
    case QuestionType::YesNo: return "yesno";
  }
  return "text";
}

std::string question_kind_label(QuestionType type) {
  switch (type) {
    case QuestionType::Single: return "Pick one";
    case QuestionType::Multi: return "Pick all that apply";
    case QuestionType::Text: return "Write freely";
    case QuestionType::Short: return "One line";
    case QuestionType::Scale: return "Pick a number";
    case QuestionType::YesNo: return "Yes or no";
  }
  return "Write freely";
}

QuestionType parse_question_type(std::string_view raw) {
  const std::string s = to_lower(trim(raw));
  if (s == "single") return QuestionType::Single;
  if (s == "multi") return QuestionType::Multi;
  if (s == "short") return QuestionType::Short;
  if (s == "scale") return QuestionType::Scale;
  if (s == "yesno") return QuestionType::YesNo;
  return QuestionType::Text;
}

bool parse_task_list_json(std::string_view json, TaskList& out, std::string* error_out) {
  Value root;
  if (!json_lite::parse(json, root) || !root.is_object()) {
    if (error_out) *error_out = "Invalid JSON object for /tasks";
    return false;
  }
  out = TaskList{};
  out.unread = static_cast<int>(root.int_or("unread", 0));
  out.pending = static_cast<int>(root.int_or("pending", 0));
  out.open = static_cast<int>(root.int_or("open", 0));

  if (const auto* arr = root.find("tasks"); arr && arr->is_array()) {
    for (const auto& item : arr->arr_val) {
      Task t;
      if (parse_task_value(item, t)) {
        out.tasks.push_back(std::move(t));
      }
    }
  }
  return true;
}

bool parse_task_json(std::string_view json, Task& out, std::string* error_out) {
  Value root;
  if (!json_lite::parse(json, root) || !parse_task_value(root, out)) {
    if (error_out) *error_out = "Invalid JSON object for task";
    return false;
  }
  return true;
}

std::map<TaskStatus, std::vector<Task>> group_tasks_by_status(const std::vector<Task>& tasks) {
  std::map<TaskStatus, std::vector<Task>> groups;
  for (TaskStatus st : all_task_statuses()) {
    groups[st] = {};
  }
  for (const auto& t : tasks) {
    groups[t.status].push_back(t);
  }
  return groups;
}

std::vector<NoteSegment> split_note_markdown(std::string_view markdown) {
  std::vector<NoteSegment> segments;
  std::string md_accum;

  auto flush_markdown = [&]() {
    if (!trim(md_accum).empty()) {
      NoteSegment seg;
      seg.kind = NoteSegment::Kind::Markdown;
      seg.markdown = md_accum;
      segments.push_back(std::move(seg));
    }
    md_accum.clear();
  };

  size_t pos = 0;
  bool in_ask = false;
  std::string ask_body;

  while (pos <= markdown.size()) {
    size_t nl = markdown.find('\n', pos);
    const bool has_nl = (nl != std::string_view::npos);
    std::string_view line = has_nl ? markdown.substr(pos, nl - pos) : markdown.substr(pos);
    if (!line.empty() && line.back() == '\r') {
      line.remove_suffix(1);
    }

    if (!in_ask) {
      // Match ^```ask[ \t]*$
      bool is_ask_open = false;
      if (line.size() >= 6 && line.substr(0, 6) == "```ask") {
        is_ask_open = true;
        for (size_t i = 6; i < line.size(); ++i) {
          if (line[i] != ' ' && line[i] != '\t') {
            is_ask_open = false;
            break;
          }
        }
      }
      if (is_ask_open) {
        flush_markdown();
        in_ask = true;
        ask_body.clear();
      } else {
        md_accum.append(line);
        if (has_nl) md_accum.push_back('\n');
      }
    } else {
      // Match ^```[ \t]*$
      bool is_fence_close = false;
      if (line.size() >= 3 && line.substr(0, 3) == "```") {
        is_fence_close = true;
        for (size_t i = 3; i < line.size(); ++i) {
          if (line[i] != ' ' && line[i] != '\t') {
            is_fence_close = false;
            break;
          }
        }
      }
      if (is_fence_close) {
        in_ask = false;
        Value parsed;
        if (json_lite::parse(ask_body, parsed)) {
          NoteSegment seg;
          seg.kind = NoteSegment::Kind::AskBlock;
          if (parsed.is_object()) {
            const std::string qid = parsed.string_or("id");
            if (!qid.empty()) seg.question_ids.push_back(qid);
          } else if (parsed.is_array()) {
            for (const auto& item : parsed.arr_val) {
              if (item.is_object()) {
                const std::string qid = item.string_or("id");
                if (!qid.empty()) seg.question_ids.push_back(qid);
              }
            }
          }
          if (!seg.question_ids.empty()) {
            segments.push_back(std::move(seg));
          }
        }
        ask_body.clear();
      } else {
        ask_body.append(line);
        ask_body.push_back('\n');
      }
    }

    if (!has_nl) break;
    pos = nl + 1;
  }

  if (in_ask) {
    // Unclosed fence: preserve as raw markdown rather than dropping text.
    md_accum += "```ask\n" + ask_body;
  }
  flush_markdown();
  return segments;
}

bool is_answered(const NoteQuestion& q, const AnswerValue* value) {
  if (!value) return false;
  switch (q.type) {
    case QuestionType::Text:
    case QuestionType::Short:
      return !trim(value->text).empty();
    case QuestionType::YesNo:
      return value->text == "yes" || value->text == "no";
    case QuestionType::Scale:
      return value->scale_value >= q.min_value && value->scale_value <= q.max_value;
    case QuestionType::Single:
      if (value->single_choice.empty()) return false;
      if (value->single_choice == kOtherChoice) {
        return q.allow_other && !trim(value->other_text).empty();
      }
      return true;
    case QuestionType::Multi:
      return !value->choices.empty() || (q.allow_other && !trim(value->other_text).empty());
  }
  return false;
}

std::vector<std::string> missing_required_ids(const NoteDoc& doc,
                                              const std::map<std::string, AnswerValue>& values) {
  std::vector<std::string> missing;
  for (const auto& q : doc.questions) {
    if (!q.required) continue;
    auto it = values.find(q.id);
    const AnswerValue* ptr = (it == values.end()) ? nullptr : &it->second;
    if (!is_answered(q, ptr)) {
      missing.push_back(q.id);
    }
  }
  return missing;
}

int count_answered(const NoteDoc& doc, const std::map<std::string, AnswerValue>& values) {
  int count = 0;
  for (const auto& q : doc.questions) {
    auto it = values.find(q.id);
    const AnswerValue* ptr = (it == values.end()) ? nullptr : &it->second;
    if (is_answered(q, ptr)) ++count;
  }
  return count;
}

std::string render_answer_text(const NoteQuestion& q, const AnswerValue* value) {
  if (!is_answered(q, value)) return "(no answer)";
  switch (q.type) {
    case QuestionType::Text:
    case QuestionType::Short:
    case QuestionType::YesNo:
      return value->text;
    case QuestionType::Scale:
      return std::to_string(value->scale_value);
    case QuestionType::Single:
      if (value->single_choice == kOtherChoice) {
        return "other: " + value->other_text;
      }
      return value->single_choice;
    case QuestionType::Multi: {
      std::ostringstream os;
      bool first = true;
      for (const auto& c : value->choices) {
        if (!first) os << "; ";
        os << c;
        first = false;
      }
      if (!trim(value->other_text).empty()) {
        if (!first) os << "; ";
        os << "other: " << value->other_text;
      }
      return os.str();
    }
  }
  return "(no answer)";
}

std::string format_answers_summary(const NoteDoc& doc,
                                   const std::map<std::string, AnswerValue>& values) {
  std::ostringstream os;
  for (size_t i = 0; i < doc.questions.size(); ++i) {
    if (i > 0) os << '\n';
    const auto& q = doc.questions[i];
    auto it = values.find(q.id);
    const AnswerValue* ptr = (it == values.end()) ? nullptr : &it->second;
    os << "[" << q.id << "] " << q.prompt << "\n  -> " << render_answer_text(q, ptr);
  }
  return os.str();
}

std::string build_patch_task_payload(std::optional<TaskStatus> status,
                                     const std::string& note,
                                     std::optional<bool> read) {
  Value obj = Value::object();
  if (status.has_value()) {
    obj.obj_val.emplace_back("status", Value::string(to_string(*status)));
  }
  obj.obj_val.emplace_back("note", Value::string(note));
  if (read.has_value()) {
    obj.obj_val.emplace_back("read", Value::boolean(*read));
  }
  return json_lite::dump(obj);
}

std::string build_answers_payload(const NoteDoc& doc,
                                  const std::map<std::string, AnswerValue>& values,
                                  bool submit) {
  Value ans_obj = Value::object();
  for (const auto& q : doc.questions) {
    auto it = values.find(q.id);
    if (it == values.end()) continue;
    const AnswerValue& v = it->second;
    switch (q.type) {
      case QuestionType::Text:
      case QuestionType::Short:
        if (!trim(v.text).empty()) {
          ans_obj.obj_val.emplace_back(q.id, Value::string(v.text));
        }
        break;
      case QuestionType::YesNo:
        if (v.text == "yes" || v.text == "no") {
          ans_obj.obj_val.emplace_back(q.id, Value::string(v.text));
        }
        break;
      case QuestionType::Scale:
        if (v.scale_value >= q.min_value && v.scale_value <= q.max_value) {
          ans_obj.obj_val.emplace_back(q.id, Value::integer(v.scale_value));
        }
        break;
      case QuestionType::Single:
        if (!v.single_choice.empty()) {
          Value sub = Value::object();
          sub.obj_val.emplace_back("choice", Value::string(v.single_choice));
          sub.obj_val.emplace_back(
              "other",
              Value::string(v.single_choice == kOtherChoice ? v.other_text : ""));
          ans_obj.obj_val.emplace_back(q.id, std::move(sub));
        }
        break;
      case QuestionType::Multi:
        if (!v.choices.empty() || (q.allow_other && !trim(v.other_text).empty())) {
          Value arr = Value::array();
          for (const auto& c : v.choices) {
            arr.arr_val.push_back(Value::string(c));
          }
          Value sub = Value::object();
          sub.obj_val.emplace_back("choices", std::move(arr));
          sub.obj_val.emplace_back("other", Value::string(q.allow_other ? v.other_text : ""));
          ans_obj.obj_val.emplace_back(q.id, std::move(sub));
        }
        break;
    }
  }

  Value root = Value::object();
  root.obj_val.emplace_back("answers", std::move(ans_obj));
  root.obj_val.emplace_back("submit", Value::boolean(submit));
  return json_lite::dump(root);
}

}  // namespace rp::dashboard::tasks
