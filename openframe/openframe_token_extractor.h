#pragma once

#include <string>
#include <memory>
#include "openframe_encryption_service.h"

class OpenframeTokenExtractor {
public:
    explicit OpenframeTokenExtractor(std::shared_ptr<OpenframeEncryptionService> encryption_service,
                                   const std::string& token_file_path);
    ~OpenframeTokenExtractor() = default;

    // Read the token file: a plain JWT (trailing whitespace ignored) as is, else decrypt the old format
    std::string extractToken();

private:
    std::string token_file_path_;
    std::shared_ptr<OpenframeEncryptionService> encryption_service_;
}; 