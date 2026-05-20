#pragma once

#include "../core/AppConfig.h"
#include "../core/FaceProfile.h"
#include "../core/RecognitionEvent.h"

#include <expected>
#include <optional>
#include <string>
#include <vector>

namespace diploma::storage {

class PgRepository {
public:
    explicit PgRepository(core::DatabaseConfig config);

    std::expected<void, std::string> initialize();
    std::expected<void, std::string> syncProfiles(const std::vector<core::FaceProfile>& profiles);
    std::expected<void, std::string> upsertProfileEmbeddings(
        const std::vector<core::FaceProfile>& profiles);
    std::expected<int, std::string> deleteProfileEmbeddings(
        const std::string& fullName,
        const std::string& profileDirectory);
    std::expected<std::optional<core::FaceMatch>, std::string> findBestMatch(
        const std::vector<float>& embedding,
        double similarityThreshold);
    std::expected<void, std::string> insertEvent(const core::RecognitionEvent& event);
    std::expected<std::vector<core::RecognitionEvent>, std::string> recentEvents(int limit);
    std::expected<int, std::string> profileCount();

private:
    static std::string vectorToPg(const std::vector<float>& embedding);

    core::DatabaseConfig m_config;
};

} // namespace diploma::storage
