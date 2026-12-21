#include "BotDialogProcessor.hpp"
#include "LoadModel.hpp"
#include "ReminderService.hpp"
#include "TaskRepository.hpp"
#include "WeekView.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace lstu;

namespace {

int g_failures = 0;

void check(bool ok, const std::string& expression, int line) {
    if (!ok) {
        ++g_failures;
        std::cerr << "FAIL line " << line << ": " << expression << '\n';
    }
}

void checkContains(const std::string& text,
                   const std::string& needle,
                   int line) {
    if (text.find(needle) == std::string::npos) {
        ++g_failures;
        std::cerr << "FAIL line " << line << ": missing [" << needle << "] in:\n"
                  << text << "\n---\n";
    }
}

void checkNotContains(const std::string& text,
                      const std::string& needle,
                      int line) {
    if (text.find(needle) != std::string::npos) {
        ++g_failures;
        std::cerr << "FAIL line " << line << ": unexpected [" << needle << "] in:\n"
                  << text << "\n---\n";
    }
}

#define CHECK(cond) check((cond), #cond, __LINE__)
#define CHECK_CONTAINS(text, needle) checkContains((text), (needle), __LINE__)
#define CHECK_NOT_CONTAINS(text, needle) checkNotContains((text), (needle), __LINE__)

Date D(int year, unsigned month, unsigned day) {
    return Date{std::chrono::year{year},
                std::chrono::month{month},
                std::chrono::day{day}};
}

Task makeTask(std::int64_t chatId, const std::string& title, Date deadline) {
    Task task;
    task.chatId = chatId;
    task.title = title;
    task.deadline = deadline;
    return task;
}

void testDates() {
    const Date today = todayDate();
    CHECK(daysUntil(today) == 0);
    CHECK(daysUntil(addDays(today, 1)) == 1);
    CHECK(daysUntil(addDays(today, -3)) == -3);
}

void testLoadModel() {
    const Date monday = D(2026, 12, 21);

    CHECK(startOfWeek(D(2026, 12, 21)) == monday);
    CHECK(startOfWeek(D(2026, 12, 27)) == monday);
    CHECK(startOfWeek(D(2027, 1, 1)) == D(2026, 12, 28));

    CHECK(levelForCount(0) == LoadLevel::Empty);
    CHECK(levelForCount(1) == LoadLevel::Light);
    CHECK(levelForCount(2) == LoadLevel::Light);
    CHECK(levelForCount(3) == LoadLevel::Medium);
    CHECK(levelForCount(4) == LoadLevel::Medium);
    CHECK(levelForCount(5) == LoadLevel::Heavy);
    CHECK(levelForCount(100) == LoadLevel::Heavy);

    CHECK(weekRangeLabel(monday) == "21–27 декабря 2026");
    CHECK(weekRangeLabel(D(2026, 12, 28)) == "28 декабря 2026 – 3 января 2027");

    std::vector<Task> tasks;
    tasks.push_back(makeTask(1, "Пн-1", monday));
    tasks.push_back(makeTask(1, "Пн-2", monday));
    for (int i = 0; i < 4; ++i)
        tasks.push_back(makeTask(1, "Вт-" + std::to_string(i), addDays(monday, 1)));
    tasks.push_back(makeTask(1, "Ср-1", addDays(monday, 2)));
    tasks.push_back(makeTask(1, "Просрочена", D(2026, 12, 20)));
    tasks.push_back(makeTask(1, "Следующая неделя", addDays(monday, 7)));

    const WeekLoad week = buildWeek(tasks, monday, monday);
    CHECK(week.days[0].count() == 2);
    CHECK(week.days[0].level == LoadLevel::Light);
    CHECK(week.days[1].count() == 4);
    CHECK(week.days[1].level == LoadLevel::Medium);
    CHECK(week.days[2].count() == 1);
    CHECK(week.days[2].level == LoadLevel::Light);
    CHECK(week.days[3].count() == 0);
    CHECK(week.days[3].level == LoadLevel::Empty);
    CHECK(week.total() == 7);
    CHECK(week.overdue.size() == 1);
    CHECK(week.level == LoadLevel::Medium);
    CHECK(week.busiestDay() == 1);

    // Пять задач в четверг — перегруз дня и всей недели.
    std::vector<Task> heavy;
    heavy.push_back(makeTask(1, "<b>Отчёт & проверка</b>", addDays(monday, 3)));
    for (int i = 1; i < 5; ++i)
        heavy.push_back(makeTask(1, "Дело " + std::to_string(i), addDays(monday, 3)));

    const WeekLoad heavyWeek = buildWeek(heavy, monday, monday);
    CHECK(heavyWeek.days[3].level == LoadLevel::Heavy);
    CHECK(heavyWeek.level == LoadLevel::Heavy);

    const WeekScreen screen = buildWeekScreen(heavyWeek, 0, monday);
    CHECK_CONTAINS(screen.text, "<b>📅 21–27 декабря 2026</b>");
    CHECK_CONTAINS(screen.text, "🔴 Перегруз · 5 задач · хуже всего — четверг");
    CHECK_CONTAINS(screen.text, "<pre>");
    CHECK_CONTAINS(screen.text, "</pre>");
    CHECK_CONTAINS(screen.text, "Чт 24");
    CHECK_CONTAINS(screen.text, "5 🟥");
    CHECK_CONTAINS(screen.text, "&lt;b&gt;Отчёт &amp; проверка&lt;/b&gt;");
    CHECK_NOT_CONTAINS(screen.text, "<b>Отчёт & проверка</b>");
    CHECK_CONTAINS(screen.text, "Четверг — самый тяжёлый день (5 задач).");
    CHECK_CONTAINS(screen.text, "Перенесите 1–2 задачи на понедельник");
    CHECK(screen.keyboard.size() == 2);
    CHECK(screen.keyboard[0].size() == 3);
    CHECK(screen.keyboard[0][0].callbackData == "week:-1");
    CHECK(screen.keyboard[0][1].callbackData == "week:0");
    CHECK(screen.keyboard[0][2].callbackData == "week:1");

    const WeekScreen nextScreen = buildWeekScreen(heavyWeek, 2, monday);
    CHECK(nextScreen.keyboard[0][0].callbackData == "week:1");
    CHECK(nextScreen.keyboard[0][1].callbackData == "week:0");
    CHECK(nextScreen.keyboard[0][2].callbackData == "week:3");

    // В пятницу перегруженный четверг уже в прошлом — советуем не переносить задачи в прошлое.
    const WeekScreen fridayScreen = buildWeekScreen(heavyWeek, 0, D(2026, 12, 25));
    CHECK_CONTAINS(fridayScreen.text, "Пт 25");
    CHECK_CONTAINS(fridayScreen.text, "← сегодня");
    CHECK_CONTAINS(fridayScreen.text, "Начните с задач с ближайшим дедлайном");
    CHECK_NOT_CONTAINS(fridayScreen.text, "Перенесите 1–2 задачи");

    // 11 задач по 2 в день: ни один день не красный, но неделя всё равно перегружена.
    std::vector<Task> many;
    for (int i = 0; i < 11; ++i)
        many.push_back(makeTask(1, "Много-" + std::to_string(i), addDays(monday, i / 2)));
    const WeekLoad manyWeek = buildWeek(many, monday, monday);
    CHECK(manyWeek.total() == 11);
    CHECK(manyWeek.level == LoadLevel::Heavy);
    for (const DayLoad& day : manyWeek.days)
        CHECK(day.level != LoadLevel::Heavy);
    CHECK_CONTAINS(buildWeekScreen(manyWeek, 0, monday).text,
                   "Начните с задач с ближайшим дедлайном");

    // Плотная и спокойная недели.
    std::vector<Task> medium;
    for (int i = 0; i < 3; ++i)
        medium.push_back(makeTask(1, "Средне-" + std::to_string(i), addDays(monday, 1)));
    const WeekLoad mediumWeek = buildWeek(medium, monday, monday);
    CHECK(mediumWeek.level == LoadLevel::Medium);
    const WeekScreen mediumScreen = buildWeekScreen(mediumWeek, 0, monday);
    CHECK_CONTAINS(mediumScreen.text, "🟡 Неделя плотная · 3 задачи");
    CHECK_CONTAINS(mediumScreen.text, "Вт 22");
    CHECK_CONTAINS(mediumScreen.text, "3 🟨");
    CHECK_CONTAINS(mediumScreen.text, "Неделя плотная, но выполнимая");

    const std::vector<Task> light = {
        makeTask(1, "Легко-1", monday),
        makeTask(1, "Легко-2", monday)
    };
    const WeekLoad lightWeek = buildWeek(light, monday, monday);
    CHECK(lightWeek.level == LoadLevel::Light);
    CHECK_CONTAINS(buildWeekScreen(lightWeek, 0, monday).text, "🟢 Неделя спокойная");

    const WeekLoad emptyWeek = buildWeek({}, monday, monday);
    CHECK(emptyWeek.level == LoadLevel::Empty);
    CHECK_CONTAINS(buildWeekScreen(emptyWeek, 0, monday).text, "⚪ Неделя свободна");
}

class FakeClient final : public IClient {
public:
    struct Sent {
        std::int64_t chatId = 0;
        std::string text;
        InlineKeyboard keyboard;
        std::string parseMode;
    };

    mutable std::vector<Sent> sent;

    std::vector<Update> getUpdates(std::int64_t, int) const override {
        return {};
    }

    void sendMessage(std::int64_t chatId, const std::string& text) const override {
        sent.push_back(Sent{chatId, text, {}, {}});
    }

    void sendMessage(std::int64_t chatId,
                     const std::string& text,
                     const InlineKeyboard& keyboard,
                     const std::string& parseMode) const override {
        sent.push_back(Sent{chatId, text, keyboard, parseMode});
    }
};

void testMainWindowButtons() {
    const std::string dbPath =
        (std::filesystem::temp_directory_path()
         / ("deadline_bot_ui_test_"
            + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())
            + ".db")).string();
    std::filesystem::remove(dbPath);
    std::filesystem::remove(dbPath + "-journal");

    {
        auto client = std::make_shared<FakeClient>();
        BotDialogProcessor proc(client, dbPath);
        constexpr std::int64_t chat = 555;

        auto hasButton = [](const InlineKeyboard& keyboard, const std::string& data) {
            for (const auto& row : keyboard)
                for (const auto& button : row)
                    if (button.callbackData == data)
                        return true;
            return false;
        };

        // /start — приветственное окно: должна быть кнопка «📅 Неделя».
        Update start;
        start.updateId = 1;
        start.chatId = chat;
        start.text = "/start";
        proc.stateMachineStep(start);
        CHECK(!client->sent.empty());
        if (!client->sent.empty()) {
            CHECK_CONTAINS(client->sent.back().text, "Привет! Я бот-дедлайн");
            CHECK(hasButton(client->sent.back().keyboard, "week"));
            CHECK(client->sent.back().parseMode.empty());
        }

        // /menu — главное меню: кнопка тоже на месте.
        Update menu;
        menu.updateId = 2;
        menu.chatId = chat;
        menu.text = "/menu";
        proc.stateMachineStep(menu);
        CHECK(!client->sent.empty());
        if (!client->sent.empty()) {
            CHECK_CONTAINS(client->sent.back().text, "Главное меню");
            CHECK(hasButton(client->sent.back().keyboard, "week"));
        }

        // Нажатие кнопки «📅 Неделя» открывает календарь с HTML-разметкой.
        Update weekButton;
        weekButton.updateId = 3;
        weekButton.chatId = chat;
        weekButton.callbackQueryId = "callback-1";
        weekButton.callbackData = "week";
        proc.stateMachineStep(weekButton);
        CHECK(!client->sent.empty());
        if (!client->sent.empty()) {
            CHECK_CONTAINS(client->sent.back().text, "<b>📅 ");
            CHECK_CONTAINS(client->sent.back().text, "<pre>");
            CHECK(client->sent.back().parseMode == "HTML");
            CHECK(hasButton(client->sent.back().keyboard, "week:0"));
        }
    }

    std::filesystem::remove(dbPath);
    std::filesystem::remove(dbPath + "-journal");
}

void testReminders() {
    const std::string dbPath =
        (std::filesystem::temp_directory_path()
         / ("deadline_bot_reminders_test_"
            + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())
            + ".db")).string();
    std::filesystem::remove(dbPath);
    std::filesystem::remove(dbPath + "-journal");

    const Date today = todayDate();
    constexpr std::int64_t chat = 12345;
    constexpr std::int64_t other = 777;

    {
        TaskRepository repo(dbPath);

        auto addTask = [&](std::int64_t chatId,
                           const std::string& title,
                           Date deadline,
                           bool done = false) {
            Task task = makeTask(chatId, title, deadline);
            task.done = done;
            return repo.addTask(task);
        };

        addTask(chat, "Сегодня", today);
        addTask(chat, "Завтра", addDays(today, 1));
        addTask(chat, "Через три дня", addDays(today, 3));
        addTask(chat, "Через пять дней", addDays(today, 5));
        addTask(chat, "Просрочена", addDays(today, -2));
        addTask(chat, "Выполнена сегодня", today, true);
        addTask(other, "Завтра в другом чате", addDays(today, 1));

        auto client = std::make_shared<FakeClient>();
        {
            ReminderService reminders(repo, client, 0, 24);
            reminders.tick();
        }

        int todayReminders = 0;
        int tomorrowReminders = 0;
        int threeDayReminders = 0;
        int digests = 0;
        int otherTomorrow = 0;

        for (const auto& message : client->sent) {
            if (message.text.find("🔥 Сегодня дедлайн: «Сегодня»") != std::string::npos)
                ++todayReminders;
            if (message.text.find("🔔 Завтра дедлайн: «Завтра»") != std::string::npos)
                ++tomorrowReminders;
            if (message.text.find("⏳ Через 3 дня дедлайн: «Через три дня»") != std::string::npos)
                ++threeDayReminders;
            if (message.chatId == other
                && message.text.find("🔔 Завтра дедлайн: «Завтра в другом чате»") != std::string::npos)
                ++otherTomorrow;

            CHECK_NOT_CONTAINS(message.text, "«Через пять дней»");
            CHECK_NOT_CONTAINS(message.text, "«Выполнена сегодня»");
            CHECK_NOT_CONTAINS(message.text, "«Просрочена»");

            if (message.text.find("☀️ Доброе утро!") != std::string::npos) {
                ++digests;
                CHECK(!message.keyboard.empty());
                if (message.chatId == chat) {
                    CHECK_CONTAINS(message.text, "Сегодня 1 задача:");
                    CHECK_CONTAINS(message.text, "Просрочено: 1");
                } else {
                    CHECK_CONTAINS(message.text, "На сегодня дедлайнов нет.");
                }
            }
        }

        CHECK(todayReminders == 1);
        CHECK(tomorrowReminders == 1);
        CHECK(threeDayReminders == 1);
        CHECK(otherTomorrow == 1);
        CHECK(digests == 2);
        CHECK(client->sent.size() == 6);

        CHECK(repo.wasReminderSent(chat, 0, "digest", dateToIso(today)));
        repo.markReminderSent(chat, 0, "digest", dateToIso(today)); // повтор не должен падать

        // Повторный запуск в тот же день ничего не дублирует.
        auto secondClient = std::make_shared<FakeClient>();
        {
            ReminderService reminders(repo, secondClient, 0, 24);
            reminders.tick();
        }
        CHECK(secondClient->sent.empty());

        // Новая задача на сегодня: приходит только её напоминание, без второй сводки.
        addTask(chat, "Новая сегодня", today);
        auto thirdClient = std::make_shared<FakeClient>();
        {
            ReminderService reminders(repo, thirdClient, 0, 24);
            reminders.tick();
        }
        CHECK(thirdClient->sent.size() == 1);
        if (!thirdClient->sent.empty()) {
            CHECK(thirdClient->sent[0].chatId == chat);
            CHECK_CONTAINS(thirdClient->sent[0].text, "Новая сегодня");
            CHECK_NOT_CONTAINS(thirdClient->sent[0].text, "Доброе утро");
        }
    }

    std::filesystem::remove(dbPath);
    std::filesystem::remove(dbPath + "-journal");
}

} // namespace

int main() {
    testDates();
    testLoadModel();
    testMainWindowButtons();
    testReminders();

    if (g_failures != 0) {
        std::cerr << g_failures << " test(s) failed\n";
        return 1;
    }

    std::cout << "All tests passed\n";
    return 0;
}
