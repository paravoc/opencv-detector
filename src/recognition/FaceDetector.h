#pragma once

#include <expected>
#include <filesystem>
#include <opencv2/core.hpp>
#include <opencv2/objdetect.hpp>
#include <string>
#include <vector>

#ifdef DIPLOMA_ENABLE_DNN_RECOGNITION
#include <opencv2/objdetect/face.hpp>
#endif

namespace diploma::recognition {

struct Detection {
    cv::Rect boundingBox;
    cv::Mat faceImage;
    cv::Mat recognizerBox;
};

class FaceDetector {
public:
    std::expected<void, std::string> load(const std::filesystem::path& cascadePath);
    std::vector<Detection> detect(const cv::Mat& frame, int minFaceSize);

private:
    cv::CascadeClassifier m_classifier;
    cv::CascadeClassifier m_eyeClassifier;
#ifdef DIPLOMA_ENABLE_DNN_RECOGNITION
    cv::Ptr<cv::FaceDetectorYN> m_yunetDetector;
#endif
    bool m_eyeDetectorAvailable{false};
    bool m_yunetAvailable{false};
};

} // namespace diploma::recognition
