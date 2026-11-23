#include "Task.hpp"

#include <stdexcept>

using namespace lstu;

namespace {

std::string trim(std::string s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

} // namespace

TaskDraft::TaskDraft(std::int64_t id, std::int64_t chatId)
    : m_id(id), m_chatId(chatId) {}

TaskDraft& TaskDraft::setOwner(std::int64_t id) {
    m_owner = id;
    return *this;
}

TaskDraft& TaskDraft::setTitle(std::string t) {
    m_title = std::move(t);
    return *this;
}

TaskDraft& TaskDraft::setDeadline(Date d) {
    m_deadline = d;
    return *this;
}

TaskDraft& TaskDraft::setDescription(std::string n) {
    m_description = std::move(n);
    return *this;
}

Task TaskDraft::build() {
    if (!m_title)
        throw std::invalid_argument("не задано название");

    *m_title = trim(std::move(*m_title));
    if (m_title->empty())
        throw std::invalid_argument("название не может быть пустым");

    if (!m_deadline)
        throw std::invalid_argument("не задан дедлайн");
    if (!m_deadline->ok())
        throw std::invalid_argument("некорректный дедлайн");

    Task t;
    t.id          = m_id;
    t.chatId      = m_owner.value_or(m_chatId);
    t.title       = *m_title;
    t.deadline    = *m_deadline;
    t.description = m_description ? trim(std::move(*m_description)) : std::string{};

    return t;
}
