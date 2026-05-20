#pragma once

#include <opencv2/core.hpp>

#include <vector>

namespace diploma::recognition {

class SimpleFaceRecognizer {
public:
    static std::vector<float> computeEmbedding(const cv::Mat& faceImage);
    static std::vector<float> computeEmbedding(const cv::Mat& sourceImage, const cv::Mat& recognizerBox);
    static cv::Mat alignFace(const cv::Mat& sourceImage, const cv::Mat& recognizerBox);
};

} // namespace diploma::recognition
