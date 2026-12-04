#include "lichess_oauth.hpp"

#include "lichess_client.hpp"
#include "input.hpp"

#include <SDL.h>

#include <array>
#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

#ifdef CHESS_NX_SWITCH
#include <switch.h>
#elif defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace lichess {
namespace {

std::string base64Url(const std::uint8_t* bytes, std::size_t count) {
    static const char alphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string result;
    result.reserve((count * 4 + 2) / 3);
    for (std::size_t i = 0; i < count; i += 3) {
        const std::uint32_t a = bytes[i];
        const std::uint32_t b = i + 1 < count ? bytes[i + 1] : 0;
        const std::uint32_t c = i + 2 < count ? bytes[i + 2] : 0;
        const std::uint32_t value = (a << 16) | (b << 8) | c;
        result.push_back(alphabet[(value >> 18) & 63]);
        result.push_back(alphabet[(value >> 12) & 63]);
        if (i + 1 < count) result.push_back(alphabet[(value >> 6) & 63]);
        if (i + 2 < count) result.push_back(alphabet[value & 63]);
    }
    return result;
}

std::array<std::uint8_t, 32> sha256(const std::string& input) {
    static constexpr std::uint32_t constants[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5,
        0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
        0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
        0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
        0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
        0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
        0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5,
        0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
        0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    std::vector<std::uint8_t> message(input.begin(), input.end());
    const std::uint64_t bitLength =
        static_cast<std::uint64_t>(message.size()) * 8;
    message.push_back(0x80);
    while ((message.size() % 64) != 56) message.push_back(0);
    for (int shift = 56; shift >= 0; shift -= 8) {
        message.push_back(static_cast<std::uint8_t>(bitLength >> shift));
    }

    std::uint32_t state[8] = {
        0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    for (std::size_t chunk = 0; chunk < message.size(); chunk += 64) {
        std::uint32_t words[64]{};
        for (unsigned i = 0; i < 16; ++i) {
            const std::size_t offset = chunk + i * 4;
            words[i] = (static_cast<std::uint32_t>(message[offset]) << 24) |
                       (static_cast<std::uint32_t>(message[offset + 1]) << 16) |
                       (static_cast<std::uint32_t>(message[offset + 2]) << 8) |
                       static_cast<std::uint32_t>(message[offset + 3]);
        }
        for (unsigned i = 16; i < 64; ++i) {
            const std::uint32_t x = words[i - 15];
            const std::uint32_t y = words[i - 2];
            const std::uint32_t s0 = ((x >> 7) | (x << 25)) ^
                                     ((x >> 18) | (x << 14)) ^ (x >> 3);
            const std::uint32_t s1 = ((y >> 17) | (y << 15)) ^
                                     ((y >> 19) | (y << 13)) ^ (y >> 10);
            words[i] = words[i - 16] + s0 + words[i - 7] + s1;
        }
        std::uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
        std::uint32_t e = state[4], f = state[5], g = state[6], h = state[7];
        for (unsigned i = 0; i < 64; ++i) {
            const std::uint32_t s1 = ((e >> 6) | (e << 26)) ^
                                     ((e >> 11) | (e << 21)) ^
                                     ((e >> 25) | (e << 7));
            const std::uint32_t choice = (e & f) ^ (~e & g);
            const std::uint32_t temp1 =
                h + s1 + choice + constants[i] + words[i];
            const std::uint32_t s0 = ((a >> 2) | (a << 30)) ^
                                     ((a >> 13) | (a << 19)) ^
                                     ((a >> 22) | (a << 10));
            const std::uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
            const std::uint32_t temp2 = s0 + majority;
            h = g; g = f; f = e; e = d + temp1;
            d = c; c = b; b = a; a = temp1 + temp2;
        }
        state[0] += a; state[1] += b; state[2] += c; state[3] += d;
        state[4] += e; state[5] += f; state[6] += g; state[7] += h;
    }

    std::array<std::uint8_t, 32> digest{};
    for (unsigned i = 0; i < 8; ++i) {
        for (unsigned byte = 0; byte < 4; ++byte) {
            digest[i * 4 + byte] =
                static_cast<std::uint8_t>(state[i] >> (24 - byte * 8));
        }
    }
    return digest;
}

std::string urlEncode(const std::string& value) {
    static const char digits[] = "0123456789ABCDEF";
    std::string result;
    for (unsigned char ch : value) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' ||
            ch == '.' || ch == '~') {
            result.push_back(static_cast<char>(ch));
        } else {
            result.push_back('%');
            result.push_back(digits[ch >> 4]);
            result.push_back(digits[ch & 0x0F]);
        }
    }
    return result;
}

bool decodeQueryValue(const std::string& value, std::string& output) {
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '+') {
            output.push_back(' ');
        } else if (value[i] == '%') {
            if (i + 2 >= value.size()) return false;
            auto hex = [](char digit) -> int {
                if (digit >= '0' && digit <= '9') return digit - '0';
                if (digit >= 'a' && digit <= 'f') return digit - 'a' + 10;
                if (digit >= 'A' && digit <= 'F') return digit - 'A' + 10;
                return -1;
            };
            const int high = hex(value[i + 1]);
            const int low = hex(value[i + 2]);
            if (high < 0 || low < 0) return false;
            output.push_back(static_cast<char>((high << 4) | low));
            i += 2;
        } else {
            output.push_back(value[i]);
        }
    }
    return true;
}

std::string queryValue(const std::string& url, const std::string& name) {
    const std::size_t query = url.find('?');
    if (query == std::string::npos) return {};
    std::size_t start = query + 1;
    while (start < url.size()) {
        const std::size_t end = url.find('&', start);
        const std::string pair = url.substr(
            start, end == std::string::npos ? std::string::npos : end - start);
        const std::size_t equals = pair.find('=');
        if (pair.substr(0, equals) == name) {
            std::string decoded;
            const std::string value =
                equals == std::string::npos ? std::string{} : pair.substr(equals + 1);
            return decodeQueryValue(value, decoded) ? decoded : std::string{};
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return {};
}

std::string authorizationUrl(const std::string& redirectUri,
                             const std::string& verifier,
                             const std::string& state) {
    return std::string("https://lichess.org/oauth?response_type=code&client_id=") +
           OAuthClientId + "&redirect_uri=" + urlEncode(redirectUri) +
           "&code_challenge_method=S256&code_challenge=" +
           urlEncode(pkceCodeChallenge(verifier)) + "&scope=board%3Aplay&state=" +
           urlEncode(state);
}

bool secureRandomBytes(std::uint8_t* output, std::size_t count) {
#ifdef CHESS_NX_SWITCH
    if (R_FAILED(csrngInitialize())) return false;
    const Result result = csrngGetRandomBytes(output, count);
    csrngExit();
    return R_SUCCEEDED(result);
#elif defined(_WIN32)
    return BCryptGenRandom(nullptr, output, static_cast<ULONG>(count),
                           BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0;
#else
    std::ifstream randomSource("/dev/urandom", std::ios::binary);
    return randomSource &&
           static_cast<bool>(randomSource.read(
               reinterpret_cast<char*>(output),
               static_cast<std::streamsize>(count)));
#endif
}

bool generateCredentials(std::string& verifier, std::string& state,
                         std::string& error) {
    std::array<std::uint8_t, 32> verifierBytes{};
    std::array<std::uint8_t, 32> stateBytes{};
    if (!secureRandomBytes(verifierBytes.data(), verifierBytes.size()) ||
        !secureRandomBytes(stateBytes.data(), stateBytes.size())) {
        error = "Unable to generate secure Lichess login credentials.";
        return false;
    }
    verifier = base64Url(verifierBytes.data(), verifierBytes.size());
    state = base64Url(stateBytes.data(), stateBytes.size());
    return true;
}

#ifdef CHESS_NX_SWITCH
bool receiveSwitchCallback(const std::string& loginUrl,
                           const std::string& redirectUri,
                           std::string& returnedUrl, std::string& error) {
    WebCommonConfig config{};
    WebCommonReply reply{};
    Result result = webPageCreate(&config, loginUrl.c_str());
    if (R_FAILED(result)) {
        error = "The Nintendo Switch web browser could not be opened.";
        return false;
    }
    webConfigSetCallbackUrl(&config, redirectUri.c_str());
    if (R_FAILED(webConfigSetWhitelist(
        &config,
        "^https://([A-Za-z0-9-]+\\.)*lichess\\.org/.*$\n"
        "^http://localhost/chessnx-callback.*$"))) {
        error = "Could not configure the Lichess login browser.";
        return false;
    }
    if (R_FAILED(webConfigSetPointer(&config, true))) {
        error = "Could not configure the Lichess login browser.";
        return false;
    }
    result = webConfigShow(&config, &reply);
    if (R_FAILED(result)) {
        error = "The Nintendo Switch web browser could not complete login.";
        return false;
    }
    WebExitReason reason = WebExitReason_UnknownE;
    if (R_FAILED(webReplyGetExitReason(&reply, &reason)) ||
        reason != WebExitReason_LastUrl) {
        error = "Lichess login was cancelled or did not return to Chess NX.";
        return false;
    }
    std::size_t outputSize = 0;
    if (R_FAILED(webReplyGetLastUrl(&reply, nullptr, 0, &outputSize)) ||
        outputSize < 2 || outputSize > 2048) {
        error = "Lichess returned an invalid login callback.";
        return false;
    }
    std::vector<char> buffer(outputSize);
    if (R_FAILED(webReplyGetLastUrl(&reply, buffer.data(), buffer.size(),
                                    &outputSize))) {
        error = "Lichess returned an invalid login callback.";
        return false;
    }
    returnedUrl.assign(buffer.data());
    return true;
}
#elif defined(_WIN32)
using SocketHandle = SOCKET;
constexpr SocketHandle InvalidSocket = INVALID_SOCKET;
void closeSocket(SocketHandle socket) { closesocket(socket); }

bool receiveDesktopCallback(const std::string& verifier,
                            const std::string& state,
                            std::string& redirectUri,
                            std::string& returnedUrl, std::string& error) {
    WSADATA winsock{};
    if (WSAStartup(MAKEWORD(2, 2), &winsock) != 0) {
        error = "Unable to start the local Lichess login callback.";
        return false;
    }
    SocketHandle listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener == InvalidSocket) {
        WSACleanup();
        error = "Unable to start the local Lichess login callback.";
        return false;
    }
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    if (bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) ==
            SOCKET_ERROR ||
        listen(listener, 1) == SOCKET_ERROR) {
        closeSocket(listener);
        WSACleanup();
        error = "Unable to listen for the Lichess login callback.";
        return false;
    }
    int addressLength = sizeof(address);
    if (getsockname(listener, reinterpret_cast<sockaddr*>(&address),
                    &addressLength) == SOCKET_ERROR) {
        closeSocket(listener);
        WSACleanup();
        error = "Unable to prepare the Lichess login callback.";
        return false;
    }
    redirectUri = "http://127.0.0.1:" + std::to_string(ntohs(address.sin_port)) +
                  "/chessnx-callback";
    const std::string loginUrl = authorizationUrl(redirectUri, verifier, state);
    if (SDL_OpenURL(loginUrl.c_str()) != 0) {
        closeSocket(listener);
        WSACleanup();
        error = "Unable to open the system browser for Lichess login.";
        return false;
    }

    for (unsigned attempt = 0; attempt < 300; ++attempt) {
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(listener, &readSet);
        timeval timeout{1, 0};
        const int ready = select(0, &readSet, nullptr, nullptr, &timeout);
        if (ready == SOCKET_ERROR) {
            closeSocket(listener);
            WSACleanup();
            error = "The local Lichess login callback failed.";
            return false;
        }
        if (ready == 0) {
            const InputAction action = pollInput();
            if (action == InputAction::Cancel || action == InputAction::Quit) {
                closeSocket(listener);
                WSACleanup();
                error = "Lichess login was cancelled.";
                return false;
            }
            continue;
        }
        SocketHandle client = accept(listener, nullptr, nullptr);
        if (client == InvalidSocket) continue;
        const DWORD receiveTimeoutMs = 5000;
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO,
                   reinterpret_cast<const char*>(&receiveTimeoutMs),
                   sizeof(receiveTimeoutMs));
        char buffer[8192]{};
        const int received = recv(client, buffer, sizeof(buffer) - 1, 0);
        const std::string request(buffer,
            received > 0 ? static_cast<std::size_t>(received) : 0);
        const std::size_t pathStart = request.find(' ');
        const std::size_t pathEnd = pathStart == std::string::npos
            ? std::string::npos : request.find(' ', pathStart + 1);
        const std::string path = pathStart == std::string::npos ||
                                 pathEnd == std::string::npos
            ? std::string{} : request.substr(pathStart + 1,
                                              pathEnd - pathStart - 1);
        if (path.rfind("/chessnx-callback", 0) == 0) {
            returnedUrl = redirectUri + path.substr(
                std::string("/chessnx-callback").size());
            const char response[] =
                "HTTP/1.1 200 OK\r\nContent-Type: text/plain; charset=utf-8\r\n"
                "Connection: close\r\nContent-Length: 43\r\n\r\n"
                "Lichess login received. Return to Chess NX.";
            send(client, response, static_cast<int>(sizeof(response) - 1), 0);
            closeSocket(client);
            closeSocket(listener);
            WSACleanup();
            return true;
        }
        const char notFound[] =
            "HTTP/1.1 404 Not Found\r\nConnection: close\r\nContent-Length: 0\r\n\r\n";
        send(client, notFound, static_cast<int>(sizeof(notFound) - 1), 0);
        closeSocket(client);
    }
    closeSocket(listener);
    WSACleanup();
    error = "Timed out waiting for the Lichess login callback.";
    return false;
}
#else
using SocketHandle = int;
constexpr SocketHandle InvalidSocket = -1;
void closeSocket(SocketHandle socket) { close(socket); }

bool receiveDesktopCallback(const std::string& verifier,
                            const std::string& state,
                            std::string& redirectUri,
                            std::string& returnedUrl, std::string& error) {
    SocketHandle listener = socket(AF_INET, SOCK_STREAM, 0);
    if (listener == InvalidSocket) {
        error = "Unable to start the local Lichess login callback.";
        return false;
    }
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    if (bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0 ||
        listen(listener, 1) < 0) {
        closeSocket(listener);
        error = "Unable to listen for the Lichess login callback.";
        return false;
    }
    socklen_t addressLength = sizeof(address);
    if (getsockname(listener, reinterpret_cast<sockaddr*>(&address),
                    &addressLength) < 0) {
        closeSocket(listener);
        error = "Unable to prepare the Lichess login callback.";
        return false;
    }
    redirectUri = "http://127.0.0.1:" + std::to_string(ntohs(address.sin_port)) +
                  "/chessnx-callback";
    const std::string loginUrl = authorizationUrl(redirectUri, verifier, state);
    if (SDL_OpenURL(loginUrl.c_str()) != 0) {
        closeSocket(listener);
        error = "Unable to open the system browser for Lichess login.";
        return false;
    }

    for (unsigned attempt = 0; attempt < 300; ++attempt) {
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(listener, &readSet);
        timeval timeout{1, 0};
        const int ready = select(listener + 1, &readSet, nullptr, nullptr, &timeout);
        if (ready < 0) {
            closeSocket(listener);
            error = "The local Lichess login callback failed.";
            return false;
        }
        if (ready == 0) {
            const InputAction action = pollInput();
            if (action == InputAction::Cancel || action == InputAction::Quit) {
                closeSocket(listener);
                error = "Lichess login was cancelled.";
                return false;
            }
            continue;
        }
        SocketHandle client = accept(listener, nullptr, nullptr);
        if (client == InvalidSocket) continue;
        timeval receiveTimeout{5, 0};
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &receiveTimeout,
                   sizeof(receiveTimeout));
        char buffer[8192]{};
        const ssize_t received = recv(client, buffer, sizeof(buffer) - 1, 0);
        const std::string request(buffer,
            received > 0 ? static_cast<std::size_t>(received) : 0);
        const std::size_t pathStart = request.find(' ');
        const std::size_t pathEnd = pathStart == std::string::npos
            ? std::string::npos : request.find(' ', pathStart + 1);
        const std::string path = pathStart == std::string::npos ||
                                 pathEnd == std::string::npos
            ? std::string{} : request.substr(pathStart + 1,
                                              pathEnd - pathStart - 1);
        if (path.rfind("/chessnx-callback", 0) == 0) {
            returnedUrl = redirectUri + path.substr(
                std::string("/chessnx-callback").size());
            const char response[] =
                "HTTP/1.1 200 OK\r\nContent-Type: text/plain; charset=utf-8\r\n"
                "Connection: close\r\nContent-Length: 43\r\n\r\n"
                "Lichess login received. Return to Chess NX.";
            send(client, response, sizeof(response) - 1, 0);
            closeSocket(client);
            closeSocket(listener);
            return true;
        }
        const char notFound[] =
            "HTTP/1.1 404 Not Found\r\nConnection: close\r\nContent-Length: 0\r\n\r\n";
        send(client, notFound, sizeof(notFound) - 1, 0);
        closeSocket(client);
    }
    closeSocket(listener);
    error = "Timed out waiting for the Lichess login callback.";
    return false;
}
#endif

}  // namespace

std::string pkceCodeChallenge(const std::string& verifier) {
    const auto digest = sha256(verifier);
    return base64Url(digest.data(), digest.size());
}

bool authorizeWithLichess(std::string& code, std::string& verifier,
                          std::string& redirectUri, std::string& error) {
    std::string state;
    if (!generateCredentials(verifier, state, error)) return false;
#ifdef CHESS_NX_SWITCH
    redirectUri = "http://localhost/chessnx-callback";
    const std::string url = authorizationUrl(redirectUri, verifier, state);
    std::string callback;
    if (!receiveSwitchCallback(url, redirectUri, callback, error)) return false;
#else
    std::string callback;
    if (!receiveDesktopCallback(verifier, state, redirectUri, callback, error)) {
        return false;
    }
#endif
    if (queryValue(callback, "state") != state) {
        error = "Lichess login state did not match; the response was rejected.";
        return false;
    }
    const std::string oauthError = queryValue(callback, "error");
    if (!oauthError.empty()) {
        error = oauthError == "access_denied"
            ? "Lichess login was cancelled."
            : "Lichess authorization failed.";
        return false;
    }
    code = queryValue(callback, "code");
    if (code.empty()) {
        error = "Lichess did not return an authorization code.";
        return false;
    }
    return true;
}

}  // namespace lichess
