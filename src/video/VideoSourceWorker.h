#pragma once

#include "../core/AppConfig.h"
#include "../core/FaceProfile.h"
#include "../core/RecognitionEvent.h"
#include "../services/SnapshotService.h"
#include "../storage/PgRepository.h"

#include <QImage>
#include <QObject>
#include <QString>
#include <QByteArray>

#include <atomic>
#include <chrono>
#include <memory>
#include <opencv2/core.hpp>
#include <opencv2/videoio.hpp>
#include <string>
#include <unordered_map>

namespace diploma::recognition {
class AntiSpoofingAnalyzer;
struct Detection;
class FaceDetector;
}

namespace diploma::video {

class VideoSourceWorker final : public QObject {
    Q_OBJECT

public:
    VideoSourceWorker(
        core::VideoSourceConfig source,
        core::DetectionConfig detectionConfig,
        core::AntiSpoofingConfig antiSpoofingConfig,
        int refreshDelayMs,
        std::shared_ptr<storage::PgRepository> repository,
        std::shared_ptr<services::SnapshotService> snapshotService,
        std::vector<core::FaceProfile> localProfiles,
        QObject* parent = nullptr);
    ~VideoSourceWorker() override;

public slots:
    void process();
    void stop();

signals:
    void frameReady(int cameraId, const QImage& frame);
    void cleanFrameReady(int cameraId, const QImage& frame);
    void statusChanged(int cameraId, bool online, const QString& message);
    void eventRaised(const diploma::core::RecognitionEvent& event);
    void finished();

private:
    bool tryOpenCapture(cv::VideoCapture& capture) const;
    bool tryOpenCameraCapture(cv::VideoCapture& capture, int cameraIndex) const;
    void processHttpStream(recognition::FaceDetector& detector, bool detectorReady);
    void handleFrame(cv::Mat& frame, recognition::FaceDetector& detector, bool detectorReady);
    static void configureOpenedCapture(cv::VideoCapture& capture);
    void processFrame(cv::Mat& frame, recognition::FaceDetector& detector);
    void updateFaceObservation(const recognition::Detection& detection);
    void resetFaceObservation();
    [[nodiscard]] double faceObservationProgress() const;
    [[nodiscard]] bool faceObservationReady() const;
    void recognizeObservedFace(cv::Mat& frame);
    void drawDetectionOverlays(cv::Mat& frame, const std::vector<recognition::Detection>& detections) const;
    bool shouldRaiseEvent(const std::string& key);
    bool shouldRaiseUnknownEvent(const cv::Rect& boundingBox);
    static QImage toImage(const cv::Mat& frame);
    static std::string nowAsText();

    core::VideoSourceConfig m_source;
    core::DetectionConfig m_detectionConfig;
    int m_refreshDelayMs{33};
    std::shared_ptr<storage::PgRepository> m_repository;
    std::shared_ptr<services::SnapshotService> m_snapshotService;
    std::vector<core::FaceProfile> m_localProfiles;
    std::atomic<bool> m_running{false};
    int m_frameCounter{0};

    struct FaceObservationState {
        bool active{false};
        bool recognitionCompleted{false};
        bool recognized{false};
        cv::Rect boundingBox;
        cv::Mat faceImage;
        cv::Mat recognizerBox;
        std::string displayName{"Analyzing"};
        double similarity{0.0};
        bool spoofSuspected{false};
        double liveScore{0.0};
        double spoofScore{0.0};
        std::chrono::steady_clock::time_point firstSeenAt{};
        std::chrono::steady_clock::time_point lastSeenAt{};
        int consecutiveFrames{0};
    };

    FaceObservationState m_faceObservation;
    std::unique_ptr<recognition::AntiSpoofingAnalyzer> m_antiSpoofingAnalyzer;
    std::unordered_map<std::string, std::chrono::steady_clock::time_point> m_lastEvents;
    cv::Rect m_lastUnknownBoundingBox;
    int m_unknownConsecutiveDetections{0};
    std::chrono::steady_clock::time_point m_lastUnknownSeenAt{};
};

} // namespace diploma::video
