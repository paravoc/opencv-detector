#pragma once

#include <QMetaType>

#include <string>

namespace diploma::core {

struct RecognitionEvent {
    std::string occurredAt;
    int cameraId{0};
    std::string cameraName;
    std::string personName;
    std::string department;
    std::string role;
    std::string accessLevel;
    double similarity{0.0};
    bool recognized{false};
    std::string portraitPath;
    std::string snapshotPath;
    std::string message;
};

} // namespace diploma::core

Q_DECLARE_METATYPE(diploma::core::RecognitionEvent)
