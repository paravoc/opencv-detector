#include "PgRepository.h"

#include <libpq-fe.h>

#include <cstdlib>
#include <iomanip>
#include <memory>
#include <sstream>
#include <string_view>

namespace diploma::storage {
namespace {

using ConnectionHandle = std::unique_ptr<PGconn, decltype(&PQfinish)>;
using ResultHandle = std::unique_ptr<PGresult, decltype(&PQclear)>;

std::string trimMessage(std::string message) {
    while (!message.empty() && (message.back() == '\n' || message.back() == '\r')) {
        message.pop_back();
    }
    return message;
}

std::expected<ConnectionHandle, std::string> openConnection(const core::DatabaseConfig& config) {
    const auto port = std::to_string(config.port);

    const char* keywords[] = {
        "host",
        "port",
        "dbname",
        "user",
        "password",
        "sslmode",
        nullptr};

    const char* values[] = {
        config.host.c_str(),
        port.c_str(),
        config.name.c_str(),
        config.user.c_str(),
        config.password.c_str(),
        config.sslmode.c_str(),
        nullptr};

    ConnectionHandle connection{PQconnectdbParams(keywords, values, 0), &PQfinish};
    if (connection == nullptr) {
        return std::unexpected("PostgreSQL connection allocation failed.");
    }

    if (PQstatus(connection.get()) != CONNECTION_OK) {
        return std::unexpected(trimMessage(PQerrorMessage(connection.get())));
    }

    return connection;
}

std::expected<std::string, std::string> quoteLiteral(PGconn* connection, std::string_view value) {
    char* escaped = PQescapeLiteral(connection, value.data(), value.size());
    if (escaped == nullptr) {
        return std::unexpected(trimMessage(PQerrorMessage(connection)));
    }

    std::string quoted{escaped};
    PQfreemem(escaped);
    return quoted;
}

std::expected<ResultHandle, std::string> execSql(
    PGconn* connection,
    const std::string& sql,
    ExecStatusType expectedStatus) {
    ResultHandle result{PQexec(connection, sql.c_str()), &PQclear};
    if (result == nullptr) {
        return std::unexpected("PostgreSQL returned a null result.");
    }

    if (PQresultStatus(result.get()) != expectedStatus) {
        return std::unexpected(trimMessage(PQresultErrorMessage(result.get())));
    }

    return result;
}

std::expected<void, std::string> execCommand(PGconn* connection, const std::string& sql) {
    const auto result = execSql(connection, sql, PGRES_COMMAND_OK);
    if (!result.has_value()) {
        return std::unexpected(result.error());
    }
    return {};
}

std::expected<ResultHandle, std::string> execQuery(PGconn* connection, const std::string& sql) {
    return execSql(connection, sql, PGRES_TUPLES_OK);
}

void rollbackQuietly(PGconn* connection) {
    if (connection == nullptr || PQstatus(connection) != CONNECTION_OK) {
        return;
    }

    ResultHandle rollbackResult{PQexec(connection, "rollback"), &PQclear};
    static_cast<void>(rollbackResult);
}

std::string textAt(const PGresult* result, int row, int column) {
    if (PQgetisnull(result, row, column) != 0) {
        return {};
    }

    const char* value = PQgetvalue(result, row, column);
    return value == nullptr ? std::string{} : std::string{value};
}

bool boolAt(const PGresult* result, int row, int column) {
    const auto value = textAt(result, row, column);
    return value == "t" || value == "true" || value == "1";
}

int commandRowsAffected(PGresult* result) {
    const char* rows = PQcmdTuples(result);
    if (rows == nullptr || rows[0] == '\0') {
        return 0;
    }

    try {
        return std::stoi(rows);
    } catch (...) {
        return 0;
    }
}

} // namespace

PgRepository::PgRepository(core::DatabaseConfig config)
    : m_config(std::move(config)) {}

std::expected<void, std::string> PgRepository::initialize() {
    auto connectionResult = openConnection(m_config);
    if (!connectionResult.has_value()) {
        return std::unexpected("PostgreSQL initialization failed: " + connectionResult.error());
    }

    auto connection = std::move(connectionResult.value());

    if (const auto beginResult = execCommand(connection.get(), "begin"); !beginResult.has_value()) {
        return std::unexpected("PostgreSQL initialization failed: " + beginResult.error());
    }

    const std::string initializationSql =
        "create extension if not exists vector;"
        "drop table if exists person_profiles;"
        "create table person_profiles ("
        " id bigserial primary key,"
        " full_name text not null,"
        " department text not null default '',"
        " role text not null default '',"
        " access_level text not null default '',"
        " card_id text not null default '',"
        " profile_directory text not null default '',"
        " preview_image_path text not null default '',"
        " embedding_source_path text not null default '',"
        " embedding vector(128) not null,"
        " updated_at timestamptz not null default now()"
        ");"
        "create table if not exists recognition_events ("
        " id bigserial primary key,"
        " occurred_at timestamptz not null default now(),"
        " camera_id integer not null,"
        " camera_name text not null,"
        " person_name text not null,"
        " department text not null default '',"
        " role text not null default '',"
        " access_level text not null default '',"
        " similarity double precision not null,"
        " recognized boolean not null,"
        " portrait_path text not null default '',"
        " snapshot_path text not null default '',"
        " message text not null"
        ");"
        "create index if not exists idx_person_profiles_embedding "
        "on person_profiles using ivfflat (embedding vector_cosine_ops) with (lists = 100);"
        "create index if not exists idx_person_profiles_identity "
        "on person_profiles (full_name, profile_directory);"
        "create index if not exists idx_person_profiles_source "
        "on person_profiles (embedding_source_path);"
        "create index if not exists idx_recognition_events_occurred_at "
        "on recognition_events (occurred_at desc);";

    const auto initResult = execCommand(connection.get(), initializationSql);
    if (!initResult.has_value()) {
        rollbackQuietly(connection.get());
        return std::unexpected("PostgreSQL initialization failed: " + initResult.error());
    }

    const auto commitResult = execCommand(connection.get(), "commit");
    if (!commitResult.has_value()) {
        rollbackQuietly(connection.get());
        return std::unexpected("PostgreSQL initialization failed: " + commitResult.error());
    }

    return {};
}

std::expected<void, std::string> PgRepository::syncProfiles(
    const std::vector<core::FaceProfile>& profiles) {
    auto connectionResult = openConnection(m_config);
    if (!connectionResult.has_value()) {
        return std::unexpected("Failed to sync watchlist with PostgreSQL: " + connectionResult.error());
    }

    auto connection = std::move(connectionResult.value());

    if (const auto beginResult = execCommand(connection.get(), "begin"); !beginResult.has_value()) {
        return std::unexpected("Failed to sync watchlist with PostgreSQL: " + beginResult.error());
    }

    if (const auto clearResult = execCommand(connection.get(), "delete from person_profiles");
        !clearResult.has_value()) {
        rollbackQuietly(connection.get());
        return std::unexpected("Failed to sync watchlist with PostgreSQL: " + clearResult.error());
    }

    for (const auto& profile : profiles) {
        const auto fullName = quoteLiteral(connection.get(), profile.fullName);
        const auto department = quoteLiteral(connection.get(), profile.department);
        const auto role = quoteLiteral(connection.get(), profile.role);
        const auto accessLevel = quoteLiteral(connection.get(), profile.accessLevel);
        const auto cardId = quoteLiteral(connection.get(), profile.cardId);
        const auto profileDirectory = quoteLiteral(connection.get(), profile.profileDirectory.string());
        const auto previewImage = quoteLiteral(connection.get(), profile.previewImagePath.string());
        const auto embeddingSource = quoteLiteral(connection.get(), profile.embeddingSourcePath.string());
        const auto embedding = quoteLiteral(connection.get(), vectorToPg(profile.embedding));

        if (!fullName.has_value() || !department.has_value() || !role.has_value()
            || !accessLevel.has_value() || !cardId.has_value() || !profileDirectory.has_value()
            || !previewImage.has_value() || !embeddingSource.has_value() || !embedding.has_value()) {
            rollbackQuietly(connection.get());
            return std::unexpected("Failed to sync watchlist with PostgreSQL: failed to escape values.");
        }

        const std::string sql =
            "insert into person_profiles ("
            " full_name, department, role, access_level, card_id, profile_directory,"
            " preview_image_path, embedding_source_path, embedding"
            ") values ("
            + fullName.value() + ", "
            + department.value() + ", "
            + role.value() + ", "
            + accessLevel.value() + ", "
            + cardId.value() + ", "
            + profileDirectory.value() + ", "
            + previewImage.value() + ", "
            + embeddingSource.value() + ", "
            + embedding.value() + "::vector"
            + ")";

        const auto queryResult = execCommand(connection.get(), sql);
        if (!queryResult.has_value()) {
            rollbackQuietly(connection.get());
            return std::unexpected("Failed to sync watchlist with PostgreSQL: " + queryResult.error());
        }
    }

    const auto commitResult = execCommand(connection.get(), "commit");
    if (!commitResult.has_value()) {
        rollbackQuietly(connection.get());
        return std::unexpected("Failed to sync watchlist with PostgreSQL: " + commitResult.error());
    }

    return {};
}

std::expected<void, std::string> PgRepository::upsertProfileEmbeddings(
    const std::vector<core::FaceProfile>& profiles) {
    if (profiles.empty()) {
        return {};
    }

    auto connectionResult = openConnection(m_config);
    if (!connectionResult.has_value()) {
        return std::unexpected("Failed to update profile embeddings in PostgreSQL: " + connectionResult.error());
    }

    auto connection = std::move(connectionResult.value());

    if (const auto beginResult = execCommand(connection.get(), "begin"); !beginResult.has_value()) {
        return std::unexpected("Failed to update profile embeddings in PostgreSQL: " + beginResult.error());
    }

    const auto identityName = quoteLiteral(connection.get(), profiles.front().fullName);
    const auto identityDirectory =
        quoteLiteral(connection.get(), profiles.front().profileDirectory.string());
    if (!identityName.has_value() || !identityDirectory.has_value()) {
        rollbackQuietly(connection.get());
        return std::unexpected("Failed to update profile embeddings in PostgreSQL: failed to escape identity.");
    }

    const std::string deleteSql =
        "delete from person_profiles where full_name = "
        + identityName.value()
        + " and profile_directory = "
        + identityDirectory.value();
    if (const auto deleteResult = execCommand(connection.get(), deleteSql); !deleteResult.has_value()) {
        rollbackQuietly(connection.get());
        return std::unexpected("Failed to update profile embeddings in PostgreSQL: " + deleteResult.error());
    }

    for (const auto& profile : profiles) {
        const auto fullName = quoteLiteral(connection.get(), profile.fullName);
        const auto department = quoteLiteral(connection.get(), profile.department);
        const auto role = quoteLiteral(connection.get(), profile.role);
        const auto accessLevel = quoteLiteral(connection.get(), profile.accessLevel);
        const auto cardId = quoteLiteral(connection.get(), profile.cardId);
        const auto profileDirectory = quoteLiteral(connection.get(), profile.profileDirectory.string());
        const auto previewImage = quoteLiteral(connection.get(), profile.previewImagePath.string());
        const auto embeddingSource = quoteLiteral(connection.get(), profile.embeddingSourcePath.string());
        const auto embedding = quoteLiteral(connection.get(), vectorToPg(profile.embedding));

        if (!fullName.has_value() || !department.has_value() || !role.has_value()
            || !accessLevel.has_value() || !cardId.has_value() || !profileDirectory.has_value()
            || !previewImage.has_value() || !embeddingSource.has_value() || !embedding.has_value()) {
            rollbackQuietly(connection.get());
            return std::unexpected("Failed to update profile embeddings in PostgreSQL: failed to escape values.");
        }

        const std::string sql =
            "insert into person_profiles ("
            " full_name, department, role, access_level, card_id, profile_directory,"
            " preview_image_path, embedding_source_path, embedding"
            ") values ("
            + fullName.value() + ", "
            + department.value() + ", "
            + role.value() + ", "
            + accessLevel.value() + ", "
            + cardId.value() + ", "
            + profileDirectory.value() + ", "
            + previewImage.value() + ", "
            + embeddingSource.value() + ", "
            + embedding.value() + "::vector"
            + ")";

        const auto queryResult = execCommand(connection.get(), sql);
        if (!queryResult.has_value()) {
            rollbackQuietly(connection.get());
            return std::unexpected("Failed to update profile embeddings in PostgreSQL: " + queryResult.error());
        }
    }

    const auto commitResult = execCommand(connection.get(), "commit");
    if (!commitResult.has_value()) {
        rollbackQuietly(connection.get());
        return std::unexpected("Failed to update profile embeddings in PostgreSQL: " + commitResult.error());
    }

    return {};
}

std::expected<int, std::string> PgRepository::deleteProfileEmbeddings(
    const std::string& fullName,
    const std::string& profileDirectory) {
    auto connectionResult = openConnection(m_config);
    if (!connectionResult.has_value()) {
        return std::unexpected("Failed to delete profile embeddings: " + connectionResult.error());
    }

    auto connection = std::move(connectionResult.value());

    const auto fullNameLiteral = quoteLiteral(connection.get(), fullName);
    const auto profileDirectoryLiteral = quoteLiteral(connection.get(), profileDirectory);
    if (!fullNameLiteral.has_value() || !profileDirectoryLiteral.has_value()) {
        return std::unexpected("Failed to delete profile embeddings: failed to escape values.");
    }

    const std::string sql =
        "delete from person_profiles where "
        "(profile_directory <> '' and profile_directory = "
        + profileDirectoryLiteral.value()
        + ") or (profile_directory = '' and full_name = "
        + fullNameLiteral.value()
        + ")";

    const auto result = execSql(connection.get(), sql, PGRES_COMMAND_OK);
    if (!result.has_value()) {
        return std::unexpected("Failed to delete profile embeddings: " + result.error());
    }

    return commandRowsAffected(result->get());
}

std::expected<std::optional<core::FaceMatch>, std::string> PgRepository::findBestMatch(
    const std::vector<float>& embedding,
    double similarityThreshold) {
    constexpr double kAmbiguousMatchMargin = 0.06;
    constexpr double kRivalToleranceBelowThreshold = 0.03;

    if (embedding.empty()) {
        return std::optional<core::FaceMatch>{};
    }

    auto connectionResult = openConnection(m_config);
    if (!connectionResult.has_value()) {
        return std::unexpected("PostgreSQL pgvector search failed: " + connectionResult.error());
    }

    auto connection = std::move(connectionResult.value());
    const auto embeddingLiteral = quoteLiteral(connection.get(), vectorToPg(embedding));
    if (!embeddingLiteral.has_value()) {
        return std::unexpected("PostgreSQL pgvector search failed: " + embeddingLiteral.error());
    }

    const auto query =
        "select full_name, department, role, access_level, card_id, preview_image_path, "
        "       profile_directory, embedding_source_path, "
        "       1 - (embedding <=> " + embeddingLiteral.value() + "::vector) as similarity "
        "from person_profiles "
        "order by embedding <=> " + embeddingLiteral.value() + "::vector "
        "limit 5";

    const auto result = execQuery(connection.get(), query);
    if (!result.has_value()) {
        return std::unexpected("PostgreSQL pgvector search failed: " + result.error());
    }

    if (PQntuples(result->get()) == 0) {
        return std::optional<core::FaceMatch>{};
    }

    const auto bestSimilarity = std::stod(textAt(result->get(), 0, 8));
    if (bestSimilarity < similarityThreshold) {
        return std::optional<core::FaceMatch>{};
    }

    const auto bestName = textAt(result->get(), 0, 0);
    const auto bestDirectory = textAt(result->get(), 0, 6);
    const auto bestIdentity = bestDirectory.empty() ? bestName : bestDirectory;
    const auto rivalFloor = similarityThreshold - kRivalToleranceBelowThreshold;

    for (int row = 1; row < PQntuples(result->get()); ++row) {
        const auto rivalName = textAt(result->get(), row, 0);
        const auto rivalDirectory = textAt(result->get(), row, 6);
        const auto rivalIdentity = rivalDirectory.empty() ? rivalName : rivalDirectory;
        if (rivalIdentity == bestIdentity) {
            continue;
        }

        const auto rivalSimilarity = std::stod(textAt(result->get(), row, 8));
        const bool rivalIsTooClose =
            rivalSimilarity >= rivalFloor
            && bestSimilarity - rivalSimilarity < kAmbiguousMatchMargin;
        if (rivalIsTooClose) {
            return std::optional<core::FaceMatch>{};
        }
    }

    core::FaceMatch match;
    match.profile.fullName = textAt(result->get(), 0, 0);
    match.profile.department = textAt(result->get(), 0, 1);
    match.profile.role = textAt(result->get(), 0, 2);
    match.profile.accessLevel = textAt(result->get(), 0, 3);
    match.profile.cardId = textAt(result->get(), 0, 4);
    match.profile.previewImagePath = textAt(result->get(), 0, 5);
    match.profile.profileDirectory = textAt(result->get(), 0, 6);
    match.profile.embeddingSourcePath = textAt(result->get(), 0, 7);
    match.similarity = bestSimilarity;
    return std::optional<core::FaceMatch>{match};
}

std::expected<void, std::string> PgRepository::insertEvent(const core::RecognitionEvent& event) {
    auto connectionResult = openConnection(m_config);
    if (!connectionResult.has_value()) {
        return std::unexpected("Failed to insert recognition event: " + connectionResult.error());
    }

    auto connection = std::move(connectionResult.value());

    const auto occurredAt = quoteLiteral(connection.get(), event.occurredAt);
    const auto cameraName = quoteLiteral(connection.get(), event.cameraName);
    const auto personName = quoteLiteral(connection.get(), event.personName);
    const auto department = quoteLiteral(connection.get(), event.department);
    const auto role = quoteLiteral(connection.get(), event.role);
    const auto accessLevel = quoteLiteral(connection.get(), event.accessLevel);
    const auto portraitPath = quoteLiteral(connection.get(), event.portraitPath);
    const auto snapshotPath = quoteLiteral(connection.get(), event.snapshotPath);
    const auto message = quoteLiteral(connection.get(), event.message);

    if (!occurredAt.has_value() || !cameraName.has_value() || !personName.has_value()
        || !department.has_value() || !role.has_value() || !accessLevel.has_value()
        || !portraitPath.has_value() || !snapshotPath.has_value() || !message.has_value()) {
        return std::unexpected("Failed to insert recognition event: failed to escape values.");
    }

    const auto similarity = std::to_string(event.similarity);
    const auto recognized = event.recognized ? "true" : "false";

    const std::string sql =
        "insert into recognition_events ("
        " occurred_at, camera_id, camera_name, person_name, department, role, access_level,"
        " similarity, recognized, portrait_path, snapshot_path, message"
        ") values ("
        + occurredAt.value() + "::timestamptz, "
        + std::to_string(event.cameraId) + ", "
        + cameraName.value() + ", "
        + personName.value() + ", "
        + department.value() + ", "
        + role.value() + ", "
        + accessLevel.value() + ", "
        + similarity + ", "
        + recognized + ", "
        + portraitPath.value() + ", "
        + snapshotPath.value() + ", "
        + message.value()
        + ")";

    const auto result = execCommand(connection.get(), sql);
    if (!result.has_value()) {
        return std::unexpected("Failed to insert recognition event: " + result.error());
    }

    return {};
}

std::expected<std::vector<core::RecognitionEvent>, std::string> PgRepository::recentEvents(int limit) {
    auto connectionResult = openConnection(m_config);
    if (!connectionResult.has_value()) {
        return std::unexpected("Failed to load recent events: " + connectionResult.error());
    }

    auto connection = std::move(connectionResult.value());
    const auto query =
        "select occurred_at::text, camera_id, camera_name, person_name, department, role,"
        " access_level, similarity, recognized, portrait_path, snapshot_path, message "
        "from recognition_events "
        "order by occurred_at desc "
        "limit " + std::to_string(limit);

    const auto result = execQuery(connection.get(), query);
    if (!result.has_value()) {
        return std::unexpected("Failed to load recent events: " + result.error());
    }

    const auto rowCount = PQntuples(result->get());
    std::vector<core::RecognitionEvent> events;
    events.reserve(static_cast<std::size_t>(rowCount));

    for (int row = 0; row < rowCount; ++row) {
        core::RecognitionEvent event;
        event.occurredAt = textAt(result->get(), row, 0);
        event.cameraId = std::stoi(textAt(result->get(), row, 1));
        event.cameraName = textAt(result->get(), row, 2);
        event.personName = textAt(result->get(), row, 3);
        event.department = textAt(result->get(), row, 4);
        event.role = textAt(result->get(), row, 5);
        event.accessLevel = textAt(result->get(), row, 6);
        event.similarity = std::stod(textAt(result->get(), row, 7));
        event.recognized = boolAt(result->get(), row, 8);
        event.portraitPath = textAt(result->get(), row, 9);
        event.snapshotPath = textAt(result->get(), row, 10);
        event.message = textAt(result->get(), row, 11);
        events.push_back(std::move(event));
    }

    return events;
}

std::expected<int, std::string> PgRepository::profileCount() {
    auto connectionResult = openConnection(m_config);
    if (!connectionResult.has_value()) {
        return std::unexpected("Failed to count profiles: " + connectionResult.error());
    }

    auto connection = std::move(connectionResult.value());
    const auto result = execQuery(
        connection.get(),
        "select count(distinct coalesce(nullif(profile_directory, ''), full_name)) "
        "from person_profiles");
    if (!result.has_value()) {
        return std::unexpected("Failed to count profiles: " + result.error());
    }

    if (PQntuples(result->get()) == 0) {
        return 0;
    }

    return std::stoi(textAt(result->get(), 0, 0));
}

std::string PgRepository::vectorToPg(const std::vector<float>& embedding) {
    std::ostringstream stream;
    stream << "[";
    for (std::size_t index = 0; index < embedding.size(); ++index) {
        if (index > 0) {
            stream << ", ";
        }
        stream << std::fixed << std::setprecision(6) << embedding[index];
    }
    stream << "]";
    return stream.str();
}

} // namespace diploma::storage
