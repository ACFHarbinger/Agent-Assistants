// Qt-free core for the Command Telemetry screen: route parsers + widget models.

#include "telemetry_model.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace rp::dashboard::telemetry {

// --- lane 27: analysis helpers ----------------------------------------------

namespace {

std::string lower_ascii(std::string text) {
  for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

}  // namespace

bool matches_query(const std::string& text, const std::string& query) {
  if (query.empty()) return true;
  return lower_ascii(text).find(lower_ascii(query)) != std::string::npos;
}

std::vector<StudyRow> filter_studies(const std::vector<StudyRow>& in, const std::string& query,
                                     const std::string& source) {
  std::vector<StudyRow> out;
  for (const auto& row : in) {
    if (!source.empty() && row.source != source) continue;
    if (!matches_query(row.name + " " + row.source, query)) continue;
    out.push_back(row);
  }
  return out;
}

std::vector<RunRow> filter_runs(const std::vector<RunRow>& in, const std::string& query) {
  std::vector<RunRow> out;
  for (const auto& row : in) {
    if (!matches_query(row.id + " " + row.name + " " + row.kind + " " + row.status, query)) continue;
    out.push_back(row);
  }
  return out;
}

std::vector<BusEvent> filter_events(const std::vector<BusEvent>& in, const std::string& query) {
  std::vector<BusEvent> out;
  for (const auto& row : in) {
    if (!matches_query(row.agent + " " + row.kind + " " + row.title, query)) continue;
    out.push_back(row);
  }
  return out;
}

std::vector<PlaytestRow> filter_playtests(const std::vector<PlaytestRow>& in,
                                          const std::string& query) {
  std::vector<PlaytestRow> out;
  for (const auto& row : in) {
    if (!matches_query(row.title + " " + row.tester + " " + row.status + " " + row.prototype,
                       query)) {
      continue;
    }
    out.push_back(row);
  }
  return out;
}

std::vector<ChartSeries> trial_history_series(const StudyDetail& detail) {
  ChartSeries series{"objective", {}, {}};
  for (const auto& trial : detail.trials) {
    if (!trial.has_objective) continue;
    series.xs.push_back(static_cast<double>(trial.index) + 1.0);
    series.ys.push_back(trial.objective);
  }
  if (series.xs.empty()) return {};
  return {std::move(series)};
}

std::vector<double> importance_values(const StudyDetail& detail) {
  std::vector<double> out;
  out.reserve(detail.importance.size());
  for (const auto& row : detail.importance) out.push_back(row.eta2);
  return out;
}

ChartSeries series_for_key(const std::vector<MetricRow>& rows, const std::string& key) {
  ChartSeries series{key, {}, {}};
  double fallback = 1.0;
  for (const auto& row : rows) {
    for (const auto& kv : row.values) {
      if (kv.first != key) continue;
      series.xs.push_back(row.step);
      series.ys.push_back(kv.second);
      fallback = row.step;
      break;
    }
  }
  (void)fallback;
  return series;
}

std::vector<std::string> metric_keys(const std::vector<MetricRow>& rows) {
  std::vector<std::string> keys;
  for (const auto& row : rows) {
    for (const auto& kv : row.values) {
      if (std::find(keys.begin(), keys.end(), kv.first) == keys.end()) keys.push_back(kv.first);
    }
  }
  return keys;
}

namespace {

std::vector<std::pair<double, double>> as_points(const ChartSeries& series) {
  std::vector<std::pair<double, double>> out;
  out.reserve(series.xs.size());
  for (std::size_t i = 0; i < series.xs.size() && i < series.ys.size(); ++i)
    out.emplace_back(series.xs[i], series.ys[i]);
  std::sort(out.begin(), out.end());
  return out;
}

double interpolate(const std::vector<std::pair<double, double>>& points, double x) {
  if (points.empty()) return 0.0;
  if (x <= points.front().first) return points.front().second;
  if (x >= points.back().first) return points.back().second;
  for (std::size_t i = 1; i < points.size(); ++i) {
    if (x > points[i].first) continue;
    const auto& lo = points[i - 1];
    const auto& hi = points[i];
    const double span = hi.first - lo.first;
    if (span <= 0.0) return hi.second;
    const double t = (x - lo.first) / span;
    return lo.second * (1.0 - t) + hi.second * t;
  }
  return points.back().second;
}

}  // namespace

SeriesDelta compare_series(const ChartSeries& a, const ChartSeries& b) {
  SeriesDelta delta;
  const auto pa = as_points(a);
  const auto pb = as_points(b);
  if (pa.empty() || pb.empty()) return delta;
  std::vector<double> steps;
  for (const auto& p : pa) steps.push_back(p.first);
  for (const auto& p : pb) steps.push_back(p.first);
  std::sort(steps.begin(), steps.end());
  steps.erase(std::unique(steps.begin(), steps.end()), steps.end());
  double sum_a = 0.0, sum_b = 0.0;
  for (double step : steps) {
    const double va = interpolate(pa, step);
    const double vb = interpolate(pb, step);
    sum_a += va;
    sum_b += vb;
    delta.deltas.push_back(vb - va);
  }
  delta.n = static_cast<int>(steps.size());
  delta.mean_a = sum_a / static_cast<double>(delta.n);
  delta.mean_b = sum_b / static_cast<double>(delta.n);
  delta.mean_delta = delta.mean_b - delta.mean_a;
  delta.last_delta = delta.deltas.back();
  delta.max_abs_delta = 0.0;
  for (double d : delta.deltas) delta.max_abs_delta = std::max(delta.max_abs_delta, std::fabs(d));
  return delta;
}

std::string csv_escape(const std::string& field) {
  const bool needs = field.find_first_of(",\"\r\n") != std::string::npos;
  if (!needs) return field;
  std::string out{"\""};
  for (char c : field) {
    if (c == '"') out.push_back('"');
    out.push_back(c);
  }
  out.push_back('"');
  return out;
}

std::string to_csv(const std::vector<std::string>& headers,
                   const std::vector<std::vector<std::string>>& rows) {
  std::string out;
  for (std::size_t i = 0; i < headers.size(); ++i) {
    if (i) out.push_back(',');
    out += csv_escape(headers[i]);
  }
  out += "\r\n";
  for (const auto& row : rows) {
    for (std::size_t i = 0; i < row.size(); ++i) {
      if (i) out.push_back(',');
      out += csv_escape(row[i]);
    }
    out += "\r\n";
  }
  return out;
}

}  // namespace rp::dashboard::telemetry
