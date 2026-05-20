#pragma once

#include <opencv2/core.hpp>
#include <string>

namespace diploma::recognition {

struct DisplaySpoofResult {
    double score{0.0};
    std::string reason;
};

class DisplaySpoofDetector {
public:
    explicit DisplaySpoofDetector(double searchScale);

    [[nodiscard]] DisplaySpoofResult analyze(const cv::Mat& frame, const cv::Rect& faceBox) const;

private:
    double m_searchScale{7.5};
};

} // namespace diploma::recognition
