#include "ReminderService.hpp"

#include "LoadModel.hpp"

#include <ctime>
#include <exception>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

using namespace lstu;

namespace {

int localHour() {
    const std::time_t now = std::time(nullptr);
    std::tm local{};

#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif

    return local.tm_hour;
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

} // namespace

ReminderService::ReminderService(TaskRepository& repo,
                                 std::shared_ptr<IClient> client,
                                 int digestHour,
                                 int digestHourLimit) :
    m_repo(repo),
    m_client(std::move(client)),
    m_digestHour(digestHour),
    m_digestHourLimit(digestHourLimit)
{}

void ReminderService::tick() {
    const auto now = std::chrono::steady_clock::now();

    if (m_lastRun.time_since_epoch().count() != 0
        && now - m_lastRun < std::chrono::seconds{30})
        return;

    m_lastRun = now;

    const int hour = localHour();
    if (hour < m_digestHour || hour >= m_digestHourLimit)
        return;

    const Date today = todayDate();

    for (const std::int64_t chatId : m_repo.activeChats()) {
        try {
            sendTaskReminders(chatId, today);
            sendDigest(chatId, today);
        } catch (const std::exception& error) {
            std::cerr << "reminders for chat " << chatId << ": " << error.what() << '\n';
        }
    }
}

void ReminderService::sendTaskReminders(std::int64_t chatId, Date today) {
    for (const Task& task : m_repo.taskList(chatId, TaskFilter::Active)) {
        const std::int64_t days = daysUntil(task.deadline);

        std::string kind;
        std::string intro;

        if (days == 3) {
            kind = "3d";
            intro = "⏳ Через 3 дня дедлайн: ";
        } else if (days == 1) {
            kind = "1d";
            intro = "🔔 Завтра дедлайн: ";
        } else if (days == 0) {
            kind = "0d";
            intro = "🔥 Сегодня дедлайн: ";
        } else {
            continue;
        }

        if (m_repo.wasReminderSent(chatId, task.id, kind, dateToIso(today)))
            continue;

        m_client->sendMessage(
            chatId,
            intro + "«" + truncate(task.title, 80) + "»\nСрок: " + dateToIso(task.deadline) + ".",
            InlineKeyboard{
                {{ "Открыть задачу", "task:" + std::to_string(task.id) },
                 { "📅 Неделя", "week" }}
            });

        markSent(chatId, task.id, kind, today);
    }
}

void ReminderService::sendDigest(std::int64_t chatId, Date today) {
    if (m_repo.wasReminderSent(chatId, 0, "digest", dateToIso(today)))
        return;

    const std::vector<Task> tasks = m_repo.taskList(chatId, TaskFilter::Active);

    std::vector<const Task*> dueToday;
    for (const Task& task : tasks)
        if (task.deadline == today)
            dueToday.push_back(&task);

    std::string text = "☀️ Доброе утро!\n";

    if (dueToday.empty()) {
        text += "На сегодня дедлайнов нет.";
    } else {
        text += "Сегодня " + std::to_string(dueToday.size()) + " "
            + tasksWord(dueToday.size()) + ":\n";

        constexpr std::size_t maxLines = 8;
        for (std::size_t i = 0; i < dueToday.size() && i < maxLines; ++i)
            text += "• " + truncate(dueToday[i]->title, 50) + "\n";

        if (dueToday.size() > maxLines)
            text += "… и ещё " + std::to_string(dueToday.size() - maxLines) + "\n";
    }

    const WeekLoad week = buildWeek(tasks, startOfWeek(today), today);

    if (!week.overdue.empty())
        text += "\n⚠️ Просрочено: " + std::to_string(week.overdue.size()) + ".";

    if (week.level == LoadLevel::Heavy)
        text += "\n🔴 На неделе " + std::to_string(week.total()) + " " + tasksWord(week.total())
            + " — перегруз. Посмотрите /week.";

    m_client->sendMessage(
        chatId,
        text,
        InlineKeyboard{
            {{ "📅 Неделя", "week" }, { "📋 Мои задачи", "list" }}
        });

    markSent(chatId, 0, "digest", today);
}

void ReminderService::markSent(std::int64_t chatId,
                               std::int64_t taskId,
                               const std::string& kind,
                               Date day) {
    m_repo.markReminderSent(chatId, taskId, kind, dateToIso(day));
}
