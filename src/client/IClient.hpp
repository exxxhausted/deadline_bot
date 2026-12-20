#ifndef ICLIENT_HPP
#define ICLIENT_HPP

#include <cstdint>
#include <string>
#include <vector>

namespace lstu {

struct InlineButton {
    std::string text;
    std::string callbackData;
};

using InlineKeyboard = std::vector<std::vector<InlineButton>>;

struct Update {
    std::int64_t updateId = 0;
    std::int64_t chatId = 0;
    std::string text;

    /** Заполняется для нажатий на inline-кнопки. */
    std::string callbackData;
    std::string callbackQueryId;

    bool isCallback() const noexcept { return !callbackQueryId.empty(); }
};

class IClient {
public:
    virtual ~IClient() = default;

    /**
     * @param marker идентификатор следующего ожидаемого обновления
     * @param timeoutSec максимальное время ожидания в секундах
     * @throws ApiException: ReachedTimeout, NetworkFailure, HttpError, ApiNotOk, UnexpectedFormat
     */
    virtual std::vector<Update> getUpdates(std::int64_t marker, int timeoutSec) const = 0;

    /**
     * @throws ApiException: ReachedTimeout, NetworkFailure, HttpError, ApiNotOk, UnexpectedFormat
     */
    virtual void sendMessage(std::int64_t chatId, const std::string& text) const = 0;

    /**
     * Отправляет сообщение с inline-клавиатурой.
     * По умолчанию клавиатура игнорируется (полезно для консольного клиента).
     */
    virtual void sendMessage(std::int64_t chatId,
                             const std::string& text,
                             const InlineKeyboard& keyboard) const;

    /**
     * Отправляет сообщение с inline-клавиатурой и разметкой текста.
     * parseMode — «HTML» или «MarkdownV2»; пустая строка означает обычный текст.
     * По умолчанию разметка игнорируется (полезно для консольного клиента).
     */
    virtual void sendMessage(std::int64_t chatId,
                             const std::string& text,
                             const InlineKeyboard& keyboard,
                             const std::string& parseMode) const;

    /** Подтверждает нажатие кнопки, чтобы убрать индикатор загрузки в Telegram. */
    virtual void answerCallbackQuery(const std::string& callbackQueryId,
                                     const std::string& text) const;
};

} // namespace lstu

#endif // ICLIENT_HPP
