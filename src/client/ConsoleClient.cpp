#include "ConsoleClient.hpp"

#include <algorithm>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lstu {

namespace {

std::string trim(std::string s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

} // namespace

ConsoleClient::ConsoleClient(std::int64_t chatId) : m_chatId(chatId) {}

std::vector<Update>
ConsoleClient::getUpdates(std::int64_t marker, int /*timeoutSec*/) const
{
    m_nextUpdateId = std::max(m_nextUpdateId, marker);

    std::string line;
    if (!std::getline(std::cin, line)) {
        m_eof = true;
        return {};
    }

    Update update;
    update.updateId = m_nextUpdateId++;
    update.chatId = m_chatId;

    const std::string text = trim(std::move(line));
    constexpr std::string_view pressPrefix = "/press ";

    if (text.rfind(pressPrefix, 0) == 0) {
        update.callbackQueryId = "console";
        update.callbackData = trim(text.substr(pressPrefix.size()));
    } else {
        update.text = text;
    }

    return {std::move(update)};
}

void ConsoleClient::sendMessage(std::int64_t chatId, const std::string& text) const {
    std::cout << "[" << chatId << "] " << text << std::endl;
}

void ConsoleClient::sendMessage(std::int64_t chatId,
                                const std::string& text,
                                const InlineKeyboard& keyboard) const {
    sendMessage(chatId, text);

    for (const auto& row : keyboard) {
        for (const auto& button : row)
            std::cout << "    [" << button.text << "] (/press "
                      << button.callbackData << ")\n";
    }
    if (!keyboard.empty())
        std::cout.flush();
}

bool ConsoleClient::eof() const noexcept {
    return m_eof;
}

} // namespace lstu
