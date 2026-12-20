#ifndef LOADMODEL_HPP
#define LOADMODEL_HPP

#include "Task.hpp"

#include <array>
#include <cstddef>
#include <string>
#include <vector>

namespace lstu {

/** Насколько тяжёл день или неделя. */
enum class LoadLevel {
    Empty,   // задач нет
    Light,   // 1-2 задачи
    Medium,  // 3-4 задачи
    Heavy    // 5 и больше
};

/** Один день недели и задачи, у которых на этот день дедлайн. */
struct DayLoad {
    Date date{};
    std::vector<Task> tasks;
    LoadLevel level = LoadLevel::Empty;

    std::size_t count() const noexcept { return tasks.size(); }
};

/** Неделя с понедельника по воскресенье. */
struct WeekLoad {
    Date monday{};
    std::array<DayLoad, 7> days{};
    /** Активные задачи, срок которых уже прошёл (не зависят от недели). */
    std::vector<Task> overdue;
    LoadLevel level = LoadLevel::Empty;

    std::size_t total() const noexcept;

    /** Индекс самого загруженного дня (0 — понедельник) или -1, если задач нет. */
    int busiestDay() const noexcept;
};

/** Понедельник недели, в которую попадает дата. */
Date startOfWeek(Date d);

/** Уровень нагрузки по количеству задач в день. */
LoadLevel levelForCount(std::size_t count);

/**
 * Считает нагрузку недели.
 * @param tasks активные (не выполненные) задачи одного пользователя
 * @param monday понедельник нужной недели
 * @param today сегодняшняя дата: всё, что раньше неё, попадает в overdue
 */
WeekLoad buildWeek(const std::vector<Task>& tasks, Date monday, Date today);

/** Короткое название дня недели: Пн, Вт, ... */
std::string weekdayShort(Date d);

/** Полное название дня недели: понедельник, вторник, ... */
std::string weekdayFull(Date d);

/** Название дня для «на ...»: понедельник, вторник, среду, четверг, ... */
std::string weekdayAccusative(Date d);

/** «15–21 декабря 2026» или «29 декабря 2026 – 4 января 2027». */
std::string weekRangeLabel(Date monday);

} // namespace lstu

#endif // LOADMODEL_HPP
