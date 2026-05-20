#include "VideoSourceWorker.h"

#include "../recognition/AntiSpoofingAnalyzer.h"
#include "../recognition/FaceDetector.h"
#include "../recognition/SimpleFaceRecognizer.h"

#include <QProcess>
#include <QStandardPaths>
#include <QThread>
#include <QUrl>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/videoio.hpp>
#include <optional>
#include <sstream>
#include <thread>
#include <vector>

namespace diploma::video {
namespace {

QString toQString(const std::string& text) {
    return QString::fromStdString(text);
}

bool probeCapture(cv::VideoCapture& capture) {
    if (!capture.isOpened()) {
        return false;
    }

    cv::Mat probeFrame;
    if (!capture.read(probeFrame) || probeFrame.empty()) {
        capture.release();
        return false;
    }

    return true;
}

void configureNetworkCapture(cv::VideoCapture& capture) {
    capture.set(cv::CAP_PROP_BUFFERSIZE, 1);
    capture.set(cv::CAP_PROP_FRAME_WIDTH, 1280);
    capture.set(cv::CAP_PROP_FRAME_HEIGHT, 720);
    capture.set(cv::CAP_PROP_FPS, 30);
}

bool tryOpenNetworkCapture(cv::VideoCapture& capture, const std::string& url) {
    const int backends[] = {
        cv::CAP_FFMPEG,
        cv::CAP_ANY
    };

    for (const auto backend : backends) {
        const bool opened = backend == cv::CAP_ANY
            ? capture.open(url)
            : capture.open(url, backend);

        if (!opened) {
            continue;
        }

        configureNetworkCapture(capture);
        if (probeCapture(capture)) {
            return true;
        }
    }

    return false;
}

bool extractNextJpegFrame(QByteArray& buffer, QByteArray& jpegFrame) {
    static constexpr std::array<char, 2> kJpegStartMarker{
        static_cast<char>(0xFF),
        static_cast<char>(0xD8)};
    static constexpr std::array<char, 2> kJpegEndMarker{
        static_cast<char>(0xFF),
        static_cast<char>(0xD9)};

    const QByteArray startMarker{kJpegStartMarker.data(), static_cast<qsizetype>(kJpegStartMarker.size())};
    const QByteArray endMarker{kJpegEndMarker.data(), static_cast<qsizetype>(kJpegEndMarker.size())};

    const auto startIndex = buffer.indexOf(startMarker);
    if (startIndex < 0) {
        constexpr qsizetype kBufferLimit = 512 * 1024;
        if (buffer.size() > kBufferLimit) {
            buffer = buffer.right(64 * 1024);
        }
        return false;
    }

    if (startIndex > 0) {
        buffer.remove(0, startIndex);
    }

    const auto endIndex = buffer.indexOf(endMarker, 2);
    if (endIndex < 0) {
        return false;
    }

    const auto frameSize = endIndex + static_cast<qsizetype>(endMarker.size());
    jpegFrame = buffer.left(frameSize);
    buffer.remove(0, frameSize);
    return true;
}

QString authUserName(const core::VideoSourceConfig& source, const QUrl& url) {
    if (!source.connection.username.empty()) {
        return QString::fromStdString(source.connection.username);
    }
    return url.userName();
}

QString authPassword(const core::VideoSourceConfig& source, const QUrl& url) {
    if (!source.connection.password.empty()) {
        return QString::fromStdString(source.connection.password);
    }
    return url.password();
}

QString resolveCurlExecutable() {
    const QStringList candidates{
        "curl.exe",
        "curl",
        "C:/Windows/System32/curl.exe"
    };

    for (const auto& candidate : candidates) {
        const auto resolved = QStandardPaths::findExecutable(candidate);
        if (!resolved.isEmpty()) {
            return resolved;
        }
    }

    return {};
}

void trimBacklog(QByteArray& buffer) {
    constexpr qsizetype kBacklogLimit = 2 * 1024 * 1024;
    constexpr qsizetype kRetainedTail = 256 * 1024;
    if (buffer.size() > kBacklogLimit) {
        buffer = buffer.right(kRetainedTail);
    }
}

double intersectionOverUnion(const cv::Rect& left, const cv::Rect& right) {
    const auto intersection = left & right;
    if (intersection.empty()) {
        return 0.0;
    }

    const double intersectionArea = static_cast<double>(intersection.area());
    const double unionArea =
        static_cast<double>(left.area()) + static_cast<double>(right.area()) - intersectionArea;
    if (unionArea <= 0.0) {
        return 0.0;
    }

    return intersectionArea / unionArea;
}

double centerDistance(const cv::Rect& left, const cv::Rect& right) {
    const cv::Point2d leftCenter{
        static_cast<double>(left.x) + static_cast<double>(left.width) / 2.0,
        static_cast<double>(left.y) + static_cast<double>(left.height) / 2.0};
    const cv::Point2d rightCenter{
        static_cast<double>(right.x) + static_cast<double>(right.width) / 2.0,
        static_cast<double>(right.y) + static_cast<double>(right.height) / 2.0};

    const double dx = leftCenter.x - rightCenter.x;
    const double dy = leftCenter.y - rightCenter.y;
    return std::sqrt(dx * dx + dy * dy);
}

cv::Rect smoothRect(const cv::Rect& previous, const cv::Rect& current) {
    constexpr double kPreviousWeight = 0.65;
    constexpr double kCurrentWeight = 1.0 - kPreviousWeight;

    return {
        static_cast<int>(std::lround(previous.x * kPreviousWeight + current.x * kCurrentWeight)),
        static_cast<int>(std::lround(previous.y * kPreviousWeight + current.y * kCurrentWeight)),
        static_cast<int>(std::lround(previous.width * kPreviousWeight + current.width * kCurrentWeight)),
        static_cast<int>(std::lround(previous.height * kPreviousWeight + current.height * kCurrentWeight))};
}

bool isSameObservedFace(
    const cv::Rect& previous,
    const cv::Rect& current,
    std::chrono::milliseconds elapsedSinceLastSeen) {
    if (previous.empty() || current.empty() || elapsedSinceLastSeen.count() > 500) {
        return false;
    }

    if (intersectionOverUnion(previous, current) >= 0.18) {
        return true;
    }

    const double distance = centerDistance(previous, current);
    const double allowedDistance =
        static_cast<double>(std::max(previous.width, previous.height)) * 0.45;
    return distance <= allowedDistance;
}

int stableFaceDurationMs(const core::DetectionConfig& config) {
    return std::max(250, static_cast<int>(std::lround(config.stableFaceSeconds * 1000.0)));
}

std::string progressLabel(double progress) {
    const auto percent = static_cast<int>(std::lround(std::clamp(progress, 0.0, 1.0) * 100.0));
    return "Analyzing " + std::to_string(percent) + "%";
}

double cosineSimilarity(const std::vector<float>& left, const std::vector<float>& right) {
    if (left.empty() || left.size() != right.size()) {
        return -1.0;
    }

    double dot = 0.0;
    double leftNorm = 0.0;
    double rightNorm = 0.0;
    for (std::size_t index = 0; index < left.size(); ++index) {
        dot += static_cast<double>(left[index]) * static_cast<double>(right[index]);
        leftNorm += static_cast<double>(left[index]) * static_cast<double>(left[index]);
        rightNorm += static_cast<double>(right[index]) * static_cast<double>(right[index]);
    }

    if (leftNorm <= 0.0 || rightNorm <= 0.0) {
        return -1.0;
    }

    return dot / std::sqrt(leftNorm * rightNorm);
}

std::optional<core::FaceMatch> findLocalBestMatch(
    const std::vector<core::FaceProfile>& profiles,
    const std::vector<float>& embedding,
    double threshold,
    std::string& warning) {
    constexpr double kAmbiguousMatchMargin = 0.06;

    std::vector<core::FaceMatch> candidates;
    candidates.reserve(profiles.size());
    for (const auto& profile : profiles) {
        const double similarity = cosineSimilarity(embedding, profile.embedding);
        if (similarity < threshold) {
            continue;
        }

        candidates.push_back(core::FaceMatch{profile, similarity});
    }

    if (candidates.empty()) {
        return std::nullopt;
    }

    std::ranges::sort(
        candidates,
        [](const auto& left, const auto& right) {
            return left.similarity > right.similarity;
        });

    if (candidates.size() > 1) {
        const bool samePerson =
            candidates[0].profile.fullName == candidates[1].profile.fullName
            && candidates[0].profile.profileDirectory == candidates[1].profile.profileDirectory;
        if (!samePerson
            && candidates[0].similarity - candidates[1].similarity < kAmbiguousMatchMargin) {
            warning = "local matching ambiguous; top candidates are too close";
            return std::nullopt;
        }
    }

    return candidates.front();
}

void drawLabel(
    cv::Mat& frame,
    const cv::Rect& box,
    const std::string& label,
    const cv::Scalar& color) {
    const double fontScale = 0.62;
    const int thickness = 2;
    const cv::Point origin{box.x, std::max(22, box.y - 8)};

    cv::putText(
        frame,
        label,
        origin,
        cv::FONT_HERSHEY_SIMPLEX,
        fontScale,
        cv::Scalar(0, 0, 0),
        thickness + 2,
        cv::LINE_AA);
    cv::putText(
        frame,
        label,
        origin,
        cv::FONT_HERSHEY_SIMPLEX,
        fontScale,
        color,
        thickness,
        cv::LINE_AA);
}

void drawProgressBar(
    cv::Mat& frame,
    const cv::Rect& box,
    double progress,
    const cv::Scalar& color) {
    constexpr int kBarHeight = 7;
    constexpr int kBarPadding = 2;
    const int y = std::min(frame.rows - kBarHeight - 1, box.y + box.height + 6);
    if (y < 0 || box.width <= 0) {
        return;
    }

    const cv::Rect background{
        std::max(0, box.x),
        y,
        std::min(box.width, frame.cols - std::max(0, box.x)),
        kBarHeight};
    if (background.width <= 0 || background.height <= 0) {
        return;
    }

    cv::rectangle(frame, background, cv::Scalar(18, 28, 38), cv::FILLED);
    cv::rectangle(frame, background, color, 1);

    const int fillWidth = std::max(
        0,
        static_cast<int>(std::lround((background.width - kBarPadding * 2)
            * std::clamp(progress, 0.0, 1.0))));
    if (fillWidth <= 0) {
        return;
    }

    const cv::Rect fill{
        background.x + kBarPadding,
        background.y + kBarPadding,
        fillWidth,
        std::max(1, background.height - kBarPadding * 2)};
    cv::rectangle(frame, fill, color, cv::FILLED);
}

} // namespace

VideoSourceWorker::VideoSourceWorker(
    core::VideoSourceConfig source,
    core::DetectionConfig detectionConfig,
    core::AntiSpoofingConfig antiSpoofingConfig,
    int refreshDelayMs,
    std::shared_ptr<storage::PgRepository> repository,
    std::shared_ptr<services::SnapshotService> snapshotService,
    std::vector<core::FaceProfile> localProfiles,
    QObject* parent)
    : QObject(parent)
    , m_source(std::move(source))
    , m_detectionConfig(std::move(detectionConfig))
    , m_refreshDelayMs(refreshDelayMs)
    , m_repository(std::move(repository))
    , m_snapshotService(std::move(snapshotService))
    , m_localProfiles(std::move(localProfiles))
    , m_antiSpoofingAnalyzer(
          std::make_unique<recognition::AntiSpoofingAnalyzer>(std::move(antiSpoofingConfig))) {}

VideoSourceWorker::~VideoSourceWorker() = default;

void VideoSourceWorker::process() {
    m_running.store(true);

    recognition::FaceDetector detector;
    bool detectorReady = false;

    try {
        const auto detectorResult = detector.load(m_detectionConfig.cascadePath);
        detectorReady = detectorResult.has_value();

        if (!detectorReady) {
            emit statusChanged(
                m_source.id,
                false,
                toQString("Detector unavailable: " + detectorResult.error()));
        }
    } catch (const std::exception& exception) {
        emit statusChanged(
            m_source.id,
            false,
            toQString("Detector warning: " + std::string{exception.what()}));
    } catch (...) {
        emit statusChanged(m_source.id, false, "Detector warning: unknown initialization error");
    }

    if (m_antiSpoofingAnalyzer && m_antiSpoofingAnalyzer->enabled()) {
        const auto antiSpoofingResult = m_antiSpoofingAnalyzer->load();
        if (!antiSpoofingResult.has_value()) {
            emit statusChanged(
                m_source.id,
                true,
                toQString("Anti-spoofing warning: " + antiSpoofingResult.error()));
        }
    }

    if (m_source.kind == core::SourceKind::Http) {
        processHttpStream(detector, detectorReady);
        m_running.store(false);
        emit finished();
        return;
    }

    cv::VideoCapture capture;
    const auto refreshDelayMs = static_cast<unsigned long>(std::max(10, m_refreshDelayMs));

    while (m_running.load()) {
        try {
            if (!capture.isOpened()) {
                const bool online = tryOpenCapture(capture);
                emit statusChanged(
                    m_source.id,
                    online,
                    online ? "LIVE" : "OFFLINE: camera or source unavailable");

                if (!online) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1000));
                    continue;
                }
            }

            cv::Mat frame;
            capture >> frame;

            if (frame.empty()) {
                capture.release();
                emit statusChanged(m_source.id, false, "RECONNECTING");
                std::this_thread::sleep_for(std::chrono::milliseconds(400));
                continue;
            }

            handleFrame(frame, detector, detectorReady);
            QThread::msleep(refreshDelayMs);
        } catch (const std::exception& exception) {
            capture.release();
            emit statusChanged(
                m_source.id,
                false,
                toQString("Processing warning: " + std::string{exception.what()}));
            std::this_thread::sleep_for(std::chrono::milliseconds(350));
        } catch (...) {
            capture.release();
            emit statusChanged(m_source.id, false, "Processing warning: unknown runtime error");
            std::this_thread::sleep_for(std::chrono::milliseconds(350));
        }
    }

    if (capture.isOpened()) {
        capture.release();
    }

    m_running.store(false);
    emit finished();
}

void VideoSourceWorker::stop() {
    m_running.store(false);
}

bool VideoSourceWorker::tryOpenCapture(cv::VideoCapture& capture) const {
    try {
        const auto sourceValue = m_source.resolvedValue();

        if (m_source.kind == core::SourceKind::CameraIndex) {
            int cameraIndex = 0;
            try {
                cameraIndex = std::stoi(sourceValue);
            } catch (...) {
                cameraIndex = 0;
            }

            return tryOpenCameraCapture(capture, cameraIndex);
        }

        if (m_source.kind == core::SourceKind::VideoFile) {
            return capture.open(sourceValue);
        }

        if (m_source.kind == core::SourceKind::Http || m_source.kind == core::SourceKind::Rtsp) {
            return tryOpenNetworkCapture(capture, sourceValue);
        }

        return capture.open(sourceValue);
    } catch (...) {
        return false;
    }
}

bool VideoSourceWorker::tryOpenCameraCapture(cv::VideoCapture& capture, int cameraIndex) const {
#ifdef _WIN32
    const int backends[] = {
        cv::CAP_MSMF,
        cv::CAP_DSHOW,
        cv::CAP_ANY
    };
#else
    const int backends[] = {
        cv::CAP_ANY
    };
#endif

    for (const auto backend : backends) {
        const bool opened = backend == cv::CAP_ANY
            ? capture.open(cameraIndex)
            : capture.open(cameraIndex, backend);

        if (!opened) {
            continue;
        }

        configureOpenedCapture(capture);
        if (probeCapture(capture)) {
            return true;
        }
    }

    return false;
}

void VideoSourceWorker::processHttpStream(recognition::FaceDetector& detector, bool detectorReady) {
    const auto sourceUrl = QString::fromStdString(m_source.resolvedValue());
    QUrl url{sourceUrl};
    if (!url.isValid() || url.scheme().isEmpty() || url.host().isEmpty()) {
        emit statusChanged(m_source.id, false, "OFFLINE: invalid HTTP camera URL");
        return;
    }

    const auto curlExecutable = resolveCurlExecutable();
    if (curlExecutable.isEmpty()) {
        emit statusChanged(m_source.id, false, "OFFLINE: curl.exe not found on system");
        return;
    }

    const auto userName = authUserName(m_source, url);
    const auto password = authPassword(m_source, url);

    const auto refreshInterval = std::chrono::milliseconds(std::max(10, m_refreshDelayMs));
    auto lastFrameAt = std::chrono::steady_clock::time_point::min();

    while (m_running.load()) {
        QByteArray streamBuffer;
        QByteArray errorBuffer;
        QString failureMessage = "OFFLINE: HTTP MJPEG stream unavailable";
        bool sawFrame = false;

        QProcess curlProcess;
        curlProcess.setProgram(curlExecutable);

        QStringList arguments{
            "--silent",
            "--show-error",
            "--location",
            "--no-buffer",
            "--http1.1",
            "--header",
            "Accept: multipart/x-mixed-replace, image/jpeg;q=0.9, */*;q=0.8"
        };

        if (!userName.isEmpty()) {
            arguments << "--anyauth"
                      << "--user"
                      << (userName + ":" + password);
        }

        arguments << url.toString(QUrl::FullyEncoded);
        curlProcess.setArguments(arguments);
        curlProcess.start();

        emit statusChanged(m_source.id, false, "CONNECTING HTTP MJPEG");

        if (!curlProcess.waitForStarted(5000)) {
            emit statusChanged(m_source.id, false, "OFFLINE: curl failed to start");
            std::this_thread::sleep_for(std::chrono::milliseconds(700));
            continue;
        }

        const auto connectDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(8);
        while (m_running.load() && curlProcess.state() != QProcess::NotRunning) {
            curlProcess.waitForReadyRead(200);

            streamBuffer += curlProcess.readAllStandardOutput();
            errorBuffer += curlProcess.readAllStandardError();
            trimBacklog(streamBuffer);

            QByteArray latestJpegFrame;
            QByteArray jpegFrame;
            while (extractNextJpegFrame(streamBuffer, jpegFrame)) {
                latestJpegFrame = std::move(jpegFrame);
                jpegFrame.clear();
            }

            if (!latestJpegFrame.isEmpty()) {
                std::vector<unsigned char> encoded(
                    reinterpret_cast<const unsigned char*>(latestJpegFrame.constData()),
                    reinterpret_cast<const unsigned char*>(latestJpegFrame.constData()) + latestJpegFrame.size());

                cv::Mat frame = cv::imdecode(encoded, cv::IMREAD_COLOR);
                if (!frame.empty()) {
                    const auto now = std::chrono::steady_clock::now();
                    if (lastFrameAt == std::chrono::steady_clock::time_point::min()
                        || now - lastFrameAt >= refreshInterval) {
                        lastFrameAt = now;
                        sawFrame = true;
                        emit statusChanged(m_source.id, true, "LIVE (HTTP MJPEG)");
                        handleFrame(frame, detector, detectorReady);
                    }
                }
            }

            if (!sawFrame && std::chrono::steady_clock::now() > connectDeadline) {
                failureMessage = errorBuffer.isEmpty()
                    ? "OFFLINE: HTTP MJPEG timeout"
                    : "OFFLINE: " + QString::fromUtf8(errorBuffer).trimmed();
                break;
            }
        }

        if (curlProcess.state() != QProcess::NotRunning) {
            curlProcess.kill();
            curlProcess.waitForFinished(2000);
        }

        errorBuffer += curlProcess.readAllStandardError();

        if (!m_running.load()) {
            break;
        }

        if (sawFrame) {
            failureMessage = "RECONNECTING HTTP MJPEG";
        } else if (!errorBuffer.isEmpty()) {
            failureMessage = "OFFLINE: " + QString::fromUtf8(errorBuffer).trimmed();
        }

        emit statusChanged(m_source.id, false, failureMessage);
        std::this_thread::sleep_for(std::chrono::milliseconds(700));
    }
}

void VideoSourceWorker::handleFrame(
    cv::Mat& frame,
    recognition::FaceDetector& detector,
    bool detectorReady) {
    const cv::Mat cleanFrame = frame.clone();
    emit cleanFrameReady(m_source.id, toImage(cleanFrame));

    const int processEveryNthFrame = std::max(1, m_detectionConfig.processEveryNthFrame);
    ++m_frameCounter;
    if (detectorReady && m_frameCounter % processEveryNthFrame == 0) {
        processFrame(frame, detector);
    }

    emit frameReady(m_source.id, toImage(frame));
}

void VideoSourceWorker::configureOpenedCapture(cv::VideoCapture& capture) {
    capture.set(cv::CAP_PROP_BUFFERSIZE, 1);
    capture.set(cv::CAP_PROP_FRAME_WIDTH, 1280);
    capture.set(cv::CAP_PROP_FRAME_HEIGHT, 720);
    capture.set(cv::CAP_PROP_FPS, 30);
}

void VideoSourceWorker::processFrame(cv::Mat& frame, recognition::FaceDetector& detector) {
    const auto detections = detector.detect(frame, m_detectionConfig.minFaceSize);

    if (detections.empty()) {
        resetFaceObservation();
        return;
    }

    const auto primaryDetection = std::max_element(
        detections.begin(),
        detections.end(),
        [](const recognition::Detection& left, const recognition::Detection& right) {
            return left.boundingBox.area() < right.boundingBox.area();
        });
    if (primaryDetection == detections.end()) {
        resetFaceObservation();
        return;
    }

    updateFaceObservation(*primaryDetection);
    if (faceObservationReady() && !m_faceObservation.recognitionCompleted) {
        recognizeObservedFace(frame);
    }

    drawDetectionOverlays(frame, detections);
}

void VideoSourceWorker::updateFaceObservation(const recognition::Detection& detection) {
    const auto now = std::chrono::steady_clock::now();
    const auto elapsedSinceLastSeen = m_faceObservation.active
        ? std::chrono::duration_cast<std::chrono::milliseconds>(now - m_faceObservation.lastSeenAt)
        : std::chrono::milliseconds::max();

    const bool sameFace = m_faceObservation.active
        && isSameObservedFace(
            m_faceObservation.boundingBox,
            detection.boundingBox,
            elapsedSinceLastSeen);

    if (!sameFace) {
        m_faceObservation = {};
        m_faceObservation.active = true;
        m_faceObservation.boundingBox = detection.boundingBox;
        m_faceObservation.firstSeenAt = now;
        m_faceObservation.lastSeenAt = now;
        m_faceObservation.consecutiveFrames = 1;
        m_faceObservation.displayName = "Analyzing";
        m_faceObservation.faceImage = detection.faceImage.clone();
        m_faceObservation.recognizerBox = detection.recognizerBox.clone();
        return;
    }

    m_faceObservation.boundingBox = smoothRect(m_faceObservation.boundingBox, detection.boundingBox);
    m_faceObservation.faceImage = detection.faceImage.clone();
    m_faceObservation.recognizerBox = detection.recognizerBox.clone();
    m_faceObservation.lastSeenAt = now;
    ++m_faceObservation.consecutiveFrames;
}

void VideoSourceWorker::resetFaceObservation() {
    m_faceObservation = {};
}

double VideoSourceWorker::faceObservationProgress() const {
    if (!m_faceObservation.active) {
        return 0.0;
    }

    const auto now = std::chrono::steady_clock::now();
    const auto elapsedMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(now - m_faceObservation.firstSeenAt)
            .count();
    const int requiredMs = stableFaceDurationMs(m_detectionConfig);
    return std::clamp(static_cast<double>(elapsedMs) / static_cast<double>(requiredMs), 0.0, 1.0);
}

bool VideoSourceWorker::faceObservationReady() const {
    return m_faceObservation.active
        && m_faceObservation.consecutiveFrames >= 2
        && faceObservationProgress() >= 1.0;
}

void VideoSourceWorker::recognizeObservedFace(cv::Mat& frame) {
    m_faceObservation.recognitionCompleted = true;
    m_faceObservation.recognized = false;
    m_faceObservation.similarity = 0.0;
    m_faceObservation.spoofSuspected = false;
    m_faceObservation.liveScore = 0.0;
    m_faceObservation.spoofScore = 0.0;
    m_faceObservation.displayName = "Unknown";

    auto embedding = !m_faceObservation.recognizerBox.empty()
        ? recognition::SimpleFaceRecognizer::computeEmbedding(frame, m_faceObservation.recognizerBox)
        : recognition::SimpleFaceRecognizer::computeEmbedding(m_faceObservation.faceImage);
    if (embedding.empty()) {
        m_faceObservation.displayName = "Low quality";
        return;
    }

    const bool repositoryAvailable = static_cast<bool>(m_repository);
    const bool snapshotAvailable = static_cast<bool>(m_snapshotService);
    std::optional<core::FaceMatch> match;
    std::string matchWarning;
    std::string livenessWarning;

    if (m_antiSpoofingAnalyzer && m_antiSpoofingAnalyzer->enabled()) {
        const auto livenessResult =
            m_antiSpoofingAnalyzer->analyze(frame, m_faceObservation.boundingBox);
        m_faceObservation.liveScore = livenessResult.liveScore;
        m_faceObservation.spoofScore = livenessResult.spoofScore;
        m_faceObservation.spoofSuspected = livenessResult.spoofSuspected();

        if (livenessResult.spoofSuspected()) {
            const auto spoofPercent = static_cast<int>(std::lround(livenessResult.spoofScore * 100.0));
            const auto livePercent = static_cast<int>(std::lround(livenessResult.liveScore * 100.0));
            const auto screenPercent = static_cast<int>(std::lround(livenessResult.screenScore * 100.0));
            const auto displayPercent = static_cast<int>(std::lround(livenessResult.displayScore * 100.0));
            const auto phonePercent = static_cast<int>(std::lround(livenessResult.phoneScore * 100.0));
            livenessWarning =
                "spoofing suspected: spoof " + std::to_string(spoofPercent)
                + "%, live " + std::to_string(livePercent)
                + "%, screen " + std::to_string(screenPercent)
                + "%, display " + std::to_string(displayPercent)
                + "%, phone " + std::to_string(phonePercent)
                + "%";
            if (!livenessResult.reason.empty()) {
                livenessWarning += " (" + livenessResult.reason + ")";
            }
        } else if (livenessResult.status == recognition::LivenessStatus::Unavailable
                   && !livenessResult.reason.empty()) {
            livenessWarning = livenessResult.reason;
        }
    }

    if (repositoryAvailable) {
        try {
            const auto matchResult =
                m_repository->findBestMatch(embedding, m_detectionConfig.recognitionThreshold);
            if (matchResult.has_value()) {
                match = matchResult.value();
            } else {
                matchWarning = matchResult.error();
            }
        } catch (const std::exception& exception) {
            matchWarning = exception.what();
        } catch (...) {
            matchWarning = "unknown database matching error";
        }
    } else {
        matchWarning = "database unavailable";
    }

    if (!match.has_value() && !m_localProfiles.empty()) {
        std::string localWarning;
        const auto localMatch =
            findLocalBestMatch(m_localProfiles, embedding, m_detectionConfig.recognitionThreshold, localWarning);
        if (localMatch.has_value()) {
            match = localMatch.value();
            matchWarning = repositoryAvailable
                ? "database match unavailable; local watchlist fallback used"
                : "local watchlist fallback used";
        } else if (!localWarning.empty()) {
            matchWarning = matchWarning.empty()
                ? localWarning
                : matchWarning + "; " + localWarning;
        }
    }

    if (m_faceObservation.spoofSuspected
        && m_antiSpoofingAnalyzer
        && m_antiSpoofingAnalyzer->blockSpoofedFaces()) {
        match.reset();
        matchWarning = matchWarning.empty()
            ? "face match blocked by anti-spoofing"
            : matchWarning + "; face match blocked by anti-spoofing";
    }

    const bool hasMatch = match.has_value();
    if (hasMatch) {
        m_faceObservation.recognized = true;
        m_faceObservation.similarity = match->similarity;
        m_faceObservation.displayName = match->profile.fullName;
    }

    const std::string eventKey = hasMatch
        ? "known:" + match->profile.fullName
        : "unknown:" + std::to_string(m_source.id);
    if (!shouldRaiseEvent(eventKey)) {
        return;
    }

    core::RecognitionEvent event;
    event.occurredAt = nowAsText();
    event.cameraId = m_source.id;
    event.cameraName = m_source.name;
    event.personName = hasMatch ? match->profile.fullName : "Unknown";
    event.department = hasMatch ? match->profile.department : "Unassigned";
    event.role = hasMatch ? match->profile.role : "Visitor";
    event.accessLevel = hasMatch ? match->profile.accessLevel : "Needs review";
    event.similarity = hasMatch ? match->similarity : 0.0;
    event.recognized = hasMatch;
    event.portraitPath = hasMatch ? match->profile.previewImagePath.string() : std::string{};
    event.message = hasMatch ? "Face recognized after stable observation" : "Unknown stable face detected";

    if (!matchWarning.empty()) {
        event.message += " | match warning: " + matchWarning;
    }

    if (!livenessWarning.empty()) {
        event.message += " | anti-spoofing: " + livenessWarning;
    }

    if (hasMatch || m_detectionConfig.saveUnknownFaces) {
        if (snapshotAvailable) {
            if (!hasMatch) {
                const auto portraitResult =
                    m_snapshotService->savePortrait(
                        m_faceObservation.faceImage,
                        m_source.name,
                        "unknown");
                if (portraitResult.has_value()) {
                    event.portraitPath = portraitResult.value().string();
                } else {
                    event.message += " | portrait warning: " + portraitResult.error();
                }
            }

            const auto snapshotResult =
                m_snapshotService->save(frame, m_source.name, event.personName);
            if (snapshotResult.has_value()) {
                event.snapshotPath = snapshotResult.value().string();
            } else {
                event.message += " | snapshot warning: " + snapshotResult.error();
            }
        } else {
            event.message += " | snapshot warning: snapshot service unavailable";
        }
    }

    if (repositoryAvailable) {
        const auto insertResult = m_repository->insertEvent(event);
        if (!insertResult.has_value()) {
            event.message += " | db warning: " + insertResult.error();
        }
    } else {
        event.message += " | db warning: database unavailable";
    }

    emit eventRaised(event);
}

void VideoSourceWorker::drawDetectionOverlays(
    cv::Mat& frame,
    const std::vector<recognition::Detection>& detections) const {
    const double progress = faceObservationProgress();

    for (const auto& detection : detections) {
        const bool observed = m_faceObservation.active
            && intersectionOverUnion(detection.boundingBox, m_faceObservation.boundingBox) >= 0.18;

        cv::Scalar color{94, 174, 255};
        std::string label = "Face";
        double barProgress = 0.0;

        if (observed) {
            barProgress = progress;
            if (!m_faceObservation.recognitionCompleted) {
                label = progressLabel(progress);
                color = cv::Scalar(42, 184, 255);
            } else if (m_faceObservation.recognized) {
                label = m_faceObservation.displayName;
                if (m_faceObservation.similarity > 0.0) {
                    const auto score = static_cast<int>(std::lround(m_faceObservation.similarity * 100.0));
                    label += " " + std::to_string(score) + "%";
                }
                if (m_faceObservation.spoofSuspected) {
                    label += " SPOOF?";
                    color = cv::Scalar(58, 83, 255);
                } else {
                    color = cv::Scalar(32, 196, 124);
                }
                barProgress = 1.0;
            } else {
                label = m_faceObservation.displayName;
                if (m_faceObservation.spoofSuspected) {
                    label = "Spoof suspected";
                    color = cv::Scalar(58, 83, 255);
                } else {
                    color = cv::Scalar(58, 83, 255);
                }
                barProgress = 1.0;
            }
        }

        cv::rectangle(frame, detection.boundingBox, color, observed ? 3 : 2);
        drawLabel(frame, detection.boundingBox, label, color);
        if (observed) {
            drawProgressBar(frame, detection.boundingBox, barProgress, color);
        }
    }
}

bool VideoSourceWorker::shouldRaiseEvent(const std::string& key) {
    const auto now = std::chrono::steady_clock::now();
    const auto iterator = m_lastEvents.find(key);
    if (iterator == m_lastEvents.end()) {
        m_lastEvents.emplace(key, now);
        return true;
    }

    const auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - iterator->second);
    if (elapsed.count() < m_detectionConfig.eventCooldownSeconds) {
        return false;
    }

    iterator->second = now;
    return true;
}

bool VideoSourceWorker::shouldRaiseUnknownEvent(const cv::Rect& boundingBox) {
    const auto now = std::chrono::steady_clock::now();
    if (m_unknownConsecutiveDetections <= 0) {
        m_unknownConsecutiveDetections = 1;
        m_lastUnknownBoundingBox = boundingBox;
        m_lastUnknownSeenAt = now;
        return false;
    }

    const auto elapsed =
        std::chrono::duration_cast<std::chrono::milliseconds>(now - m_lastUnknownSeenAt);
    const bool sameRegion =
        elapsed.count() <= 1200
        && intersectionOverUnion(m_lastUnknownBoundingBox, boundingBox) >= 0.22;

    if (sameRegion) {
        ++m_unknownConsecutiveDetections;
    } else {
        m_unknownConsecutiveDetections = 1;
    }

    m_lastUnknownBoundingBox = boundingBox;
    m_lastUnknownSeenAt = now;
    return m_unknownConsecutiveDetections >= 2;
}

QImage VideoSourceWorker::toImage(const cv::Mat& frame) {
    if (frame.empty()) {
        return {};
    }

    cv::Mat rgb;
    cv::cvtColor(frame, rgb, cv::COLOR_BGR2RGB);
    return QImage(
               rgb.data,
               rgb.cols,
               rgb.rows,
               static_cast<int>(rgb.step),
               QImage::Format_RGB888)
        .copy();
}

std::string VideoSourceWorker::nowAsText() {
    const auto now = std::chrono::system_clock::now();
    const auto timeValue = std::chrono::system_clock::to_time_t(now);
    std::tm localTime{};
#ifdef _WIN32
    localtime_s(&localTime, &timeValue);
#else
    localtime_r(&timeValue, &localTime);
#endif

    std::ostringstream stream;
    stream << std::put_time(&localTime, "%Y-%m-%d %H:%M:%S");
    return stream.str();
}

} // namespace diploma::video
