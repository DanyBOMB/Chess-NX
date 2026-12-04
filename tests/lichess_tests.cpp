#include "lichess_client.hpp"
#include "lichess_json.hpp"
#include "lichess_oauth.hpp"

#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void testStreamMessages() {
    const std::string gameStart =
        R"({"type":"gameStart","game":{"gameId":"abc123","id":"abc123","color":"black","isMyTurn":false}})";
    lichess::JsonValue event;
    std::string error;
    require(lichess::parseJson(gameStart, event, error),
            "A Board API gameStart event was rejected: " + error);
    const lichess::JsonValue* game = event.find("game");
    require(event.find("type") != nullptr &&
                event.find("type")->stringOr() == "gameStart" &&
                game != nullptr && game->find("id") != nullptr &&
                game->find("id")->stringOr() == "abc123" &&
                game->find("color") != nullptr &&
                game->find("color")->stringOr() == "black",
            "Board API gameStart fields were not preserved");

    const std::string gameState =
        R"({"type":"gameState","moves":"e2e4 e7e5 g1f3","wtime":300000,"btime":299500,"status":"started"})";
    require(lichess::parseJson(gameState, event, error),
            "A Board API gameState event was rejected: " + error);
    require(event.find("moves") != nullptr &&
                event.find("moves")->stringOr() == "e2e4 e7e5 g1f3" &&
                event.find("wtime") != nullptr &&
                event.find("wtime")->intOr() == 300000 &&
                event.find("status") != nullptr &&
                event.find("status")->stringOr() == "started",
            "Board API gameState fields were not preserved");
}

void testJsonValidation() {
    lichess::JsonValue value;
    std::string error;
    require(lichess::parseJson(R"({"text":"\uD83D\uDE00","ok":true})",
                               value, error),
            "Valid escaped Unicode JSON was rejected: " + error);
    require(value.find("text") != nullptr &&
                value.find("text")->stringOr() == "\xF0\x9F\x98\x80" &&
                value.find("ok") != nullptr && value.find("ok")->boolOr(),
            "Unicode escapes or booleans were decoded incorrectly");

    require(!lichess::parseJson(R"({"id":"first","id":"second"})",
                                value, error),
            "Duplicate JSON object keys must be rejected");
    require(!lichess::parseJson(R"({"moves": [1,]})", value, error),
            "Malformed JSON arrays must be rejected");

    require(lichess::parseJson("null", value, error),
            "A valid JSON null value was rejected: " + error);
    require(value.find("text") == nullptr,
            "Parsing a new value must clear the previous parsed object");

    const std::string oversized(2 * 1024 * 1024 + 1, ' ');
    require(!lichess::parseJson(oversized, value, error),
            "JSON responses larger than the parser limit must be rejected");
}

void testPkceChallenge() {
    const std::string verifier =
        "dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk";
    require(lichess::pkceCodeChallenge(verifier) ==
                "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM",
            "PKCE S256 challenge does not match the RFC 7636 test vector");
}

void testUnauthenticatedMatchmaking() {
    const auto unique = std::chrono::steady_clock::now()
                            .time_since_epoch().count();
    const std::string tokenPath =
        (std::filesystem::temp_directory_path() /
         ("chessnx-lichess-no-token-" + std::to_string(unique)))
            .string();
    lichess::LichessClient client(tokenPath);
    std::string error;
    require(client.initialize(error),
            "The Lichess client could not initialize without a token: " + error);
    client.startQuickMatch(lichess::TimeControl::Rapid);
    const std::vector<lichess::Event> events = client.takeEvents();
    require(!client.searching() && !events.empty() &&
                events.back().type == lichess::EventType::Error,
            "Unauthenticated matchmaking must fail without showing a search");
    client.shutdown();
}

}  // namespace

int main() {
    try {
        testStreamMessages();
        testJsonValidation();
        testPkceChallenge();
        testUnauthenticatedMatchmaking();
        std::cout << "Lichess protocol parsing tests passed\n";
    } catch (const std::exception& exception) {
        std::cerr << "Lichess test failure: " << exception.what() << '\n';
        return 1;
    }
    return 0;
}
