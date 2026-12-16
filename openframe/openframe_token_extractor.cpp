#include "openframe_token_extractor.h"
#include <fstream>
#include <iterator>
#include <stdexcept>

// True when the file is exactly a JWT: three non-empty base64url parts joined by dots.
static bool isPlainJwt(const std::string& data) {
    size_t parts = 1;
    size_t part_len = 0;
    for (char c : data) {
        if (c == '.') {
            if (part_len == 0) {
                return false;
            }
            ++parts;
            part_len = 0;
        } else if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_') {
            ++part_len;
        } else {
            return false;
        }
    }
    return parts == 3 && part_len > 0;
}

OpenframeTokenExtractor::OpenframeTokenExtractor(std::shared_ptr<OpenframeEncryptionService> encryption_service,
                                               const std::string& token_file_path)
    : encryption_service_(encryption_service), token_file_path_(token_file_path) {
    if (!encryption_service_) {
        throw std::runtime_error("Encryption service cannot be null");
    }
    if (token_file_path_.empty()) {
        throw std::runtime_error("Token file path cannot be empty");
    }
}

std::string OpenframeTokenExtractor::extractToken() {
    // Open the token file
    std::ifstream token_file(token_file_path_);
    if (!token_file.is_open()) {
        throw std::runtime_error("Failed to open token file at: " + token_file_path_);
    }

    std::string contents((std::istreambuf_iterator<char>(token_file)), std::istreambuf_iterator<char>());
    token_file.close();

    std::string trimmed = contents.substr(0, contents.find_last_not_of(" \t\r\n") + 1);
    if (isPlainJwt(trimmed)) {
        return trimmed;
    }

    // Old encrypted format: its first line
    std::string encrypted_token = contents.substr(0, contents.find('\n'));
    if (encrypted_token.empty()) {
        throw std::runtime_error("Token file is empty");
    }

    try {
        // Decrypt the token using the encryption service
        return encryption_service_->decrypt(encrypted_token);
    } catch (const std::exception& e) {
        throw std::runtime_error("Failed to decrypt token: " + std::string(e.what()));
    }
} 