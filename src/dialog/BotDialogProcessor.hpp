#ifndef BOTDIALOGPROCESSOR_HPP
#define BOTDIALOGPROCESSOR_HPP

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "IClient.hpp"
#include "Task.hpp"
#include "TaskRepository.hpp"

namespace lstu {

class BotDialogProcessor {

    enum class EditField {
        Title,
        Deadline,
        Description
    };

    struct EditContext {
        Task task;
        EditField field;
    };

    struct StateMachineInput {
        enum class Kind {
            Command,
            Text,
            Callback
        };

        std::int64_t chatId = 0;
        Kind kind = Kind::Text;
        std::string text;
        std::string command;
        std::string callbackQueryId;
    };

    using Handler = std::function<DialogState(const StateMachineInput&)>;

    std::unordered_map<DialogState, Handler> m_transitionHandlers;
    const DialogState m_initialState = DialogState::Start;

    std::shared_ptr<IClient> m_client;
    TaskRepository m_repo;

    std::unordered_map<std::int64_t, DialogState> m_sessions;
    std::unordered_map<std::int64_t, TaskDraft> m_drafts;
    std::unordered_map<std::int64_t, EditContext> m_edits;

public:
    BotDialogProcessor(std::shared_ptr<IClient> client,
                       const std::string& repoPath);

    void stateMachineStep(const Update& update);

    void restoreSession(std::int64_t chatId);
    void saveSessions();

    /** Доступ к хранилищу задач (нужен планировщику напоминаний). */
    TaskRepository& repository() noexcept { return m_repo; }

private:

    static StateMachineInput parseUpdate(const Update&);

    /** Обрабатывает команды и кнопки, не зависящие от текущего состояния. */
    bool handleCommon(const StateMachineInput& input, DialogState& state);

    void resetFlow(std::int64_t chatId);

    void sendWelcome(std::int64_t chatId);
    void sendHelp(std::int64_t chatId);
    void sendMainMenu(std::int64_t chatId, const std::string& intro = {});
    void sendTaskList(std::int64_t chatId,
                      bool archive,
                      std::size_t page = 0,
                      const std::string& intro = {});
    bool sendTaskCard(std::int64_t chatId,
                      std::int64_t taskId,
                      const std::string& intro = {});
    void sendEditMenu(std::int64_t chatId, std::int64_t taskId);
    void sendWeek(std::int64_t chatId, int weekOffset);

    void promptTitle(std::int64_t chatId);
    void promptDeadline(std::int64_t chatId);
    void promptDescription(std::int64_t chatId);

    TaskDraft& draftFor(std::int64_t chatId);
    void sendDeleteConfirmation(std::int64_t chatId, std::int64_t taskId);

    DialogState beginEdit(std::int64_t chatId, std::int64_t taskId, EditField field);
    DialogState finishEdit(std::int64_t chatId, const std::string& intro);

    void finishAdd(std::int64_t chatId, const std::string& description);
};

} // namespace lstu

#endif // BOTDIALOGPROCESSOR_HPP
