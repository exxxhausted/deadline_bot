#ifndef TASKREPOSITORY_HPP
#define TASKREPOSITORY_HPP

#include <SQLiteCpp/Database.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "Task.hpp"
#include "DialogState.hpp"

namespace lstu {

enum class TaskFilter {
    Active,
    Done,
    All
};

class TaskRepository {
public:
    explicit TaskRepository(const std::string& dbPath);

    std::int64_t addTask(const Task& t);

    std::vector<Task> taskList(std::int64_t chatId,
                               TaskFilter filter = TaskFilter::Active);

    std::optional<Task> getTask(std::int64_t chatId, std::int64_t id);

    /** Обновляет все поля задачи. Возвращает false, если задача не найдена. */
    bool updateTask(const Task& t);

    /** Меняет только статус выполнения. */
    bool setTaskDone(std::int64_t chatId, std::int64_t id, bool done);

    /** Возвращает false, если задачи не было. */
    bool deleteTask(std::int64_t chatId, std::int64_t id);

    std::optional<DialogState> getState(std::int64_t chatId);
    void setState(std::int64_t chatId, DialogState state);

    /** Чаты, у которых есть хотя бы одна активная задача. */
    std::vector<std::int64_t> activeChats();

    /** Отправлялось ли уже напоминание этого вида в этот день. */
    bool wasReminderSent(std::int64_t chatId,
                         std::int64_t taskId,
                         const std::string& kind,
                         const std::string& day);

    /** Запоминает отправленное напоминание, чтобы не дублировать его. */
    void markReminderSent(std::int64_t chatId,
                          std::int64_t taskId,
                          const std::string& kind,
                          const std::string& day);

private:
    SQLite::Database m_db;
};

} // namespace lstu

#endif // TASKREPOSITORY_HPP
