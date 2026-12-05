#include "lichess_client.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <utility>

#if !defined(CHESS_NX_SWITCH) && !defined(_WIN32)
#include <sys/stat.h>
#endif

namespace lichess {
namespace {

constexpr const char* UserAgent = "Chess NX/0.2.0 (Lichess Board API)";
constexpr std::size_t MaxResponseBytes = 2 * 1024 * 1024;
constexpr std::size_t MaxStreamLineBytes = 1024 * 1024;

std::uint64_t nowMilliseconds() {
    using namespace std::chrono;
    return static_cast<std::uint64_t>(
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

bool validPersonalToken(const std::string& token) {
    return !token.empty() && token.size() <= 512 &&
           std::all_of(token.begin(), token.end(), [](unsigned char ch) {
               return ch > 0x20 && ch <= 0x7e;
           });
}

void wipeString(std::string& value) {
    std::fill(value.begin(), value.end(), '\0');
    value.clear();
}

void wipeAndFreeHeaders(curl_slist*& headers) {
    for (curl_slist* header = headers; header != nullptr; header = header->next) {
        if (header->data != nullptr) {
            std::fill(header->data, header->data + std::strlen(header->data), '\0');
        }
    }
    curl_slist_free_all(headers);
    headers = nullptr;
}

std::string percentEncode(const std::string& value) {
    static const char digits[] = "0123456789ABCDEF";
    std::string encoded;
    for (unsigned char ch : value) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' ||
            ch == '.' || ch == '~') {
            encoded.push_back(static_cast<char>(ch));
        } else {
            encoded.push_back('%');
            encoded.push_back(digits[ch >> 4]);
            encoded.push_back(digits[ch & 0x0F]);
        }
    }
    return encoded;
}

std::string formEncode(const std::vector<std::pair<std::string, std::string>>& fields) {
    std::string output;
    for (const auto& field : fields) {
        if (!output.empty()) output.push_back('&');
        output += percentEncode(field.first);
        output.push_back('=');
        output += percentEncode(field.second);
    }
    return output;
}

const JsonValue* property(const JsonValue& value, const char* key) {
    return value.find(key);
}

std::string stringProperty(const JsonValue& value, const char* key) {
    const JsonValue* field = property(value, key);
    return field == nullptr ? std::string{} : field->stringOr();
}

Challenge readChallenge(const JsonValue& value) {
    Challenge challenge;
    challenge.id = stringProperty(value, "id");
    challenge.rated = value.find("rated") != nullptr &&
                      value.find("rated")->boolOr();
    const JsonValue* challenger = value.find("challenger");
    if (challenger != nullptr) {
        challenge.username = stringProperty(*challenger, "name");
    }
    const JsonValue* timeControl = value.find("timeControl");
    if (timeControl != nullptr) {
        const int limit = timeControl->find("limit") == nullptr
            ? 0 : timeControl->find("limit")->intOr();
        const int increment = timeControl->find("increment") == nullptr
            ? 0 : timeControl->find("increment")->intOr();
        const int days = timeControl->find("days") == nullptr
            ? 0 : timeControl->find("days")->intOr();
        if (days > 0) {
            challenge.timeControl = std::to_string(days) + " DAYS";
        } else if (limit > 0) {
            challenge.timeControl = std::to_string(limit / 60) + "+" +
                                   std::to_string(increment);
        } else {
            challenge.timeControl = "UNLIMITED";
        }
    }
    return challenge;
}

std::string errorMessage(const std::string& operation, long status,
                         CURLcode result) {
    if (status == 429) return "Lichess rate limit reached. Wait at least one minute.";
    if (status == 401) {
        return "Lichess authorization failed or expired. Log in again.";
    }
    if (status == 403) {
        return "Lichess denied access. Check that the token has board:play permission.";
    }
    if (result != CURLE_OK) {
        return std::string("Lichess connection failed: ") +
               curl_easy_strerror(result);
    }
    if (status == 0) return "Could not connect to Lichess.";
    return "Lichess rejected " + operation + " (HTTP " +
           std::to_string(status) + ").";
}

}  // namespace

struct LichessClient::Request {
    ~Request() {
        wipeString(authorizationToken);
    }

    std::string method;
    std::string path;
    std::string body;
    std::string operation;
    std::string authorizationToken;
};

struct LichessClient::Transfer {
    CURL* easy = nullptr;
    curl_slist* headers = nullptr;
    LichessClient* owner = nullptr;
    std::unique_ptr<Request> request;
    StreamKind streamKind = StreamKind::UserEvents;
    bool isStream = false;
    bool cancelled = false;
    std::string response;
    std::string partialLine;
    std::string streamBody;
};

LichessClient::LichessClient(std::string tokenPath, std::string apiRoot)
    : tokenPath_(std::move(tokenPath)), apiRoot_(std::move(apiRoot)) {
    while (apiRoot_.size() > 8 && apiRoot_.back() == '/') apiRoot_.pop_back();
}

LichessClient::~LichessClient() {
    shutdown();
    wipeString(token_);
}

void LichessClient::shutdown() {
    clearStreams();
    for (auto& transfer : transfers_) {
        if (multi_ != nullptr) {
            curl_multi_remove_handle(multi_, transfer->easy);
        }
        if (transfer->easy != nullptr) curl_easy_cleanup(transfer->easy);
        wipeAndFreeHeaders(transfer->headers);
    }
    transfers_.clear();
    if (multi_ != nullptr) {
        curl_multi_cleanup(multi_);
        multi_ = nullptr;
    }
    queuedRequests_.clear();
    initialized_ = false;
}

bool LichessClient::initialize(std::string& error) {
    if (initialized_) return true;
    static const CURLcode curlInit = curl_global_init(CURL_GLOBAL_DEFAULT);
    if (curlInit != CURLE_OK) {
        error = "Unable to initialize the network client.";
        return false;
    }
    multi_ = curl_multi_init();
    if (multi_ == nullptr) {
        error = "Unable to initialize the network request manager.";
        return false;
    }
    initialized_ = true;

    std::ifstream tokenFile(tokenPath_, std::ios::binary);
    if (tokenFile) {
        std::getline(tokenFile, token_);
        if (!validPersonalToken(token_)) {
            wipeString(token_);
            clearTokenFile();
            emit({EventType::Error, "Stored Lichess token is invalid; log in again."});
        } else if (tokenFile.bad()) {
            wipeString(token_);
            emit({EventType::Error, "Could not read the saved Lichess token."});
        }
    } else {
        std::error_code fileError;
        if (std::filesystem::exists(tokenPath_, fileError) && !fileError) {
            emit({EventType::Error,
                  "Could not read the saved Lichess token; check local storage."});
        }
    }
    if (!token_.empty()) {
        tokenValidated_ = false;
        refreshAccount();
        emit({EventType::Status, "Connecting to Lichess..."});
    }
    return true;
}

bool LichessClient::connectWithPersonalToken(const std::string& candidate,
                                             std::string& error) {
    if (!initialized_ && !initialize(error)) return false;
    if (!validPersonalToken(candidate)) {
        error = "Enter a valid Lichess personal API token.";
        return false;
    }
    if (tokenValidationPending_) {
        error = "Lichess token validation is already in progress.";
        return false;
    }
    if (nowMilliseconds() < rateLimitedUntilMs_) {
        error = "Lichess rate limit reached. Wait at least one minute.";
        return false;
    }

    auto request = std::make_unique<Request>();
    request->method = "GET";
    request->path = "/api/account";
    request->operation = "token-validation";
    request->authorizationToken = candidate;
    queuedRequests_.push_front(std::move(request));
    tokenValidationPending_ = true;
    username_.clear();
    tokenValidated_ = false;
    emit({EventType::Status, "Validating Lichess personal API token..."});
    return true;
}

void LichessClient::cancelTokenValidation() {
    if (!tokenValidationPending_) return;
    for (auto iterator = queuedRequests_.begin();
         iterator != queuedRequests_.end();) {
        if ((*iterator)->operation != "token-validation") {
            ++iterator;
            continue;
        }
        iterator = queuedRequests_.erase(iterator);
    }
    for (auto iterator = transfers_.begin(); iterator != transfers_.end();) {
        Transfer& transfer = **iterator;
        if (transfer.isStream || transfer.request == nullptr ||
            transfer.request->operation != "token-validation") {
            ++iterator;
            continue;
        }
        curl_multi_remove_handle(multi_, transfer.easy);
        curl_easy_cleanup(transfer.easy);
        wipeAndFreeHeaders(transfer.headers);
        iterator = transfers_.erase(iterator);
    }
    tokenValidationPending_ = false;
    emit({EventType::Status, "Lichess token validation cancelled."});
}

void LichessClient::logout() {
    clearStreams();
    queuedRequests_.clear();
    for (auto iterator = transfers_.begin(); iterator != transfers_.end();) {
        Transfer& transfer = **iterator;
        if (!transfer.isStream) {
            curl_multi_remove_handle(multi_, transfer.easy);
            curl_easy_cleanup(transfer.easy);
            wipeAndFreeHeaders(transfer.headers);
            iterator = transfers_.erase(iterator);
        } else {
            ++iterator;
        }
    }
    if (!token_.empty()) enqueueRequest("DELETE", "/api/token", {}, "logout");
    wipeString(token_);
    tokenValidated_ = false;
    tokenValidationPending_ = false;
    username_.clear();
    incomingChallenges_.clear();
    activeGameId_.clear();
    searching_ = false;
    correspondenceSearch_ = false;
    const bool removed = clearTokenFile();
    emit({removed ? EventType::Status : EventType::Error,
          removed ? "Logged out of Lichess."
                  : "Disconnected, but the saved token file could not be removed."});
}

void LichessClient::update() {
    if (!initialized_ || multi_ == nullptr) return;
    const std::uint64_t now = nowMilliseconds();
    if (tokenValidated_ && !token_.empty()) {
        if (!eventStreamActive_ && now >= eventRetryAtMs_) {
            startStream(StreamKind::UserEvents, "/api/stream/event");
        }
        if (!activeGameId_.empty() && !gameStreamActive_ &&
            now >= gameRetryAtMs_) {
            startStream(StreamKind::Game,
                        "/api/board/game/stream/" + percentEncode(activeGameId_));
        }
    }
    startQueuedRequest();

    int running = 0;
    CURLMcode multiResult = CURLM_OK;
    do {
        multiResult = curl_multi_perform(multi_, &running);
    } while (multiResult == CURLM_CALL_MULTI_PERFORM);
    if (multiResult != CURLM_OK) {
        emit({EventType::Error, "The Lichess network client encountered an error."});
        return;
    }

    int remaining = 0;
    CURLMsg* message = nullptr;
    while ((message = curl_multi_info_read(multi_, &remaining)) != nullptr) {
        if (message->msg != CURLMSG_DONE) continue;
        for (auto iterator = transfers_.begin(); iterator != transfers_.end(); ++iterator) {
            if ((*iterator)->easy != message->easy_handle) continue;
            processFinishedTransfer(**iterator, message->data.result);
            curl_multi_remove_handle(multi_, (*iterator)->easy);
            curl_easy_cleanup((*iterator)->easy);
            wipeAndFreeHeaders((*iterator)->headers);
            transfers_.erase(iterator);
            break;
        }
    }
    if (cancelSeekRequested_) {
        stopStream(StreamKind::Seek);
        cancelSeekRequested_ = false;
    }
    if (stopGameRequested_) {
        stopStream(StreamKind::Game);
        stopGameRequested_ = false;
    }
}

bool LichessClient::authenticated() const {
    return tokenValidated_ && !token_.empty();
}

bool LichessClient::tokenValidationPending() const {
    return tokenValidationPending_;
}

bool LichessClient::searching() const {
    return searching_;
}

const std::string& LichessClient::username() const {
    return username_;
}

const std::vector<Challenge>& LichessClient::incomingChallenges() const {
    return incomingChallenges_;
}

std::vector<Event> LichessClient::takeEvents() {
    std::vector<Event> events;
    events.swap(events_);
    return events;
}

void LichessClient::refreshAccount() {
    enqueueRequest("GET", "/api/account", {}, "account");
}

void LichessClient::createChallenge(const std::string& username,
                                    TimeControl control) {
    if (username.empty() || username.size() > 64) {
        emit({EventType::Error, "Enter a valid Lichess username."});
        return;
    }
    std::vector<std::pair<std::string, std::string>> fields{
        {"rated", "false"}, {"variant", "standard"}
    };
    if (control == TimeControl::Correspondence) {
        fields.emplace_back("days", "1");
    } else {
        fields.emplace_back("clock.limit",
                            control == TimeControl::Rapid ? "600" : "1800");
        fields.emplace_back("clock.increment", "0");
    }
    enqueueRequest("POST", "/api/challenge/" + percentEncode(username),
                   formEncode(fields), "challenge-create");
}

void LichessClient::acceptChallenge(const std::string& challengeId) {
    if (!challengeId.empty()) {
        enqueueRequest("POST", "/api/challenge/" + percentEncode(challengeId) +
                       "/accept", {}, "challenge-accept");
    }
}

void LichessClient::declineChallenge(const std::string& challengeId) {
    if (!challengeId.empty()) {
        enqueueRequest("POST", "/api/challenge/" + percentEncode(challengeId) +
                       "/decline", {}, "challenge-decline");
    }
}

void LichessClient::startQuickMatch(TimeControl control) {
    if (searching_) return;
    if (token_.empty()) {
        emit({EventType::Error, "Log in to Lichess before matchmaking."});
        return;
    }
    if (nowMilliseconds() < rateLimitedUntilMs_) {
        emit({EventType::Error,
              "Lichess rate limit reached. Wait at least one minute."});
        return;
    }
    searching_ = true;
    correspondenceSearch_ = control == TimeControl::Correspondence;
    if (correspondenceSearch_) {
        enqueueRequest("POST", "/api/board/seek",
                       formEncode({{"rated", "false"}, {"variant", "standard"},
                                   {"days", "1"}}),
                       "seek-correspondence");
        emit({EventType::Status,
              "Correspondence seek is active in the Lichess lobby; it cannot be cancelled there."});
    } else {
        const std::string time =
            control == TimeControl::Rapid ? "10" : "30";
        startStream(StreamKind::Seek, "/api/board/seek",
                    formEncode({{"rated", "false"}, {"variant", "standard"},
                                {"time", time}, {"increment", "0"}}));
        emit({EventType::Status, std::string("Searching for a ") +
                                 timeControlName(control) + " opponent..."});
    }
}

void LichessClient::cancelQuickMatch() {
    if (!searching_) return;
    if (correspondenceSearch_) {
        const auto queued = std::find_if(
            queuedRequests_.begin(), queuedRequests_.end(),
            [](const std::unique_ptr<Request>& request) {
                return request->operation == "seek-correspondence";
            });
        if (queued != queuedRequests_.end()) {
            queuedRequests_.erase(queued);
            searching_ = false;
            emit({EventType::Status,
                  "Correspondence seek cancelled before it was sent."});
            return;
        }
        searching_ = false;
        emit({EventType::Status,
              "The client stopped waiting, but Lichess keeps correspondence seeks in its lobby until matched or replaced."});
        return;
    }
    stopStream(StreamKind::Seek);
    searching_ = false;
    emit({EventType::Status, "Matchmaking cancelled."});
}

void LichessClient::setActiveGame(const std::string& gameId) {
    if (activeGameId_ == gameId) return;
    stopStream(StreamKind::Game);
    activeGameId_ = gameId;
    gameRetryAtMs_ = nowMilliseconds();
    gameRetrySeconds_ = 1;
    if (gameId.empty()) gameStreamActive_ = false;
}

void LichessClient::sendMove(const std::string& gameId,
                             const std::string& uciMove,
                             bool offeringDraw) {
    if (gameId.empty() || uciMove.size() < 4 || uciMove.size() > 5) {
        emit({EventType::Error, "The move could not be submitted."});
        return;
    }
    const std::string path = "/api/board/game/" + percentEncode(gameId) +
        "/move/" + percentEncode(uciMove) +
        (offeringDraw ? "?offeringDraw=true" : "");
    enqueueRequest("POST", path, {}, "move");
}

void LichessClient::resign(const std::string& gameId) {
    if (!gameId.empty()) {
        enqueueRequest("POST", "/api/board/game/" + percentEncode(gameId) +
                       "/resign", {}, "resign");
    }
}

void LichessClient::acceptDraw(const std::string& gameId, bool accept) {
    if (!gameId.empty()) {
        enqueueRequest("POST", "/api/board/game/" + percentEncode(gameId) +
                       "/draw/" + (accept ? "yes" : "no"), {}, "draw");
    }
}

void LichessClient::enqueueRequest(const std::string& method,
                                  const std::string& path,
                                  const std::string& body,
                                  const std::string& operation) {
    if (token_.empty() &&
        operation != "logout" && operation != "account") {
        emit({EventType::Error, "Log in to Lichess before using online play."});
        return;
    }
    auto request = std::make_unique<Request>();
    request->method = method;
    request->path = path;
    request->body = body;
    request->operation = operation;
    request->authorizationToken = token_;
    queuedRequests_.push_back(std::move(request));
}

void LichessClient::startQueuedRequest() {
    if (queuedRequests_.empty() || nowMilliseconds() < rateLimitedUntilMs_) return;
    const bool requestInFlight = std::any_of(
        transfers_.begin(), transfers_.end(),
        [](const std::unique_ptr<Transfer>& transfer) {
            return !transfer->isStream;
        });
    if (requestInFlight) return;

    auto transfer = std::make_unique<Transfer>();
    transfer->request = std::move(queuedRequests_.front());
    queuedRequests_.pop_front();
    transfer->easy = curl_easy_init();
    if (transfer->easy == nullptr) {
        if (transfer->request->operation == "seek-correspondence") {
            searching_ = false;
        }
        emit({EventType::Error, "Unable to create a Lichess request."});
        return;
    }
    const std::string url = apiRoot_ + transfer->request->path;
    std::string authorization =
        "Authorization: Bearer " + transfer->request->authorizationToken;
    curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, authorization.c_str());
    wipeString(authorization);
    if (!transfer->request->body.empty()) {
        headers = curl_slist_append(
            headers, "Content-Type: application/x-www-form-urlencoded");
        curl_easy_setopt(transfer->easy, CURLOPT_POSTFIELDS,
                         transfer->request->body.c_str());
        curl_easy_setopt(transfer->easy, CURLOPT_POSTFIELDSIZE,
                         static_cast<long>(transfer->request->body.size()));
    }
    curl_easy_setopt(transfer->easy, CURLOPT_URL, url.c_str());
    curl_easy_setopt(transfer->easy, CURLOPT_CUSTOMREQUEST,
                     transfer->request->method.c_str());
    curl_easy_setopt(transfer->easy, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(transfer->easy, CURLOPT_PRIVATE, transfer.get());
    curl_easy_setopt(transfer->easy, CURLOPT_USERAGENT, UserAgent);
    curl_easy_setopt(transfer->easy, CURLOPT_WRITEFUNCTION, writeCallback);
    curl_easy_setopt(transfer->easy, CURLOPT_WRITEDATA, transfer.get());
    curl_easy_setopt(transfer->easy, CURLOPT_CONNECTTIMEOUT_MS, 15000L);
    curl_easy_setopt(transfer->easy, CURLOPT_TIMEOUT_MS, 30000L);
    curl_easy_setopt(transfer->easy, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(transfer->easy, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(transfer->easy, CURLOPT_HTTPHEADER, headers);
    const CURLMcode result = curl_multi_add_handle(multi_, transfer->easy);
    transfer->headers = headers;
    if (result != CURLM_OK) {
        wipeAndFreeHeaders(transfer->headers);
        curl_easy_cleanup(transfer->easy);
        if (transfer->request->operation == "seek-correspondence") {
            searching_ = false;
        }
        emit({EventType::Error, "Unable to queue a Lichess request."});
        return;
    }
    transfers_.push_back(std::move(transfer));
}

void LichessClient::startStream(StreamKind kind, const std::string& path,
                                const std::string& body) {
    if (token_.empty() || multi_ == nullptr) return;
    if (nowMilliseconds() < rateLimitedUntilMs_) return;
    if ((kind == StreamKind::UserEvents && eventStreamActive_) ||
        (kind == StreamKind::Game && gameStreamActive_) ||
        (kind == StreamKind::Seek && seekStreamActive_)) {
        return;
    }
    auto transfer = std::make_unique<Transfer>();
    transfer->isStream = true;
    transfer->streamKind = kind;
    transfer->owner = this;
    transfer->easy = curl_easy_init();
    if (transfer->easy == nullptr) {
        if (kind == StreamKind::Seek) searching_ = false;
        emit({EventType::Error, "Unable to start a Lichess stream."});
        return;
    }
    const std::string url = apiRoot_ + path;
    std::string authorization = "Authorization: Bearer " + token_;
    transfer->headers = nullptr;
    transfer->headers = curl_slist_append(transfer->headers,
                                          authorization.c_str());
    wipeString(authorization);
    transfer->headers = curl_slist_append(transfer->headers,
                                          "Accept: application/x-ndjson");
    curl_easy_setopt(transfer->easy, CURLOPT_URL, url.c_str());
    curl_easy_setopt(transfer->easy, CURLOPT_HTTPHEADER, transfer->headers);
    curl_easy_setopt(transfer->easy, CURLOPT_USERAGENT, UserAgent);
    curl_easy_setopt(transfer->easy, CURLOPT_WRITEFUNCTION, writeCallback);
    curl_easy_setopt(transfer->easy, CURLOPT_WRITEDATA, transfer.get());
    curl_easy_setopt(transfer->easy, CURLOPT_CONNECTTIMEOUT_MS, 15000L);
    curl_easy_setopt(transfer->easy, CURLOPT_TIMEOUT_MS, 0L);
    curl_easy_setopt(transfer->easy, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(transfer->easy, CURLOPT_TCP_KEEPALIVE, 1L);
    if (!body.empty()) {
        transfer->streamBody = body;
        transfer->headers = curl_slist_append(
            transfer->headers, "Content-Type: application/x-www-form-urlencoded");
        curl_easy_setopt(transfer->easy, CURLOPT_POST, 1L);
        curl_easy_setopt(transfer->easy, CURLOPT_POSTFIELDS,
                         transfer->streamBody.c_str());
        curl_easy_setopt(transfer->easy, CURLOPT_POSTFIELDSIZE,
                         static_cast<long>(body.size()));
        curl_easy_setopt(transfer->easy, CURLOPT_HTTPHEADER, transfer->headers);
    }
    const CURLMcode result = curl_multi_add_handle(multi_, transfer->easy);
    if (result != CURLM_OK) {
        wipeAndFreeHeaders(transfer->headers);
        curl_easy_cleanup(transfer->easy);
        if (kind == StreamKind::Seek) searching_ = false;
        emit({EventType::Error, "Unable to connect to the Lichess stream."});
        return;
    }
    if (kind == StreamKind::UserEvents) eventStreamActive_ = true;
    else if (kind == StreamKind::Game) gameStreamActive_ = true;
    else seekStreamActive_ = true;
    transfers_.push_back(std::move(transfer));
}

void LichessClient::stopStream(StreamKind kind) {
    for (auto iterator = transfers_.begin(); iterator != transfers_.end();) {
        Transfer& transfer = **iterator;
        if (!transfer.isStream || transfer.streamKind != kind) {
            ++iterator;
            continue;
        }
        transfer.cancelled = true;
        curl_multi_remove_handle(multi_, transfer.easy);
        curl_easy_cleanup(transfer.easy);
        wipeAndFreeHeaders(transfer.headers);
        iterator = transfers_.erase(iterator);
    }
    if (kind == StreamKind::UserEvents) eventStreamActive_ = false;
    else if (kind == StreamKind::Game) gameStreamActive_ = false;
    else seekStreamActive_ = false;
}

void LichessClient::processStreamLine(StreamKind kind, const std::string& line) {
    if (line.empty()) return;
    JsonValue value;
    std::string error;
    if (!parseJson(line, value, error)) {
        emit({EventType::Error, "Lichess sent an invalid stream update."});
        return;
    }
    if (kind == StreamKind::UserEvents) eventRetrySeconds_ = 1;
    else if (kind == StreamKind::Game) gameRetrySeconds_ = 1;
    applyEvent(value, line, kind);
}

void LichessClient::applyEvent(const JsonValue& value, const std::string& raw,
                               StreamKind kind) {
    const std::string type = stringProperty(value, "type");
    if (kind == StreamKind::UserEvents) {
        if (type == "challenge") {
            const JsonValue* challengeValue = value.find("challenge");
            if (challengeValue == nullptr) return;
            const std::string direction =
                stringProperty(*challengeValue, "direction");
            if (direction != "in") return;
            Challenge challenge = readChallenge(*challengeValue);
            if (challenge.id.empty()) return;
            const auto existing = std::find_if(
                incomingChallenges_.begin(), incomingChallenges_.end(),
                [&challenge](const Challenge& item) {
                    return item.id == challenge.id;
                });
            if (existing == incomingChallenges_.end()) {
                incomingChallenges_.push_back(challenge);
            } else {
                *existing = challenge;
            }
            emit({EventType::ChallengeChanged,
                  "Incoming challenge from " + challenge.username + ".",
                  challenge.id, challenge.username, raw});
        } else if (type == "challengeCanceled" || type == "challengeDeclined" ||
                   type == "challengeExpired") {
            const JsonValue* challengeValue = value.find("challenge");
            const std::string id = challengeValue == nullptr
                ? stringProperty(value, "challengeId")
                : stringProperty(*challengeValue, "id");
            incomingChallenges_.erase(
                std::remove_if(incomingChallenges_.begin(),
                               incomingChallenges_.end(),
                               [&id](const Challenge& challenge) {
                                   return challenge.id == id;
                               }),
                incomingChallenges_.end());
            emit({EventType::ChallengeChanged, "Challenge is no longer available.",
                  id, {}, raw});
        } else if (type == "gameStart") {
            const JsonValue* game = value.find("game");
            std::string id = game == nullptr
                ? std::string{} : stringProperty(*game, "id");
            if (id.empty() && game != nullptr) {
                id = stringProperty(*game, "gameId");
            }
            if (!id.empty()) {
                searching_ = false;
                correspondenceSearch_ = false;
                cancelSeekRequested_ = true;
                if (activeGameId_ != id) {
                    activeGameId_ = id;
                    gameRetryAtMs_ = nowMilliseconds();
                    gameRetrySeconds_ = 1;
                    stopGameRequested_ = true;
                }
                emit({EventType::GameStarted, "Lichess game started.", id, {}, raw});
            }
        } else if (type == "gameFinish") {
            const JsonValue* game = value.find("game");
            std::string id = game == nullptr
                ? std::string{} : stringProperty(*game, "id");
            if (id.empty() && game != nullptr) {
                id = stringProperty(*game, "gameId");
            }
            if (!id.empty() && id == activeGameId_) {
                activeGameId_.clear();
                stopGameRequested_ = true;
            }
            emit({EventType::GameState, "Lichess game finished.", id, {}, raw});
        }
        return;
    }
    if (kind == StreamKind::Game) {
        if (type == "gameFull") {
            emit({EventType::GameFull, "Lichess game state synchronized.",
                  activeGameId_, {}, raw});
        } else if (type == "gameState") {
            emit({EventType::GameState, "Lichess game state updated.",
                  activeGameId_, {}, raw});
            const std::string status = stringProperty(value, "status");
            if (!status.empty() && status != "started") {
                activeGameId_.clear();
                stopGameRequested_ = true;
            }
        } else if (type == "opponentGone") {
            const bool gone = value.find("gone") == nullptr ||
                              value.find("gone")->boolOr(true);
            emit({EventType::OpponentGone,
                  gone ? "The opponent disconnected. The game is still active."
                       : "The opponent reconnected.",
                  activeGameId_, {}, raw});
        } else if (type == "chatLine") {
            return;
        }
    }
}

void LichessClient::processResponse(const Request& request, long status) {
    if (status == 429) {
        setRateLimit();
        if (request.operation == "token-validation") {
            tokenValidationPending_ = false;
            emit({EventType::Error,
                  "Lichess rate limit reached. Wait at least one minute.",
                  {}, {}, {}, static_cast<int>(status)});
            return;
        }
        if (request.operation == "seek-correspondence") searching_ = false;
        emit({EventType::Error, errorMessage(request.operation, status, CURLE_OK),
              {}, {}, {}, static_cast<int>(status)});
        return;
    }
    if (request.operation == "token-validation" &&
        (status == 401 || status == 403)) {
        tokenValidationPending_ = false;
        emit({EventType::Error,
              status == 401
                  ? "Invalid or expired Lichess personal API token."
                  : "Token rejected or missing required Lichess permissions.",
              {}, {}, {}, static_cast<int>(status)});
        return;
    }
    if (request.operation == "account" &&
        (status == 401 || status == 403)) {
        wipeString(token_);
        tokenValidated_ = false;
        username_.clear();
        clearTokenFile();
        emit({EventType::Error,
              status == 401
                  ? "Saved Lichess token is invalid or expired; connect again."
                  : "Saved token lacks account access; connect again.",
              {}, {}, {}, static_cast<int>(status)});
        return;
    }
    if (status == 401 || status == 403) {
        if (request.operation == "seek-correspondence") searching_ = false;
        if (request.operation == "token-validation") {
            tokenValidationPending_ = false;
        }
        emit({EventType::Error, errorMessage(request.operation, status, CURLE_OK),
              {}, {}, {}, static_cast<int>(status)});
        return;
    }
    if (status < 200 || status >= 300) {
        if (request.operation == "seek-correspondence") searching_ = false;
        if (request.operation == "token-validation") {
            tokenValidationPending_ = false;
        }
        emit({EventType::Error, errorMessage(request.operation, status, CURLE_OK),
              {}, {}, {}, static_cast<int>(status)});
        return;
    }

    if (request.operation == "account" ||
        request.operation == "token-validation") {
        JsonValue account;
        std::string error;
        if (!parseJson(request.body, account, error)) {
            if (request.operation == "token-validation") {
                tokenValidationPending_ = false;
            }
            emit({EventType::Error, "Lichess returned an invalid account response."});
            return;
        }
        const std::string username = stringProperty(account, "username").empty()
            ? stringProperty(account, "id")
            : stringProperty(account, "username");
        if (username.empty()) {
            if (request.operation == "token-validation") {
                tokenValidationPending_ = false;
            } else {
                wipeString(token_);
                tokenValidated_ = false;
                clearTokenFile();
            }
            username_.clear();
            emit({EventType::Error, "Lichess account response did not include a username."});
            return;
        }
        if (request.operation == "token-validation") {
            if (!saveToken(request.authorizationToken, error)) {
                tokenValidationPending_ = false;
                emit({EventType::Error, error});
                return;
            }
            token_ = request.authorizationToken;
            tokenValidationPending_ = false;
        }
        username_ = username;
        tokenValidated_ = true;
        emit({EventType::Account, "Connected as " + username_, {}, username_,
              request.body});
    } else if (request.operation == "challenge-create") {
        JsonValue challengeResponse;
        std::string error;
        std::string id;
        if (parseJson(request.body, challengeResponse, error)) {
            const JsonValue* challenge = challengeResponse.find("challenge");
            id = challenge == nullptr
                ? stringProperty(challengeResponse, "id")
                : stringProperty(*challenge, "id");
        }
        emit({EventType::OperationSucceeded, "Challenge sent.", id});
    } else if (request.operation == "seek-correspondence") {
        emit({EventType::OperationSucceeded, "Correspondence seek created."});
    } else if (request.operation == "logout") {
        emit({EventType::OperationSucceeded, "Lichess token revoked."});
    } else {
        emit({EventType::OperationSucceeded,
              request.operation == "move" ? "Move accepted by Lichess."
                                          : "Lichess request completed.",
              {}, {}, {}, static_cast<int>(status)});
    }
}

void LichessClient::processFinishedTransfer(Transfer& transfer,
                                            CURLcode result) {
    long status = 0;
    curl_easy_getinfo(transfer.easy, CURLINFO_RESPONSE_CODE, &status);
    if (transfer.isStream) {
        const StreamKind kind = transfer.streamKind;
        if (!transfer.partialLine.empty()) {
            std::string line = std::move(transfer.partialLine);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            transfer.owner->processStreamLine(kind, line);
        }
        if (kind == StreamKind::UserEvents) eventStreamActive_ = false;
        else if (kind == StreamKind::Game) gameStreamActive_ = false;
        else seekStreamActive_ = false;
        if (transfer.cancelled) return;
        if (status == 429) setRateLimit();
        if (kind == StreamKind::Seek) {
            if (status == 429) {
                searching_ = false;
                emit({EventType::Error,
                      "Lichess rate limit reached. Wait at least one minute.",
                      {}, {}, {}, 429});
            } else if (status < 200 || status >= 300) {
                searching_ = false;
                emit({EventType::Error,
                      errorMessage("matchmaking", status, result),
                      {}, {}, {}, static_cast<int>(status)});
            } else if (searching_ && result == CURLE_OK) {
                searching_ = false;
                emit({EventType::Status,
                      "The matchmaking stream ended before a game started."});
            } else if (result != CURLE_OK && searching_) {
                searching_ = false;
                emit({EventType::Error, errorMessage("matchmaking", status, result)});
            }
            return;
        }
        const std::uint64_t now = nowMilliseconds();
        const unsigned retrySeconds = kind == StreamKind::UserEvents
            ? eventRetrySeconds_ : gameRetrySeconds_;
        const std::uint64_t retryAt =
            std::max(now + static_cast<std::uint64_t>(retrySeconds) * 1000,
                     rateLimitedUntilMs_);
        if (kind == StreamKind::UserEvents) {
            eventRetryAtMs_ = retryAt;
            eventRetrySeconds_ = std::min(30U, eventRetrySeconds_ * 2);
        } else {
            gameRetryAtMs_ = retryAt;
            gameRetrySeconds_ = std::min(30U, gameRetrySeconds_ * 2);
        }
        if (status == 429) {
            emit({EventType::Error,
                  "Lichess rate limit reached. Waiting at least one minute before reconnecting.",
                  {}, {}, {}, 429});
        } else if (result != CURLE_OK && !token_.empty()) {
            emit({EventType::Status,
                  "Lichess stream interrupted; reconnecting automatically."});
        }
        return;
    }

    if (result != CURLE_OK) {
        if (transfer.request->operation == "seek-correspondence") {
            searching_ = false;
        }
        if (transfer.request->operation == "token-validation") {
            tokenValidationPending_ = false;
            emit({EventType::Error,
                  std::string("Could not reach Lichess to validate the token: ") +
                      curl_easy_strerror(result)});
            return;
        }
        emit({EventType::Error,
              errorMessage(transfer.request->operation, status, result),
              {}, {}, {}, static_cast<int>(status)});
        return;
    }
    transfer.request->body = std::move(transfer.response);
    processResponse(*transfer.request, status);
}

void LichessClient::emit(Event event) {
    if (events_.size() >= 256) events_.erase(events_.begin());
    events_.push_back(std::move(event));
}

bool LichessClient::saveToken(const std::string& token,
                             std::string& error) const {
    const std::filesystem::path path(tokenPath_);
    std::error_code filesystemError;
    if (!path.parent_path().empty()) {
        std::filesystem::create_directories(path.parent_path(), filesystemError);
        if (filesystemError) {
            error = "Unable to create the Lichess settings directory.";
            return false;
        }
    }
    std::ofstream file(tokenPath_, std::ios::binary | std::ios::trunc);
    if (!file) {
        error = "Unable to save the Lichess login on this device.";
        return false;
    }
    file << token << '\n';
    file.flush();
    if (!file) {
        error = "Unable to save the Lichess login on this device.";
        return false;
    }
#if !defined(CHESS_NX_SWITCH) && !defined(_WIN32)
    if (::chmod(tokenPath_.c_str(), S_IRUSR | S_IWUSR) != 0) {
        std::error_code removeError;
        std::filesystem::remove(tokenPath_, removeError);
        error = "Unable to restrict access to the saved Lichess token.";
        return false;
    }
#endif
    return true;
}

bool LichessClient::clearTokenFile() const {
    std::error_code error;
    std::filesystem::remove(tokenPath_, error);
    return !error;
}

void LichessClient::clearStreams() {
    if (multi_ == nullptr) return;
    for (auto iterator = transfers_.begin(); iterator != transfers_.end();) {
        Transfer& transfer = **iterator;
        if (!transfer.isStream) {
            ++iterator;
            continue;
        }
        transfer.cancelled = true;
        curl_multi_remove_handle(multi_, transfer.easy);
        curl_easy_cleanup(transfer.easy);
        wipeAndFreeHeaders(transfer.headers);
        iterator = transfers_.erase(iterator);
    }
    eventStreamActive_ = false;
    gameStreamActive_ = false;
    seekStreamActive_ = false;
}

void LichessClient::setRateLimit() {
    rateLimitedUntilMs_ = nowMilliseconds() + 60000;
}

std::size_t LichessClient::writeCallback(char* data, std::size_t size,
                                         std::size_t count, void* context) {
    if (size != 0 && count > std::numeric_limits<std::size_t>::max() / size) {
        return 0;
    }
    const std::size_t bytes = size * count;
    auto* transfer = static_cast<Transfer*>(context);
    if (transfer == nullptr || transfer->cancelled) return 0;
    if (!transfer->isStream) {
        if (bytes > MaxResponseBytes -
                        std::min(transfer->response.size(), MaxResponseBytes)) {
            return 0;
        }
        transfer->response.append(data, bytes);
        return bytes;
    }
    transfer->partialLine.append(data, bytes);
    if (transfer->partialLine.size() > MaxStreamLineBytes) return 0;
    std::size_t newline = std::string::npos;
    while ((newline = transfer->partialLine.find('\n')) != std::string::npos) {
        std::string line = transfer->partialLine.substr(0, newline);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        transfer->partialLine.erase(0, newline + 1);
        if (!line.empty()) {
            transfer->owner->processStreamLine(transfer->streamKind, line);
        }
    }
    return bytes;
}

const char* timeControlName(TimeControl control) {
    switch (control) {
        case TimeControl::Rapid: return "RAPID";
        case TimeControl::Classical: return "CLASSICAL";
        case TimeControl::Correspondence: return "CORRESPONDENCE";
    }
    return "RAPID";
}

}  // namespace lichess
