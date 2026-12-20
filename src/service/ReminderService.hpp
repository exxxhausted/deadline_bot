#ifndef REMINDERSERVICE_HPP
#define REMINDERSERVICE_HPP

#include "IClient.hpp"
#include "TaskRepository.hpp"

#include <chrono>
#include <cstdint>
#include <memory>

namespace lstu {

/**
 * Рассылает напоминания о дедлайнах и утреннюю сводку.
 *
 * Работает без отдельного потока: главный цикл вызывает tick() после каждого
 * опроса Telegram, а сервис сам решает, что и когда отправить. Отправленное
 * запоминается в базе, поэтому после перезапуска напоминания не дублируются.
 */
class ReminderService {
public:
    /**
     * @param digestHour час (локальное время), с которого отправляется утренняя сводка
     * @param digestHourLimit после этого часа сводка за сегодня уже не отправляется
     */
    ReminderService(TaskRepository& repo,
                    std::shared_ptr<IClient> client,
                    int digestHour = 9,
                    int digestHourLimit = 22);

    void tick();

private:
    void sendDigest(std::int64_t chatId, Date today);
    void sendTaskReminders(std::int64_t chatId, Date today);
    void markSent(std::int64_t chatId, std::int64_t taskId, const std::string& kind, Date day);

    TaskRepository& m_repo;
    std::shared_ptr<IClient> m_client;
    const int m_digestHour;
    const int m_digestHourLimit;
    std::chrono::steady_clock::time_point m_lastRun{};
};

} // namespace lstu

#endif // REMINDERSERVICE_HPP
