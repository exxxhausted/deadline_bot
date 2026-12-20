#include "TaskRepository.hpp"

namespace lstu {

namespace {

const char* filterClause(TaskFilter filter) {
    switch (filter) {
    case TaskFilter::Active:
        return " AND done = 0";
    case TaskFilter::Done:
        return " AND done = 1";
    case TaskFilter::All:
        return "";
    }
    return "";
}

Task readTask(SQLite::Statement& q) {
    return Task{
        .id          = q.getColumn("id").getInt64(),
        .chatId      = q.getColumn("chat_id").getInt64(),
        .title       = q.getColumn("title").getString(),
        .deadline    = dateFromIso(q.getColumn("deadline").getString()),
        .description = q.getColumn("description").getString(),
        .done        = q.getColumn("done").getInt() != 0,
    };
}

} // namespace

TaskRepository::TaskRepository(const std::string& dbPath)
    : m_db(dbPath, SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE) {
    m_db.exec(R"sql(
        CREATE TABLE IF NOT EXISTS tasks (
            id          INTEGER PRIMARY KEY AUTOINCREMENT,
            chat_id     INTEGER NOT NULL,
            title       TEXT    NOT NULL,
            deadline    TEXT    NOT NULL,
            description TEXT    NOT NULL DEFAULT '',
            done        INTEGER NOT NULL DEFAULT 0 CHECK (done IN (0, 1))
        );
        CREATE INDEX IF NOT EXISTS tasks_by_chat ON tasks (chat_id, done, deadline);

        CREATE TABLE IF NOT EXISTS sessions (
            chat_id     INTEGER PRIMARY KEY,
            state       TEXT    NOT NULL
        );

        CREATE TABLE IF NOT EXISTS reminders (
            chat_id     INTEGER NOT NULL,
            task_id     INTEGER NOT NULL,
            kind        TEXT    NOT NULL,
            sent_on     TEXT    NOT NULL,
            PRIMARY KEY (chat_id, task_id, kind, sent_on)
        );
    )sql");
}

std::int64_t TaskRepository::addTask(const Task& task) {
    SQLite::Statement q(m_db, R"sql(
        INSERT INTO tasks (chat_id, title, deadline, description, done)
        VALUES (:chat_id, :title, :deadline, :description, :done)
    )sql");
    q.bind(":chat_id", task.chatId);
    q.bind(":title", task.title);
    q.bind(":deadline", dateToIso(task.deadline));
    q.bind(":description", task.description);
    q.bind(":done", task.done ? 1 : 0);
    q.exec();
    return m_db.getLastInsertRowid();
}

std::vector<Task> TaskRepository::taskList(std::int64_t chatId, TaskFilter filter) {
    const std::string sql = std::string(R"sql(
        SELECT id, chat_id, title, deadline, description, done
        FROM tasks
        WHERE chat_id = :chat_id
    )sql") + filterClause(filter) + " ORDER BY deadline, id";

    SQLite::Statement q(m_db, sql);
    q.bind(":chat_id", chatId);

    std::vector<Task> tasks;
    while (q.executeStep())
        tasks.push_back(readTask(q));

    return tasks;
}

std::optional<Task> TaskRepository::getTask(std::int64_t chatId, std::int64_t id) {
    SQLite::Statement q(m_db, R"sql(
        SELECT id, chat_id, title, deadline, description, done
        FROM tasks
        WHERE chat_id = :chat_id AND id = :id
    )sql");
    q.bind(":chat_id", chatId);
    q.bind(":id", id);

    if (q.executeStep())
        return readTask(q);

    return std::nullopt;
}

bool TaskRepository::updateTask(const Task& task) {
    SQLite::Statement q(m_db, R"sql(
        UPDATE tasks
        SET title = :title,
            deadline = :deadline,
            description = :description,
            done = :done
        WHERE chat_id = :chat_id AND id = :id
    )sql");
    q.bind(":chat_id", task.chatId);
    q.bind(":id", task.id);
    q.bind(":title", task.title);
    q.bind(":deadline", dateToIso(task.deadline));
    q.bind(":description", task.description);
    q.bind(":done", task.done ? 1 : 0);
    return q.exec() > 0;
}

bool TaskRepository::setTaskDone(std::int64_t chatId, std::int64_t id, bool done) {
    SQLite::Statement q(m_db, R"sql(
        UPDATE tasks SET done = :done WHERE chat_id = :chat_id AND id = :id
    )sql");
    q.bind(":chat_id", chatId);
    q.bind(":id", id);
    q.bind(":done", done ? 1 : 0);
    return q.exec() > 0;
}

bool TaskRepository::deleteTask(std::int64_t chatId, std::int64_t id) {
    SQLite::Statement q(m_db, R"sql(
        DELETE FROM tasks WHERE chat_id = :chat_id AND id = :id
    )sql");
    q.bind(":chat_id", chatId);
    q.bind(":id", id);
    return q.exec() > 0;
}

std::optional<DialogState> TaskRepository::getState(std::int64_t chatId) {
    SQLite::Statement q(m_db, R"sql(
        SELECT state FROM sessions WHERE chat_id = :chat_id
    )sql");
    q.bind(":chat_id", chatId);

    if (q.executeStep())
        return stateFromString(q.getColumn("state").getString());

    return std::nullopt;
}

void TaskRepository::setState(std::int64_t chatId, DialogState state) {
    SQLite::Statement q(m_db, R"sql(
        INSERT INTO sessions (chat_id, state) VALUES (:chat_id, :state)
        ON CONFLICT (chat_id) DO UPDATE SET state = excluded.state
    )sql");
    q.bind(":chat_id", chatId);
    q.bind(":state", toString(state));
    q.exec();
}

std::vector<std::int64_t> TaskRepository::activeChats() {
    SQLite::Statement q(m_db, R"sql(
        SELECT DISTINCT chat_id FROM tasks WHERE done = 0
    )sql");

    std::vector<std::int64_t> chats;
    while (q.executeStep())
        chats.push_back(q.getColumn("chat_id").getInt64());

    return chats;
}

bool TaskRepository::wasReminderSent(std::int64_t chatId,
                                     std::int64_t taskId,
                                     const std::string& kind,
                                     const std::string& day) {
    SQLite::Statement q(m_db, R"sql(
        SELECT 1 FROM reminders
        WHERE chat_id = :chat_id AND task_id = :task_id
          AND kind = :kind AND sent_on = :sent_on
    )sql");
    q.bind(":chat_id", chatId);
    q.bind(":task_id", taskId);
    q.bind(":kind", kind);
    q.bind(":sent_on", day);

    return q.executeStep();
}

void TaskRepository::markReminderSent(std::int64_t chatId,
                                      std::int64_t taskId,
                                      const std::string& kind,
                                      const std::string& day) {
    SQLite::Statement q(m_db, R"sql(
        INSERT OR IGNORE INTO reminders (chat_id, task_id, kind, sent_on)
        VALUES (:chat_id, :task_id, :kind, :sent_on)
    )sql");
    q.bind(":chat_id", chatId);
    q.bind(":task_id", taskId);
    q.bind(":kind", kind);
    q.bind(":sent_on", day);
    q.exec();
}

} // namespace lstu
