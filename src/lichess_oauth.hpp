#pragma once

#include <string>

namespace lichess {

std::string pkceCodeChallenge(const std::string& verifier);
bool authorizeWithLichess(std::string& code, std::string& verifier,
                          std::string& redirectUri, std::string& error);

}  // namespace lichess
