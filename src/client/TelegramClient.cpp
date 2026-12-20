#include "TelegramClient.hpp"
#include "ApiException.hpp"

#include <cpr/cpr.h>
#include <nlohmann/json.hpp>

#include <utility>

namespace lstu {

using json = nlohmann::json;

namespace {

json parseResponseJson(const std::string& body) {
    try {
        return json::parse(body);
    } catch (const json::exception& error) {
        throw UnexpectedFormat{std::string{"invalid response JSON: "} + error.what()};
    }
}

void ensureSuccessful(const cpr::Response& response) {
    if (response.error) {
        if (response.error.code == cpr::ErrorCode::OPERATION_TIMEDOUT)
            throw ReachedTimeout{response.error.message};
        throw NetworkFailure{response.error.message};
    }

    if (response.status_code != 200)
        throw HttpError{response.status_code, response.text};

    const json responseJson = parseResponseJson(response.text);
    if (!responseJson.value("ok", false))
        throw ApiNotOk{responseJson.value("description", std::string{})};
}

json buildInlineKeyboard(const InlineKeyboard& keyboard) {
    json markup;
    markup["inline_keyboard"] = json::array();

    for (const auto& row : keyboard) {
        json jsonRow = json::array();
        for (const auto& button : row) {
            jsonRow.push_back({
                {"text", button.text},
                {"callback_data", button.callbackData}
            });
        }
        if (!jsonRow.empty())
            markup["inline_keyboard"].push_back(std::move(jsonRow));
    }

    return markup;
}

} // namespace

TelegramClient::TelegramClient(std::string token) : m_token(std::move(token)) {}

std::string TelegramClient::url(const std::string& method) const {
    return "https://api.telegram.org/bot" + m_token + "/" + method;
}

std::vector<Update> TelegramClient::getUpdates(std::int64_t marker, int timeoutSec) const {
    cpr::Response response = cpr::Get(
        cpr::Url{url("getUpdates")},
        cpr::Parameters{
            {"offset", std::to_string(marker)},
            {"timeout", std::to_string(timeoutSec)},
            {"allowed_updates", R"(["message","callback_query"])"}
        },
        cpr::Timeout{(timeoutSec + 5) * 1000}
        );

    ensureSuccessful(response);

    json responseJson = parseResponseJson(response.text);
    if (!responseJson.contains("result"))
        throw UnexpectedFormat{"no result field"};

    std::vector<Update> updates;
    for (const auto& item : responseJson["result"]) {
        Update update;
        update.updateId = item.value("update_id", std::int64_t{0});

        if (item.contains("message")) {
            const auto& message = item["message"];
            if (message.contains("chat") && message.contains("text")) {
                update.chatId = message["chat"].value("id", std::int64_t{0});
                update.text = message["text"].get<std::string>();
            }
        } else if (item.contains("callback_query")) {
            const auto& query = item["callback_query"];
            update.callbackQueryId = query.value("id", std::string{});
            update.callbackData = query.value("data", std::string{});

            if (query.contains("message") && query["message"].contains("chat"))
                update.chatId = query["message"]["chat"].value("id", std::int64_t{0});
        }

        // Обновления без текста/кнопки всё равно возвращаем: main должен
        // сдвинуть offset, иначе Telegram будет отдавать их бесконечно.
        // chatId == 0 означает, что обрабатывать нечего.
        updates.push_back(std::move(update));
    }
    return updates;
}

void TelegramClient::sendMessage(std::int64_t chatId, const std::string& text) const {
    sendMessage(chatId, text, {});
}

void TelegramClient::sendMessage(std::int64_t chatId,
                                 const std::string& text,
                                 const InlineKeyboard& keyboard) const {
    sendMessage(chatId, text, keyboard, {});
}

void TelegramClient::sendMessage(std::int64_t chatId,
                                 const std::string& text,
                                 const InlineKeyboard& keyboard,
                                 const std::string& parseMode) const {
    cpr::Payload payload{
        {"chat_id", std::to_string(chatId)},
        {"text", text}
    };

    if (!parseMode.empty())
        payload.Add(cpr::Pair{"parse_mode", parseMode});

    if (!keyboard.empty())
        payload.Add(cpr::Pair{"reply_markup", buildInlineKeyboard(keyboard).dump()});

    cpr::Response response = cpr::Post(
        cpr::Url{url("sendMessage")},
        std::move(payload),
        cpr::Timeout{5000}
        );

    ensureSuccessful(response);
}

void TelegramClient::answerCallbackQuery(const std::string& callbackQueryId,
                                         const std::string& text) const {
    cpr::Payload payload{{"callback_query_id", callbackQueryId}};
    if (!text.empty())
        payload.Add(cpr::Pair{"text", text});

    cpr::Response response = cpr::Post(
        cpr::Url{url("answerCallbackQuery")},
        std::move(payload),
        cpr::Timeout{3000}
        );

    ensureSuccessful(response);
}

} // namespace lstu
