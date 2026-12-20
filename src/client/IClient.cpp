#include "IClient.hpp"

namespace lstu {

void IClient::sendMessage(std::int64_t chatId,
                          const std::string& text,
                          const InlineKeyboard& keyboard) const {
    sendMessage(chatId, text, keyboard, {});
}

void IClient::sendMessage(std::int64_t chatId,
                          const std::string& text,
                          const InlineKeyboard& /*keyboard*/,
                          const std::string& /*parseMode*/) const {
    sendMessage(chatId, text);
}

void IClient::answerCallbackQuery(const std::string& /*callbackQueryId*/,
                                  const std::string& /*text*/) const {
}

} // namespace lstu
