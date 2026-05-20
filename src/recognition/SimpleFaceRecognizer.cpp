#include "SimpleFaceRecognizer.h"

#include <cmath>
#include <filesystem>
#include <numeric>

#include <opencv2/imgproc.hpp>
#ifdef DIPLOMA_ENABLE_DNN_RECOGNITION
#include <opencv2/objdetect/face.hpp>
#endif

namespace diploma::recognition {
namespace {

constexpr int kNormalizedFaceSize = 64;
constexpr int kCellGridSize = 4;
constexpr int kHistogramBins = 8;
constexpr int kCellSize = kNormalizedFaceSize / kCellGridSize;
constexpr int kEmbeddingSize = kCellGridSize * kCellGridSize * kHistogramBins;
constexpr int kSFaceAlignedSize = 112;

std::filesystem::path projectRoot() {
#ifdef DIPLOMA_PROJECT_SOURCE_DIR
    return std::filesystem::path{DIPLOMA_PROJECT_SOURCE_DIR};
#else
    return std::filesystem::current_path();
#endif
}

void l2Normalize(std::vector<float>& embedding) {
    double squaredNorm = 0.0;
    for (const auto value : embedding) {
        squaredNorm += static_cast<double>(value) * static_cast<double>(value);
    }

    const auto norm = static_cast<float>(std::sqrt(squaredNorm));
    if (norm <= 0.0f) {
        return;
    }

    for (auto& value : embedding) {
        value /= norm;
    }
}

#ifdef DIPLOMA_ENABLE_DNN_RECOGNITION
std::filesystem::path sfaceModelPath() {
    return projectRoot() / "assets" / "models" / "face_recognition_sface_2021dec.onnx";
}

cv::Ptr<cv::FaceRecognizerSF> sfaceRecognizer() {
    static cv::Ptr<cv::FaceRecognizerSF> recognizer = []() {
        const auto modelPath = sfaceModelPath();
        if (!std::filesystem::exists(modelPath)) {
            return cv::Ptr<cv::FaceRecognizerSF>{};
        }

        try {
            return cv::FaceRecognizerSF::create(modelPath.string(), "");
        } catch (...) {
            return cv::Ptr<cv::FaceRecognizerSF>{};
        }
    }();

    return recognizer;
}
#endif

std::vector<float> matToEmbeddingVector(const cv::Mat& feature) {
    if (feature.empty()) {
        return {};
    }

    cv::Mat continuous = feature.reshape(1, 1);
    if (!continuous.isContinuous()) {
        continuous = continuous.clone();
    }

    std::vector<float> embedding;
    embedding.reserve(static_cast<std::size_t>(continuous.total()));
    for (int column = 0; column < continuous.cols; ++column) {
        embedding.push_back(continuous.at<float>(0, column));
    }

    l2Normalize(embedding);
    return embedding;
}

cv::Mat toNormalizedGrayFace(const cv::Mat& faceImage) {
    cv::Mat grayscale;
    if (faceImage.channels() == 4) {
        cv::cvtColor(faceImage, grayscale, cv::COLOR_BGRA2GRAY);
    } else if (faceImage.channels() == 3) {
        cv::cvtColor(faceImage, grayscale, cv::COLOR_BGR2GRAY);
    } else {
        grayscale = faceImage.clone();
    }

    cv::Mat resized;
    cv::resize(
        grayscale,
        resized,
        cv::Size(kNormalizedFaceSize, kNormalizedFaceSize),
        0.0,
        0.0,
        cv::INTER_AREA);

    auto clahe = cv::createCLAHE(2.0, cv::Size{8, 8});
    clahe->apply(resized, resized);
    cv::GaussianBlur(resized, resized, cv::Size{3, 3}, 0.0, 0.0, cv::BORDER_DEFAULT);
    return resized;
}

unsigned char computeLbpCode(const cv::Mat& image, int row, int column) {
    const auto center = image.at<unsigned char>(row, column);
    unsigned char code = 0;
    code |= static_cast<unsigned char>((image.at<unsigned char>(row - 1, column - 1) >= center) << 7);
    code |= static_cast<unsigned char>((image.at<unsigned char>(row - 1, column) >= center) << 6);
    code |= static_cast<unsigned char>((image.at<unsigned char>(row - 1, column + 1) >= center) << 5);
    code |= static_cast<unsigned char>((image.at<unsigned char>(row, column + 1) >= center) << 4);
    code |= static_cast<unsigned char>((image.at<unsigned char>(row + 1, column + 1) >= center) << 3);
    code |= static_cast<unsigned char>((image.at<unsigned char>(row + 1, column) >= center) << 2);
    code |= static_cast<unsigned char>((image.at<unsigned char>(row + 1, column - 1) >= center) << 1);
    code |= static_cast<unsigned char>(image.at<unsigned char>(row, column - 1) >= center);
    return code;
}

std::vector<float> computeFallbackLbpEmbedding(const cv::Mat& faceImage) {
    cv::Mat normalizedFace = toNormalizedGrayFace(faceImage);
    if (normalizedFace.empty()) {
        return {};
    }

    std::vector<float> embedding(kEmbeddingSize, 0.0f);

    for (int row = 1; row < normalizedFace.rows - 1; ++row) {
        for (int column = 1; column < normalizedFace.cols - 1; ++column) {
            const auto lbpCode = computeLbpCode(normalizedFace, row, column);
            const int cellRow = std::min((row - 1) / kCellSize, kCellGridSize - 1);
            const int cellColumn = std::min((column - 1) / kCellSize, kCellGridSize - 1);
            const int histogramBin = std::min<int>(lbpCode / 32, kHistogramBins - 1);

            const int offset =
                (cellRow * kCellGridSize + cellColumn) * kHistogramBins + histogramBin;
            embedding[static_cast<std::size_t>(offset)] += 1.0f;
        }
    }

    const float sum = std::accumulate(embedding.begin(), embedding.end(), 0.0f);
    if (sum <= 0.0f) {
        return {};
    }

    for (auto& value : embedding) {
        value /= sum;
    }

    l2Normalize(embedding);
    return embedding;
}

} // namespace

std::vector<float> SimpleFaceRecognizer::computeEmbedding(const cv::Mat& faceImage) {
    if (faceImage.empty()) {
        return {};
    }

#ifdef DIPLOMA_ENABLE_DNN_RECOGNITION
    if (const auto recognizer = sfaceRecognizer(); !recognizer.empty()) {
        try {
            cv::Mat bgrFace;
            if (faceImage.channels() == 4) {
                cv::cvtColor(faceImage, bgrFace, cv::COLOR_BGRA2BGR);
            } else if (faceImage.channels() == 1) {
                cv::cvtColor(faceImage, bgrFace, cv::COLOR_GRAY2BGR);
            } else {
                bgrFace = faceImage;
            }

            cv::Mat alignedFace;
            cv::resize(
                bgrFace,
                alignedFace,
                cv::Size{kSFaceAlignedSize, kSFaceAlignedSize},
                0.0,
                0.0,
                cv::INTER_AREA);

            cv::Mat feature;
            recognizer->feature(alignedFace, feature);
            auto embedding = matToEmbeddingVector(feature);
            if (!embedding.empty()) {
                return embedding;
            }
        } catch (...) {
            // Fall through to deterministic LBP fallback.
        }
    }
#endif

    return computeFallbackLbpEmbedding(faceImage);
}

std::vector<float> SimpleFaceRecognizer::computeEmbedding(
    const cv::Mat& sourceImage,
    const cv::Mat& recognizerBox) {
    const auto alignedFace = alignFace(sourceImage, recognizerBox);
    if (!alignedFace.empty()) {
        return computeEmbedding(alignedFace);
    }

    return {};
}

cv::Mat SimpleFaceRecognizer::alignFace(
    const cv::Mat& sourceImage,
    const cv::Mat& recognizerBox) {
    if (sourceImage.empty() || recognizerBox.empty()) {
        return {};
    }

#ifdef DIPLOMA_ENABLE_DNN_RECOGNITION
    const auto recognizer = sfaceRecognizer();
    if (recognizer.empty()) {
        return {};
    }

    try {
        cv::Mat alignedFace;
        recognizer->alignCrop(sourceImage, recognizerBox, alignedFace);
        return alignedFace;
    } catch (...) {
        return {};
    }
#else
    return {};
#endif
}

} // namespace diploma::recognition
