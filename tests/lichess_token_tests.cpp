#include "lichess_client.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

bool waitForValidation(lichess::LichessClient& client) {
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::seconds(8);
    while (client.tokenValidationPending() &&
           std::chrono::steady_clock::now() < deadline) {
        client.update();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return !client.tokenValidationPending();
}

bool waitForAccount(lichess::LichessClient& client) {
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::seconds(8);
    while (!client.authenticated() &&
           std::chrono::steady_clock::now() < deadline) {
        client.update();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return client.authenticated();
}

std::string errorEvent(const std::vector<lichess::Event>& events) {
    for (auto it = events.rbegin(); it != events.rend(); ++it) {
        if (it->type == lichess::EventType::Error) return it->message;
    }
    return {};
}

void testValidTokenPersistenceAndLogout(const std::string& apiRoot,
                                        const std::filesystem::path& directory) {
    const auto tokenPath = directory / "valid-token.txt";
    {
        lichess::LichessClient client(tokenPath.string(), apiRoot);
        std::string error;
        require(client.initialize(error), "Client initialization failed: " + error);
        require(client.connectWithPersonalToken("valid-test-token", error),
                "Valid token was not queued: " + error);
        require(waitForValidation(client), "Valid token request timed out");
        require(client.authenticated() && client.username() == "TestUser",
                "HTTP 200 did not connect the account profile");
        client.takeEvents();
        client.shutdown();
    }

    {
        std::ifstream saved(tokenPath, std::ios::binary);
        std::string stored;
        std::getline(saved, stored);
        require(saved.good() || saved.eof(), "Saved token file could not be read");
        require(stored == "valid-test-token",
                "The validated token was not persisted correctly");
    }

    {
        lichess::LichessClient client(tokenPath.string(), apiRoot);
        std::string error;
        require(client.initialize(error), "Restart initialization failed: " + error);
        require(waitForAccount(client),
                "Saved token did not restore the validated account");
        require(client.username() == "TestUser",
                "Restored account username did not match");
        client.logout();
        require(!client.authenticated() && !std::filesystem::exists(tokenPath),
                "Logout did not clear the local token");
        const auto deadline = std::chrono::steady_clock::now() +
                              std::chrono::seconds(3);
        bool revoked = false;
        while (!revoked && std::chrono::steady_clock::now() < deadline) {
            client.update();
            for (const auto& event : client.takeEvents()) {
                if (event.type == lichess::EventType::OperationSucceeded &&
                    event.message == "Lichess token revoked.") {
                    revoked = true;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        require(revoked, "Logout did not revoke the token through Lichess");
    }
}

void testRejectedTokens(const std::string& apiRoot,
                        const std::filesystem::path& directory,
                        const std::string& token, const std::string& expected) {
    const auto tokenPath = directory / (token + ".txt");
    lichess::LichessClient client(tokenPath.string(), apiRoot);
    std::string error;
    require(client.initialize(error), "Client initialization failed: " + error);
    require(client.connectWithPersonalToken(token, error),
            "Rejected-token request was not queued: " + error);
    require(waitForValidation(client), "Rejected-token request timed out");
    const std::string message = errorEvent(client.takeEvents());
    require(!client.authenticated(), "A rejected token authenticated");
    require(message.find(expected) != std::string::npos,
            "Unexpected token rejection message: " + message);
    require(message.find(token) == std::string::npos,
            "An API token was exposed in an error message");
    require(!std::filesystem::exists(tokenPath),
            "A rejected token was written to local storage");
    client.shutdown();
}

void testRateLimitAndNetworkError(const std::string& apiRoot,
                                 const std::filesystem::path& directory) {
    const auto ratePath = directory / "rate-token.txt";
    {
        lichess::LichessClient client(ratePath.string(), apiRoot);
        std::string error;
        require(client.initialize(error), "Client initialization failed: " + error);
        require(client.connectWithPersonalToken("rate-test-token", error),
                "Rate-limit test request was not queued");
        require(waitForValidation(client), "Rate-limit response timed out");
        require(errorEvent(client.takeEvents()).find("rate limit") !=
                    std::string::npos,
                "HTTP 429 did not report rate limiting");
        require(!client.connectWithPersonalToken("second-test-token", error) &&
                    error.find("rate limit") != std::string::npos,
                "A retry was allowed during the one-minute rate limit");
    }

    const auto networkPath = directory / "network-token.txt";
    lichess::LichessClient client(networkPath.string(), "http://127.0.0.1:1");
    std::string error;
    require(client.initialize(error), "Network-error client initialization failed");
    require(client.connectWithPersonalToken("network-test-token", error),
            "Network-error test request was not queued");
    require(waitForValidation(client), "Network-error request timed out");
    const std::string message = errorEvent(client.takeEvents());
    require(message.find("Could not reach Lichess") != std::string::npos,
            "Network failure did not produce useful validation feedback");
    require(message.find("network-test-token") == std::string::npos,
            "Network error exposed the supplied token");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "Usage: lichess-token-tests <mock-api-root> <temp-directory>\n";
        return 2;
    }
    try {
        const std::string apiRoot = argv[1];
        const std::filesystem::path directory = argv[2];
        std::filesystem::create_directories(directory);
        testValidTokenPersistenceAndLogout(apiRoot, directory);
        testRejectedTokens(apiRoot, directory, "invalid-test-token",
                           "Invalid or expired");
        testRejectedTokens(apiRoot, directory, "scope-test-token",
                           "permissions");
        testRateLimitAndNetworkError(apiRoot, directory);
        std::filesystem::remove_all(directory);
        std::cout << "Lichess personal-token tests passed\n";
    } catch (const std::exception& exception) {
        std::cerr << "Lichess token test failure: " << exception.what() << '\n';
        return 1;
    }
    return 0;
}
