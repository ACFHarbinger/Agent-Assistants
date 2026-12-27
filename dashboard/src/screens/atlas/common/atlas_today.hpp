#pragma once

// The day the Atlas takes for today. What it shows depends on the day: "oldest 50 days", which
// range a "7d" button fills, the dated name and caption of an export. A test or a capture that
// wants the same result on any day sets it once; unset, it is the system's date.

#include <QDate>

namespace rp::dashboard::atlas {

inline QDate& fixed_today() {
  static QDate day;  // invalid until one is set
  return day;
}

// An invalid date gives the system's date back.
inline void set_today(const QDate& day) { fixed_today() = day; }

inline QDate today() { return fixed_today().isValid() ? fixed_today() : QDate::currentDate(); }

}  // namespace rp::dashboard::atlas
