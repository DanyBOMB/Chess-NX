#pragma once

#include "lichess_json.hpp"

#include <curl/curl.h>

#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace lichess {

enum class TimeControl { Rapid, Classical, Correspondence };

struct Challenge {
    std::string id;
    std::string username;
    std::string timeControl;
    bool rated = false;
};

enum class EventType {
    Status,
    Account,
    ChallengeChanged,
    GameStarted,
    GameFull,
    GameState,
    OpponentGone,
    OperationSucceeded,
    Error
};

struct Event {
    EventType type = EventType::Status;
    std::string message;
    std::string id;
    std::string username;
    std::string json;
    int httpStatus = 0;
};

class LichessClient {
public:
    explicit LichessClient(std::string tokenPath,
                           std::string apiRoot = "https://lichess.org");
    ~LichessClient();

    LichessClient(const LichessClient&) = delete;
    LichessClient& operator=(const LichessClient&) = delete;

    bool initialize(std::string& error);
    void shutdown();
    bool connectWithPersonalToken(const std::string& token,
                                  std::string& error);
    void cancelTokenValidation();
    void logout();
    void update();

    bool authenticated() const;
    bool tokenValidationPending() const;
    bool searching() const;
    const std::string& username() const;
    const std::vector<Challenge>& incomingChallenges() const;
    std::vector<Event> takeEvents();

    void refreshAccount();
    void createChallenge(const std::string& username, TimeControl control);
    void acceptChallenge(const std::string& challengeId);
    void declineChallenge(const std::string& challengeId);
    void startQuickMatch(TimeControl control);
    void cancelQuickMatch();
    void setActiveGame(const std::string& gameId);
    void sendMove(const std::string& gameId, const std::string& uciMove,
                  bool offeringDraw = false);
    void resign(const std::string& gameId);
    void acceptDraw(const std::string& gameId, bool accept);

private:
    struct Request;
    struct Transfer;
    enum class StreamKind { UserEvents, Game, Seek };

    void enqueueRequest(const std::string& method, const std::string& path,
                        const std::string& body, const std::string& operation);
    void startQueuedRequest();
    void startStream(StreamKind kind, const std::string& path,
                     const std::string& body = {});
    void stopStream(StreamKind kind);
    void processStreamLine(StreamKind kind, const std::string& line);
    void processResponse(const Request& request, long status);
    void processFinishedTransfer(Transfer& transfer, CURLcode result);
    void emit(Event event);
    void applyEvent(const JsonValue& value, const std::string& raw,
                    StreamKind kind);
    bool saveToken(const std::string& token, std::string& error) const;
    bool clearTokenFile() const;
    void clearStreams();
    void setRateLimit();

    static std::size_t writeCallback(char* data, std::size_t size,
                                     std::size_t count, void* context);

    std::string tokenPath_;
    std::string apiRoot_;
    std::string token_;
    std::string username_;
    bool tokenValidated_ = false;
    bool tokenValidationPending_ = false;
    std::string activeGameId_;
    std::vector<Challenge> incomingChallenges_;
    std::vector<Event> events_;
    std::deque<std::unique_ptr<Request>> queuedRequests_;
    std::vector<std::unique_ptr<Transfer>> transfers_;
    CURLM* multi_ = nullptr;
    bool initialized_ = false;
    bool searching_ = false;
    bool correspondenceSearch_ = false;
    bool cancelSeekRequested_ = false;
    bool stopGameRequested_ = false;
    bool eventStreamActive_ = false;
    bool gameStreamActive_ = false;
    bool seekStreamActive_ = false;
    std::uint64_t rateLimitedUntilMs_ = 0;
    std::uint64_t eventRetryAtMs_ = 0;
    std::uint64_t gameRetryAtMs_ = 0;
    unsigned eventRetrySeconds_ = 1;
    unsigned gameRetrySeconds_ = 1;
};

const char* timeControlName(TimeControl control);

}  // namespace lichess
