#include "WeekView.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <utility>

using namespace lstu;

namespace {

std::string htmlEscape(const std::string& value) {
    std::string result;
    result.reserve(value.size());

    for (char c : value) {
        switch (c) {
        case '&':
            result += "&amp;";
            break;
        case '<':
            result += "&lt;";
            break;
        case '>':
            result += "&gt;";
            break;
        default:
            result += c;
            break;
        }
    }

    return result;
}

/** Обрезает UTF-8 строку по количеству символов, не разрывая многобайтные буквы. */
std::string truncate(const std::string& value, std::size_t maxChars) {
    std::size_t chars = 0;
    std::size_t pos = 0;

    while (pos < value.size() && chars < maxChars) {
        const unsigned char byte = static_cast<unsigned char>(value[pos]);
        std::size_t length = 1;
        if ((byte & 0xE0) == 0xC0)
            length = 2;
        else if ((byte & 0xF0) == 0xE0)
            length = 3;
        else if ((byte & 0xF8) == 0xF0)
            length = 4;

        if (pos + length > value.size())
            length = 1;

        pos += length;
        ++chars;
    }

    if (pos >= value.size())
        return value;
    return value.substr(0, pos) + "…";
}

std::string dayEmoji(LoadLevel level) {
    switch (level) {
    case LoadLevel::Empty:
        return "⬜";
    case LoadLevel::Light:
        return "🟩";
    case LoadLevel::Medium:
        return "🟨";
    case LoadLevel::Heavy:
        return "🟥";
    }
    return "⬜";
}

std::string weekEmoji(LoadLevel level) {
    switch (level) {
    case LoadLevel::Empty:
        return "⚪";
    case LoadLevel::Light:
        return "🟢";
    case LoadLevel::Medium:
        return "🟡";
    case LoadLevel::Heavy:
        return "🔴";
    }
    return "⚪";
}

std::string weekWord(LoadLevel level) {
    switch (level) {
    case LoadLevel::Empty:
        return "неделя свободна";
    case LoadLevel::Light:
        return "неделя спокойная";
    case LoadLevel::Medium:
        return "неделя плотная";
    case LoadLevel::Heavy:
        return "перегруз";
    }
    return "неделя";
}

std::string tasksWord(std::size_t count) {
    const std::size_t mod100 = count % 100;
    const std::size_t mod10 = count % 10;

    if (mod100 >= 11 && mod100 <= 14)
        return "задач";
    if (mod10 == 1)
        return "задача";
    if (mod10 >= 2 && mod10 <= 4)
        return "задачи";
    return "задач";
}

std::string daysWord(std::int64_t days) {
    days = std::llabs(days) % 100;
    const std::int64_t last = days % 10;

    if (days >= 11 && days <= 14)
        return "дней";
    if (last == 1)
        return "день";
    if (last >= 2 && last <= 4)
        return "дня";
    return "дней";
}

/** Полоска загрузки: одна клетка — доля от самого занятого дня. */
std::string loadBar(std::size_t count, std::size_t maxCount) {
    constexpr std::size_t width = 10;

    std::string bar;
    bar.reserve(width * 3);

    std::size_t filled = 0;
    if (maxCount > 0 && count > 0)
        filled = (count * width + maxCount - 1) / maxCount;
    if (filled > width)
        filled = width;

    for (std::size_t i = 0; i < filled; ++i)
        bar += "█";
    for (std::size_t i = filled; i < width; ++i)
        bar += "░";

    return bar;
}

/** Аккуратно обрезает HTML-текст: не рвёт UTF-8, теги и сущности вроде &amp;. */
std::string truncateHtml(const std::string& html, std::size_t maxBytes) {
    if (html.size() <= maxBytes)
        return html;

    std::size_t cut = maxBytes;

    // Не разрываем многобайтный символ UTF-8.
    while (cut > 0 && (static_cast<unsigned char>(html[cut]) & 0xC0) == 0x80)
        --cut;

    // Не оставляем незакрытый тег.
    const std::size_t lastOpen = html.rfind('<', cut);
    const std::size_t lastClose = html.rfind('>', cut);
    if (lastOpen != std::string::npos
        && (lastClose == std::string::npos || lastOpen > lastClose))
        cut = lastOpen;

    // Не оставляем половину HTML-сущности.
    const std::size_t lastAmp = html.rfind('&', cut);
    if (lastAmp != std::string::npos && cut - lastAmp <= 8
        && html.find(';', lastAmp) >= cut)
        cut = lastAmp;

    return html.substr(0, cut) + "…";
}

/** Делает первую букву заглавной (в том числе для кириллицы в UTF-8). */
std::string capitalized(std::string value) {
    if (value.size() >= 2) {
        const unsigned char first = static_cast<unsigned char>(value[0]);
        const unsigned char second = static_cast<unsigned char>(value[1]);

        // а-п (D0 B0..BF) -> А-П (D0 90..9F)
        if (first == 0xD0 && second >= 0xB0 && second <= 0xBF) {
            value[1] = static_cast<char>(second - 0x20);
            return value;
        }

        // р-я (D1 80..8F) -> Р-Я (D0 A0..AF)
        if (first == 0xD1 && second >= 0x80 && second <= 0x8F) {
            value[0] = static_cast<char>(0xD0);
            value[1] = static_cast<char>(second + 0x20);
            return value;
        }

        // ё (D1 91) -> Ё (D0 81)
        if (first == 0xD1 && second == 0x91) {
            value[0] = static_cast<char>(0xD0);
            value[1] = static_cast<char>(0x81);
            return value;
        }
    }

    if (!value.empty() && value[0] >= 'a' && value[0] <= 'z')
        value[0] = static_cast<char>(value[0] - 'a' + 'A');

    return value;
}

std::string advice(const WeekLoad& week, Date today) {
    if (week.total() == 0 && week.overdue.empty())
        return "Активных задач на неделе нет — можно планировать новое.";

    std::string result;

    if (week.level == LoadLevel::Heavy) {
        result = "Задач слишком много: " + std::to_string(week.total()) + " "
            + tasksWord(week.total()) + ".";

        // Советуем только по сегодняшнему и будущим дням: переносить задачу
        // в уже прошедший день бессмысленно.
        int busiestDay = -1;
        std::size_t busiestCount = 0;
        int freestDay = -1;
        std::size_t freestCount = 0;

        for (std::size_t i = 0; i < week.days.size(); ++i) {
            if (week.days[i].date < today)
                continue;

            const std::size_t count = week.days[i].count();
            if (count > busiestCount) {
                busiestDay = static_cast<int>(i);
                busiestCount = count;
            }
            if (freestDay == -1 || count < freestCount) {
                freestDay = static_cast<int>(i);
                freestCount = count;
            }
        }

        if (busiestDay >= 0 && busiestCount >= 3) {
            const std::string heavyDay = capitalized(weekdayFull(week.days[busiestDay].date));
            result += "\n" + heavyDay + " — самый тяжёлый день ("
                + std::to_string(busiestCount) + " " + tasksWord(busiestCount) + "). ";

            if (freestDay >= 0 && freestDay != busiestDay) {
                result += "Перенесите 1–2 задачи на " + weekdayAccusative(week.days[freestDay].date) + ": там "
                    + (freestCount == 0 ? "пока свободно"
                                        : std::to_string(freestCount) + " " + tasksWord(freestCount))
                    + ".";
            } else {
                result += "Перенесите 1–2 задачи на следующую неделю.";
            }
        } else {
            result += "\nНачните с задач с ближайшим дедлайном, чтобы не копить всё на конец недели.";
        }
    } else if (week.level == LoadLevel::Medium) {
        result = "Неделя плотная, но выполнимая. Старайтесь не больше 4 задач в день.";
    } else {
        result = "Неделя спокойная — можно добавить новые задачи.";
    }

    if (!week.overdue.empty())
        result += "\nСначала закройте просроченные: их " + std::to_string(week.overdue.size()) + ".";

    return result;
}

} // namespace

WeekScreen lstu::buildWeekScreen(const WeekLoad& week, int weekOffset, Date today) {
    const std::size_t total = week.total();
    const int busiest = week.busiestDay();

    std::string text = "<b>📅 " + weekRangeLabel(week.monday) + "</b>\n";
    text += weekEmoji(week.level) + " " + capitalized(weekWord(week.level));
    if (total > 0)
        text += " · " + std::to_string(total) + " " + tasksWord(total);
    if (busiest >= 0 && week.days[busiest].count() > 0)
        text += " · хуже всего — " + weekdayFull(week.days[busiest].date);
    text += "\n\n<pre>";

    std::size_t maxCount = 0;
    for (const DayLoad& day : week.days)
        maxCount = std::max(maxCount, day.count());

    for (const DayLoad& day : week.days) {
        const std::string dayNumber = std::to_string(static_cast<unsigned>(day.date.day()));
        const std::string count = std::to_string(day.count());

        text += weekdayShort(day.date) + " " + dayNumber + "  ";
        text += loadBar(day.count(), maxCount) + "  ";
        if (count.size() < 2)
            text += " ";
        text += count + " " + dayEmoji(day.level);

        if (day.date == today)
            text += " ← сегодня";

        text += "\n";
    }

    text += "</pre>\n";

    if (total > 0) {
        std::string lines;
        std::size_t shown = 0;
        constexpr std::size_t maxLines = 18;

        for (const DayLoad& day : week.days) {
            for (const Task& task : day.tasks) {
                if (shown == maxLines)
                    break;

                lines += "• " + weekdayShort(day.date) + " "
                    + std::to_string(static_cast<unsigned>(day.date.day())) + " — "
                    + htmlEscape(truncate(task.title, 60)) + "\n";
                ++shown;
            }
            if (shown == maxLines)
                break;
        }

        if (total > shown)
            lines += "… и ещё " + std::to_string(total - shown) + "\n";

        text += "\n<b>Дедлайны</b>\n" + lines;
    }

    if (!week.overdue.empty()) {
        std::string lines;
        std::size_t shown = 0;
        constexpr std::size_t maxOverdue = 5;

        for (const Task& task : week.overdue) {
            if (shown == maxOverdue)
                break;

            const std::int64_t late = -daysUntil(task.deadline);
            lines += "• " + dateToIso(task.deadline) + " — "
                + htmlEscape(truncate(task.title, 50)) + " (" + std::to_string(late) + " "
                + daysWord(late) + " назад)\n";
            ++shown;
        }

        if (week.overdue.size() > shown)
            lines += "… и ещё " + std::to_string(week.overdue.size() - shown) + "\n";

        text += "\n<b>⚠️ Просрочено: " + std::to_string(week.overdue.size()) + "</b>\n" + lines;
    }

    text += "\n<b>💡 Совет</b>\n" + advice(week, today);

    if (text.size() > 4000)
        text = truncateHtml(text, 4000);

    InlineKeyboard keyboard{
        {{ "⬅️", "week:" + std::to_string(weekOffset - 1) },
         { "Текущая", "week:0" },
         { "➡️", "week:" + std::to_string(weekOffset + 1) }},
        {{ "📋 Мои задачи", "list" }, { "➕ Добавить", "add" }}
    };

    return WeekScreen{std::move(text), std::move(keyboard)};
}
