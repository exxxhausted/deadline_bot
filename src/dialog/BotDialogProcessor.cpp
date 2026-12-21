#include "BotDialogProcessor.hpp"
#include "ApiException.hpp"
#include "LoadModel.hpp"
#include "WeekView.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

using namespace lstu;

namespace {

constexpr std::size_t taskPageSize = 8;

std::string trim(std::string_view value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos)
        return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return std::string{value.substr(first, last - first + 1)};
}

std::string toLower(std::string value) {
    for (std::size_t i = 0; i < value.size();) {
        const unsigned char c = static_cast<unsigned char>(value[i]);

        if (c >= 'A' && c <= 'Z') {
            value[i] = static_cast<char>(c - 'A' + 'a');
            ++i;
            continue;
        }

        // Кириллица в UTF-8: А-П (D0 90..9F), Р-Я (D0 A0..AF) и Ё (D0 81).
        if (c == 0xD0 && i + 1 < value.size()) {
            const unsigned char next = static_cast<unsigned char>(value[i + 1]);
            if (next >= 0x90 && next <= 0x9F)
                value[i + 1] = static_cast<char>(next + 0x20);
            else if (next >= 0xA0 && next <= 0xAF) {
                value[i] = static_cast<char>(0xD1);
                value[i + 1] = static_cast<char>(next - 0x20);
            } else if (next == 0x81) {
                value[i] = static_cast<char>(0xD1);
                value[i + 1] = static_cast<char>(0x91);
            }
            i += 2;
            continue;
        }

        if (c == 0xD1 && i + 1 < value.size()) {
            i += 2;
            continue;
        }

        ++i;
    }
    return value;
}

/** Обрезает UTF-8 строку по количеству символов, не разрывая многобайтные буквы. */
std::string truncateUtf8(const std::string& value, std::size_t maxChars) {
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

std::vector<std::string_view> split(std::string_view value, char separator) {
    std::vector<std::string_view> parts;
    std::size_t begin = 0;

    while (begin <= value.size()) {
        const std::size_t end = value.find(separator, begin);
        if (end == std::string_view::npos) {
            parts.push_back(value.substr(begin));
            break;
        }
        parts.push_back(value.substr(begin, end - begin));
        begin = end + 1;
    }

    return parts;
}

std::optional<std::int64_t> parseId(std::string_view value) {
    value = value.substr(0, value.find_first_of(" \t\r\n"));
    if (value.empty())
        return std::nullopt;

    std::int64_t id = 0;
    const auto result = std::from_chars(value.data(), value.data() + value.size(), id);
    if (result.ec != std::errc{} || result.ptr != value.data() + value.size() || id < 0)
        return std::nullopt;

    return id;
}

std::string_view argsAfterCommand(std::string_view text) {
    const std::size_t separator = text.find_first_of(" @");
    if (separator == std::string_view::npos)
        return {};

    std::size_t begin = separator + 1;
    if (text[separator] == '@') {
        const std::size_t space = text.find(' ', begin);
        if (space == std::string_view::npos)
            return {};
        begin = space + 1;
    }

    return text.substr(begin);
}

std::optional<int> parseInt(std::string_view value) {
    value = value.substr(0, value.find_first_of(" \t\r\n"));
    if (value.empty())
        return std::nullopt;

    int number = 0;
    const auto result = std::from_chars(value.data(), value.data() + value.size(), number);
    if (result.ec != std::errc{} || result.ptr != value.data() + value.size())
        return std::nullopt;

    return number;
}

std::optional<Date> quickDate(std::string_view callbackData) {
    if (callbackData == "dd:today")
        return todayDate();
    if (callbackData == "dd:tomorrow")
        return addDays(todayDate(), 1);
    if (callbackData == "dd:week")
        return addDays(todayDate(), 7);
    return std::nullopt;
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

std::string dueLabel(Date deadline) {
    const std::int64_t days = daysUntil(deadline);

    if (days < 0)
        return "просрочена на " + std::to_string(-days) + " " + daysWord(days);
    if (days == 0)
        return "сегодня";
    if (days == 1)
        return "завтра";
    return "через " + std::to_string(days) + " " + daysWord(days);
}

InlineKeyboard cancelKeyboard() {
    return InlineKeyboard{{{ "Отмена", "cancel" }}};
}

InlineKeyboard deadlineKeyboard() {
    return InlineKeyboard{
        {{ "Сегодня", "dd:today" }, { "Завтра", "dd:tomorrow" }, { "Через 7 дней", "dd:week" }},
        {{ "Отмена", "cancel" }}
    };
}

} // namespace

BotDialogProcessor::StateMachineInput
BotDialogProcessor::parseUpdate(const Update& update) {
    if (update.isCallback()) {
        return StateMachineInput{
            .chatId = update.chatId,
            .kind = StateMachineInput::Kind::Callback,
            .text = update.callbackData,
            .command = {},
            .callbackQueryId = update.callbackQueryId
        };
    }

    const std::string text = trim(update.text);

    if (text.size() > 1 && text.front() == '/') {
        const std::size_t end = text.find_first_of(" @");
        const std::string command = toLower(
            text.substr(1, end == std::string::npos ? std::string::npos : end - 1));

        return StateMachineInput{
            .chatId = update.chatId,
            .kind = StateMachineInput::Kind::Command,
            .text = text,
            .command = command,
            .callbackQueryId = {}
        };
    }

    return StateMachineInput{
        .chatId = update.chatId,
        .kind = StateMachineInput::Kind::Text,
        .text = text,
        .command = {},
        .callbackQueryId = {}
    };
}

BotDialogProcessor::BotDialogProcessor(std::shared_ptr<IClient> client,
                                       const std::string& repoPath) :
    m_client(std::move(client)),
    m_repo(repoPath)
{
    m_transitionHandlers.emplace(
        DialogState::Start,
        [this](const StateMachineInput& input) {
            sendWelcome(input.chatId);
            return DialogState::Echo;
        }
    );

    m_transitionHandlers.emplace(
        DialogState::Echo,
        [this](const StateMachineInput& input) {
            if (input.kind == StateMachineInput::Kind::Command) {
                m_client->sendMessage(
                    input.chatId,
                    "🤔 Неизвестная команда /" + input.command
                        + ".\nПосмотрите /help или выберите действие на клавиатуре.",
                    InlineKeyboard{
                        {{ "➕ Добавить задачу", "add" }, { "📋 Мои задачи", "list" }},
                        {{ "📅 Неделя", "week" }, { "❓ Помощь", "help" }}
                    });
            } else if (input.kind == StateMachineInput::Kind::Callback) {
                m_client->sendMessage(
                    input.chatId,
                    "Эта кнопка уже неактуальна. Откройте меню заново.",
                    InlineKeyboard{
                        {{ "🏠 В меню", "menu" }, { "📋 Мои задачи", "list" }},
                        {{ "📅 Неделя", "week" }}
                    });
            } else {
                m_client->sendMessage(
                    input.chatId,
                    "Я работаю с задачами. Выберите действие на клавиатуре или "
                    "посмотрите /help.",
                    InlineKeyboard{
                        {{ "➕ Добавить задачу", "add" }, { "📋 Мои задачи", "list" }},
                        {{ "📅 Неделя", "week" }, { "🗂 Архив", "archive" }},
                        {{ "❓ Помощь", "help" }}
                    });
            }
            return DialogState::Echo;
        }
    );

    m_transitionHandlers.emplace(
        DialogState::AwaitTitle,
        [this](const StateMachineInput& input) {
            if (input.kind == StateMachineInput::Kind::Text) {
                const std::string title = trim(input.text);
                if (title.empty()) {
                    m_client->sendMessage(
                        input.chatId,
                        "Название не может быть пустым.\n"
                        "Введите название задачи, например: «Сдать отчёт».",
                        cancelKeyboard());
                    return DialogState::AwaitTitle;
                }

                auto& draft = draftFor(input.chatId);
                draft.setTitle(title);
                promptDeadline(input.chatId);
                return DialogState::AwaitDeadline;
            }

            m_client->sendMessage(
                input.chatId,
                "Сейчас нужен текст — название задачи.\n"
                "Введите его или нажмите «Отмена».",
                cancelKeyboard());
            return DialogState::AwaitTitle;
        }
    );

    m_transitionHandlers.emplace(
        DialogState::AwaitDeadline,
        [this](const StateMachineInput& input) {
            if (input.kind == StateMachineInput::Kind::Callback) {
                if (const auto date = quickDate(input.text)) {
                    draftFor(input.chatId).setDeadline(*date);
                    promptDescription(input.chatId);
                    return DialogState::AwaitDescription;
                }
            }

            if (input.kind != StateMachineInput::Kind::Text) {
                m_client->sendMessage(
                    input.chatId,
                    "Выберите быстрый вариант или введите дату в формате ДД-ММ-ГГГГ.\n"
                    "Например: 25-12-2026.",
                    deadlineKeyboard());
                return DialogState::AwaitDeadline;
            }

            try {
                draftFor(input.chatId).setDeadline(dateFromUserInput(input.text));
            } catch (const std::invalid_argument&) {
                m_client->sendMessage(
                    input.chatId,
                    "Не удалось распознать дату.\n"
                    "Введите её как ДД-ММ-ГГГГ (25-12-2026), можно также "
                    "ДД.ММ.ГГГГ, ГГГГ-ММ-ДД или «завтра».",
                    deadlineKeyboard());
                return DialogState::AwaitDeadline;
            }

            promptDescription(input.chatId);
            return DialogState::AwaitDescription;
        }
    );

    m_transitionHandlers.emplace(
        DialogState::AwaitDescription,
        [this](const StateMachineInput& input) {
            if (input.kind == StateMachineInput::Kind::Callback && input.text == "skipdesc") {
                finishAdd(input.chatId, {});
                return DialogState::Echo;
            }

            if (input.kind != StateMachineInput::Kind::Text) {
                m_client->sendMessage(
                    input.chatId,
                    "Введите описание текстом или нажмите «Пропустить».",
                    InlineKeyboard{
                        {{ "Пропустить", "skipdesc" }},
                        {{ "Отмена", "cancel" }}
                    });
                return DialogState::AwaitDescription;
            }

            finishAdd(input.chatId, input.text);
            return DialogState::Echo;
        }
    );

    m_transitionHandlers.emplace(
        DialogState::EditTitle,
        [this](const StateMachineInput& input) {
            if (input.kind != StateMachineInput::Kind::Text) {
                m_client->sendMessage(
                    input.chatId,
                    "Введите новое название задачи текстом или нажмите «Отмена».",
                    cancelKeyboard());
                return DialogState::EditTitle;
            }

            const std::string title = trim(input.text);
            if (title.empty()) {
                m_client->sendMessage(
                    input.chatId,
                    "Название не может быть пустым. Введите новое название:",
                    cancelKeyboard());
                return DialogState::EditTitle;
            }

            auto it = m_edits.find(input.chatId);
            if (it == m_edits.end()) {
                sendMainMenu(input.chatId, "Черновик редактирования потерян. Откройте задачу заново.");
                return DialogState::Echo;
            }

            it->second.task.title = title;
            return finishEdit(input.chatId, "✅ Название обновлено.");
        }
    );

    m_transitionHandlers.emplace(
        DialogState::EditDeadline,
        [this](const StateMachineInput& input) {
            std::optional<Date> deadline;

            if (input.kind == StateMachineInput::Kind::Callback)
                deadline = quickDate(input.text);
            else if (input.kind == StateMachineInput::Kind::Text) {
                try {
                    deadline = dateFromUserInput(input.text);
                } catch (const std::invalid_argument&) {
                    m_client->sendMessage(
                        input.chatId,
                        "Не удалось распознать дату.\n"
                        "Введите её как ДД-ММ-ГГГГ (25-12-2026) или выберите "
                        "быстрый вариант.",
                        deadlineKeyboard());
                    return DialogState::EditDeadline;
                }
            }

            if (!deadline) {
                m_client->sendMessage(
                    input.chatId,
                    "Выберите быстрый вариант или введите новую дату в формате ДД-ММ-ГГГГ.",
                    deadlineKeyboard());
                return DialogState::EditDeadline;
            }

            auto it = m_edits.find(input.chatId);
            if (it == m_edits.end()) {
                sendMainMenu(input.chatId, "Черновик редактирования потерян. Откройте задачу заново.");
                return DialogState::Echo;
            }

            it->second.task.deadline = *deadline;
            return finishEdit(input.chatId, "✅ Дедлайн обновлён.");
        }
    );

    m_transitionHandlers.emplace(
        DialogState::EditDescription,
        [this](const StateMachineInput& input) {
            if (input.kind == StateMachineInput::Kind::Callback && input.text == "cleardesc") {
                auto it = m_edits.find(input.chatId);
                if (it == m_edits.end()) {
                    sendMainMenu(input.chatId, "Черновик редактирования потерян. Откройте задачу заново.");
                    return DialogState::Echo;
                }
                it->second.task.description.clear();
                return finishEdit(input.chatId, "✅ Описание очищено.");
            }

            if (input.kind != StateMachineInput::Kind::Text) {
                m_client->sendMessage(
                    input.chatId,
                    "Введите новое описание текстом, нажмите «Очистить описание» "
                    "или «Отмена».",
                    InlineKeyboard{
                        {{ "Очистить описание", "cleardesc" }},
                        {{ "Отмена", "cancel" }}
                    });
                return DialogState::EditDescription;
            }

            auto it = m_edits.find(input.chatId);
            if (it == m_edits.end()) {
                sendMainMenu(input.chatId, "Черновик редактирования потерян. Откройте задачу заново.");
                return DialogState::Echo;
            }

            it->second.task.description = input.text;
            return finishEdit(input.chatId, "✅ Описание обновлено.");
        }
    );
}

void BotDialogProcessor::stateMachineStep(const Update& update) {
    // Служебные обновления без текста и без кнопки нужны только для сдвига offset.
    if (update.chatId == 0)
        return;

    if (update.isCallback()) {
        // Не блокируем обработку действия, если Telegram уже не ждёт ответ
        // (например, кнопка нажата очень давно).
        try {
            m_client->answerCallbackQuery(update.callbackQueryId, {});
        } catch (const ApiException&) {
        }
    }

    const StateMachineInput input = parseUpdate(update);

    if (m_sessions.count(input.chatId) == 0)
        restoreSession(input.chatId);

    auto& currentState = m_sessions.at(input.chatId);

    DialogState nextState = currentState;
    if (!handleCommon(input, nextState))
        nextState = m_transitionHandlers.at(currentState)(input);

    if (nextState != currentState) {
        currentState = nextState;
        m_repo.setState(input.chatId, nextState);
    }
}

bool BotDialogProcessor::handleCommon(const StateMachineInput& input, DialogState& state) {
    if (input.kind == StateMachineInput::Kind::Command) {
        const std::string& command = input.command;

        if (command == "start" || command == "menu") {
            resetFlow(input.chatId);
            state = DialogState::Echo;
            if (command == "start")
                sendWelcome(input.chatId);
            else
                sendMainMenu(input.chatId);
            return true;
        }

        if (command == "help") {
            resetFlow(input.chatId);
            state = DialogState::Echo;
            sendHelp(input.chatId);
            return true;
        }

        if (command == "cancel") {
            const bool hadSomething =
                m_drafts.erase(input.chatId) > 0 || m_edits.erase(input.chatId) > 0;
            state = DialogState::Echo;
            sendMainMenu(input.chatId,
                         hadSomething ? "Действие отменено." : "Сейчас нечего отменять.");
            return true;
        }

        if (command == "add") {
            resetFlow(input.chatId);
            m_drafts.emplace(input.chatId, TaskDraft(0, input.chatId));
            state = DialogState::AwaitTitle;
            promptTitle(input.chatId);
            return true;
        }

        if (command == "list" || command == "tasks") {
            resetFlow(input.chatId);
            state = DialogState::Echo;
            sendTaskList(input.chatId, false);
            return true;
        }

        if (command == "archive") {
            resetFlow(input.chatId);
            state = DialogState::Echo;
            sendTaskList(input.chatId, true);
            return true;
        }

        if (command == "week" || command == "calendar") {
            resetFlow(input.chatId);
            state = DialogState::Echo;
            sendWeek(input.chatId, 0);
            return true;
        }

        if (command == "show" || command == "task"
            || command == "edit" || command == "delete"
            || command == "done" || command == "undone") {
            const auto id = parseId(argsAfterCommand(input.text));
            if (!id) {
                state = DialogState::Echo;
                m_client->sendMessage(
                    input.chatId,
                    "Укажите id задачи, например:\n/"
                        + command + " 12.\nId виден в списке задач.",
                    InlineKeyboard{{{ "📋 Мои задачи", "list" }}});
                return true;
            }

            resetFlow(input.chatId);
            state = DialogState::Echo;

            if (command == "show" || command == "task")
                sendTaskCard(input.chatId, *id);
            else if (command == "edit")
                sendEditMenu(input.chatId, *id);
            else if (command == "delete")
                sendDeleteConfirmation(input.chatId, *id);
            else if (command == "done") {
                if (m_repo.setTaskDone(input.chatId, *id, true))
                    sendTaskCard(input.chatId, *id, "✅ Задача выполнена.");
                else
                    sendMainMenu(input.chatId, "Задача не найдена.");
            } else if (command == "undone") {
                if (m_repo.setTaskDone(input.chatId, *id, false))
                    sendTaskCard(input.chatId, *id, "↩️ Задача возвращена в работу.");
                else
                    sendMainMenu(input.chatId, "Задача не найдена.");
            }
            return true;
        }

        return false;
    }

    if (input.kind != StateMachineInput::Kind::Callback)
        return false;

    const std::string& data = input.text;
    const auto parts = split(data, ':');

    if (data == "noop")
        return true;

    if (data == "menu" || data == "help" || data == "cancel"
        || data == "add" || data == "list" || data == "archive" || data == "week") {
        resetFlow(input.chatId);
        state = DialogState::Echo;

        if (data == "menu")
            sendMainMenu(input.chatId);
        else if (data == "help")
            sendHelp(input.chatId);
        else if (data == "cancel")
            sendMainMenu(input.chatId, "Действие отменено.");
        else if (data == "add") {
            m_drafts.emplace(input.chatId, TaskDraft(0, input.chatId));
            state = DialogState::AwaitTitle;
            promptTitle(input.chatId);
        } else if (data == "list")
            sendTaskList(input.chatId, false);
        else if (data == "week")
            sendWeek(input.chatId, 0);
        else
            sendTaskList(input.chatId, true);
        return true;
    }

    if (parts.size() == 2 && parts[0] == "week") {
        const auto offset = parseInt(parts[1]);
        if (!offset)
            return false;

        resetFlow(input.chatId);
        state = DialogState::Echo;
        sendWeek(input.chatId, *offset);
        return true;
    }

    if (parts.size() == 2 && (parts[0] == "list" || parts[0] == "archive")) {
        const auto page = parseId(parts[1]);
        if (!page)
            return false;

        resetFlow(input.chatId);
        state = DialogState::Echo;
        sendTaskList(input.chatId, parts[0] == "archive",
                     static_cast<std::size_t>(*page));
        return true;
    }

    if (parts.size() == 2 && parts[0] == "task") {
        const auto id = parseId(parts[1]);
        if (!id)
            return false;

        resetFlow(input.chatId);
        state = DialogState::Echo;
        sendTaskCard(input.chatId, *id);
        return true;
    }

    if (parts.size() == 2 && (parts[0] == "done" || parts[0] == "undone")) {
        const auto id = parseId(parts[1]);
        if (!id)
            return false;

        resetFlow(input.chatId);
        state = DialogState::Echo;

        const bool done = parts[0] == "done";
        if (m_repo.setTaskDone(input.chatId, *id, done))
            sendTaskCard(input.chatId, *id,
                         done ? "✅ Задача выполнена." : "↩️ Задача возвращена в работу.");
        else
            sendMainMenu(input.chatId, "Задача не найдена.");
        return true;
    }

    if (parts.size() == 2 && parts[0] == "del") {
        const auto id = parseId(parts[1]);
        if (!id)
            return false;

        resetFlow(input.chatId);
        state = DialogState::Echo;
        sendDeleteConfirmation(input.chatId, *id);
        return true;
    }

    if (parts.size() == 2 && parts[0] == "delok") {
        const auto id = parseId(parts[1]);
        if (!id)
            return false;

        resetFlow(input.chatId);
        state = DialogState::Echo;

        if (m_repo.deleteTask(input.chatId, *id))
            sendTaskList(input.chatId, false, 0, "🗑 Задача удалена.");
        else
            sendMainMenu(input.chatId, "Задача не найдена — возможно, она уже удалена.");
        return true;
    }

    if (parts.size() == 2 && parts[0] == "edit") {
        const auto id = parseId(parts[1]);
        if (!id)
            return false;

        resetFlow(input.chatId);
        state = DialogState::Echo;
        sendEditMenu(input.chatId, *id);
        return true;
    }

    if (parts.size() == 3 && parts[0] == "edit") {
        const auto id = parseId(parts[2]);
        if (!id)
            return false;

        if (parts[1] == "title")
            state = beginEdit(input.chatId, *id, EditField::Title);
        else if (parts[1] == "deadline")
            state = beginEdit(input.chatId, *id, EditField::Deadline);
        else if (parts[1] == "description")
            state = beginEdit(input.chatId, *id, EditField::Description);
        else
            return false;

        return true;
    }

    return false;
}

void BotDialogProcessor::resetFlow(std::int64_t chatId) {
    m_drafts.erase(chatId);
    m_edits.erase(chatId);
}

TaskDraft& BotDialogProcessor::draftFor(std::int64_t chatId) {
    auto it = m_drafts.find(chatId);
    if (it == m_drafts.end())
        it = m_drafts.emplace(chatId, TaskDraft(0, chatId)).first;
    return it->second;
}

void BotDialogProcessor::sendDeleteConfirmation(std::int64_t chatId, std::int64_t taskId) {
    const auto task = m_repo.getTask(chatId, taskId);
    if (!task) {
        sendMainMenu(chatId, "Задача не найдена — возможно, она уже удалена.");
        return;
    }

    m_client->sendMessage(
        chatId,
        "🗑 Удалить задачу #" + std::to_string(taskId) + " «"
            + truncateUtf8(task->title, 80) + "»?\nЭто действие нельзя отменить.",
        InlineKeyboard{
            {{ "Да, удалить", "delok:" + std::to_string(taskId) },
             { "Отмена", "task:" + std::to_string(taskId) }}
        });
}

void BotDialogProcessor::sendWelcome(std::int64_t chatId) {
    m_client->sendMessage(
        chatId,
        "👋 Привет! Я бот-дедлайн.\n\n"
        "Помогаю не забывать о задачах: добавляйте дела, следите за сроками, "
        "редактируйте и отмечайте выполненное.\n\n"
        "Что можно сделать:\n"
        "• ➕ добавить задачу с дедлайном и описанием;\n"
        "• 📋 посмотреть активные задачи и сроки;\n"
        "• 📅 оценить нагрузку на неделю и увидеть перегруженные дни;\n"
        "• ✏️ изменить название, дедлайн или описание;\n"
        "• ✅ отметить задачу выполненной;\n"
        "• 🗂 держать выполненные в архиве.\n\n"
        "Выберите действие на клавиатуре ниже или введите /help.",
        InlineKeyboard{
            {{ "➕ Добавить задачу", "add" }, { "📋 Мои задачи", "list" }},
            {{ "📅 Неделя", "week" }, { "🗂 Архив", "archive" }},
            {{ "❓ Помощь", "help" }}
        });
}

void BotDialogProcessor::sendHelp(std::int64_t chatId) {
    m_client->sendMessage(
        chatId,
        "🤖 Что я умею\n\n"
        "Команды:\n"
        "/add — добавить задачу\n"
        "/list — активные задачи\n"
        "/week — нагрузка на неделю\n"
        "/archive — выполненные задачи\n"
        "/show <id> — открыть задачу\n"
        "/edit <id> — изменить задачу\n"
        "/done <id> — отметить выполненной\n"
        "/undone <id> — вернуть в работу\n"
        "/delete <id> — удалить задачу\n"
        "/cancel — отменить текущий ввод\n"
        "/menu — главное меню\n\n"
        "Напоминания приходят сами: утренняя сводка в 9:00, а также за 3 дня, "
        "за 1 день и в день дедлайна.\n\n"
        "Во время добавления или редактирования можно нажимать кнопки — "
        "они подскажут следующий шаг.",
        InlineKeyboard{
            {{ "➕ Добавить задачу", "add" }, { "📋 Мои задачи", "list" }},
            {{ "📅 Неделя", "week" }, { "🏠 В меню", "menu" }}
        });
}

void BotDialogProcessor::sendMainMenu(std::int64_t chatId, const std::string& intro) {
    std::string text = intro;
    if (!text.empty())
        text += "\n\n";
    text += "Главное меню. Выберите действие:";

    m_client->sendMessage(
        chatId,
        text,
        InlineKeyboard{
            {{ "➕ Добавить задачу", "add" }, { "📋 Мои задачи", "list" }},
            {{ "📅 Неделя", "week" }, { "🗂 Архив", "archive" }},
            {{ "❓ Помощь", "help" }}
        });
}

void BotDialogProcessor::sendTaskList(std::int64_t chatId,
                                      bool archive,
                                      std::size_t page,
                                      const std::string& intro) {
    const auto tasks = m_repo.taskList(
        chatId, archive ? TaskFilter::Done : TaskFilter::Active);

    std::string text = intro;
    if (!text.empty())
        text += "\n\n";

    if (tasks.empty()) {
        text += archive ? "🗂 Выполненных задач пока нет."
                        : "📋 Активных задач нет. Самое время добавить первую!";

        InlineKeyboard keyboard;
        if (archive)
            keyboard = {
                {{ "📋 Активные задачи", "list" }, { "📅 Неделя", "week" }},
                {{ "➕ Добавить задачу", "add" }}
            };
        else
            keyboard = {
                {{ "➕ Добавить задачу", "add" }, { "📅 Неделя", "week" }},
                {{ "🗂 Архив", "archive" }}
            };

        m_client->sendMessage(chatId, text, keyboard);
        return;
    }

    const std::size_t totalPages = (tasks.size() + taskPageSize - 1) / taskPageSize;
    page = std::min(page, totalPages - 1);

    const std::size_t begin = page * taskPageSize;
    const std::size_t end = std::min(begin + taskPageSize, tasks.size());

    text += archive ? "🗂 Выполненные задачи" : "📋 Активные задачи";
    if (totalPages > 1)
        text += " — стр. " + std::to_string(page + 1) + "/" + std::to_string(totalPages);
    text += "\n";

    InlineKeyboard keyboard;
    for (std::size_t i = begin; i < end; ++i) {
        const Task& task = tasks[i];
        const std::size_t number = i + 1;

        text += "\n" + std::to_string(number) + ". "
            + truncateUtf8(task.title, 120) + " — до " + dateToIso(task.deadline);
        if (!archive)
            text += " (" + dueLabel(task.deadline) + ")";

        keyboard.push_back({
            { std::to_string(number) + ". " + truncateUtf8(task.title, 32),
              "task:" + std::to_string(task.id) }
        });
    }

    if (totalPages > 1) {
        std::vector<InlineButton> navigation;
        const std::string prefix = archive ? "archive:" : "list:";

        if (page > 0)
            navigation.push_back({ "⬅️ Назад", prefix + std::to_string(page - 1) });
        if (page + 1 < totalPages)
            navigation.push_back({ "Вперёд ➡️", prefix + std::to_string(page + 1) });

        keyboard.push_back(std::move(navigation));
    }

    if (archive)
        keyboard.push_back({
            { "📋 Активные задачи", "list" },
            { "➕ Добавить задачу", "add" }
        });
    else
        keyboard.push_back({
            { "➕ Добавить задачу", "add" },
            { "🗂 Архив", "archive" }
        });

    keyboard.push_back({{ "📅 Неделя", "week" }});

    m_client->sendMessage(chatId, text, keyboard);
}

bool BotDialogProcessor::sendTaskCard(std::int64_t chatId,
                                      std::int64_t taskId,
                                      const std::string& intro) {
    const auto task = m_repo.getTask(chatId, taskId);
    if (!task) {
        sendMainMenu(chatId, "Задача не найдена — возможно, её уже удалили.");
        return false;
    }

    std::string text = intro;
    if (!text.empty())
        text += "\n\n";

    text += "📌 Задача #" + std::to_string(task->id) + "\n"
        + "Название: " + task->title + "\n"
        + "Дедлайн: " + dateToIso(task->deadline)
        + " (" + dueLabel(task->deadline) + ")\n";

    if (!task->description.empty())
        text += "Описание: " + truncateUtf8(task->description, 500) + "\n";

    text += std::string("Статус: ") + (task->done ? "выполнена" : "активна");

    const std::string id = std::to_string(task->id);
    InlineKeyboard keyboard;

    if (task->done) {
        keyboard = {
            {{ "↩️ Вернуть в работу", "undone:" + id }, { "✏️ Изменить", "edit:" + id }},
            {{ "🗑 Удалить", "del:" + id }, { "🗂 Архив", "archive" }}
        };
    } else {
        keyboard = {
            {{ "✅ Выполнить", "done:" + id }, { "✏️ Изменить", "edit:" + id }},
            {{ "🗑 Удалить", "del:" + id }, { "⬅️ К списку", "list" }}
        };
    }

    m_client->sendMessage(chatId, text, keyboard);
    return true;
}

void BotDialogProcessor::sendEditMenu(std::int64_t chatId, std::int64_t taskId) {
    const auto task = m_repo.getTask(chatId, taskId);
    if (!task) {
        sendMainMenu(chatId, "Задача не найдена — возможно, её уже удалили.");
        return;
    }

    const std::string id = std::to_string(task->id);
    m_client->sendMessage(
        chatId,
        "✏️ Редактирование задачи #" + id + " «"
            + truncateUtf8(task->title, 80) + "»\n\nЧто изменить?",
        InlineKeyboard{
            {{ "Название", "edit:title:" + id }, { "Дедлайн", "edit:deadline:" + id }},
            {{ "Описание", "edit:description:" + id }},
            {{ "⬅️ К задаче", "task:" + id }}
        });
}

void BotDialogProcessor::sendWeek(std::int64_t chatId, int weekOffset) {
    // Далеко от текущей недели листать незачем.
    weekOffset = std::clamp(weekOffset, -52, 52);

    const Date today = todayDate();
    const Date monday = addDays(startOfWeek(today), static_cast<std::int64_t>(weekOffset) * 7);
    const std::vector<Task> tasks = m_repo.taskList(chatId, TaskFilter::Active);
    const WeekLoad week = buildWeek(tasks, monday, today);
    const WeekScreen screen = buildWeekScreen(week, weekOffset, today);

    m_client->sendMessage(chatId, screen.text, screen.keyboard, "HTML");
}

void BotDialogProcessor::promptTitle(std::int64_t chatId) {
    m_client->sendMessage(
        chatId,
        "➕ Новая задача.\n\n"
        "Введите название задачи.\n"
        "Например: «Сдать отчёт» или «Позвонить врачу».",
        cancelKeyboard());
}

void BotDialogProcessor::promptDeadline(std::int64_t chatId) {
    m_client->sendMessage(
        chatId,
        "Когда дедлайн?\n\n"
        "Введите дату в формате ДД-ММ-ГГГГ (например, 25-12-2026) "
        "или выберите быстрый вариант ниже.",
        deadlineKeyboard());
}

void BotDialogProcessor::promptDescription(std::int64_t chatId) {
    m_client->sendMessage(
        chatId,
        "Добавьте описание задачи — это необязательно.\n\n"
        "Отправьте текст или нажмите «Пропустить». "
        "Если передумали, нажмите «Отмена».",
        InlineKeyboard{
            {{ "Пропустить", "skipdesc" }},
            {{ "Отмена", "cancel" }}
        });
}

DialogState BotDialogProcessor::beginEdit(std::int64_t chatId,
                                          std::int64_t taskId,
                                          EditField field) {
    const auto task = m_repo.getTask(chatId, taskId);
    if (!task) {
        sendMainMenu(chatId, "Задача не найдена — возможно, её уже удалили.");
        return DialogState::Echo;
    }

    resetFlow(chatId);
    m_edits.emplace(chatId, EditContext{*task, field});

    switch (field) {
    case EditField::Title:
        m_client->sendMessage(
            chatId,
            "✏️ Введите новое название задачи.\n"
            "Сейчас: «" + truncateUtf8(task->title, 200) + "».",
            cancelKeyboard());
        return DialogState::EditTitle;

    case EditField::Deadline:
        m_client->sendMessage(
            chatId,
            "✏️ Введите новый дедлайн.\n"
            "Сейчас: " + dateToIso(task->deadline) + " (" + dueLabel(task->deadline) + ").\n\n"
            "Формат: ДД-ММ-ГГГГ, или выберите быстрый вариант.",
            deadlineKeyboard());
        return DialogState::EditDeadline;

    case EditField::Description:
        m_client->sendMessage(
            chatId,
            "✏️ Введите новое описание задачи.\n"
            + (task->description.empty()
                   ? std::string("Сейчас описание не задано.")
                   : "Сейчас: «" + truncateUtf8(task->description, 300) + "».")
            + "\n\nОтправьте пустое сообщение или нажмите «Очистить описание».",
            InlineKeyboard{
                {{ "Очистить описание", "cleardesc" }},
                {{ "Отмена", "cancel" }}
            });
        return DialogState::EditDescription;
    }

    return DialogState::Echo;
}

DialogState BotDialogProcessor::finishEdit(std::int64_t chatId,
                                           const std::string& intro) {
    auto it = m_edits.find(chatId);
    if (it == m_edits.end()) {
        sendMainMenu(chatId, "Черновик редактирования потерян. Откройте задачу заново.");
        return DialogState::Echo;
    }

    const Task task = it->second.task;
    m_edits.erase(it);

    if (!m_repo.updateTask(task)) {
        sendMainMenu(chatId, "Не удалось сохранить изменения: задача не найдена.");
        return DialogState::Echo;
    }

    sendTaskCard(chatId, task.id, intro);
    return DialogState::Echo;
}

void BotDialogProcessor::finishAdd(std::int64_t chatId, const std::string& description) {
    auto it = m_drafts.find(chatId);
    if (it == m_drafts.end()) {
        sendMainMenu(chatId, "Черновик потерян. Начните добавление заново: /add.");
        return;
    }

    it->second.setDescription(description);

    try {
        const Task task = it->second.build();
        const std::int64_t id = m_repo.addTask(task);
        m_drafts.erase(it);
        sendTaskCard(chatId, id,
                     "✅ Задача добавлена. Дедлайн: " + dateToIso(task.deadline)
                         + " (" + dueLabel(task.deadline) + ").");
    } catch (const std::invalid_argument& error) {
        m_drafts.erase(it);
        sendMainMenu(chatId,
                     std::string("Не удалось сохранить задачу: ") + error.what()
                         + ". Начните заново командой /add.");
    }
}

void BotDialogProcessor::restoreSession(std::int64_t chatId) {
    std::optional<DialogState> saved;
    try {
        saved = m_repo.getState(chatId);
    } catch (const std::invalid_argument&) {
        saved.reset();
    }

    if (!saved || *saved == DialogState::Start) {
        m_sessions[chatId] = DialogState::Start;
        return;
    }

    m_sessions[chatId] = DialogState::Echo;

    if (*saved != DialogState::Echo)
        m_client->sendMessage(
            chatId,
            "Бот перезапускался, поэтому незавершённый ввод сброшен.\n"
            "Откройте /menu и продолжите.",
            InlineKeyboard{
                {{ "🏠 В меню", "menu" }, { "📋 Мои задачи", "list" }},
                {{ "📅 Неделя", "week" }}
            });
}

void BotDialogProcessor::saveSessions() {
    for (const auto& [chatId, state] : m_sessions)
        if (state != DialogState::Start)
            m_repo.setState(chatId, state);
}
