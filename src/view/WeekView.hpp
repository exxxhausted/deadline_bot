#ifndef WEEKVIEW_HPP
#define WEEKVIEW_HPP

#include "IClient.hpp"
#include "LoadModel.hpp"

#include <string>

namespace lstu {

struct WeekScreen {
    std::string text;      // HTML-текст сообщения
    InlineKeyboard keyboard;
};

/**
 * Готовит экран нагрузки на неделю.
 * @param week посчитанная неделя
 * @param weekOffset сдвиг относительно текущей недели в неделях (0 — текущая)
 * @param today сегодняшняя дата: отмечает текущий день и не даёт советовать перенос в прошлое
 */
WeekScreen buildWeekScreen(const WeekLoad& week, int weekOffset, Date today = todayDate());

} // namespace lstu

#endif // WEEKVIEW_HPP
