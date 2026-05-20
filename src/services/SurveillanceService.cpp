#include "SurveillanceService.h"

#include "../video/VideoSourceWorker.h"

#include <QThread>

namespace diploma::services {

SurveillanceService::SurveillanceService(
    core::AppConfig config,
    std::shared_ptr<storage::PgRepository> repository,
    std::shared_ptr<SnapshotService> snapshotService,
    std::vector<core::FaceProfile> localProfiles,
    QObject* parent)
    : QObject(parent)
    , m_config(std::move(config))
    , m_repository(std::move(repository))
    , m_snapshotService(std::move(snapshotService))
    , m_localProfiles(std::move(localProfiles)) {}

SurveillanceService::~SurveillanceService() {
    stop();
}

void SurveillanceService::start() {
    if (!m_workers.empty()) {
        return;
    }

    for (const auto& source : m_config.sources) {
        if (!source.enabled) {
            continue;
        }

        auto* thread = new QThread{this};
        auto* worker = new video::VideoSourceWorker{
            source,
            m_config.detection,
            m_config.antiSpoofing,
            m_config.ui.refreshIntervalMs,
            m_repository,
            m_snapshotService,
            m_localProfiles};

        worker->moveToThread(thread);

        connect(thread, &QThread::started, worker, &video::VideoSourceWorker::process);
        connect(worker, &video::VideoSourceWorker::frameReady, this, &SurveillanceService::frameReady);
        connect(worker, &video::VideoSourceWorker::cleanFrameReady, this, &SurveillanceService::cleanFrameReady);
        connect(worker, &video::VideoSourceWorker::statusChanged, this, &SurveillanceService::statusChanged);
        connect(worker, &video::VideoSourceWorker::eventRaised, this, &SurveillanceService::eventRaised);
        connect(worker, &video::VideoSourceWorker::finished, thread, &QThread::quit);
        connect(worker, &video::VideoSourceWorker::finished, worker, &QObject::deleteLater);
        connect(thread, &QThread::finished, thread, &QObject::deleteLater);

        thread->start();
        m_workers.push_back({thread, worker});
    }
}

void SurveillanceService::stop() {
    for (auto& handle : m_workers) {
        if (handle.worker != nullptr) {
            handle.worker->stop();
        }
    }

    for (auto& handle : m_workers) {
        if (handle.thread != nullptr) {
            if (!handle.thread->wait(900)) {
                handle.thread->requestInterruption();
                handle.thread->quit();
            }
            if (!handle.thread->wait(600)) {
                handle.thread->terminate();
                handle.thread->wait(600);
            }
        }
    }

    m_workers.clear();
}

void SurveillanceService::reconfigure(core::AppConfig config) {
    stop();
    m_config = std::move(config);
    start();
}

} // namespace diploma::services
