#include "LoadModel.hpp"

#include <chrono>
#include <stdexcept>

using namespace lstu;

namespace {

const char* monthName(unsigned month) {
    static const char* names[] = {
        "января", "февраля", "марта",     "апреля", "мая",     "июня",
        "июля",   "августа", "сентября",  "октября", "ноября", "декабря"
    };
    if (month < 1 || month > 12)
        return "";
    return names[month - 1];
}

/** Индекс дня недели: 0 — понедельник, 6 — воскресенье. */
unsigned mondayIndex(Date d) {
    const std::chrono::weekday wd{std::chrono::sys_days{d}};
    return wd.iso_encoding() - 1;
}

} // namespace

Date lstu::startOfWeek(Date d) {
    if (!d.ok())
        throw std::invalid_argument("некорректная дата");

    const std::chrono::sys_days days{d};
    return Date{days - std::chrono::days{mondayIndex(d)}};
}

LoadLevel lstu::levelForCount(std::size_t count) {
    if (count == 0)
        return LoadLevel::Empty;
    if (count <= 2)
        return LoadLevel::Light;
    if (count <= 4)
        return LoadLevel::Medium;
    return LoadLevel::Heavy;
}

std::size_t WeekLoad::total() const noexcept {
    std::size_t sum = 0;
    for (const DayLoad& day : days)
        sum += day.count();
    return sum;
}

int WeekLoad::busiestDay() const noexcept {
    int best = -1;
    std::size_t bestCount = 0;

    for (std::size_t i = 0; i < days.size(); ++i) {
        if (days[i].count() > bestCount) {
            bestCount = days[i].count();
            best = static_cast<int>(i);
        }
    }

    return best;
}

WeekLoad lstu::buildWeek(const std::vector<Task>& tasks, Date monday, Date today) {
    WeekLoad week;
    week.monday = monday;

    for (std::size_t i = 0; i < week.days.size(); ++i)
        week.days[i].date = addDays(monday, static_cast<std::int64_t>(i));

    for (const Task& task : tasks) {
        if (!task.deadline.ok())
            continue;

        if (task.deadline < today) {
            week.overdue.push_back(task);
            continue;
        }

        for (DayLoad& day : week.days) {
            if (day.date == task.deadline) {
                day.tasks.push_back(task);
                break;
            }
        }
    }

    LoadLevel worst = LoadLevel::Empty;
    for (DayLoad& day : week.days) {
        day.level = levelForCount(day.count());
        if (day.level > worst)
            worst = day.level;
    }

    // Неделя красная, если есть перегруженный день или задач больше 10;
    // жёлтая — если есть плотные дни; иначе цвет по самому тяжёлому дню.
    if (worst == LoadLevel::Heavy || week.total() > 10)
        week.level = LoadLevel::Heavy;
    else if (worst == LoadLevel::Medium)
        week.level = LoadLevel::Medium;
    else
        week.level = worst;

    return week;
}

std::string lstu::weekdayShort(Date d) {
    static const char* names[] = {"Пн", "Вт", "Ср", "Чт", "Пт", "Сб", "Вс"};
    return names[mondayIndex(d)];
}

std::string lstu::weekdayFull(Date d) {
    static const char* names[] = {"понедельник", "вторник", "среда",    "четверг",
                                  "пятница",     "суббота", "воскресенье"};
    return names[mondayIndex(d)];
}

std::string lstu::weekdayAccusative(Date d) {
    static const char* names[] = {"понедельник", "вторник", "среду",    "четверг",
                                  "пятницу",     "субботу", "воскресенье"};
    return names[mondayIndex(d)];
}

std::string lstu::weekRangeLabel(Date monday) {
    const Date sunday = addDays(monday, 6);

    const unsigned firstMonth = static_cast<unsigned>(monday.month());
    const unsigned lastMonth = static_cast<unsigned>(sunday.month());
    const int firstYear = static_cast<int>(monday.year());
    const int lastYear = static_cast<int>(sunday.year());

    const std::string firstDay = std::to_string(static_cast<unsigned>(monday.day()));
    const std::string lastDay = std::to_string(static_cast<unsigned>(sunday.day()));

    if (firstMonth == lastMonth && firstYear == lastYear)
        return firstDay + "–" + lastDay + " " + monthName(firstMonth) + " "
            + std::to_string(firstYear);

    return firstDay + " " + monthName(firstMonth) + " " + std::to_string(firstYear)
        + " – " + lastDay + " " + monthName(lastMonth) + " " + std::to_string(lastYear);
}
