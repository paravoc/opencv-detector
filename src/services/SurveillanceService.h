#pragma once

#include "../core/AppConfig.h"
#include "../core/FaceProfile.h"
#include "../core/RecognitionEvent.h"
#include "../storage/PgRepository.h"

#include <QImage>
#include <QObject>
#include <QString>

#include <memory>
#include <vector>

class QThread;

namespace diploma::video {
class VideoSourceWorker;
}

namespace diploma::services {

class SnapshotService;

class SurveillanceService final : public QObject {
    Q_OBJECT

public:
    SurveillanceService(
        core::AppConfig config,
        std::shared_ptr<storage::PgRepository> repository,
        std::shared_ptr<SnapshotService> snapshotService,
        std::vector<core::FaceProfile> localProfiles,
        QObject* parent = nullptr);
    ~SurveillanceService() override;

    void start();
    void stop();
    void reconfigure(core::AppConfig config);

signals:
    void frameReady(int cameraId, const QImage& frame);
    void cleanFrameReady(int cameraId, const QImage& frame);
    void statusChanged(int cameraId, bool online, const QString& message);
    void eventRaised(const diploma::core::RecognitionEvent& event);

private:
    struct WorkerHandle {
        QThread* thread{nullptr};
        video::VideoSourceWorker* worker{nullptr};
    };

    core::AppConfig m_config;
    std::shared_ptr<storage::PgRepository> m_repository;
    std::shared_ptr<SnapshotService> m_snapshotService;
    std::vector<core::FaceProfile> m_localProfiles;
    std::vector<WorkerHandle> m_workers;
};

} // namespace diploma::services
